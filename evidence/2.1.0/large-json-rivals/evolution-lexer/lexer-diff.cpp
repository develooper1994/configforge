#include "configforge/cf_serialize.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
extern "C" cf_bool cfi_json_check_discard_text(const cf_blob*,const cf_doc_sink*,cf_error*);
static void key(const char* n,size_t k){
    if(!n){std::printf("/[array]");return;}
    std::printf("/%zu:",k);
    for(size_t i=0;i<k;++i) std::printf("%02x",static_cast<unsigned char>(n[i]));
}
static cf_bool obj(void*,const char* n,size_t k){std::printf("{");key(n,k);return CF_TRUE;}
static cf_bool arr(void*,const char* n,size_t k){std::printf("[");key(n,k);return CF_TRUE;}
static cf_bool end(void*){std::printf("|END|");return CF_TRUE;}
static cf_bool value(void*,const char* n,size_t k,const cf_value* v,cf_bool,const cf_loc* at){
    key(n,k);
    if(v->type==CF_TYPE_TEXT){std::printf("text%zu:",v->u.t.n);
        for(size_t i=0;i<v->u.t.n;++i) std::printf("%02x",static_cast<unsigned char>(v->u.t.p[i]));
    }
    uint64_t b=0;
    if(v->type==CF_TYPE_REAL)std::memcpy(&b,&v->u.r,sizeof b);
    if(v->type==CF_TYPE_INT)b=static_cast<uint64_t>(v->u.i);
    if(v->type==CF_TYPE_BOOL)b=static_cast<uint64_t>(v->u.b);
    std::printf("%u.%u.%u.%016llx;",unsigned(v->type),at->line,at->col,static_cast<unsigned long long>(b));
    return CF_TRUE;
}
int main(){
    cf_doc_sink s={}; s.size=sizeof s; s.begin_table=obj; s.begin_array=arr;s.scalar=value;s.end=end;
    const cf_codec* js5=cf_codec_by_name("json5");
    std::string row;
    while(std::getline(std::cin,row,'\x1e')){
        cf_blob b; cf_error e=CF_ERROR_INIT;
        bool friendly=!row.empty() && row[0]=='5';
        cf_blob_mem(&b,row.data()+1,row.size()-1,"test");
        bool ok=friendly?cf_codec_decode(js5,&b,&s,&e):cfi_json_check_discard_text(&b,&s,&e);
        if(ok)std::puts("OK");
        else std::printf("ERROR %d %d %u %u %zu %s\n",e.code,e.reason,e.where.line,e.where.col,e.offset,e.message);
        cf_error_clear(&e);
    }
    return 0;
}
