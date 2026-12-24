#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hybrid.h"
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"failed line %d\n",__LINE__); return 0; } } while(0)
static int apply(hy_index* h,unsigned long g,const char* s,cf_error* e) {
    cf_blob b;
    cf_blob_mem(&b,s,strlen(s),"fixture");
    return hy_refresh(h,g,&b,e);
}
static int tests(void) {
    hy_index h;
    cf_error e=CF_ERROR_INIT;
    cf_i64 v=99;
    memset(&h,0,sizeof h);
    CHECK(hy_lookup(&h,0,HY_PORT,&v)==HY_STALE && v==99);
    CHECK(apply(&h,1,"{\"server\":{\"port\":42,\"workers\":3,\"timeout_ms\":\"x\"}}",&e));
    CHECK(hy_lookup(&h,1,HY_PORT,&v)==HY_INT && v==42);
    CHECK(hy_lookup(&h,1,HY_WORKERS,&v)==HY_INT && v==3);
    CHECK(hy_lookup(&h,1,HY_TIMEOUT,&v)==HY_WRONG_TYPE && v==3);
    CHECK(hy_lookup(&h,1,HY_COUNT,&v)==HY_STALE && v==3);
    CHECK(!apply(&h,1,"{\"server\":{\"port\":41}}",&e));
    CHECK(hy_lookup(&h,1,HY_PORT,&v)==HY_INT && v==42);
    CHECK(apply(&h,2,"{\"server\":{\"port\":44,\"workers\":3,\"timeout_ms\":\"x\"}}",&e));
    CHECK(hy_lookup(&h,1,HY_PORT,&v)==HY_STALE && v==42);
    CHECK(hy_lookup(&h,2,HY_PORT,&v)==HY_INT && v==44);
    CHECK(!apply(&h,3,"{\"server\":{\"port\":22},\"ignored\":\"\\q\"}",&e));
    CHECK(hy_lookup(&h,2,HY_PORT,&v)==HY_STALE && v==44);
    CHECK(hy_lookup(&h,3,HY_PORT,&v)==HY_STALE && v==44);
    CHECK(!apply(&h,3,"{}",&e)); /* Failed generations may never be recycled. */
    CHECK(apply(&h,4,"{\"server\":{\"port\":7},\"server\":\"x\"}",&e));
    CHECK(hy_lookup(&h,4,HY_PORT,&v)==HY_MISSING && v==44);
    CHECK(apply(&h,5,"{\"server\":{\"port\":6,\"port\":{},\"workers\":3},\"server\":{\"po\\u0072t\":5}}",&e));
    CHECK(hy_lookup(&h,5,HY_PORT,&v)==HY_INT && v==5);
    CHECK(hy_lookup(&h,5,HY_WORKERS,&v)==HY_MISSING && v==5);
    CHECK(apply(&h,6,"{\"server\":{\"port\":8,\"port\":{}}}",&e));
    CHECK(hy_lookup(&h,6,HY_PORT,&v)==HY_WRONG_TYPE && v==5);
    CHECK(apply(&h,7,"{\"server\":{\"port\":8},\"server\":[{\"port\":3}]}",&e));
    CHECK(hy_lookup(&h,7,HY_PORT,&v)==HY_MISSING && v==5);
    cf_error_clear(&e);
    puts("24 directed state checks passed");
    return 1;
}
static long read_file(const char* p,char** bytes) {
    FILE* f=fopen(p,"rb");
    long n=-1;
    size_t got;
    *bytes=NULL;
    if (!f) return -1;
    if (fseek(f,0,SEEK_END)==0 && (n=ftell(f))>=0 && n<=32L*1024*1024 &&
        fseek(f,0,SEEK_SET)==0 && (*bytes=(char*)malloc((size_t)n+1))!=NULL) {
        got=fread(*bytes,1,(size_t)n,f); (*bytes)[got]='\0';
        if (got==(size_t)n) { fclose(f); return n; }
    }
    free(*bytes); *bytes=NULL; fclose(f); return -1;
}
int main(int argc,char** argv) {
    hy_index h;
    cf_blob b;
    cf_error e=CF_ERROR_INIT;
    cf_i64 v=0;
    char* bytes;
    clock_t start,stop;
    long n;
    unsigned int f;
    int rc;
    if (argc==2 && strcmp(argv[1],"test")==0) return tests()?0:1;
    if (argc!=3 || (n=read_file(argv[2],&bytes))<0) return 2;
    cf_blob_mem(&b,bytes,(size_t)n,"fixture");
    memset(&h,0,sizeof h);
    start=clock();
    rc=hy_refresh(&h,1,&b,&e);
    stop=clock();
    free(bytes); /* The warm index never holds the source. */
    if (!rc) {
        printf("error:%d:%d:%u:%u:%lu:%s\n",e.code,e.reason,e.where.line,e.where.col,
               (unsigned long)e.offset,e.message);
        cf_error_clear(&e);
        return 1;
    }
    if (strcmp(argv[1],"check")==0) {
        for (f=0;f<HY_COUNT;++f) {
            enum hy_status s=hy_lookup(&h,1,f,&v);
            if (s==HY_INT) printf("int:%ld\n",(long)v);
            else puts(s==HY_WRONG_TYPE?"not-int":"missing");
        }
    } else if (strcmp(argv[1],"bench")==0) {
        long unsigned i;
        unsigned long checksum=0;
        clock_t t0=clock();
        for (i=0;i<10000000UL;++i) {
            f=(unsigned int)(i%HY_COUNT);
            if (hy_lookup(&h,1,f,&v)==HY_INT) checksum+=(unsigned long)v;
        }
        printf("%lu %.9f %.9f %lu %lu\n",(unsigned long)n,
               (double)(stop-start)/CLOCKS_PER_SEC,
               (double)(clock()-t0)/CLOCKS_PER_SEC/1e7,checksum,(unsigned long)sizeof h);
    } else return 2;
    cf_error_clear(&e);
    return 0;
}
