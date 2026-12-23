#define _POSIX_C_SOURCE 200809L
#include <configforge/cf_serialize.h>
#include <SimpleIni.h>
#include <toml++/toml.hpp>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <ostream>
#include <string>
#include <vector>
#include <time.h>

struct Row {std::string k; int64_t value;};
struct Dest {
    char* p;
    size_t cap, len=0;
    void add(const char* s,size_t n){
        if (n>cap-len) std::abort();
        if(n) std::memcpy(p+len,s,n);
        len+=n;
    }
};
struct IniOut : CSimpleIniA::OutputWriter {
    Dest& d;
    explicit IniOut(Dest& out):d(out){}
    void Write(const char* s) override {d.add(s,std::strlen(s));}
};
struct TomlOut : std::streambuf {
    Dest& d;
    explicit TomlOut(Dest& out):d(out){}
    std::streamsize xsputn(const char* s,std::streamsize n) override {d.add(s,static_cast<size_t>(n));return n;}
    int overflow(int c) override {
        if(c!=traits_type::eof()){ char x=static_cast<char>(c); d.add(&x,1);}
        return traits_type::not_eof(c);
    }
};
static uint64_t ns(clockid_t id) { timespec t{}; if(clock_gettime(id,&t))std::abort();return uint64_t(t.tv_sec)*1000000000+t.tv_nsec; }
static uint64_t rng(uint64_t& seed){ seed=seed*6364136223846793005ULL+1; return seed; }

static size_t cfg(const std::vector<Row>& rows, const cf_codec* c, void* st,char* p,size_t cap,bool compact,bool nested){
    cf_sink out;cf_sink_init(&out,p,cap);
    cf_doc_sink sink{};
    if(!c->encoder(&out,st,&sink))std::abort();
    if(compact)static_cast<cf_encoder_head*>(st)->flags=CF_ENCODE_COMPACT;
    if(!sink.begin_table(sink.ctx,nullptr,0))std::abort();
    if(nested && !sink.begin_table(sink.ctx,"section",7))std::abort();
    for(const Row& row:rows){
       cf_value v;cf_value_int(&v,row.value);
       if(!sink.scalar(sink.ctx,row.k.data(),row.k.size(),&v,CF_FALSE,nullptr))std::abort();
    }
    if(nested && !sink.end(sink.ctx))std::abort();
    if(!sink.end(sink.ctx))std::abort();
    return out.len;
}

int main(int argc,char** argv){
    if(argc!=10)return 2;
    const std::string fmt=argv[1],mode=argv[2];
    size_t n=std::strtoul(argv[3],nullptr,10);
    uint64_t seed=std::strtoull(argv[4],nullptr,10);
    size_t reps=std::strtoul(argv[5],nullptr,10);
    const bool longkeys=std::atoi(argv[6]), tight=std::atoi(argv[7]);
    const int action=std::atoi(argv[8]), style=std::atoi(argv[9]);
    if(!n||n>16000||!reps)return 2;
    bool ini=fmt=="ini", peer=mode=="peer", compact=style&1, nested=style&2;
    const cf_codec* c=cf_codec_by_name(fmt.c_str());
    if(!c||!c->encoder)return 2;
    std::unique_ptr<void,decltype(&std::free)> state(std::malloc(c->encoder_state_size),&std::free);
    if(!state)return 2;
    std::vector<Row> data;data.reserve(n);
    CSimpleIniA simple;
    simple.SetSpaces(!compact);
    toml::table table;
    for(size_t i=0;i<n;i++){
        char prefix[32];std::snprintf(prefix,sizeof prefix,"k%07u",unsigned(i));
        std::string key=prefix;
        if(longkeys) {
            size_t len=24+rng(seed)%70;
            while(key.size()<len)key+=char('a'+(rng(seed)>>32)%26);
        }
        int64_t value=int64_t(rng(seed)>>4)%20001-10000;
        data.push_back(Row{key,value});
        if(peer&&ini){auto v=std::to_string(value);if(simple.SetValue(nested?"section":"",key.c_str(),v.c_str())<0)std::abort();}
        if(peer&&!ini)table.insert(key,value);
    }
    size_t capacity=n*120+128;
    std::vector<char> buf(capacity+2);
    char* p=buf.data()+1;
    size_t expected=cfg(data,c,state.get(),nullptr,0,compact,nested);
    if(expected+3>capacity)return 2;
    if(tight)capacity=expected+1;
    if(action==2){
        if(peer||n>32)return 2;
        for(size_t cap=0;cap<=expected+2;cap++){
            std::fill(buf.begin(),buf.end(),0x5a);
            if(cfg(data,c,state.get(),cap?p:nullptr,cap,compact,nested)!=expected||
                buf[0]!=0x5a||buf[cap+1]!=0x5a)std::abort();
            if(std::fwrite(buf.data(),1,cap+2,stdout)!=cap+2)return 2;
        }
        return 0;
    }
    auto emit=[&]()->size_t {
        if(!peer)return cfg(data,c,state.get(),p,capacity,compact,nested);
        Dest d{p,capacity};
        if(ini){
            IniOut out(d);
            if(simple.Save(out,false)<0)std::abort();
        }else{
            TomlOut out(d);
            std::ostream stream(&out);
            stream<<toml::toml_formatter{table};
            if(!stream)std::abort();
            if(d.len && d.p[d.len-1]!='\n')d.add("\n",1);
        }
        return d.len;
    };
    size_t result=emit();
    uint64_t cpu=ns(CLOCK_PROCESS_CPUTIME_ID),wall=ns(CLOCK_MONOTONIC);
    for(size_t i=0;i<reps;i++)result=emit();
    cpu=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;wall=ns(CLOCK_MONOTONIC)-wall;
    if(action==1&&std::fwrite(p,1,result,stdout)!=result)return 2;
    FILE* f=fopen("/proc/self/status","r");long peak=-1;char line[120];
    if(f){while(fgets(line,sizeof line,f))if(sscanf(line,"VmHWM: %ld kB",&peak)==1)break;fclose(f);}
    fprintf(stderr,"%llu %llu %ld\n",(unsigned long long)cpu,(unsigned long long)wall,peak);
}
