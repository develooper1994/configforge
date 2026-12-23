#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <configforge/cf_serialize.h>
static const size_t widths[]={0,1,22,23,24,25,254,255,256};
static void emit(cf_sink *out,void *mem,const cf_codec *c){
    cf_doc_sink sink;
    cf_value val;
    char key[256];
    memset(key,'k',sizeof key);
    if(!c->encoder(out,mem,&sink)||!sink.begin_table(sink.ctx,NULL,0))abort();
    for(size_t i=0;i<sizeof widths/sizeof *widths;i++){
        key[0]=(char)('a'+i);
        cf_value_int(&val,-(cf_i64)(i+1));
        if(!sink.scalar(sink.ctx,key,widths[i],&val,CF_FALSE,NULL))abort();
    }
    if(!sink.end(sink.ctx))abort();
}
int main(void){
    const cf_codec *c=cf_codec_by_name("cbor");
    void *mem=malloc(c->encoder_state_size);
    if(!mem)return 1;
    cf_sink out;
    cf_sink_init(&out,NULL,0);
    emit(&out,mem,c);
    size_t need=out.len;
    char b[4096];
    if(need+3>sizeof b)return 1;
    for(size_t i=0;i<=need+2;i++){
        memset(b,0x5a,sizeof b);
        cf_sink_init(&out,b+1,i);
        emit(&out,mem,c);
        if(out.len!=need || cf_sink_overflowed(&out)!=(i<=need)||b[0]!=0x5a||b[i+1]!=0x5a)return 2;
        if(fwrite(b,1,i+2,stdout)!=i+2)return 2;
    }
    fprintf(stderr,"%zu capacities incl count-only\n",need+3);
    free(mem);
    return 0;
}
