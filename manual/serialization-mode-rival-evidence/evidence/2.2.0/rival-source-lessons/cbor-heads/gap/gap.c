#define _POSIX_C_SOURCE 200809L
#include <configforge/cf_serialize.h>
#include <cbor.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct { char key[96]; size_t len; cf_i64 value; } row;
enum mode { EVENT, DIRECT, TYPED, REF };
extern cf_bool bench_cbor_direct(void*, const char*, size_t, const cf_value*);
extern cf_bool bench_cbor_typed(void*, const char*, size_t, cf_i64);
static size_t cfg(const row* r, size_t n, unsigned char* p, size_t cap, void* state, enum mode mode) {
    cf_sink out;
    cf_doc_sink s={0};
    const cf_codec* c=cf_codec_by_name("cbor");
    cf_sink_init(&out,(char*)p,cap);
    if (!c->encoder(&out,state,&s) || !s.begin_table(s.ctx,NULL,0)) abort();
    if (mode==TYPED) {
        for (size_t i=0;i<n;i++)
            if (!bench_cbor_typed(s.ctx,r[i].key,r[i].len,r[i].value)) abort();
    } else if (mode==DIRECT) {
        for (size_t i=0;i<n;i++) {
            cf_value v;
            cf_value_int(&v,r[i].value);
            if (!bench_cbor_direct(s.ctx,r[i].key,r[i].len,&v)) abort();
        }
    } else {
        for (size_t i=0;i<n;i++) {
            cf_value v;
            cf_value_int(&v,r[i].value);
            if (!s.scalar(s.ctx,r[i].key,r[i].len,&v,CF_FALSE,NULL)) abort();
        }
    }
    if (!s.end(s.ctx)) abort();
    return out.len;
}
static size_t ref(const row* r,size_t n,unsigned char* p,size_t cap){
    size_t k=cbor_encode_indef_map_start(p,cap);
    if (!k) abort();
    for (size_t i=0;i<n;i++){
        size_t q=cbor_encode_string_start(r[i].len,p+k,cap-k);
        if (!q || cap-k-q<r[i].len) abort();
        k+=q;
        memcpy(p+k,r[i].key,r[i].len);
        k+=r[i].len;
        if (r[i].value<0) q=cbor_encode_negint((uint64_t)(-(r[i].value+1)),p+k,cap-k);
        else q=cbor_encode_uint((uint64_t)r[i].value,p+k,cap-k);
        if (!q) abort();
        k+=q;
    }
    size_t q=cbor_encode_break(p+k,cap-k);
    if (!q) abort();
    return k+q;
}
static uint64_t rng(uint64_t* seed){*seed=*seed*6364136223846793005ULL+1;return *seed;}
static uint64_t tick(clockid_t id) {struct timespec t;if(clock_gettime(id,&t))abort();return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;}
int main(int argc,char** argv){
    if(argc!=8) return 2;
    enum mode mode=(enum mode)atoi(argv[1]);
    size_t n=strtoul(argv[2],NULL,10), reps=strtoul(argv[4],NULL,10);
    uint64_t seed=strtoull(argv[3],NULL,10);
    int longnames=atoi(argv[5]), tight=atoi(argv[6]), op=atoi(argv[7]);
    size_t cap=n*109+4;
    row* r=calloc(n,sizeof(*r));
    unsigned char* buf=malloc(cap+2);
    void* state=malloc(cf_codec_by_name("cbor")->encoder_state_size);
    if(!r||!buf||!state||n==0||reps==0)return 2;
    unsigned char* p=buf+1;
    for(size_t i=0;i<n;i++) {
        uint64_t z=rng(&seed);
        r[i].len=longnames ? 24+z%60 : 8+z%16;
        snprintf(r[i].key,sizeof r[i].key,"k%07u",(unsigned)i);
        for(size_t j=8;j<r[i].len;j++)r[i].key[j]=(char)('a'+(rng(&seed)>>35)%26);
        cf_i64 b=(cf_i64)((z>>1)&((z&4)?0x00ffffffffffffffULL:0xffffULL));
        r[i].value=(z&1)?-b:b;
    }
    size_t expected=ref(r,n,p,cap);
    if(tight)cap=expected+1;
    if(op==2) { /* Compare every clipped size; use only with a small map. */
        if(mode==REF||n>32)return 2;
        for(size_t c=0;c<=expected+1;c++) {
            memset(buf,0x5a,cap+2);
            if(cfg(r,n,c?p:NULL,c,state,mode)!=expected||buf[0]!=0x5a||buf[c+1]!=0x5a)abort();
            fwrite(buf,1,c+2,stdout);
        }
    } else {
        size_t warm=mode==REF?ref(r,n,p,cap):cfg(r,n,p,cap,state,mode);
        if(warm!=expected)abort();
        uint64_t cpu=tick(CLOCK_PROCESS_CPUTIME_ID),wall=tick(CLOCK_MONOTONIC);
        size_t len=0;
        for(size_t k=0;k<reps;k++)len=mode==REF?ref(r,n,p,cap):cfg(r,n,p,cap,state,mode);
        cpu=tick(CLOCK_PROCESS_CPUTIME_ID)-cpu;wall=tick(CLOCK_MONOTONIC)-wall;
        if(len!=expected)abort();
        if (op==1) fwrite(p,1,len,stdout);
        FILE* f=fopen("/proc/self/status","r");long peak=-1;char line[128];
        if(f){while(fgets(line,sizeof line,f))if(sscanf(line,"VmHWM: %ld kB",&peak)==1)break;fclose(f);}
        fprintf(stderr,"%llu %llu %ld\n",(unsigned long long)cpu,(unsigned long long)wall,peak);
    }
    free(state);free(buf);free(r);return 0;
}
