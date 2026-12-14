#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <sys/resource.h>
#include <time.h>
#ifdef RIVAL
#include "yyjson.h"
#else
#include "configforge/cf_serialize.h"
extern "C" cf_bool cfi_json_check_discard_text(const cf_blob*,const cf_doc_sink*,cf_error*);
#endif
using Clock=std::chrono::steady_clock;
struct Stats { uint64_t n=0, sum=0; bool full=false; };
static void put(Stats& r,uint64_t bits) {
    r.sum+=bits; ++r.n;
    if(r.full) std::printf("%016llx\n",static_cast<unsigned long long>(bits));
}
#ifndef RIVAL
static cf_bool open_ct(void*,const char*,size_t){return CF_TRUE;}
static cf_bool close_ct(void*){return CF_TRUE;}
static cf_bool scalar(void* c,const char*,size_t,const cf_value* v,cf_bool,const cf_loc*) {
#ifdef WANT_INT
    if(v->type!=CF_TYPE_INT) return CF_FALSE;
    const uint64_t bits=static_cast<uint64_t>(v->u.i);
#else
    if(v->type!=CF_TYPE_REAL) return CF_FALSE;
    uint64_t bits; std::memcpy(&bits,&v->u.r,8);
#endif
    put(*static_cast<Stats*>(c),bits);
    return CF_TRUE;
}
#endif
static bool parse(std::string& input,Stats& st) {
#ifdef RIVAL
    yyjson_doc* doc=yyjson_read_opts(input.data(),input.size(),YYJSON_READ_NOFLAG,nullptr,nullptr);
    if(!doc)return false;
    auto* a=yyjson_obj_get(yyjson_doc_get_root(doc),"quotes");
    bool ok=yyjson_is_arr(a);
    if(ok){
        size_t i,m; yyjson_val* v;
        yyjson_arr_foreach(a,i,m,v){
            uint64_t bits;
#ifdef WANT_INT
            if(yyjson_is_sint(v))bits=static_cast<uint64_t>(yyjson_get_sint(v));
            else if(yyjson_is_uint(v) && yyjson_get_uint(v)<=INT64_MAX)bits=yyjson_get_uint(v);
            else {ok=false;break;}
#else
            if(!yyjson_is_real(v)){ok=false;break;}
            double n=yyjson_get_real(v);
            std::memcpy(&bits,&n,8);
#endif
            put(st,bits);
        }
    }
    yyjson_doc_free(doc);
    return ok;
#else
    cf_blob b; cf_blob_mem(&b,input.data(),input.size(),"same");
    cf_doc_sink sink={};sink.size=sizeof(sink);sink.begin_table=open_ct;sink.begin_array=open_ct;
    sink.end=close_ct;sink.scalar=scalar;sink.ctx=&st;
    cf_error err=CF_ERROR_INIT;
    const auto ok=cfi_json_check_discard_text(&b,&sink,&err);
    cf_error_clear(&err);
    return ok!=CF_FALSE;
#endif
}
static double cpu(){
    struct timespec t;
    if(clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t))std::abort();
    return 1e3*t.tv_sec+1e-6*t.tv_nsec;
}
static double ms(Clock::time_point a,Clock::time_point b){
    return std::chrono::duration<double,std::milli>(b-a).count();
}
static long rss(){
    struct rusage u;
    if(getrusage(RUSAGE_SELF,&u))std::abort();
    return u.ru_maxrss;
}
int main(int argc,char** argv){
    if(argc!=3)return 2;
    std::ifstream f(argv[1],std::ios::binary);
    if(!f)return 2;
    std::string input((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
    const unsigned n=static_cast<unsigned>(std::stoul(argv[2]));
    Stats first; first.full=n==0;
    if(!n)return parse(input,first)?0:3;
    const auto a=Clock::now(); const auto c=cpu();
    if(!parse(input,first))return 3;
    const auto first_cpu=cpu()-c;const auto first_wall=ms(a,Clock::now());const auto first_rss=rss();
    Stats warm;
    unsigned warm_n=0;
    const auto w=Clock::now();
    do {
        if(!parse(input,warm))return 3;
        ++warm_n;
    } while(ms(w,Clock::now())<120.0);
    if(warm.n!=first.n*warm_n || warm.sum!=first.sum*warm_n)return 4;
    Stats hot;
    const auto x=Clock::now();const auto d=cpu();
    for(unsigned i=0;i<n;++i)if(!parse(input,hot))return 3;
    const auto hot_cpu=cpu()-d;const auto hot_wall=ms(x,Clock::now());
    if(hot.n!=first.n*n || hot.sum!=first.sum*n)return 4;
    std::printf("%.7f %.7f %ld %.7f %.7f %ld %u %llu %016llx\n",
        first_wall,first_cpu,first_rss,hot_wall/n,hot_cpu/n,rss(),warm_n,
        static_cast<unsigned long long>(first.n),static_cast<unsigned long long>(first.sum));
}
