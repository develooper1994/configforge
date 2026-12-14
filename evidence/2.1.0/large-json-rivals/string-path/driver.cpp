#include "configforge/cf_serialize.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

struct sink_state {
    std::vector<char> text;
    bool exact = false;
    bool refuse = false;
    bool no_storage = false;
    uint64_t hint = 0;
};
static void bytes(const char* p, size_t n){
    for(size_t i=0;i<n;++i) std::printf("%02x",static_cast<unsigned char>(p[i]));
}
static void key(void* ptr, const char* p,size_t n,char tag){
    auto& s=*static_cast<sink_state*>(ptr);
    if(!s.exact){s.hint+=(p && n ? static_cast<unsigned char>(p[n-1]):0)+n+tag;return;}
    if(p){std::printf("%c%zu:",tag,n);bytes(p,n);}else std::printf("%c-",tag);
}
static cf_bool obj(void* s,const char* p,size_t n){key(s,p,n,'{');return CF_TRUE;}
static cf_bool arr(void* s,const char* p,size_t n){key(s,p,n,'[');return CF_TRUE;}
static cf_bool end(void* ptr){auto& s=*static_cast<sink_state*>(ptr);
    if(s.exact) std::putchar(']'); else ++s.hint; return CF_TRUE;}
static char* reserve(void* ptr,size_t n){
    auto& s=*static_cast<sink_state*>(ptr);
    if(s.exact) std::printf("R%zu;",n);
    if(s.refuse) return nullptr;
    s.text.resize(n);return s.text.data();
}
static cf_bool value(void* ptr,const char* p,size_t n,const cf_value* v,cf_bool textual,const cf_loc* at){
    auto& s=*static_cast<sink_state*>(ptr);
    key(ptr,p,n,'=');
    uint64_t b=0;
    if(v->type==CF_TYPE_REAL)std::memcpy(&b,&v->u.r,sizeof b);
    if(v->type==CF_TYPE_INT)b=static_cast<uint64_t>(v->u.i);
    if(v->type==CF_TYPE_BOOL)b=static_cast<uint64_t>(v->u.b);
    if(v->type==CF_TYPE_TEXT){
        if(s.exact){std::printf("T%zu:",v->u.t.n);bytes(v->u.t.p,v->u.t.n);
            std::printf("N%u;",unsigned(static_cast<unsigned char>(v->u.t.p[v->u.t.n])));}
        else if(v->u.t.n) b=v->u.t.n+static_cast<unsigned char>(v->u.t.p[v->u.t.n/2]);
    }
    if(s.exact) std::printf("%u.%u.%u.%u.%016llx;",unsigned(v->type),unsigned(textual),
                             at->line,at->col,static_cast<unsigned long long>(b));
    else s.hint+=b;
    return CF_TRUE;
}
static bool decode(const char *data,size_t n,bool json5,sink_state& state){
    cf_doc_sink s={};
    s.size=sizeof s;s.ctx=&state;s.begin_table=obj;s.begin_array=arr;s.scalar=value;s.end=end;
    if(!state.no_storage) s.reserve_text=reserve;
    cf_blob b;cf_error e=CF_ERROR_INIT;
    cf_blob_mem(&b,data,n,"input");
    bool ok=cf_codec_decode(cf_codec_by_name(json5?"json5":"json"),&b,&s,&e);
    if(state.exact){
        if(ok) std::puts("OK");
        else std::printf("ERR %d %d %u %u %zu %s\n",e.code,e.reason,e.where.line,e.where.col,
                          e.offset,e.message?e.message:"");
    }
    cf_error_clear(&e);return ok;
}
int main(int argc,char** argv){
    sink_state state;
    if(argc==1){
        state.exact=true;
        std::string row;
        while(std::getline(std::cin,row,'\x1e')){
            if(row.size()<2) return 2;
            state.refuse=row[0]=='R';state.no_storage=row[0]=='N';
            decode(row.data()+1,row.size()-1,row[0]=='5',state);
        }
        return 0;
    }
    if(argc!=3)return 2;
    std::ifstream file(argv[1],std::ios::binary);
    if(!file)return 2;
    std::string input((std::istreambuf_iterator<char>(file)),{});
    int repeat=std::stoi(argv[2]);
    if(!decode(input.data(),input.size(),false,state))return 3;
    auto start=std::chrono::steady_clock::now();
    for(int i=0;i<repeat;++i) if(!decode(input.data(),input.size(),false,state))return 3;
    auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
    std::printf("%.3f %llu\n",double(ns)/repeat,static_cast<unsigned long long>(state.hint));
}
