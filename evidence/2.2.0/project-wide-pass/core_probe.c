/* Two lanes on the same core: resolve injected keys, or build from two files. */
#include "configforge/configforge.h"
#include "configforge/cf_keyspace.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef COUNT_COMPARISONS
static size_t comparisons;
extern int __real_cf_cmp_bytes(const char*, size_t, const char*, size_t);
int __wrap_cf_cmp_bytes(const char* a, size_t alen, const char* b, size_t blen) {
    ++comparisons;
    return __real_cf_cmp_bytes(a, alen, b, blen);
}
#endif

static void dump(const cf_keyspace* ks) {
    size_t i;
    for (i = 0; i < cf_ks_count(ks); ++i) {
        const cf_entry* e = cf_ks_at(ks,i);
        const cf_candidate* c;
        (void)printf("%s\n",e->key);
        for (c=e->chain;c!=NULL;c=c->next) {
            char s[128];
            size_t n = cf_value_to_text(&c->value,s,sizeof s);
            (void)printf("%d,%d,%u,%d,%d,%s,%s,%lu:",c->source,c->outcome,
                         c->flags,c->origin,c==e->selected,cf_type_name(c->value.type),
                         c->at==NULL?"":c->at,(unsigned long)n);
            if (n < sizeof s)
                (void)fwrite(s,1u,n,stdout);
            (void)putchar('\n');
        }
    }
}

static int direct(unsigned n, unsigned layers, const char* prefix, unsigned seed,
                  unsigned reps) {
    unsigned run, i, layer;
    size_t used=0, count=0, candidates=0;
    clock_t ticks=0;
    for(run=0;run<reps+2u;++run) {
        cf_arena* ar=cf_arena_new(NULL,0u);
        cf_keyspace ks;
        clock_t start;
        if(ar==NULL || !cf_ks_init(&ks,ar,(size_t)n*layers)) return 3;
        for(layer=0;layer<layers;++layer)
          for(i=0;i<n;++i) {
            char key[224];
            unsigned k=(i*37u+seed+layer*13u)%n;
            cf_value v;
            int len=sprintf(key,"%s.k%06u",prefix,k);
            /* Each source writes a distinct value. Within a rank, later wins. */
            cf_value_int(&v,(cf_i64)(layer*111u+k));
            if(!cf_ks_add(&ks,key,(size_t)len,(int)(layer%3u),&v,"fixture")) return 3;
          }
#ifdef COUNT_COMPARISONS
        comparisons = 0;
#endif
        start=clock();
        if(!cf_ks_resolve(&ks)) return 3;
#ifdef COUNT_COMPARISONS
        (void)fprintf(stderr,"cmp_bytes_calls=%lu\n",(unsigned long)comparisons);
#endif
        if(run>=2u) ticks+=clock()-start;
        used=cf_arena_used(ar);
        count=cf_ks_count(&ks);
        candidates=cf_ks_candidate_count(&ks);
        if(reps==0u && run==0u) dump(&ks);
        cf_arena_free(ar);
        if(reps==0u) break;
    }
    (void)fprintf(stderr,"%lu,%lu,%lu,%.9f\n",(unsigned long)count,
                  (unsigned long)candidates,(unsigned long)used,
                  reps?(double)ticks/CLOCKS_PER_SEC/(double)reps:0.0);
    return 0;
}

static int files(const char* file1,const char* file2,unsigned reps) {
    unsigned run;
    size_t count=0,candidates=0;
    clock_t ticks=0;
    for(run=0;run<reps+2u;++run) {
        cf_error err=CF_ERROR_INIT;
        cf_builder* b;
        cf_config* c;
        const cf_keyspace* ks;
        clock_t start=clock();
        b=cf_build(NULL);
        if(!b ||
           !cf_builder_file(b,"first",CF_RANK_USER_FILE,file1,NULL,0) ||
           !cf_builder_file(b,"second",CF_RANK_USER_FILE,file2,NULL,0)) return 3;
        c=cf_builder_create(b,&err);
        if(!c) {
            (void)fprintf(stderr,"%d,%d,%u,%u:%s\n",err.code,err.reason,
                          err.where.line,err.where.col,err.message);
            return 4;
        }
        if(run>=2u) ticks+=clock()-start;
        ks=cf_keys(c);
        count=cf_count(c);
        candidates=cf_ks_candidate_count(ks);
        if(reps==0u) dump(ks);
        cf_config_free(c);
        cf_error_clear(&err);
        if(reps==0u) break;
    }
    (void)fprintf(stderr,"%lu,%lu,0,%.9f\n",(unsigned long)count,
                  (unsigned long)candidates,
                  reps?(double)ticks/CLOCKS_PER_SEC/(double)reps:0.0);
    return 0;
}

int main(int argc,char** argv) {
    if(argc==7 && strcmp(argv[1],"resolve")==0) {
        unsigned n=(unsigned)strtoul(argv[2],NULL,10);
        unsigned layers=(unsigned)strtoul(argv[3],NULL,10);
        unsigned seed=(unsigned)strtoul(argv[5],NULL,10);
        unsigned reps=(unsigned)strtoul(argv[6],NULL,10);
        if(n<1u || n>65536u || layers<1u || layers>16u ||
            strlen(argv[4])>200u || reps>10000u) return 2;
        return direct(n,layers,argv[4],seed,reps);
    }
    if(argc==5 && strcmp(argv[1],"files")==0) {
        unsigned reps=(unsigned)strtoul(argv[4],NULL,10);
        if(reps>10000u) return 2;
        return files(argv[2],argv[3],reps);
    }
    return 2;
}
