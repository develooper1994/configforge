#include "configforge/configforge.h"
#include "hybrid.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct driver {
    const char* path;
    int callbacks;
} driver;

typedef struct bound {
    cf_config* owner; /* An acquired reference, never just a reused address. */
    hy_index index;
} bound;

static int assertions;
#define CHECK(x) do { ++assertions; if (!(x)) { \
    fprintf(stderr,"failed line %d: %s\n",__LINE__,#x); exit(1); } } while (0)

static cf_builder* build(void* p) {
    driver* d=(driver*)p;
    cf_builder* b=cf_build(NULL);
    if (b!=NULL) {
        cf_builder_int(b,"server.port",8080,1,65535,0);
        cf_builder_int(b,"server.workers",1,1,128,0);
        cf_builder_file(b,"fixture",CF_RANK_USER_FILE,d->path,NULL,0);
    }
    return b;
}
static void swapped(void* p,cf_u64 n,const cf_config* old,const cf_config* next) {
    driver* d=(driver*)p;
    (void)n; (void)old; (void)next;
    ++d->callbacks;
}
static void write_fixture(const char* path,const char* s) {
    FILE* f=fopen(path,"wb");
    size_t n=strlen(s);
    CHECK(f!=NULL);
    CHECK(fwrite(s,1,n,f)==n && fclose(f)==0);
}
static cf_live* open_live(driver* d,cf_live_mode mode,cf_error* e) {
    cf_live_options opt=CF_LIVE_OPTIONS_INIT;
    opt.mode=mode;
    opt.build=build;
    opt.build_user=d;
    opt.swapped=swapped;
    opt.swapped_user=d;
    return cf_live_open_with(&opt,e);
}
/* Harness only: the fixture and snapshot are explicitly paired in a single
   test thread. A product must build the projection from its candidate's
   exact input capture; this helper must NOT reopen a watched path. */
static void take(bound* dst,cf_live* live,const char* input,cf_error* error) {
    cf_blob b;
    memset(dst,0,sizeof *dst);
    dst->owner=cf_live_get(live);
    CHECK(dst->owner!=NULL);
    cf_blob_mem(&b,input,strlen(input),"fixture");
    CHECK(hy_refresh(&dst->index,1,&b,error));
}
static enum hy_status lookup(const bound* x,const cf_config* requested,cf_i64* v) {
    if (!requested || x->owner!=requested) return HY_STALE;
    return hy_lookup(&x->index,1,HY_PORT,v);
}
static void drop(bound* b) {
    cf_config_free(b->owner);
    memset(b,0,sizeof *b);
}
int main(int argc,char** argv) {
    const char* old="{\"server\":{\"port\":7103, \"workers\":12}}";
    const char* shifted="{\"server\":{\"port\": 7103,\"workers\":12}}";
    const char* invalid="{\"server\":{\"port\":7102,\"workers\":12,}}";
    const char* changed="{\"server\":{\"port\":7105,\"workers\":12}}";
    driver d;
    cf_config *running;
    const cf_config *pending;
    cf_live *live;
    cf_error error=CF_ERROR_INIT;
    cf_i64 v=0;
    cf_u64 generation;
    size_t off;
    bound a,b,c;

    CHECK(argc==2);
    d.path=argv[1]; d.callbacks=0;
    CHECK(strlen(old)==strlen(shifted));
    off=(size_t)(strstr(old,"7103")-old);
    CHECK(memcmp(old+off,"7103",4)==0 && memcmp(shifted+off," 710",4)==0);
    write_fixture(d.path,old);
    live=open_live(&d,CF_LIVE_MANUAL,&error);
    CHECK(live!=NULL);
    generation=cf_live_generation(live);
    take(&a,live,old,&error);
    CHECK(lookup(&a,a.owner,&v)==HY_INT && v==7103);

    write_fixture(d.path,shifted);
    CHECK(cf_live_reload(live,&error)==CF_LIVE_UNCHANGED);
    CHECK(cf_live_generation(live)==generation && d.callbacks==0);
    take(&b,live,shifted,&error);
    CHECK(b.owner!=a.owner && cf_get_int(b.owner,"server.port",0)==7103);
    CHECK(lookup(&a,b.owner,&v)==HY_STALE);
    CHECK(lookup(&b,b.owner,&v)==HY_INT && v==7103);
    CHECK(lookup(&a,a.owner,&v)==HY_INT && v==7103);

    write_fixture(d.path,invalid);
    CHECK(cf_live_reload(live,&error)==CF_LIVE_FAILED && error.code!=0);
    running=cf_live_get(live);
    CHECK(running==b.owner && cf_live_generation(live)==generation);
    CHECK(lookup(&b,running,&v)==HY_INT && v==7103);
    cf_config_free(running);

    write_fixture(d.path,changed);
    CHECK(cf_live_reload(live,&error)==CF_LIVE_SWAPPED && d.callbacks==1);
    CHECK(cf_live_generation(live)>generation);
    take(&c,live,changed,&error);
    CHECK(lookup(&c,c.owner,&v)==HY_INT && v==7105);
    CHECK(lookup(&b,c.owner,&v)==HY_STALE);
    cf_live_close(live);
    CHECK(cf_get_int(a.owner,"server.port",0)==7103 && cf_get_int(c.owner,"server.port",0)==7105);
    drop(&a);drop(&b);drop(&c);

    write_fixture(d.path,old);
    d.callbacks=0;
    live=open_live(&d,CF_LIVE_APPROVE,&error);
    CHECK(live!=NULL);
    take(&a,live,old,&error);
    write_fixture(d.path,changed);
    CHECK(cf_live_reload(live,&error)==CF_LIVE_PENDING && d.callbacks==0);
    pending=cf_live_pending(live);
    CHECK(pending!=NULL && pending!=a.owner);
    CHECK(lookup(&a,pending,&v)==HY_STALE);
    CHECK(cf_live_approve(live,&error)==CF_LIVE_SWAPPED && d.callbacks==1);
    take(&b,live,changed,&error);
    CHECK(b.owner==pending && lookup(&b,b.owner,&v)==HY_INT && v==7105);
    CHECK(lookup(&a,a.owner,&v)==HY_INT && v==7103);
    cf_live_close(live);
    drop(&a);drop(&b);
    cf_error_clear(&error);
    CHECK(remove(d.path)==0);
    printf("%d checks passed: quiet swap, stale offset counterexample, pinned owner, failed reload, approval\n",assertions);
    return 0;
}
