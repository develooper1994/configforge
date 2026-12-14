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
#if defined(RY_PILOT)
#define RYML_SINGLE_HDR_DEFINE_NOW
#include "rapidyaml.hpp"
#else
#include "configforge/cf_serialize.h"
#endif
using rows=std::vector<std::pair<std::string,std::string>>;
#ifndef RY_PILOT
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
    if(!p || v->type!=CF_TYPE_TEXT)return CF_FALSE;
    auto& s=*static_cast<sink_state*>(ctx);
    s.r.emplace_back(std::string(p,n),std::string(v->u.t.p,v->u.t.n));
    return CF_TRUE;
}
#endif
static rows read(const std::string& input){
    rows r;
#ifdef RY_PILOT
    auto t=ryml::parse_in_arena(c4::csubstr(input.data(),input.size()));
    const auto root=t.crootref();
    if(!root.is_map())throw std::runtime_error("not a flat map");
    for(auto ch:root.children()){
        if(!ch.has_val() || !ch.has_key() || ch.is_container())throw std::runtime_error("not a text scalar");
        auto k=ch.key(),v=ch.val();
        r.emplace_back(std::string(k.str,k.len),std::string(v.str,v.len));
    }
#else
    sink_state s;
    cf_doc_sink sink={};cf_blob blob;cf_error error=CF_ERROR_INIT;
    sink.size=sizeof sink;sink.ctx=&s;sink.begin_table=table;sink.begin_array=array;
    sink.scalar=scalar;sink.end=end;sink.reserve_work=reserve_work;sink.reserve_text=reserve_text;
    cf_blob_mem(&blob,input.data(),input.size(),"pilot.yaml");
    const bool ok=cf_codec_decode(cf_codec_by_name("yaml"),&blob,&sink,&error);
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
