#include <configforge/configforge.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *kind;
#ifdef COUNT
static unsigned calls;
extern cf_u64 __real_cf_digest(const cf_config*);
cf_u64 __wrap_cf_digest(const cf_config* c) { ++calls; return __real_cf_digest(c); }
#else
static unsigned calls;
#endif
static cf_builder* build(void* user) {
    cf_builder* b = cf_build(NULL);
    (void)user;
    if (b != NULL) {
        cf_builder_file(b, "fixture", CF_RANK_USER_FILE, kind, NULL, 0);
    }
    return b;
}
static void replace(const char* src) {
    char buf[8192];
    FILE* in=fopen(src,"rb"), *out=fopen(kind,"wb");
    size_t k;
    if (!in || !out) exit(10);
    while ((k=fread(buf,1,sizeof buf,in)) != 0) {
        if (fwrite(buf,1,k,out)!=k) exit(11);
    }
    if (ferror(in) || fclose(in) || fclose(out)) exit(12);
}
static void expect(cf_live_result got, cf_live_result want, int stage, cf_error* err) {
    if (got!=want) { fprintf(stderr,"stage=%d got=%d want=%d %s\n",stage,(int)got,(int)want,err->message); exit(20+stage); }
}
int main(int argc, char** argv) {
    int i, rounds;
    clock_t by[3]={0,0,0};
    unsigned count[3]={0,0,0};
    cf_u64 checksum=0;
    if (argc!=3) return 2;
    kind=argv[1];
    rounds=atoi(argv[2]);
    for(i=0;i<rounds;++i) {
        cf_error err = CF_ERROR_INIT;
        cf_live_options opt = CF_LIVE_OPTIONS_INIT;
        cf_config* c;
        cf_live* l;
        cf_live_result got;
        clock_t t;
        opt.mode=CF_LIVE_AUTO;
        opt.probation=2;
        opt.build=build;
        replace("a");
        l=cf_live_open_with(&opt,&err);
        if (!l) { fprintf(stderr,"open: %s\n",err.message); return 3; }
        replace("b");
        expect(cf_live_poll(l,&err),CF_LIVE_SWAPPED,1,&err);
        expect(cf_live_rollback(l,NULL,&err),CF_LIVE_ROLLED_BACK,2,&err);
        calls=0; t=clock(); got=cf_live_poll(l,&err); by[0]+=clock()-t; count[0]+=calls;
        expect(got,CF_LIVE_UNCHANGED,3,&err);
        replace("b2");
        calls=0; t=clock(); got=cf_live_poll(l,&err); by[1]+=clock()-t; count[1]+=calls;
        expect(got,CF_LIVE_UNCHANGED,4,&err);
        if(cf_live_generation(l)!=3) return 49;
        replace("c");
        calls=0; t=clock(); got=cf_live_poll(l,&err); by[2]+=clock()-t; count[2]+=calls;
        expect(got,CF_LIVE_SWAPPED,5,&err);
        c=cf_live_get(l);
        if(cf_live_generation(l)!=4 || !c || strcmp(cf_get_text(c,"mode",""),"applied")!=0) return 50;
        checksum ^= cf_digest(c)+(cf_u64)i;
        cf_config_free(c);
        cf_live_close(l);
    }
    printf("%lu:%lu [%u,%u,%u] %ld,%ld,%ld\n",(unsigned long)(checksum>>32),(unsigned long)(checksum&0xffffffffUL),count[0],count[1],count[2],(long)by[0],(long)by[1],(long)by[2]);
    return 0;
}
