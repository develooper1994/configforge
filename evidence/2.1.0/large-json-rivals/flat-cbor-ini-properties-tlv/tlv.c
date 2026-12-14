#include "configforge/cf_serialize.h"
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define N 8192
#define R 64
static unsigned char in[8*N];
static uint64_t a[N],b[N];
static uint32_t seed;
static volatile uint64_t witness;
struct sink {size_t n; uint64_t *rows;};
static cf_bool top(void *c,const char*k,size_t n){(void)c;return !k&&!n?CF_TRUE:CF_FALSE;}
static cf_bool end(void*c){(void)c;return CF_TRUE;}
static cf_bool val(void*c,const char*k,size_t n,const cf_value*v,cf_bool raw,const cf_loc*at){struct sink*s=c;uint64_t x; (void)at;if(raw||n!=1||s->n>=N)return CF_FALSE;if(k[0]=='u'&&v->type==CF_TYPE_INT)x=2*(uint64_t)v->u.i;else if(k[0]=='b'&&v->type==CF_TYPE_BOOL)x=2*(uint64_t)v->u.b+1;else return CF_FALSE;s->rows[s->n++]=x;return CF_TRUE;}
static void put(unsigned char*p,unsigned n,uint32_t x,int le){unsigned i;for(i=0;i<n;i++)p[le?i:n-1-i]=(unsigned char)(x>>(8*i));}
static uint32_t get(const unsigned char*p,unsigned n,int le){uint32_t x=0;unsigned i;for(i=0;i<n;i++)x=(x<<8)|p[le?n-1-i:i];return x;}
static uint32_t next(void){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;}
static __attribute__((noinline)) size_t ref(const unsigned char*p,size_t n,int le,uint64_t*out){size_t i=0,m=0;while(i<n){uint32_t tag,len,x;if(n-i<4||m==N)return 0;tag=get(p+i,2,le);len=get(p+i+2,2,le);i+=4;if(len>n-i)return 0;if(tag==1&&len==4)x=get(p+i,4,le);else if(tag==2&&len==1&&p[i]<=1)x=p[i];else return 0;out[m++]=2*(uint64_t)x+(tag==2);i+=len;}return m;}
static double ms(void){return 1000.0*clock()/CLOCKS_PER_SEC;}
int main(int argc,char**argv){
int le,rep,j;if(argc!=2)return 2;seed=(uint32_t)strtoul(argv[1],0,10);if(!seed)return 2;
for(le=0;le<2;le++){
static const cf_tlv_tag tags[]={{1,"u",CF_TLV_UINT,4,0,0,0,0,0},{2,"b",CF_TLV_BOOL,1,0,0,0,0,0}};
cf_tlv_layout l=CF_TLV_LAYOUT_INIT;cf_codec codec;cf_error err=CF_ERROR_INIT;cf_doc_sink d={0};
cf_blob blob;struct sink s={0,a};size_t i,n=0;
l.name="pilot";l.tag_width=2;l.length_width=2;l.order=le?CF_TLV_LITTLE:CF_TLV_BIG;l.tags=tags;l.ntags=2;
d.size=sizeof d;d.ctx=&s;d.begin_table=top;d.begin_array=top;d.scalar=val;d.end=end;
if(!cf_tlv_codec_sized(&codec,sizeof codec,&l,&err))return fprintf(stderr,"%s\n",err.message),3;
for(i=0;i<N;i++){uint32_t x=next();unsigned tag=1+(x&1),len=tag==1?4:1;put(in+n,2,tag,le);put(in+n+2,2,len,le);put(in+n+4,len,tag==1?x:(x>>1)&1,le);n+=4+len;}
cf_blob_mem(&blob,(char*)in,n,"pilot.tlv");
if(!cf_codec_decode(&codec,&blob,&d,&err))return fprintf(stderr,"%s\n",err.message),4;
if(s.n!=N||ref(in,n,le,b)!=N||memcmp(a,b,sizeof a))return 5;
{uint64_t h=UINT64_C(14695981039346656037);for(i=0;i<n;i++){h^=in[i];h*=UINT64_C(1099511628211);}printf("# %s,%zu,%zu,%016" PRIx64 "\n",le?"little":"big",n,s.n,h);}
for(rep=0;rep<11;rep++){double t[2];for(j=0;j<2;j++){int v=(rep+j)&1,r;double start=ms();for(r=0;r<R;r++){if(v){s.n=0;if(!cf_codec_decode(&codec,&blob,&d,&err)||s.n!=N)return 6;witness+=a[r];}else{if(ref(in,n,le,b)!=N)return 7;witness+=b[r];}}t[v]=(ms()-start)/R;}printf("%s,%d,%.8f,%.8f\n",le?"little":"big",rep,t[0],t[1]);}}
return 0;
}
