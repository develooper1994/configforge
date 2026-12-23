#define _POSIX_C_SOURCE 200809L
#include <configforge/cf_serialize.h>
#include <SimpleIni.h>
#include <toml++/toml.hpp>
#include <rapidjson/document.h>
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <time.h>
using Rows=std::vector<std::pair<std::string,int64_t>>;

static int64_t number(const char* p,size_t n){
    int64_t val=0;auto z=std::from_chars(p,p+n,val);
    if(z.ec!=std::errc{}||z.ptr!=p+n)std::abort();
    return val;
}
struct Context {
    Rows rows;
    std::unique_ptr<std::max_align_t[]> workspace;
    size_t slots;
    size_t used=0;
    unsigned depth=0;
    explicit Context(size_t bytes):workspace(new std::max_align_t[(bytes+sizeof(std::max_align_t)-1)/sizeof(std::max_align_t)]),slots((bytes+sizeof(std::max_align_t)-1)/sizeof(std::max_align_t)){}
};
static void* reserve(void* ptr,size_t n){
    auto& c=*static_cast<Context*>(ptr);
    const size_t a=sizeof(std::max_align_t);
    const size_t m=(n+a-1)/a;
    if(m>c.slots-c.used)return nullptr;
    auto p=c.workspace.get()+c.used;
    c.used+=m;
    return p;
}
static cf_bool begin(void* ptr,const char* name,size_t){
    auto& c=*static_cast<Context*>(ptr);
    if(name||c.depth)return CF_FALSE;
    ++c.depth;
    return CF_TRUE;
}
static cf_bool end(void* ptr){
    auto& c=*static_cast<Context*>(ptr);
    if(c.depth!=1)return CF_FALSE;
    --c.depth;
    return CF_TRUE;
}
static cf_bool row(void* ptr,const char* name,size_t n,const cf_value* val,cf_bool,const cf_loc*){
    auto& c=*static_cast<Context*>(ptr);
    if(!name||c.depth!=1)return CF_FALSE;
    if(val->type==CF_TYPE_INT)c.rows.emplace_back(std::string(name,n),val->u.i);
    else if(val->type==CF_TYPE_TEXT)c.rows.emplace_back(std::string(name,n),number(val->u.t.p,val->u.t.n));
    else return CF_FALSE;
    return CF_TRUE;
}
static void cf_read(Context& c,const cf_codec* codec,const std::string& text){
    cf_doc_sink sink{};
    sink.size=sizeof sink;sink.begin_table=begin;sink.begin_array=begin;sink.scalar=row;sink.end=end;
    sink.ctx=&c;sink.reserve_work=reserve;sink.reserve_text=+[](void* p,size_t n){return static_cast<char*>(reserve(p,n));};
    cf_blob blob{text.data(),text.size(),"<fixture>"};
    cf_error err{};
    if(!cf_codec_decode(codec,&blob,&sink,&err)) { std::fprintf(stderr,"reader error: %s\n",err.message);std::abort();}
}
static void peer_read(Rows& rows,const std::string& fmt,const std::string& text){
    if(fmt=="ini"){
        CSimpleIniA ini;
        if(ini.LoadData(text.data(),text.size())<0)std::abort();
        CSimpleIniA::TNamesDepend keys;
        ini.GetAllKeys("",keys);
        for(const auto& k:keys){
            const char* v=ini.GetValue("",k.pItem,nullptr);
            if(!v)std::abort();
            rows.emplace_back(k.pItem,number(v,std::strlen(v)));
        }
    }else if(fmt=="toml"){
        auto t=toml::parse(std::string_view(text));
        for(const auto& [k,v]:t){
            const auto* i=v.as_integer();
            if(!i)std::abort();
            rows.emplace_back(std::string(k.str()),i->get());
        }
    }else{
        rapidjson::Document d;
        d.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(),text.size());
        if(d.HasParseError()||!d.IsObject())std::abort();
        for(auto m=d.MemberBegin();m!=d.MemberEnd();++m){
            if(!m->value.IsInt64())std::abort();
            rows.emplace_back(std::string(m->name.GetString(),m->name.GetStringLength()),m->value.GetInt64());
        }
    }
}
static uint64_t ns(clockid_t clock){timespec t{};if(clock_gettime(clock,&t))std::abort();return uint64_t(t.tv_sec)*1000000000+t.tv_nsec;}
int main(int argc,char** argv){
    if(argc!=6)return 2;
    const std::string fmt=argv[1],path=argv[3];
    const bool peer=std::string(argv[2])=="peer", output=std::atoi(argv[5]);
    const size_t reps=std::strtoul(argv[4],nullptr,10);
    std::ifstream in(path,std::ios::binary);
    if(!in||!reps)return 2;
    const std::string text{std::istreambuf_iterator<char>(in),{}};
    const cf_codec* c=cf_codec_by_name(fmt.c_str());
    if(!c)return 2;
    // Workspace is preallocated uniformly for CF; only used bytes count toward RSS.
    Context ctx(peer ? 0 : 32u*1024u*1024u);
    const auto run=[&](){
        ctx.rows.clear();ctx.used=0;
        if(peer)peer_read(ctx.rows,fmt,text);
        else cf_read(ctx,c,text);
        std::sort(ctx.rows.begin(),ctx.rows.end());
    };
    run();
    uint64_t cpu=ns(CLOCK_PROCESS_CPUTIME_ID),wall=ns(CLOCK_MONOTONIC);
    for(size_t i=0;i<reps;i++)run();
    cpu=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;wall=ns(CLOCK_MONOTONIC)-wall;
    if(output)for(const auto& r:ctx.rows)std::printf("%zu:%s=%lld\n",r.first.size(),r.first.c_str(),static_cast<long long>(r.second));
    FILE* f=fopen("/proc/self/status","r");long peak=-1;char buf[128];
    if(f){while(fgets(buf,sizeof buf,f))if(sscanf(buf,"VmHWM: %ld kB",&peak)==1)break;fclose(f);}
    std::fprintf(stderr,"%llu %llu %ld %zu\n",(unsigned long long)cpu,(unsigned long long)wall,peak,ctx.used*sizeof(std::max_align_t));
}
