#include "configforge/cf_serialize.h"
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <sys/resource.h>
#include <vector>
struct S { std::vector<std::unique_ptr<unsigned char[]>> work; std::string tape; size_t left; };
static void add(S& s,const char* p,size_t n){s.tape+=p?std::to_string(n)+":"+std::string(p,n):"-:";}
static cf_bool table(void* s,const char* k,size_t n){auto& x=*static_cast<S*>(s);x.tape+='T';add(x,k,n);return CF_TRUE;}
static cf_bool array(void* s,const char* k,size_t n){auto& x=*static_cast<S*>(s);x.tape+='A';add(x,k,n);return CF_TRUE;}
static cf_bool end(void* s){static_cast<S*>(s)->tape+='E';return CF_TRUE;}
static void* alloc(void* s,size_t n){auto& x=*static_cast<S*>(s);if(!x.left)return nullptr;--x.left;x.work.emplace_back(new unsigned char[n]);return x.work.back().get();}
static cf_bool scalar(void* s,const char* k,size_t n,const cf_value* v,cf_bool textual,const cf_loc* l){
 auto& x=*static_cast<S*>(s);x.tape+='S';add(x,k,n);x.tape+=std::to_string(v->type)+","+std::to_string(textual)+",";
 if(l) x.tape+=std::to_string(l->line)+","+std::to_string(l->col)+",";
 if(v->type!=CF_TYPE_TEXT) return CF_FALSE;
 add(x,v->u.t.p,v->u.t.n);return CF_TRUE;
}
static std::string read(const char* p){std::ifstream f(p,std::ios::binary);if(!f)throw 1;return {std::istreambuf_iterator<char>(f),{}};}
static std::string parse(const std::string& x, size_t limit){
 S s={{},{},limit};cf_doc_sink d={};cf_blob b;cf_error e=CF_ERROR_INIT;
 d.size=sizeof d;d.ctx=&s;d.begin_table=table;d.begin_array=array;d.end=end;d.scalar=scalar;d.reserve_work=alloc;
 cf_blob_mem(&b,x.data(),x.size(),"fixture.xml");
 bool ok=cf_codec_decode(cf_codec_by_name("xml"),&b,&d,&e);
 s.tape+="|"+std::to_string(ok)+","+std::to_string(e.code)+","+std::to_string(e.reason)+","+std::to_string(e.where.line)+","+std::to_string(e.where.col)+","+std::to_string(e.offset)+",";
 for(auto p:{e.key,e.source,e.message}) add(s,p,p?std::char_traits<char>::length(p):0);
 cf_error_clear(&e);return std::move(s.tape);
}
static double t(){timespec s;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&s);return s.tv_sec*1e9+s.tv_nsec;}
int main(int argc,char**argv){if(argc<4)return 2;
 size_t limit=std::stoull(argv[2]);int n=std::stoi(argv[1]);
 if(!n){for(int i=3;i<argc;++i){auto s=parse(read(argv[i]),limit);std::cout<<s.size()<<":"<<s;}}
 else{auto x=read(argv[3]);auto first=parse(x,limit);size_t w=0;auto a=t();
 for(int i=0;i<n;++i){auto s=parse(x,limit);w+=s.size()+(s.empty()?0:s.back());}
 auto b=t();rusage r={};getrusage(RUSAGE_SELF,&r);std::cout<<(b-a)/n<<" "<<w<<" "<<r.ru_maxrss<<"\n";}
}
