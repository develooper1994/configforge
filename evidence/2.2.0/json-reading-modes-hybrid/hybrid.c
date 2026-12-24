#include "hybrid.h"
#include "lib/serialize/src/projection-pilot.h"
#include <stdlib.h>
#include <string.h>

/* The caller must issue a new monotonically increasing generation when a
   source changes. No source pointers are retained after synchronous refresh. */
typedef struct reader {
    hy_entry entries[HY_COUNT];
    size_t depth, capacity;
    char* scratch;
    cf_bool server;
} reader;

static cf_bool equal(const char* name,size_t n,const char* key) {
    return name != NULL && n==strlen(key) && memcmp(name,key,n)==0;
}
static unsigned int field(const reader* r,const char* name,size_t n) {
    if (r->depth!=2 || !r->server) return HY_COUNT;
    if (equal(name,n,"port")) return HY_PORT;
    if (equal(name,n,"workers")) return HY_WORKERS;
    if (equal(name,n,"timeout_ms")) return HY_TIMEOUT;
    return HY_COUNT;
}
static void replacement(reader* r,cf_bool object) {
    memset(r->entries,0,sizeof r->entries);
    r->server=object;
}
static cf_bool enter(void* ctx,const char* name,size_t n,cf_bool object) {
    reader* r=(reader*)ctx;
    unsigned int f=field(r,name,n);
    if (r->depth==1 && equal(name,n,"server")) replacement(r,object);
    if (f<HY_COUNT) r->entries[f].type=HY_WRONG_TYPE;
    ++r->depth;
    return CF_TRUE;
}
static cf_bool start_object(void* ctx,const char* name,size_t n) {
    return enter(ctx,name,n,CF_TRUE);
}
static cf_bool start_array(void* ctx,const char* name,size_t n) {
    return enter(ctx,name,n,CF_FALSE);
}
static cf_bool leave(void* ctx) {
    reader* r=(reader*)ctx;
    --r->depth;
    if (r->depth<=1) r->server=CF_FALSE;
    return CF_TRUE;
}
static cf_bool scalar(void* ctx,const char* name,size_t n,const cf_value* v,
                      cf_bool textual,const cf_loc* pos) {
    reader* r=(reader*)ctx;
    unsigned int f=field(r,name,n);
    (void)textual; (void)pos;
    if (r->depth==1 && equal(name,n,"server")) replacement(r,CF_FALSE);
    if (f<HY_COUNT) {
        r->entries[f].type=v->type==CF_TYPE_INT ? HY_INT : HY_WRONG_TYPE;
        if (v->type==CF_TYPE_INT) r->entries[f].value=v->u.i;
    }
    return CF_TRUE;
}
static char* scratch(void* ctx,size_t size) {
    reader* r=(reader*)ctx;
    if (size>r->capacity) {
        char* grown=(char*)realloc(r->scratch,size);
        if (!grown) return NULL;
        r->scratch=grown; r->capacity=size;
    }
    return r->scratch;
}
static cf_bool skip_text(void* ctx,const char* name,size_t n) {
    const reader* r=(const reader*)ctx;
    /* These few event types affect the projected index even when not integers. */
    return !(r->depth==1 && equal(name,n,"server")) && field(r,name,n)==HY_COUNT;
}
static void ignore_pos(void* ctx,const char* name,size_t n,size_t off,size_t width) {
    (void)ctx; (void)name; (void)n; (void)off; (void)width;
}

cf_bool hy_refresh(hy_index* h,unsigned long generation,const cf_blob* b,cf_error* e) {
    cf_doc_sink out;
    reader r;
    cf_bool ok;
    const cf_projection_probe probe={skip_text,ignore_pos};
    if (generation==0 || generation<=h->generation) return CF_FALSE;
    /* No stale fallback after an attempted new snapshot, including a parse error. */
    h->valid=CF_FALSE;
    h->generation=generation;
    memset(&r,0,sizeof r);
    memset(&out,0,sizeof out);
    out.size=sizeof out; out.ctx=&r;
    out.begin_table=start_object; out.begin_array=start_array;
    out.end=leave; out.scalar=scalar; out.reserve_text=scratch;
    ok=cfi_json_projection_probe(b,&out,e,&probe);
    free(r.scratch);
    if (ok) {
        memcpy(h->entries,r.entries,sizeof h->entries);
        h->valid=CF_TRUE;
    }
    return ok;
}
enum hy_status hy_lookup(const hy_index* h,unsigned long generation,unsigned int f,cf_i64* value) {
    int kind;
    if (!h->valid || generation!=h->generation || f>=HY_COUNT) return HY_STALE;
    kind=h->entries[f].type;
    if (kind==HY_INT && value!=NULL) *value=h->entries[f].value;
    return (enum hy_status)kind;
}
