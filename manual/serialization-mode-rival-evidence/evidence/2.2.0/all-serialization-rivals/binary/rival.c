#define _POSIX_C_SOURCE 200809L
#include <configforge/cf_serialize.h>
#include <cbor.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef struct { char key[32]; uint64_t v; } row;
typedef struct { row *rows; size_t cap,n,count; uint64_t h; int dom,dump; } out;
static void emit(out *o,const char *p,size_t n,uint64_t v){
 if(o->dump)printf("%.*s:%llu\n",(int)n,p,(unsigned long long)v);
 for(size_t i=0;i<n;i++)o->h=(o->h^(unsigned char)p[i])*1099511628211ULL;
 o->h=(o->h^v)*1099511628211ULL; ++o->count;
}
static cf_bool beg(void *p,const char *k,size_t n){(void)p;(void)n;return k==NULL;}
static cf_bool end(void*p){(void)p;return CF_TRUE;}
static cf_bool accept(out *o,const char*k,size_t n,uint64_t v){
 if(!o->dom){emit(o,k,n,v);return CF_TRUE;}
 if(o->dom==2){if(n==8&&!memcmp(k,"k0000000",8))emit(o,k,n,v);return CF_TRUE;}
 if(n>=32)return CF_FALSE;
 if(o->n==o->cap){size_t c=o->cap?o->cap*2:64;row *r=realloc(o->rows,c*sizeof(*r));if(!r)return CF_FALSE;o->rows=r;o->cap=c;}
 row *r=&o->rows[o->n++]; memcpy(r->key,k,n);r->key[n]=0;r->v=v;return CF_TRUE;
}
static int compare(const void *a,const void *b){return strcmp(((const row*)a)->key,((const row*)b)->key);}
static void finish(out *o,int ok) {
 if(ok&&o->dom==1)for(size_t i=0;i<o->n;i++)emit(o,o->rows[i].key,strlen(o->rows[i].key),o->rows[i].v);
 if(ok&&o->dom==3){row key={"k0000000",0};qsort(o->rows,o->n,sizeof(row),compare);const row *p=bsearch(&key,o->rows,o->n,sizeof(row),compare);if(p)emit(o,p->key,strlen(p->key),p->v);}
 free(o->rows);
}
static cf_bool scalar(void *p,const char*k,size_t n,const cf_value*v,cf_bool t,const cf_loc*l){
 (void)t;(void)l;
 return k&&v->type==CF_TYPE_INT&&v->u.i>=0&&accept(p,k,n,v->u.i);
}
static int cfparse(out *o,const unsigned char*p,size_t n){
 cf_doc_sink s={0}; cf_blob b;cf_error e=CF_ERROR_INIT;
 s.size=sizeof(s);s.ctx=o;s.begin_table=beg;s.scalar=scalar;s.end=end;
 cf_blob_mem(&b,(const char*)p,n,"test.cbor");
 int ok=cf_codec_decode(cf_codec_by_name("cbor"),&b,&s,&e);
 if(!ok)fprintf(stderr,"%s\n",e.message);
 cf_error_clear(&e);
 finish(o,ok);return ok;
}
static int libdom(out *o,const unsigned char*p,size_t n){
 struct cbor_load_result r;cbor_item_t*x=cbor_load(p,n,&r);
 if(!x)return 0;
 int ok=r.read==n&&cbor_isa_map(x)&&cbor_map_is_definite(x);
 if(ok){struct cbor_pair*a=cbor_map_handle(x);
 for(size_t i=0;i<cbor_map_size(x);i++){cbor_item_t *k=a[i].key,*v=a[i].value;
 if(!cbor_isa_string(k)||!cbor_string_is_definite(k)||!cbor_isa_uint(v)){ok=0;break;}
 emit(o,(const char*)cbor_string_handle(k),cbor_string_length(k),cbor_get_int(v));}}
 cbor_decref(&x);return ok;
}
typedef struct {int kind;size_t n;const char*p;uint64_t v;} event;
static void map(void*p,size_t n){event*e=p;e->kind=1;e->n=n;}
static void str(void*p,cbor_data d,size_t n){event*e=p;e->kind=2;e->n=n;e->p=(const char*)d;}
static void un(void*p,uint64_t v){event*e=p;e->kind=3;e->v=v;}
static void u8(void*p,uint8_t v){un(p,v);} static void u16(void*p,uint16_t v){un(p,v);} static void u32(void*p,uint32_t v){un(p,v);}
static int libsax(out *o,const unsigned char*p,size_t n){
 struct cbor_callbacks c=cbor_empty_callbacks;c.map_start=map;c.string=str;c.uint8=u8;c.uint16=u16;c.uint32=u32;c.uint64=un;
 event e={0};struct cbor_decoder_result r=cbor_stream_decode(p,n,&c,&e);
 if(r.status!=CBOR_DECODER_FINISHED||e.kind!=1)return 0;
 size_t count=e.n,i=r.read;
 for(size_t k=0;k<count;k++){
  e.kind=0;r=cbor_stream_decode(p+i,n-i,&c,&e);if(r.status!=CBOR_DECODER_FINISHED||e.kind!=2)goto fail;
  const char*key=e.p;size_t len=e.n;i+=r.read;
  for(size_t j=0;j<len;j++)if((unsigned char)key[j]>=128)goto fail;
  e.kind=0;r=cbor_stream_decode(p+i,n-i,&c,&e);if(r.status!=CBOR_DECODER_FINISHED||e.kind!=3||e.v>INT64_MAX)goto fail;
  i+=r.read;if(!accept(o,key,len,e.v)){finish(o,0);goto fail;}
 }
 finish(o,i==n);return i==n;
fail: finish(o,0);return 0;
}
static uint64_t ns(clockid_t id){struct timespec t;clock_gettime(id,&t);return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;}
int main(int argc,char**argv){
 if(argc!=5&&argc!=6)return 2;
 FILE*f=fopen(argv[3],"rb");if(!f)return 2;fseek(f,0,SEEK_END);long len=ftell(f);rewind(f);
 if(len<1||len>8000000)return 2;
 unsigned char*p=malloc(len);if(!p||fread(p,1,len,f)!=(size_t)len)return 2;fclose(f);
 int dom=!strcmp(argv[2],"dom")?1:!strcmp(argv[2],"select")?2:!strcmp(argv[2],"index")?3:0, rep=atoi(argv[4]);
 int (*decode)(out*,const unsigned char*,size_t)=!strcmp(argv[1],"cf")?cfparse:(dom==1?libdom:libsax);
 out o={0};
 if(rep>1){o.dom=dom;if(!decode(&o,p,len))return 1;}
 uint64_t cpu=ns(CLOCK_PROCESS_CPUTIME_ID),wall=ns(CLOCK_MONOTONIC);
 for(int i=0;i<rep;i++){o=(out){.dom=dom,.dump=argc==6,.h=14695981039346656037ULL};if(!decode(&o,p,len))return 1;}
 cpu=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;wall=ns(CLOCK_MONOTONIC)-wall;
 if(argc==5)printf("%zu %llx\n",o.count,(unsigned long long)o.h);
 long peak=-1;char line[128];f=fopen("/proc/self/status","r");if(f){while(fgets(line,sizeof line,f))if(sscanf(line,"VmHWM: %ld kB",&peak)==1)break;fclose(f);}
 fprintf(stderr,"%llu %llu %ld\n",(unsigned long long)cpu,(unsigned long long)wall,peak);free(p);return 0;
}
