#include <algorithm>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>
#ifdef PUGI
#include "pugixml.hpp"
#else
#include "configforge/cf_serialize.h"
#endif
using rows=std::vector<std::pair<std::string,std::string>>;
#ifndef PUGI
struct S {rows out; std::vector<std::unique_ptr<unsigned char[]>> work;};
static cf_bool root(void*,const char* k,size_t){return k?CF_FALSE:CF_TRUE;}
static cf_bool end(void*){return CF_TRUE;}
static void* alloc(void* s,size_t n){auto& w=static_cast<S*>(s)->work;w.emplace_back(new unsigned char[n]);return w.back().get();}
static cf_bool scalar(void* s,const char* k,size_t n,const cf_value* v,cf_bool,const cf_loc*){
 if(!k||v->type!=CF_TYPE_TEXT)return CF_FALSE;
 static_cast<S*>(s)->out.emplace_back(std::string(k,n),std::string(v->u.t.p,v->u.t.n));return CF_TRUE;
}
#endif
static rows parse(const std::string& x){
#ifdef PUGI
 pugi::xml_document doc;
 if(!doc.load_buffer(x.data(),x.size(),pugi::parse_default,pugi::encoding_utf8))throw 1;
 rows r; auto top=doc.document_element();
 for(auto a:top.attributes())r.emplace_back(a.name(),a.value());
 for(auto e:top.children()){
  if(e.type()!=pugi::node_element||e.first_attribute())throw 1;
  std::string s;
  for(auto t:e.children()){if(t.type()!=pugi::node_pcdata&&t.type()!=pugi::node_cdata)throw 1;s+=t.value();}
  auto first=s.find_first_not_of(" \n\t\r"),last=s.find_last_not_of(" \n\t\r");
  r.emplace_back(e.name(),first==std::string::npos?"":s.substr(first,last-first+1));
 }
#else
 S s;cf_doc_sink d={};cf_blob b;cf_error e=CF_ERROR_INIT;
 d.size=sizeof d;d.ctx=&s;d.begin_table=root;d.begin_array=root;d.end=end;d.scalar=scalar;d.reserve_work=alloc;
 cf_blob_mem(&b,x.data(),x.size(),"fixture.xml");
 bool ok=cf_codec_decode(cf_codec_by_name("xml"),&b,&d,&e);
 if(!ok)std::cerr<<e.message<<"\n";
 cf_error_clear(&e);if(!ok)throw 1;rows r=std::move(s.out);
#endif
 std::sort(r.begin(),r.end());return r;
}
static double t(){timespec s;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&s);return s.tv_sec*1e9+s.tv_nsec;}
int main(int argc,char**argv){try{
 if(argc!=3)return 2;
 std::ifstream f(argv[1],std::ios::binary);if(!f)return 2;
 const std::string x((std::istreambuf_iterator<char>(f)),{});
 if(std::string(argv[2])=="exact"){
  for(auto& a:parse(x))std::cout<<a.first.size()<<":"<<a.first<<a.second.size()<<":"<<a.second<<"\n";
 }else{int n=std::stoi(argv[2]);if(n<=0)return 2;parse(x);auto start=t();size_t witness=0;
  for(int i=0;i<n;++i)for(auto& a:parse(x))witness+=a.first.size()+a.second.size();
  std::cout<<(t()-start)/n<<" "<<witness<<"\n";
 }
 }catch(...){return 3;}}
