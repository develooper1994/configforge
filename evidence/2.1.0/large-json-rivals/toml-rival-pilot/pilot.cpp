#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <stdexcept>
#ifdef LAB_TOMLPP
#include <toml++/toml.hpp>
#elif defined(LAB_TOML11)
#include <toml.hpp>
#else
#include "configforge/cf_serialize.h"
#endif
using rows = std::map<std::string,std::string>;
#ifndef LAB_TOMLPP
#ifndef LAB_TOML11
static cf_bool shape(void*,const char* name,size_t){return name==nullptr?CF_TRUE:CF_FALSE;}
static cf_bool finish(void*){return CF_TRUE;}
static cf_bool scalar(void* ctx,const char* name,size_t n,const cf_value* v,cf_bool,const cf_loc*){
    if(!name) return CF_FALSE;
    auto& r=*static_cast<rows*>(ctx);
    std::string value;
    switch(v->type) {
    case CF_TYPE_INT: value="i"+std::to_string(v->u.i);break;
    case CF_TYPE_BOOL: value=v->u.b?"b1":"b0";break;
    case CF_TYPE_TEXT: value="s"+std::string(v->u.t.p,v->u.t.n);break;
    default:return CF_FALSE;
    }
    return r.emplace(std::string(name,n),value).second?CF_TRUE:CF_FALSE;
}
#endif
#endif
int main() {
    std::string s((std::istreambuf_iterator<char>(std::cin)),{});
    rows out;
    try {
#ifdef LAB_TOMLPP
        for(const auto& [k,v]:toml::parse(std::string_view(s))){
            auto key=std::string(k.str());
            if(auto p=v.as_integer()) out[key]="i"+std::to_string(p->get());
            else if(auto p=v.as_boolean()) out[key]=p->get()?"b1":"b0";
            else if(auto p=v.as_string()) out[key]="s"+p->get();
            else return 3;
        }
#elif defined(LAB_TOML11)
        const auto t=toml::parse_str(s,toml::spec::v(1,1,0));
        for(const auto& [k,v]:t.as_table()){
            if(v.is_integer()) out[k]="i"+std::to_string(v.as_integer());
            else if(v.is_boolean()) out[k]=v.as_boolean()?"b1":"b0";
            else if(v.is_string()) out[k]="s"+v.as_string();
            else return 3;
        }
#else
        cf_doc_sink sink={};cf_blob blob;cf_error error=CF_ERROR_INIT;
        sink.size=sizeof sink;sink.ctx=&out;sink.begin_table=shape;
        sink.begin_array=shape;sink.end=finish;sink.scalar=scalar;
        cf_blob_mem(&blob,s.data(),s.size(),"pilot.toml");
        bool ok=cf_codec_decode(cf_codec_by_name("toml"),&blob,&sink,&error);
        if(!ok)std::cerr<<(error.message?error.message:"error")<<"\n";
        cf_error_clear(&error);
        if(!ok)return 3;
#endif
    } catch(const std::exception& e) {std::cerr<<e.what()<<"\n";return 3;}
    for(const auto& [k,v]:out)
        std::cout<<k.size()<<":"<<k<<"="<<v.size()<<":"<<v<<"\n";
}
