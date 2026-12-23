#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <cbor.h>
#include <configforge/cf_serialize.h>

typedef struct { char key[9]; uint64_t v; } row;
static size_t cfg(const row *r,size_t n,unsigned char *p,size_t cap,void *st){
 const cf_codec *c=cf_codec_by_name("cbor"); cf_sink out;cf_doc_sink s={0};
 cf_sink_init(&out,(char*)p,cap);
 if(!c||!c->encoder||!c->encoder(&out,st,&s)||!s.begin_table(s.ctx,NULL,0))return 0;
 for(size_t i=0;i<n;i++){
  cf_value v;cf_value_int(&v,(cf_i64)r[i].v);
  if(!s.scalar(s.ctx,r[i].key,8,&v,CF_FALSE,NULL))return 0;
 }
 if(!s.end(s.ctx)||cf_sink_overflowed(&out))return 0;
 return out.len;
}
static size_t libc(const row *r,size_t n,unsigned char *p,size_t cap,void *st){
 (void)st;
 CborEncoder root,map;
 cbor_encoder_init(&root,p,cap,0);
 if(cbor_encoder_create_map(&root,&map,CborIndefiniteLength))return 0;
 for(size_t i=0;i<n;++i){
   if(cbor_encode_text_string(&map,r[i].key,8)||cbor_encode_uint(&map,r[i].v))return 0;
 }
 if(cbor_encoder_close_container_checked(&root,&map))return 0;
 return cbor_encoder_get_buffer_size(&root,p);
}

static uint64_t ns(clockid_t id){struct timespec t;if(clock_gettime(id,&t))abort();return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;}
static uint64_t rng(uint64_t *s){*s=*s*6364136223846793005ULL+1;return *s;}
int main(int argc,char **argv){
 if(argc!=5&&argc!=6)return 2;
 size_t n=strtoul(argv[2],NULL,10),rep=strtoul(argv[4],NULL,10);
 const uint64_t masks[]={15,255,65535,4294967295ULL,36028797018963967ULL};
 uint64_t seed=strtoull(argv[3],NULL,10);if(n<2||n>16000||!rep||seed>9999)return 2;
 size_t (*write_cbor)(const row*,size_t,unsigned char*,size_t,void*)=strcmp(argv[1],"cf")==0?cfg:libc;
 size_t cap=n*18+4;row *r=calloc(n,sizeof(*r));unsigned char *out=malloc(cap);
 const cf_codec *c=cf_codec_by_name("cbor");if(!c||!r||!out)return 2;
 void *st=write_cbor==cfg?malloc(c->encoder_state_size):NULL;if(write_cbor==cfg&&!st)return 2;
 const char *work=getenv("CBOR_WORKLOAD");
 for(size_t i=0;i<n;i++){snprintf(r[i].key,sizeof r[i].key,"k%07u",(unsigned)i);uint64_t a=rng(&seed);r[i].v=(a>>7)&masks[work ? (strcmp(work,"small")==0?0:4) : (a>>59)%5];}
 for(size_t i=n-1;i;i--){size_t j=(rng(&seed)>>32)%(i+1);row temp=r[i];r[i]=r[j];r[j]=temp;}
 if(getenv("CBOR_EXACT_CAP")){
   size_t need=libc(r,n,out,cap,NULL);
   if(!need)return 3;
   cap=need+1;
 }
 if(rep>1&&!write_cbor(r,n,out,cap,st))return 1;
 size_t len=0;uint64_t cpu=ns(CLOCK_PROCESS_CPUTIME_ID),wall=ns(CLOCK_MONOTONIC);
 for(size_t i=0;i<rep;i++){len=write_cbor(r,n,out,cap,st);if(!len)return 1;}
 cpu=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;wall=ns(CLOCK_MONOTONIC)-wall;
 uint64_t hash=14695981039346656037ULL;for(size_t i=0;i<len;i++)hash=(hash^out[i])*1099511628211ULL;
 if(argc==6){if(fwrite(out,1,len,stdout)!=len)return 2;}else printf("%zu %llx\n",len,(unsigned long long)hash);
 FILE *f=fopen("/proc/self/status","r");long peak=-1;char line[128];
 if(f){while(fgets(line,sizeof line,f))if(sscanf(line,"VmHWM: %ld kB",&peak)==1)break;fclose(f);}
 fprintf(stderr,"%llu %llu %ld\n",(unsigned long long)cpu,(unsigned long long)wall,peak);
 free(r);free(out);free(st);return 0;
}
