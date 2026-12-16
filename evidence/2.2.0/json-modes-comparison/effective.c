#include "configforge/configforge.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

cf_bool cfi_hybrid_live_get(const cf_config*, unsigned, cf_i64*);
static const char* const key[]={"server.port","server.workers","server.timeout_ms"};
#define STEPS 330000u
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); exit(1); } } while(0)
static cf_builder* builder(void* user) {
    const char* path=(const char*)user;
    cf_builder* b=cf_build(NULL);
    if (b) (void)cf_builder_file(b,"fixture",CF_RANK_USER_FILE,path,NULL,0);
    return b;
}
static double run(cf_live* live,int cache,int pin_each,cf_u64 want) {
    cf_config* pin=pin_each?NULL:cf_live_get(live);
    cf_u64 sum=0;
    unsigned i;
    clock_t a=clock(), z;
    for (i=0;i<STEPS;++i) {
        unsigned j=i%3;
        cf_config* c=pin_each?cf_live_get(live):pin;
        cf_i64 value;
        if (cache) CHECK(cfi_hybrid_live_get(c,j,&value));
        else value=cf_get_int(c,key[j],-1);
        sum+=(cf_u64)value;
        if(pin_each) cf_config_free(c);
    }
    z=clock();
    cf_config_free(pin);
    CHECK(sum==want);
    return (double)(z-a)*1e9/(CLOCKS_PER_SEC*(double)STEPS);
}
int main(int argc,char** argv) {
    cf_live_options o=CF_LIVE_OPTIONS_INIT;
    cf_error e=CF_ERROR_INIT;
    cf_config* pin;
    cf_live* live;
    cf_u64 want=0;
    unsigned i,j;
    CHECK(argc==2);
    o.build=builder; o.build_user=argv[1];
    live=cf_live_open_with(&o,&e);
    CHECK(live!=NULL);
    pin=cf_live_get(live);
    for (i=0;i<3;++i) {
        cf_i64 a=cf_get_int(pin,key[i],0), b;
        CHECK(a>0 && cfi_hybrid_live_get(pin,i,&b) && a==b);
        want+=(cf_u64)a;
    }
    want*=STEPS/3u;
    cf_config_free(pin);
    (void)run(live,0,0,want);
    (void)run(live,1,0,want);
    puts("round,pin_each,cache,ns_lookup");
    for (i=0;i<11;++i) {
        for (j=0;j<4;++j) {
            unsigned k=(j+i)%4;
            int per=(int)(k/2u), cache=(int)(k%2u);
            double ns=run(live,cache,per,want);
            printf("%u,%d,%d,%.4f\n",i+1,per,cache,ns);
        }
    }
    cf_live_close(live);
    cf_error_clear(&e);
    return 0;
}
