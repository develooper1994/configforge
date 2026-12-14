#include <algorithm>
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
#include <utility>
#include <vector>
#if defined(NATIVE)
#include "parse.hpp"
#else
#include "configforge/cf_serialize.h"
#endif
static std::string num(double d) {
 uint64_t bits; std::memcpy(&bits,&d,8); char b[20]; std::snprintf(b,sizeof b,"n%016llx",(unsigned long long)bits); return b;
}
using rows=std::vector<std::pair<std::string,std::string>>;
#ifndef NATIVE
struct sink_state {
    rows r;
    std::vector<std::unique_ptr<unsigned char[]>> work;
    std::vector<char> text;
};
static cf_bool table(void*,const char* p,size_t){return p?CF_FALSE:CF_TRUE;}
static cf_bool array(void*,const char*,size_t){return CF_FALSE;}
static cf_bool end(void*){return CF_TRUE;}
static void* reserve_work(void* ctx,size_t n){
    auto& s=*static_cast<sink_state*>(ctx);
    s.work.emplace_back(new unsigned char[n]);return s.work.back().get();
}
static char* reserve_text(void* ctx,size_t n){
    auto& s=*static_cast<sink_state*>(ctx);s.text.resize(n);return s.text.data();
}
static cf_bool scalar(void* ctx,const char* p,size_t n,const cf_value* v,cf_bool,const cf_loc*){
    if(!p)return CF_FALSE;
    std::string val;
    switch(v->type){
        case CF_TYPE_TEXT: val="s"+std::string(v->u.t.p,v->u.t.n); break;
        case CF_TYPE_INT: val=num(v->u.i); break;
        case CF_TYPE_REAL: val=num(v->u.r); break;
        case CF_TYPE_BOOL: val=v->u.b?"b1":"b0"; break;
        case CF_TYPE_NULL: val="z"; break;
        default: return CF_FALSE;
    }
    static_cast<sink_state*>(ctx)->r.emplace_back(std::string(p,n),val);
    return CF_TRUE;
}
#endif
static rows read(const std::string& input){
    rows r;
#ifdef NATIVE
    auto data=JSON5::parse(input);
    for(auto& [k,v]:std::get<JSON5::Object>(data)){
       if(auto s=std::get_if<std::string>(&v)) r.emplace_back(k,"s"+*s);
       else if(auto d=std::get_if<double>(&v)) r.emplace_back(k,num(*d));
       else if(auto b=std::get_if<bool>(&v)) r.emplace_back(k,*b?"b1":"b0");
       else if(std::holds_alternative<JSON5::Null>(v)) r.emplace_back(k,"z");
       else throw std::runtime_error("not scalar");
    }
#else
    sink_state s;
    cf_doc_sink sink={};cf_blob blob;cf_error error=CF_ERROR_INIT;
    sink.size=sizeof sink;sink.ctx=&s;sink.begin_table=table;sink.begin_array=array;
    sink.scalar=scalar;sink.end=end;sink.reserve_work=reserve_work;sink.reserve_text=reserve_text;
    cf_blob_mem(&blob,input.data(),input.size(),"pilot.json5");
    const bool ok=cf_codec_decode(cf_codec_by_name("json5"),&blob,&sink,&error);
    if(!ok){
        auto message=std::string(error.message?error.message:"error");cf_error_clear(&error);
        throw std::runtime_error(message);
    }
    cf_error_clear(&error);r=std::move(s.r);
#endif
    std::sort(r.begin(),r.end());
    return r;
}
static uint64_t process_cpu(){
    timespec t;
    if(clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t))throw std::runtime_error("clock");
    return uint64_t(t.tv_sec)*1000000000u+uint64_t(t.tv_nsec);
}
int main(int argc,char** argv){
    if(argc!=3)return 2;
    try{
        std::ifstream f(argv[1],std::ios::binary);
        if(!f)return 2;
        const std::string input((std::istreambuf_iterator<char>(f)),{});
        const std::string mode=argv[2];
        if(mode=="exact"){
            for(const auto& [k,v]:read(input))
                std::cout<<k.size()<<":"<<k<<v.size()<<":"<<v<<"\n";
        }else{
            const auto expected=read(input).size();
            const int runs=std::stoi(mode);
            if(runs<=0)return 2;
            const auto t=process_cpu();
            size_t keep=0;
            for(int i=0;i<runs;++i){
                const auto r=read(input);
                if(r.size()!=expected)return 2;
                for(const auto& [k,v]:r)keep+=k.size()+v.size();
            }
            std::printf("%.1f %zu\n",double(process_cpu()-t)/runs,keep);
        }
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 3;}
}
