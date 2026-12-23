#include <configforge/configforge.h>
#include <configforge/cf_alloc.h>
#include <configforge/cf_keyspace.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
enum { N=6000 };
typedef union header { size_t n; long double d; void* p; } header;
typedef struct stats { size_t current,peak,calls,retained,cap; } stats;
static char keys[N][48], vals[N][60];
static cf_pair pairs[N];
static unsigned char fixed[5000000];
static void* take(void* ctx,size_t n) {
    stats* s=(stats*)ctx;
    header* h;
    if(n>(size_t)-1-sizeof(header)||(s->cap && n>s->cap))return NULL;
    h=(header*)malloc(n+sizeof *h);if(!h)return NULL;
    h->n=n;
    s->current+=n; if(s->current>s->peak)s->peak=s->current;
    ++s->calls; return (void*)(h+1);
}
static void drop(void* ctx,void* p) {
    stats* s=(stats*)ctx;
    if(p){header* h=((header*)p)-1;s->current-=h->n;free(h);}
}
static void bytes(const char* p,size_t n) {
    size_t i;
    printf("%lu:",(unsigned long)n);
    for(i=0;i<n;++i)printf("%02x",(unsigned)(unsigned char)p[i]);
    putchar(' ');
}
static void transcript(const cf_keyspace* ks) {
    size_t i;
    for(i=0;i<cf_ks_count(ks);++i) {
        const cf_entry* e=cf_ks_at(ks,i);
        const cf_candidate* c;
        bytes(e->key,e->keylen);
        for(c=e->chain;c;c=c->next) {
            printf("%d,%d,%d,%u,%d ",c==e->selected,(int)c->value.type,c->source,c->flags,(int)c->outcome);
            if(c->at)bytes(c->at,strlen(c->at));else fputs("- ",stdout);
            if(c->value.type==CF_TYPE_TEXT) bytes(c->value.u.t.p,c->value.u.t.n);
            else {
                char buf[256]; size_t n=cf_value_to_text(&c->value,buf,sizeof buf);
                if(n>=sizeof buf)exit(11);
                bytes(buf,n);
            }
        }
        putchar('\n');
    }
}
static int fixed_run(size_t budget,int count) {
    cf_arena* ar;
    cf_keyspace ks;
    int i;
    if(budget>sizeof fixed)return 12;
    ar=cf_arena_fixed(fixed,budget);
    if(!ar || !cf_ks_init(&ks,ar,(size_t)count)) return 13;
    for(i=0;i<count;++i) {
        cf_value v;
        cf_value_text(&v,vals[i],strlen(vals[i]));
        if(!cf_ks_add(&ks,keys[i],strlen(keys[i]),20,&v,"sample.cfg:42:3")) return 14;
    }
    if(!cf_ks_resolve(&ks))return 15;
    transcript(&ks);
    fprintf(stderr,"arena %lu\n",(unsigned long)cf_arena_used(ar));
    cf_arena_free(ar);
    return 0;
}
static int capped_run(size_t cap) {
    static char loc[300], val[8100];
    cf_keyspace ks;
    cf_value v;
    cf_allocator a;
    cf_arena* ar;
    stats s;
    cf_bool ok;
    memset(&s,0,sizeof s); s.cap=cap; a.alloc=take; a.release=drop; a.ctx=&s;
    ar=cf_arena_new(&a,1024);
    if(!ar||!cf_ks_init(&ks,ar,1)) return 13;
    memset(loc,'a',sizeof loc-1); loc[sizeof loc-1]='\0';
    memset(val,'b',sizeof val);
    cf_value_text(&v,val,sizeof val);
    ok=cf_ks_add(&ks,"single",6,20,&v,loc);
    if(ok && !cf_ks_resolve(&ks))return 15;
    fprintf(stderr,"capped %d %lu %lu\n",(int)ok,(unsigned long)cf_arena_used(ar),(unsigned long)s.peak);
    cf_arena_free(ar);
    return ok?0:14;
}
static int fixed_file(const char* path,size_t count,size_t budget) {
    cf_arena* ar;
    cf_builder* b;
    cf_config* c;
    cf_error err=CF_ERROR_INIT;
    if(budget>sizeof fixed) return 12;
    ar=cf_arena_fixed(fixed,budget);
    if(!ar) return 13;
    b=cf_build_in(ar);
    if(!b) return 13;
    if(!cf_builder_file(b,"source",20,path,NULL,0))return 5;
    c=cf_builder_create(b,&err);
    if(!c){fprintf(stderr,"%d %s\n",(int)err.code,err.message);return 6;}
    if(cf_count(c)!=count)return 7;
    transcript(cf_keys(c));
    fprintf(stderr,"arena %lu\n",(unsigned long)cf_arena_used(ar));
    cf_config_free(c);cf_arena_free(ar);
    return 0;
}
int main(int argc,char** argv) {
    int i,count,repeat;
    unsigned long seed;
    clock_t cpu=0;
    const char* input;
    size_t filecap=0;
    stats first;
    if(argc!=6)return 2;
    memset(&first,0,sizeof first);
    input=argv[1];count=atoi(argv[2]);repeat=atoi(argv[3]);seed=strtoul(argv[4],NULL,10);filecap=(size_t)strtoul(argv[5],NULL,10);
    if(count<1||count>N||repeat<1)return 2;
    for(i=0;i<count;++i) {
        seed=(seed*1664525UL+1013904223UL)&0xffffffffUL;
        sprintf(keys[i],"k_%04d_%08lx",i,seed);
        sprintf(vals[i],"text-%08lx",seed);
        if (strstr(input,"short") != NULL) {
            sprintf(keys[i],"k%03x",(unsigned)i);
            sprintf(vals[i],"v%01lx",seed&15UL);
        }
        pairs[i].key=keys[i];pairs[i].value=vals[i];
    }
    if(strcmp(input,"capped")==0)return capped_run(filecap);
    if(strncmp(input,"filefixed:",10)==0)return fixed_file(input+10,(size_t)count,filecap);
    if(strncmp(input,"fixed",5)==0)return fixed_run(filecap,count);
    for(i=0;i<repeat;++i) {
        stats s;
        cf_allocator a;
        cf_builder* b;
        cf_config* c;
        cf_error err=CF_ERROR_INIT;
        clock_t start;
        memset(&s,0,sizeof s);
        s.cap=filecap;a.alloc=take;a.release=drop;a.ctx=&s;
        start=clock();
        b=cf_build(&a);
        if(!b)return 3;
        if(strncmp(input,"mem",3)==0) {
            if(!cf_builder_memory(b,"source",20,pairs,(size_t)count))return 4;
        } else if(!cf_builder_file(b,"source",20,input,NULL,0))return 5;
        c=cf_builder_create(b,&err);
        cpu+=clock()-start;
        if(!c) { fprintf(stderr,"%d %s\n",(int)err.code,err.message); return 6; }
        if(cf_count(c)!=(size_t)count)return 7;
        s.retained=s.current;
        if(i==0){first=s;transcript(cf_keys(c));}
        cf_config_free(c);
        if(s.current!=0)return 8;
    }
    fprintf(stderr,"%lu %lu %lu %ld\n",(unsigned long)first.peak,(unsigned long)first.retained,(unsigned long)first.calls,(long)cpu);
    return 0;
}
