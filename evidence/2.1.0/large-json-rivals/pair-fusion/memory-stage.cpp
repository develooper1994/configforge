#include "configforge/cf_serialize.h"
#include "configforge/cf_encoding.h"
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
extern "C" cf_bool cfi_json_check_discard_text(const cf_blob*,const cf_doc_sink*,cf_error*);
struct State { uint64_t sum=0; uint64_t count=0; bool audit=false; };
static cf_bool container(void*,const char*,size_t){return CF_TRUE;}
static cf_bool end(void*){return CF_TRUE;}
static cf_bool scalar(void* v,const char*,size_t,const cf_value* value,cf_bool,const cf_loc*){
    State& st=*static_cast<State*>(v);
    if(value->type!=CF_TYPE_REAL) return CF_FALSE;
    uint64_t bits;
    std::memcpy(&bits,&value->u.r,sizeof(bits));
    st.sum+=bits;
    ++st.count;
    if(st.audit) std::printf("%016llx\n",static_cast<unsigned long long>(bits));
    return CF_TRUE;
}
int main(int argc,char** argv){
    if(argc!=4)return 2;
    std::ifstream r(argv[2],std::ios::binary);
    if(!r)return 2;
    const std::string all((std::istreambuf_iterator<char>(r)),std::istreambuf_iterator<char>());
    const std::string mode=argv[1];
    const unsigned n=static_cast<unsigned>(std::stoul(argv[3]));
    cf_blob b; cf_blob_mem(&b,all.data(),all.size(),"same");
    State st; st.audit=!n;
    cf_doc_sink s={}; s.size=sizeof(s);s.begin_table=container;s.begin_array=container;
    s.scalar=scalar;s.end=end;s.ctx=&st;
    const cf_codec* codec=cf_codec_by_name("json");
    cf_error err=CF_ERROR_INIT;
    if(!codec || !cf_encoding_check("same",b.p,b.n,&err)) return 3;
    const auto start=std::chrono::steady_clock::now();
    for(unsigned i=0;i<(n?n:1);++i){
        const bool ok=(mode=="utf8")?cf_encoding_check("same",b.p,b.n,&err)
            :(mode=="raw")?cfi_codec_decode_raw(codec,&b,&s,&err)
            :cfi_json_check_discard_text(&b,&s,&err);
        if(!ok) return 3;
    }
    const auto stop=std::chrono::steady_clock::now();
    if(n)std::printf("%.8f %llu %016llx\n",
      std::chrono::duration<double,std::milli>(stop-start).count()/n,
      static_cast<unsigned long long>(st.count),
      static_cast<unsigned long long>(st.sum));
    cf_error_clear(&err);
    return 0;
}
