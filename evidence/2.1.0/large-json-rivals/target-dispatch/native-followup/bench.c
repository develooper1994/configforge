#define _POSIX_C_SOURCE 200809L
#include <configforge/cf_serialize.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
typedef struct stats { uint64_t h; size_t n; } stats;
static cf_bool begin(void* ctx,const char* k,size_t n) {
    (void)ctx;(void)k;(void)n;return CF_TRUE;
}
static cf_bool end(void* ctx) { (void)ctx;return CF_TRUE; }
static cf_bool scalar(void* ctx,const char* k,size_t n,const cf_value* v,
                      cf_bool textual,const cf_loc* loc) {
    stats* s=(stats*)ctx; uint64_t x=0;
    (void)k;(void)n;(void)loc;
    if (textual) return CF_FALSE;
    if (v->type==CF_TYPE_INT) x=(uint64_t)v->u.i;
    else if(v->type==CF_TYPE_REAL) memcpy(&x,&v->u.r,sizeof x);
    else return CF_FALSE;
    s->h=(s->h ^ (x+((uint64_t)v->type << 56)))*UINT64_C(1099511628211);
    ++s->n;return CF_TRUE;
}
static double cpu(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t)!=0) exit(2);
    return (double)t.tv_sec+(double)t.tv_nsec*1e-9;
}
static void suite(const char* p,const char* stop,struct cf_doc_sink* sink,const cf_codec* c) {
    while (p<stop) {
        const char* tail=memchr(p,0,(size_t)(stop-p)); cf_blob b;
        cf_error err=CF_ERROR_INIT;
        if (!tail) exit(2);
        cf_blob_mem(&b,p,(size_t)(tail-p),"fixture");
        if (!cf_codec_decode(c,&b,sink,&err)) {
            fprintf(stderr,"%s\n",err.message?err.message:"decode"); exit(3);
        }
        p=tail+1;
    }
}
int main(int argc,char** argv) {
    static char input[2000000];
    FILE* f; size_t bytes, n=0; stats s; double start,t,count;
    const cf_codec* c=cf_codec_by_name("toml");cf_doc_sink sink={0};
    if (argc!=3 || (f=fopen(argv[1],"rb"))==NULL) return 2;
    bytes=fread(input,1,sizeof input,f);if(ferror(f)||bytes==sizeof input) return 2;
    fclose(f);
    s.h=0;s.n=0;sink.size=sizeof sink;sink.ctx=&s;
    sink.begin_table=begin;sink.begin_array=begin;sink.end=end;sink.scalar=scalar;
    if (strcmp(argv[2],"check")==0) {
        suite(input,input+bytes,&sink,c);
        printf("%zu %016llx\n",s.n,(unsigned long long)s.h);return 0;
    }
    count=strtod(argv[2],NULL);
    start=cpu();
    do { suite(input,input+bytes,&sink,c); } while(cpu()-start<0.035);
    start=cpu();
    do {suite(input,input+bytes,&sink,c);++n;t=cpu()-start;} while(t<count);
    printf("%.12g %zu\n",t,n);
    return s.n==0;
}
