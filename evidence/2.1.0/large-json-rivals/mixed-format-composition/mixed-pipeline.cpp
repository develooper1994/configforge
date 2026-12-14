#include "configforge/cf_serialize.h"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <sys/resource.h>
#include <time.h>
extern "C" cf_bool cfi_json_check_discard_text(const cf_blob*,const cf_doc_sink*,cf_error*);
using Clock=std::chrono::steady_clock;
struct Totals { uint64_t ints=0,reals=0,sum=0; bool dump=false; };
struct Doc { std::string format,bytes; };
static cf_bool begin(void*,const char*,size_t){return CF_TRUE;}
static cf_bool end(void*){return CF_TRUE;}
static cf_bool value(void* s,const char*,size_t,const cf_value* v,cf_bool,const cf_loc*){
    Totals &t=*static_cast<Totals*>(s);
    uint64_t bits;
    char kind;
    if(v->type==CF_TYPE_INT){++t.ints;kind='I';bits=static_cast<uint64_t>(v->u.i);}
    else if(v->type==CF_TYPE_REAL){++t.reals;kind='R';std::memcpy(&bits,&v->u.r,8);}
    else return CF_FALSE;
    if(t.dump)std::printf("%c %016llx\n",kind,static_cast<unsigned long long>(bits));
    t.sum+=bits;
    return CF_TRUE;
}
static bool parse(Doc const& x,Totals& t){
    cf_blob b; cf_blob_mem(&b,x.bytes.data(),x.bytes.size(),"fixture");
    cf_doc_sink s={};s.size=sizeof(s);s.ctx=&t;s.begin_array=begin;s.begin_table=begin;
    s.end=end;s.scalar=value;
    cf_error e=CF_ERROR_INIT;
    cf_bool pass=x.format=="json"?cfi_json_check_discard_text(&b,&s,&e):
        cf_codec_decode(cf_codec_by_name(x.format.c_str()),&b,&s,&e);
    if(!pass)std::fprintf(stderr,"%s: %s (%u:%u, %zu)\n",x.format.c_str(),
                          e.message?e.message:"",e.where.line,e.where.col,e.offset);
    cf_error_clear(&e);
    return pass!=CF_FALSE;
}
static double cpu(){
    struct timespec t;
    if(clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t))std::abort();
    return 1000.0*t.tv_sec+1e-6*t.tv_nsec;
}
static double ms(Clock::time_point a,Clock::time_point b){
    return std::chrono::duration<double,std::milli>(b-a).count();
}
static long rss(){
    struct rusage u; if(getrusage(RUSAGE_SELF,&u))std::abort(); return u.ru_maxrss;
}
int main(int argc,char** argv){
    if(argc<4 || argc%2!=0)return 2;
    unsigned loops=static_cast<unsigned>(std::stoul(argv[1]));
    std::vector<Doc> docs;
    for(int i=2;i<argc;i+=2){
        std::ifstream f(argv[i+1],std::ios::binary);
        if(!f)return 2;
        std::string contents((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
        docs.push_back(Doc{argv[i],std::move(contents)});
    }
    Totals first; first.dump=loops==0;
    const auto f0=Clock::now();const double c0=cpu();
    for(auto const& d:docs)if(!parse(d,first))return 3;
    const double first_cpu=cpu()-c0;const double first_wall=ms(f0,Clock::now());const long first_rss=rss();
    if(!loops)return 0;
    Totals warm;unsigned rounds=0;
    const auto w=Clock::now();
    do{
        for(auto const& d:docs)if(!parse(d,warm))return 3;
        ++rounds;
    }while(ms(w,Clock::now())<100.);
    if(warm.ints!=first.ints*rounds || warm.reals!=first.reals*rounds ||
        warm.sum!=first.sum*rounds)return 4;
    Totals hot;const auto h0=Clock::now();const double hc0=cpu();
    for(unsigned i=0;i<loops;++i)for(auto const& d:docs)if(!parse(d,hot))return 3;
    const double hot_cpu=cpu()-hc0;const double hot_wall=ms(h0,Clock::now());
    if(hot.ints!=first.ints*loops || hot.reals!=first.reals*loops ||
        hot.sum!=first.sum*loops)return 4;
    std::printf("%.8f %.8f %ld %.8f %.8f %ld %u %llu %llu %016llx\n",
                first_wall,first_cpu,first_rss,hot_wall/loops,hot_cpu/loops,rss(),rounds,
                static_cast<unsigned long long>(first.ints),static_cast<unsigned long long>(first.reals),
                static_cast<unsigned long long>(first.sum));
    return 0;
}
