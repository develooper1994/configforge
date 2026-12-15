#include "configforge/cf_serialize.h"
#include <ctime>
#include <expat.h>
static size_t pass_count=0;
static double passes[2]={0,0};
static double t();
extern "C" enum XML_Status __real_XML_Parse(XML_Parser,const char*,int,int);
extern "C" enum XML_Status __wrap_XML_Parse(XML_Parser p,const char* b,int n,int f){
 auto a=t();auto q=__real_XML_Parse(p,b,n,f);auto z=t();
 if(pass_count<2)passes[pass_count]+=z-a;
 ++pass_count;return q;
}
static size_t grow_calls=0, grow_requested=0;
extern "C" void* __real_XML_MemRealloc(XML_Parser,void*,size_t);
extern "C" void* __wrap_XML_MemRealloc(XML_Parser p,void* b,size_t n){
 ++grow_calls;grow_requested+=n;return __real_XML_MemRealloc(p,b,n);
}
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
#include <memory>
struct Witness { size_t calls=0, allocated=0, scalars=0, text=0, key=0, tables=0, arrays=0, ends=0, grow_calls=0, grow_bytes=0; uint64_t sig=0; };
struct Sink { Witness w; bool materialize=false; std::vector<char> projection; std::vector<std::unique_ptr<char[]>> arena; };
static void save(Sink &s,const char*p,size_t n) {
 if(n && !p) std::abort();
 if(n) s.w.sig=s.w.sig*131+static_cast<unsigned char>(p[0])+static_cast<unsigned char>(p[n-1]);
 if(n && s.materialize) s.projection.insert(s.projection.end(),p,p+n);
}
static cf_bool table(void*p,const char*k,size_t n){auto&s=*static_cast<Sink*>(p);++s.w.tables;s.w.key+=n;save(s,k,n);return CF_TRUE;}
static cf_bool array(void*p,const char*k,size_t n){auto&s=*static_cast<Sink*>(p);++s.w.arrays;s.w.key+=n;save(s,k,n);return CF_TRUE;}
static cf_bool end(void*p){++static_cast<Sink*>(p)->w.ends;return CF_TRUE;}
static cf_bool scalar(void*p,const char*k,size_t n,const cf_value*v,cf_bool textual,const cf_loc*l){
 auto&s=*static_cast<Sink*>(p);if(v->type!=CF_TYPE_TEXT||!textual||!l)std::abort();
 ++s.w.scalars;s.w.text+=v->u.t.n;s.w.key+=n;
 save(s,k,n);save(s,v->u.t.p,v->u.t.n);return CF_TRUE;
}
static void* alloc(void*p,size_t n){auto&s=*static_cast<Sink*>(p);++s.w.calls;s.w.allocated+=n;
 s.arena.emplace_back(new char[n]);return s.arena.back().get();}
static Witness parse(const std::string& x,bool mode){
 grow_calls=0;grow_requested=0;pass_count=0;passes[0]=passes[1]=0;
 Sink s;s.materialize=mode;cf_doc_sink d={};cf_blob b;cf_error e=CF_ERROR_INIT;
 d.size=sizeof d;d.ctx=&s;d.begin_table=table;d.begin_array=array;d.end=end;d.scalar=scalar;d.reserve_work=alloc;
 cf_blob_mem(&b,x.data(),x.size(),"fixture.xml");
 if(!cf_codec_decode(cf_codec_by_name("xml"),&b,&d,&e))std::abort();
 if(mode&&s.projection.size()!=s.w.text+s.w.key)std::abort();
 cf_error_clear(&e);s.w.grow_calls=grow_calls;s.w.grow_bytes=grow_requested;return s.w;
}
static double t(){timespec s;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&s);return s.tv_sec*1e9+s.tv_nsec;}
int main(int argc,char** argv){if(argc!=4)return 2;
 std::ifstream f(argv[1],std::ios::binary);if(!f)return 3;
 std::string x{std::istreambuf_iterator<char>(f),{}};
 int n=std::stoi(argv[2]);bool mode=std::stoi(argv[3])!=0;
 Witness w=parse(x,mode);uint64_t witness=0;double a1=0,a2=0;
 auto a=t();for(int i=0;i<n;++i){witness+=parse(x,mode).sig;a1+=passes[0];a2+=passes[1];}auto b=t();
 std::cout<<(b-a)/n<<" "<<w.calls<<" "<<w.allocated<<" "<<w.scalars<<" "<<w.text<<" "<<w.key<<" "<<w.tables<<" "<<w.arrays<<" "<<w.ends<<" "<<w.grow_calls<<" "<<w.grow_bytes<<" "<<witness<<" "<<a1/n<<" "<<a2/n<<"\n";
}
