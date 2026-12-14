#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/resource.h>
#include <utility>
#include <vector>
#ifdef LAB_TOMLPP
#include <toml++/toml.hpp>
#elif defined(LAB_TOML11)
#include <toml.hpp>
#else
#include "configforge/cf_serialize.h"
#endif

struct unsupported {};
struct row {
    std::string key;
    char kind;
    uint64_t bits;
    std::string text;
};
using rows=std::vector<row>;
static uint64_t float_bits(double x) {
    static_assert(sizeof x==sizeof(uint64_t),"IEEE binary64 required");
    if(std::isnan(x))return UINT64_C(0x7ff8000000000000);
    uint64_t b;
    std::memcpy(&b,&x,sizeof b);
    return b;
}
#ifndef LAB_TOMLPP
#ifndef LAB_TOML11
struct state {
    rows out;
    std::vector<char> text;
    std::vector<std::unique_ptr<unsigned char[]>> work;
    bool wrong_shape=false;
};
static cf_bool shape(void* ctx,const char* p,size_t){
    if(p)static_cast<state*>(ctx)->wrong_shape=true;
    return p?CF_FALSE:CF_TRUE;
}
static cf_bool array(void* ctx,const char*,size_t){
    static_cast<state*>(ctx)->wrong_shape=true;return CF_FALSE;
}
static cf_bool end(void*){return CF_TRUE;}
static char* reserve_text(void* ctx,size_t n){
    auto& s=*static_cast<state*>(ctx);s.text.resize(n);return s.text.data();
}
static void* reserve_work(void* ctx,size_t n){
    auto& s=*static_cast<state*>(ctx);
    s.work.emplace_back(new unsigned char[n]);return s.work.back().get();
}
static cf_bool scalar(void* ctx,const char* p,size_t n,const cf_value* v,cf_bool,const cf_loc*){
    auto& s=*static_cast<state*>(ctx);
    if(!p){s.wrong_shape=true;return CF_FALSE;}
    row r{std::string(p,n),'?',0,{}};
    switch(v->type){
    case CF_TYPE_INT:r.kind='i';r.bits=static_cast<uint64_t>(v->u.i);break;
    case CF_TYPE_BOOL:r.kind='b';r.bits=v->u.b?1:0;break;
    case CF_TYPE_REAL:r.kind='f';r.bits=float_bits(v->u.r);break;
    case CF_TYPE_TEXT:r.kind='s';r.text.assign(v->u.t.p,v->u.t.n);break;
    default:s.wrong_shape=true;return CF_FALSE;
    }
    s.out.push_back(std::move(r));return CF_TRUE;
}
#endif
#endif
static rows parse(std::string_view s){
    rows r;
#ifdef LAB_TOMLPP
    for(const auto& [k,v]:toml::parse(s)){
        auto key=std::string(k.str());
        if(auto p=v.as_integer()) r.push_back({std::move(key),'i',static_cast<uint64_t>(p->get()),{}});
        else if(auto p=v.as_boolean()) r.push_back({std::move(key),'b',p->get()?1u:0u,{}});
        else if(auto p=v.as_floating_point()) r.push_back({std::move(key),'f',float_bits(p->get()),{}});
        else if(auto p=v.as_string()) r.push_back({std::move(key),'s',0,p->get()});
        else throw unsupported{};
    }
#elif defined(LAB_TOML11)
    const auto t=toml::parse_str(std::string(s),toml::spec::v(1,1,0));
    for(const auto& [k,v]:t.as_table()){
        if(v.is_integer()) r.push_back({k,'i',static_cast<uint64_t>(v.as_integer()),{}});
        else if(v.is_boolean()) r.push_back({k,'b',v.as_boolean()?1u:0u,{}});
        else if(v.is_floating()) r.push_back({k,'f',float_bits(v.as_floating()),{}});
        else if(v.is_string()) r.push_back({k,'s',0,v.as_string()});
        else throw unsupported{};
    }
#else
    state st;
    cf_blob b;cf_error err=CF_ERROR_INIT;cf_doc_sink sink={};
    sink.size=sizeof sink;sink.ctx=&st;sink.begin_table=shape;sink.begin_array=array;
    sink.end=end;sink.scalar=scalar;sink.reserve_text=reserve_text;sink.reserve_work=reserve_work;
    cf_blob_mem(&b,s.data(),s.size(),"input.toml");
    bool ok=cf_codec_decode(cf_codec_by_name("toml"),&b,&sink,&err);
    if(!ok){
        std::string msg=err.message?err.message:"unknown";
        cf_error_clear(&err);
        if(st.wrong_shape)throw unsupported{};
        throw std::runtime_error(msg);
    }
    cf_error_clear(&err);r=std::move(st.out);
#endif
    std::sort(r.begin(),r.end(),[](const row& a,const row& b){return a.key<b.key;});
    return r;
}
template<class Out> static void emit(const rows& r,Out&& out) {
    const auto u64=[&](uint64_t b){
        unsigned char x[8];
        for(unsigned i=0;i<8;++i)x[i]=static_cast<unsigned char>(b>>(i*8));
        out(reinterpret_cast<const char*>(x),sizeof x);
    };
    u64(r.size());
    for(const auto& e:r){
        u64(e.key.size());out(e.key.data(),e.key.size());
        out(&e.kind,1);u64(e.bits);
        u64(e.text.size());out(e.text.data(),e.text.size());
    }
}
static uint64_t read_ns(clockid_t c){
    timespec t;
    if(clock_gettime(c,&t)!=0)throw std::runtime_error("clock");
    return uint64_t(t.tv_sec)*1000000000u+uint64_t(t.tv_nsec);
}
int main(int argc,char** argv){
    try{
        if(argc!=3)return 2;
        std::ifstream f(argv[1],std::ios::binary);
        if(!f)return 2;
        std::string s((std::istreambuf_iterator<char>(f)),{});
        std::string mode=argv[2];
        if(mode=="exact"){
            emit(parse(s),[](const char* p,size_t n){std::cout.write(p,static_cast<std::streamsize>(n));});
            return std::cout?0:2;
        }
        const int repeat=std::stoi(mode);
        if(repeat<1)return 2;
        // A row is materialized, sorted and destroyed on every call. Receipt
        // serialization itself is checked separately so it cannot hide parser cost.
        const auto warm=parse(s).size();
        unsigned long long witness=0;
        const auto wall=read_ns(CLOCK_MONOTONIC),cpu=read_ns(CLOCK_PROCESS_CPUTIME_ID);
        for(int i=0;i<repeat;++i){
            const auto r=parse(s);
            if(r.size()!=warm)return 2;
            for(const auto& e:r)
                witness+=e.bits+e.text.size()+e.key.size()+static_cast<unsigned>(e.kind);
        }
        const auto dcpu=read_ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;
        const auto dwall=read_ns(CLOCK_MONOTONIC)-wall;
        struct rusage u;
        if(getrusage(RUSAGE_SELF,&u)!=0)return 2;
        std::printf("%llu %.1f %.1f %ld\n",witness,double(dcpu)/repeat,double(dwall)/repeat,u.ru_maxrss);
    }catch(const unsupported&){return 4;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 3;}
}
