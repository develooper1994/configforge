#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <configforge/cf_serialize.h>
static void output(cf_sink *o,const cf_codec *c,void *state){
 cf_doc_sink s;cf_value v;char text[280]; const cf_i64 vals[]={0,23,24,255,256,65535,65536,4294967295LL,4294967296LL,9223372036854775807LL,-1,-24,-25,-256,-257,(-9223372036854775807LL-1)};
 memset(text,'x',sizeof text);text[0]='$';text[1]='{';text[2]='y';text[3]='}';
 if(!c->encoder(o,state,&s))abort();
 ((cf_encoder_head*)state)->flags=CF_ENCODE_ESCAPE_REFS;
 if(!s.begin_table(s.ctx,NULL,0)||!s.begin_array(s.ctx,"nums",4))abort();
 for(size_t i=0;i<sizeof vals/sizeof *vals;i++){cf_value_int(&v,vals[i]);if(!s.scalar(s.ctx,NULL,0,&v,CF_FALSE,NULL))abort();}
 cf_value_real(&v,1.5);if(!s.scalar(s.ctx,NULL,0,&v,CF_FALSE,NULL))abort();
 cf_value_real(&v,123.125003);if(!s.scalar(s.ctx,NULL,0,&v,CF_FALSE,NULL))abort();
 if(!s.end(s.ctx))abort();
 cf_value_text(&v,text,sizeof text);if(!s.scalar(s.ctx,"text",4,&v,CF_TRUE,NULL)||!s.end(s.ctx))abort();
}
int main(void){
 const cf_codec *c=cf_codec_by_name("cbor");if(!c||!c->encoder)return 2;
 void *state=malloc(c->encoder_state_size);if(!state)return 2;cf_sink o;char out[1024];
 cf_sink_init(&o,NULL,0);output(&o,c,state);size_t required=o.len;if(required+3>=sizeof out)return 2;
 for(size_t cap=0;cap<=required+2;cap++){
  memset(out,0x6b,sizeof out);
  cf_sink_init(&o,out+1,cap);
  output(&o,c,state);
  if(o.len!=required || cf_sink_overflowed(&o)!=(cap<=required))return 1;
  if(fwrite(out,1,sizeof out,stdout)!=sizeof out)return 2;
 }
 free(state);printf("%zu\n",required);return 0;
}
