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
#include <string_view>
#include <utility>
#include <vector>
#if defined(P_INIH)
#include "ini.h"
#elif defined(P_TINY)
#include "cbor.h"
#elif defined(P_LIBCB)
#include <cbor.h>
#else
#include "configforge/cf_serialize.h"
#endif
using row=std::pair<std::string,std::string>;
using rows=std::vector<row>;
#if defined(P_INIH)
static int entry(void* ctx,const char* sec,const char* key,const char* val){
    if(!key || !val)return 0;
    std::string k=sec;
    if(!k.empty())k+='.';
    k+=key;
    static_cast<rows*>(ctx)->emplace_back(std::move(k),"s"+std::string(val));
    return 1;
}
#elif !defined(P_TINY) && !defined(P_LIBCB)
struct state{
    rows out;
    std::vector<std::unique_ptr<unsigned char[]>> work;
    std::vector<std::string> path;
    std::vector<char> str;
};
static cf_bool table(void* ptr,const char* key,size_t n){
    auto& s=*static_cast<state*>(ptr);
    s.path.emplace_back(key?std::string(key,n):std::string{});
    return CF_TRUE;
}
static cf_bool array(void*,const char*,size_t){return CF_FALSE;}
static cf_bool end(void* ptr){
    auto& s=*static_cast<state*>(ptr);
    if(s.path.empty())return CF_FALSE;
    s.path.pop_back();return CF_TRUE;
}
static void* reserve_work(void* ptr,size_t n) {
    auto& s=*static_cast<state*>(ptr);
    s.work.emplace_back(new unsigned char[n]);return s.work.back().get();
}
static char* reserve_text(void* ptr,size_t n) {
    auto& s=*static_cast<state*>(ptr);s.str.resize(n);return s.str.data();
}
static cf_bool scalar(void* ptr,const char* p,size_t n,const cf_value* v,cf_bool,const cf_loc*){
    if(!p)return CF_FALSE;
    auto& s=*static_cast<state*>(ptr);
    std::string k;
    for(const auto& frame:s.path){if(!frame.empty()){k+=frame;k+='.';}}
    k.append(p,n);
    if(v->type==CF_TYPE_TEXT)s.out.emplace_back(std::move(k),"s"+std::string(v->u.t.p,v->u.t.n));
    else if(v->type==CF_TYPE_INT)s.out.emplace_back(std::move(k),"i"+std::to_string(v->u.i));
    else if(v->type==CF_TYPE_BOOL)s.out.emplace_back(std::move(k),v->u.b?"btrue":"bfalse");
    else return CF_FALSE;
    return CF_TRUE;
}
#endif
#if defined(P_TINY)
static void ck(CborError e){if(e!=CborNoError)throw std::runtime_error(cbor_error_string(e));}
#elif defined(P_LIBCB)
struct del_cbor {
    void operator()(cbor_item_t* x)const{if(x)cbor_decref(&x);}
};
#endif
static rows parse(const std::string& input,const char* format){
    rows r;
#if defined(P_INIH)
    (void)format;
    if(ini_parse_string(input.c_str(),entry,&r)!=0)throw std::runtime_error("inih refusal");
#elif defined(P_TINY)
    (void)format;
    CborParser p;CborValue root,iter;
    const auto* input_ptr=reinterpret_cast<const uint8_t*>(input.data());
    ck(cbor_parser_init(input_ptr,input.size(),0,&p,&root));
    ck(cbor_value_validate(&root,CborValidateUtf8|CborValidateCompleteData));
    if(!cbor_value_is_map(&root)||!cbor_value_is_length_known(&root))throw std::runtime_error("not a definite map");
    ck(cbor_value_enter_container(&root,&iter));
    while(!cbor_value_at_end(&iter)){
        char key[64];size_t n=sizeof key;
        if(!cbor_value_is_text_string(&iter))throw std::runtime_error("nontext key");
        ck(cbor_value_copy_text_string(&iter,key,&n,&iter));
        if(cbor_value_is_integer(&iter)){
            int64_t i;ck(cbor_value_get_int64_checked(&iter,&i));
            r.emplace_back(std::string(key,n),"i"+std::to_string(i));ck(cbor_value_advance_fixed(&iter));
        }else if(cbor_value_is_text_string(&iter)){
            char buf[512];size_t sz=sizeof buf;
            ck(cbor_value_copy_text_string(&iter,buf,&sz,&iter));
            r.emplace_back(std::string(key,n),"s"+std::string(buf,sz));
        }else throw std::runtime_error("unsupported value");
    }
    ck(cbor_value_leave_container(&root,&iter));
    if(cbor_value_get_next_byte(&root)!=input_ptr+input.size())throw std::runtime_error("trailing");
#elif defined(P_LIBCB)
    (void)format;
    cbor_load_result status{};
    const std::unique_ptr<cbor_item_t,del_cbor> root(cbor_load(reinterpret_cast<const unsigned char*>(input.data()), input.size(),&status));
    if(!root||status.read!=input.size()||!cbor_isa_map(root.get())||!cbor_map_is_definite(root.get()))throw std::runtime_error("invalid map");
    const cbor_pair* pairs=cbor_map_handle(root.get());
    for(size_t i=0;i<cbor_map_size(root.get());++i){
        auto k=pairs[i].key,v=pairs[i].value;
        if(!cbor_isa_string(k)||!cbor_string_is_definite(k))throw std::runtime_error("nontext key");
        const char* kb=reinterpret_cast<const char*>(cbor_string_handle(k));
        std::string key(kb,cbor_string_length(k));
        if(cbor_is_int(v)){
            const uint64_t mag=cbor_get_int(v);
            if(mag>INT64_MAX)throw std::runtime_error("not signed int");
            int64_t num=static_cast<int64_t>(mag);
            if(cbor_isa_negint(v))num=-1-num;
            r.emplace_back(std::move(key),"i"+std::to_string(num));
        }else if(cbor_isa_string(v)&&cbor_string_is_definite(v)){
            const char* vb=reinterpret_cast<const char*>(cbor_string_handle(v));
            r.emplace_back(std::move(key),"s"+std::string(vb,cbor_string_length(v)));
        }else throw std::runtime_error("unsupported value");
    }
#else
    state s;
    cf_doc_sink sink={};cf_blob blob;cf_error error=CF_ERROR_INIT;
    sink.size=sizeof sink;sink.ctx=&s;sink.begin_table=table;sink.begin_array=array;
    sink.scalar=scalar;sink.end=end;sink.reserve_work=reserve_work;sink.reserve_text=reserve_text;
    cf_blob_mem(&blob,input.data(),input.size(),"pilot");
    const bool ok=cf_codec_decode(cf_codec_by_name(format),&blob,&sink,&error);
    if(!ok){
        auto message=std::string(error.message?error.message:"error");cf_error_clear(&error);
        throw std::runtime_error(message);
    }
    cf_error_clear(&error);r=std::move(s.out);
#endif
    std::sort(r.begin(),r.end());
    return r;
}
static uint64_t clk(clockid_t id){timespec t;if(clock_gettime(id,&t))throw std::runtime_error("clock");return uint64_t(t.tv_sec)*1000000000u+uint64_t(t.tv_nsec);}
int main(int argc,char** argv){
    if(argc!=4)return 2;
    try{
        std::ifstream f(argv[1],std::ios::binary);if(!f)return 2;
        const std::string input((std::istreambuf_iterator<char>(f)),{});
        const std::string mode=argv[2];
        if(mode=="exact"){
            for(const auto& [k,v]:parse(input,argv[3]))std::cout<<k.size()<<":"<<k<<v.size()<<":"<<v<<"\n";
        }else{
            const auto expected=parse(input,argv[3]).size();
            const int runs=std::stoi(mode);if(runs<=0)return 2;
            const auto w=clk(CLOCK_MONOTONIC),t=clk(CLOCK_PROCESS_CPUTIME_ID);size_t keep=0;
            for(int i=0;i<runs;++i){const auto r=parse(input,argv[3]);if(r.size()!=expected)return 2;for(const auto& [k,v]:r)keep+=k.size()+v.size();}
            std::printf("%.1f %.1f %zu\n",double(clk(CLOCK_PROCESS_CPUTIME_ID)-t)/runs,double(clk(CLOCK_MONOTONIC)-w)/runs,keep);
        }
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 3;}
}
