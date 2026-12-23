#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <time.h>
#include <rapidjson/prettywriter.h>
#include <configforge/cf_serialize.h>

struct R { std::string k,v; };
struct OS {
  using Ch=char;
  char *dst;
  size_t cap;
  size_t n=0;
  void Put(char c){if(n<cap)dst[n]=c; ++n;}
  void Flush(){}
};
static size_t cf_run(const std::vector<R>&rows, char *buf, size_t cap,void *state,const cf_codec*c) {
    cf_sink out; cf_doc_sink writer;
    cf_sink_init(&out,buf,cap);
    if(!c->encoder(&out,state,&writer) || !writer.begin_table(writer.ctx,nullptr,0))return 0;
    for(auto &r:rows) {
        cf_value v; cf_value_text(&v,r.v.c_str(),r.v.size());
        if(!writer.scalar(writer.ctx,r.k.c_str(),r.k.size(),&v,CF_FALSE,nullptr))return 0;
    }
    if(!writer.end(writer.ctx)||cf_sink_overflowed(&out))return 0;
    return out.len;
}
static size_t rj_run(const std::vector<R>&rows,char *buf,size_t cap){
    OS s{buf,cap}; rapidjson::PrettyWriter<OS> w(s); w.SetIndent(' ',2);
    if(!w.StartObject())return 0;
    for(auto&r:rows) if(!w.Key(r.k.c_str(),r.k.size())||!w.String(r.v.c_str(),r.v.size()))return 0;
    if(!w.EndObject())return 0; s.Put('\n'); return s.n<=cap?s.n:0;
}
static uint64_t ns(clockid_t id){
    timespec t;
    if(clock_gettime(id,&t)) abort();
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}
int main(int argc,char**argv){
    if(argc!=4 && argc!=5)return 2;
    auto name=std::string(argv[1]);int repeats=atoi(argv[3]);bool dump=argc==5;
    if((name!="cf"&&name!="rapid")||repeats<1||(dump&&repeats!=1))return 2;
    std::ifstream src(argv[2]);
    if(!src)return 2;
    std::string l;std::vector<R> rows;size_t cap=2;
    while(std::getline(src,l)){
        auto i=l.find('\t');if(i==std::string::npos)return 2;
        rows.push_back({l.substr(0,i),l.substr(i+1)});
        cap+=10+6*l.size();
    }
    std::unique_ptr<char[]> buf(new char[cap]); // equally preallocated, pages touched by each writer
    const cf_codec*c=cf_codec_by_name("json");
    if(!c||!c->encoder)return 2;
    void *state=malloc(c->encoder_state_size);if(!state)return 2;
    if (getenv("EXACT_CAP")) {
        size_t need=cf_run(rows,nullptr,0,state,c);
        if(!need)return 2;
        cap=need+1;
        buf.reset(new char[cap]);
    }
    auto run=[&](){return name=="cf"?cf_run(rows,buf.get(),cap,state,c):rj_run(rows,buf.get(),cap);};
    if(repeats>1&&!run())return 1;
    size_t n=0;uint64_t t=ns(CLOCK_PROCESS_CPUTIME_ID),w=ns(CLOCK_MONOTONIC);
    for(int i=0;i<repeats;i++){
        n=run();if(!n)return 1;
        asm volatile("" : : "g"(buf.get()), "g"(n) : "memory");
    }
    t=ns(CLOCK_PROCESS_CPUTIME_ID)-t;w=ns(CLOCK_MONOTONIC)-w;
    long rss=-1;std::ifstream proc("/proc/self/status");
    while(std::getline(proc,l))if(sscanf(l.c_str(),"VmHWM: %ld kB",&rss)==1)break;
    fprintf(stderr,"%llu %llu %ld\n",(unsigned long long)t,(unsigned long long)w,rss);
    if(dump)fwrite(buf.get(),1,n,stdout);
    else{
        uint64_t h=14695981039346656037ULL;
        for(size_t i=0;i<n;i++)h=(h^(unsigned char)buf[i])*1099511628211ULL;
        printf("%zu %016llx\n",n,(unsigned long long)h);
    }
    free(state);return 0;
}
