#include <configforge/configforge.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
enum { NMAX=2048, SMAX=48 };
static char keys[NMAX][48], labels[SMAX][48], old_values[NMAX][32], new_values[NMAX][32];
static cf_pair old_pairs[NMAX], new_pairs[NMAX];
static unsigned calls;
#ifdef COUNT
extern const char* __real_cfi_source_name(const cf_config*,int);
const char* __wrap_cfi_source_name(const cf_config* c,int rank) {
    ++calls;
    return __real_cfi_source_name(c,rank);
}
#endif
static cf_config* config(int n,int sources,int side) {
    cf_builder* b=cf_build(NULL);
    cf_error err=CF_ERROR_INIT;
    cf_config* c;
    int i;
    if (!b) return NULL;
    for(i=0;i<sources;++i) {
        int lo=(n*i)/sources, hi=(n*(i+1))/sources;
        if (!cf_builder_memory(b,labels[i],1024+i,(side?new_pairs:old_pairs)+lo,(size_t)(hi-lo))) exit(3);
    }
    c=cf_builder_create(b,&err);
    if(!c) fprintf(stderr,"%s\n",err.message);
    return c;
}
int main(int argc,char** argv) {
    cf_config *a,*b;
    int i,n,ns,rep;
    unsigned long seed;
    size_t cap,len,observed=0;
    char *out,tiny[23];
    clock_t t;
    if(argc!=5) return 2;
    n=atoi(argv[1]); ns=atoi(argv[2]); rep=atoi(argv[3]); seed=strtoul(argv[4],NULL,10);
    if(n<1||n>NMAX||ns<1||ns>SMAX||n<ns||rep<1) return 2;
    for(i=0;i<ns;++i) sprintf(labels[i],"src_%02d_\\\"_%lu",i,seed);
    for(i=0;i<n;++i) {
        seed=(seed*1664525UL+1013904223UL)&0xffffffffUL;
        sprintf(keys[i],"keys.%05d_%08lx",i,seed);
        sprintf(old_values[i],"before_%08lx",seed);
        sprintf(new_values[i],"after_%08lx",seed);
        old_pairs[i].key=keys[i]; old_pairs[i].value=old_values[i];
        new_pairs[i].key=keys[i]; new_pairs[i].value=new_values[i];
    }
    a=config(n,ns,0); b=config(n,ns,1);
    if(!a||!b) return 4;
    len=cf_diff_json(a,b,NULL,0); cap=len+1;
    out=(char*)malloc(cap);
    if(!out||len==0||cf_diff_json(a,b,out,cap)!=len||strlen(out)!=len) return 5;
    if(cf_diff_json(a,b,tiny,sizeof tiny)!=len||tiny[sizeof tiny-1]!='\0'||strncmp(tiny,out,sizeof tiny-1)!=0) return 6;
    fwrite(out,1,len,stdout);
    calls=0;
    t=clock();
    for(i=0;i<rep;++i) observed+=cf_diff_json(a,b,out,cap);
    t=clock()-t;
    if(observed!=len*(size_t)rep) return 7;
    fprintf(stderr,"%ld %lu %u\n",(long)t,(unsigned long)len,calls);
    free(out); cf_config_free(a);cf_config_free(b);
    return 0;
}
