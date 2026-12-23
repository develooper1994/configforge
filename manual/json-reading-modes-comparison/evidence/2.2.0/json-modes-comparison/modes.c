#include "configforge/cf_numeric.h"
#include "lib/serialize/src/projection-pilot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { DOM, SAX, SELECT, RANGE, TYPED, LAZY_TOKEN, LAZY_SOURCE };
enum { MISSING, WRONG, VALUE, SPAN };
enum { NPORT, NNOTE, SLOTS };
#define SOURCE_BUDGET (256u * 1024u)
#define TOKEN_BUDGET (256u * 1024u)
#define MAX_INPUT (32UL * 1024 * 1024)
#define WARM_QUERIES 128u

typedef struct entry {
    cf_i64 i;
    char* text;
    size_t n, off, width;
    int state;
} entry;
typedef struct node {
    struct node *next,*child;
    char* key;
    size_t n;
    int kind;
    cf_value v;
} node;
typedef struct data {
    cf_arena* ar;
    node* root;
    node* levels[CF_MAX_DEPTH];
    entry field[SLOTS];
    char *scratch,*bytes,*token,*replayed;
    size_t cap,length,dom_bytes,replay_cap;
    unsigned depth;
    int in_server,mode,need_note;
    FILE* snap;
    unsigned range_reads;
} data;

static int eq(const char* s,size_t n,const char* want) {
    return s!=NULL && n==strlen(want) && memcmp(s,want,n)==0;
}
static int field(const data* d,const char* s,size_t n) {
    if (d->depth!=2 || !d->in_server) return -1;
    if (eq(s,n,"port")) return NPORT;
    if (eq(s,n,"note")) return NNOTE;
    return -1;
}
static void clear(entry* v,int kind) {
    free(v->text);
    memset(v,0,sizeof *v);
    v->state=kind;
}
static char* reserve(void* p,size_t n) {
    data* d=(data*)p;
    char* b;
    if (d->cap>=n) return d->scratch;
    b=(char*)realloc(d->scratch,n);
    if (!b) return NULL;
    d->scratch=b; d->cap=n;
    return b;
}
static void* arena(data* d,size_t n) {
    void* p=cf_arena_alloc(d->ar,n);
    if (p) d->dom_bytes+=n;
    return p;
}
static node* append(data* d,const char* key,size_t n,int kind) {
    node* v=(node*)arena(d,sizeof *v);
    if (!v) return NULL;
    memset(v,0,sizeof *v);
    v->kind=kind;
    if (key) {
        v->key=(char*)arena(d,n+1);
        if (!v->key) return NULL;
        memcpy(v->key,key,n); v->key[n]=0; v->n=n;
    }
    if (d->depth) {
        node* at=d->levels[d->depth-1];
        v->next=at->child; at->child=v;
    } else d->root=v;
    return v;
}
static void reset_parent(data* d,int kind) {
    d->in_server=kind==0;
    clear(&d->field[NPORT],MISSING);
    clear(&d->field[NNOTE],MISSING);
}
static cf_bool begin(void* p,const char* key,size_t n,int kind) {
    data* d=(data*)p;
    int which=field(d,key,n);
    if (d->depth>=CF_MAX_DEPTH) return CF_FALSE;
    if (d->mode==DOM) {
        d->levels[d->depth]=append(d,key,n,kind);
        if (!d->levels[d->depth]) return CF_FALSE;
    } else if (d->depth==1 && eq(key,n,"server")) reset_parent(d,kind);
    else if (which>=0) clear(&d->field[which],WRONG);
    ++d->depth;
    return CF_TRUE;
}
static cf_bool object(void* p,const char* key,size_t n) { return begin(p,key,n,0); }
static cf_bool array(void* p,const char* key,size_t n) { return begin(p,key,n,1); }
static cf_bool end(void* p) {
    data* d=(data*)p;
    --d->depth;
    if(d->depth<=1) d->in_server=0;
    return CF_TRUE;
}
static cf_bool scalar(void* p,const char* key,size_t n,const cf_value* value,
                      cf_bool textual,const cf_loc* loc) {
    data* d=(data*)p;
    entry* v;
    int which=field(d,key,n);
    (void)textual; (void)loc;
    if (d->mode==DOM) {
        node* out=append(d,key,n,2);
        if (!out) return CF_FALSE;
        out->v=*value;
        if (value->type==CF_TYPE_TEXT) {
            char* dst=(char*)arena(d,value->u.t.n+1);
            if (!dst) return CF_FALSE;
            memcpy(dst,value->u.t.p,value->u.t.n); dst[value->u.t.n]=0;
            out->v.u.t.p=dst;
        }
        return CF_TRUE;
    }
    if (d->depth==1 && eq(key,n,"server")) reset_parent(d,2);
    if (which<0 || (which==NNOTE && !d->need_note)) return CF_TRUE;
    v=&d->field[which];
    if (which==NPORT && value->type==CF_TYPE_INT) {
        if (d->mode==RANGE) {
            /* The observer immediately preceding this callback owns the range. */
            if (v->state!=SPAN) return CF_FALSE;
        } else {
            clear(v,VALUE); v->i=value->u.i;
        }
    } else if (which==NNOTE && value->type==CF_TYPE_TEXT) {
        clear(v,VALUE);
        v->text=(char*)malloc(value->u.t.n+1);
        if (!v->text) return CF_FALSE;
        memcpy(v->text,value->u.t.p,value->u.t.n); v->text[value->u.t.n]=0;
        v->n=value->u.t.n;
    } else clear(v,WRONG);
    return CF_TRUE;
}
static cf_bool ignore_text(void* p,const char* key,size_t n) {
    const data* d=(const data*)p;
    int which=field(d,key,n);
    /* Preserve last-wins parent replacement and selected type, including a
       wrong-type string at port. In int-only workloads omit note everywhere. */
    if (d->depth==1 && eq(key,n,"server")) return CF_FALSE;
    if (which==NPORT || (which==NNOTE && d->need_note)) return CF_FALSE;
    return CF_TRUE;
}
static void int_span(void* p,const char* key,size_t n,size_t off,size_t width) {
    data* d=(data*)p;
    if (d->mode==RANGE && field(d,key,n)==NPORT) {
        entry* v=&d->field[NPORT];
        clear(v,SPAN);
        v->off=off; v->width=width;
    }
}
static cf_bool text_span(void* p,const char* key,size_t n,size_t off,size_t width,size_t decoded) {
    data* d=(data*)p;
    entry* v=&d->field[NNOTE];
    if (!d->need_note || field(d,key,n)!=NNOTE) return CF_FALSE;
    if (d->mode!=RANGE &&
        !(d->mode==LAZY_TOKEN && width<=TOKEN_BUDGET) &&
        !(d->mode==LAZY_SOURCE && d->length<=SOURCE_BUDGET)) return CF_FALSE;
    clear(v,SPAN);
    v->off=off; v->width=width; v->n=decoded;
    return CF_TRUE;
}
static node* member(node* q,const char* name) {
    if (!q || q->kind!=0) return NULL;
    for (q=q->child;q;q=q->next) if (eq(q->key,q->n,name)) return q;
    return NULL;
}
static int read_doc(data* d,cf_error* err) {
    cf_doc_sink sink;
    cf_blob b;
    const cf_projection_probe observer={ignore_text,int_span,text_span};
    cf_blob_mem(&b,d->bytes,d->length,"fixture");
    memset(&sink,0,sizeof sink);
    sink.size=sizeof sink; sink.ctx=d; sink.scalar=scalar; sink.end=end;
    sink.begin_table=object; sink.begin_array=array; sink.reserve_text=reserve;
    return d->mode<=SAX ? cf_codec_decode(cf_codec_by_name("json"),&b,&sink,err)
                         : cfi_json_projection_probe(&b,&sink,err,&observer);
}
static int valid_span(const data* d,const entry* v) {
    return v->width>0 && v->off<=d->length && v->width<=d->length-v->off;
}
static int finish(data* d) {
    entry* note=&d->field[NNOTE];
    size_t i;
    free(d->scratch); d->scratch=NULL; d->cap=0;
    for (i=0;i<SLOTS;++i)
        if (d->field[i].state==SPAN && !valid_span(d,&d->field[i])) return 0;
    if (d->mode==RANGE && (note->state==SPAN || d->field[NPORT].state==SPAN)) {
        d->snap=tmpfile();
        if (!d->snap || setvbuf(d->snap,NULL,_IONBF,0)!=0 ||
            fwrite(d->bytes,1,d->length,d->snap)!=d->length ||
            fflush(d->snap)!=0) return 0;
    }
    if (d->mode==LAZY_TOKEN && note->state==SPAN) {
        d->token=(char*)malloc(note->width);
        if (!d->token) return 0;
        memcpy(d->token,d->bytes+note->off,note->width);
    }
    if (!(d->mode==LAZY_SOURCE && note->state==SPAN)) {
        free(d->bytes); d->bytes=NULL;
    }
    return 1;
}
static int span_file(data* d,const entry* v,char* dest) {
    if (!d->snap || !valid_span(d,v)) return 0;
    ++d->range_reads;
    return !fseek(d->snap,(long)v->off,SEEK_SET) && fread(dest,1,v->width,d->snap)==v->width;
}
static int query(data* d,unsigned slot,entry* out) {
    entry* v=&d->field[slot];
    memset(out,0,sizeof *out);
    if (d->mode==DOM) {
        node* q=member(member(d->root,"server"),slot==NPORT?"port":"note");
        if (!q) out->state=MISSING;
        else if (q->kind!=2) out->state=WRONG;
        else if (slot==NPORT && q->v.type==CF_TYPE_INT) {
            out->state=VALUE; out->i=q->v.u.i;
        } else if (slot==NNOTE && q->v.type==CF_TYPE_TEXT) {
            out->state=VALUE; out->text=(char*)q->v.u.t.p; out->n=q->v.u.t.n;
        } else out->state=WRONG;
        return 1;
    }
    *out=*v;
    if (v->state!=SPAN) return 1;
    if (slot==NPORT) {
        char raw[64];
        if (v->width>sizeof raw || !span_file(d,v,raw) ||
            !cf_text_to_i64(raw,v->width,&out->i,NULL)) return 0;
    } else if (d->mode==RANGE) {
        char* raw=(char*)malloc(v->width);
        char* decoded;
        int ok;
        if (!raw) return 0;
        if (d->replay_cap<v->n+1) {
            decoded=(char*)realloc(d->replayed,v->n+1);
            if (!decoded) { free(raw); return 0; }
            d->replayed=decoded; d->replay_cap=v->n+1;
        }
        ok=span_file(d,v,raw) &&
           cfi_json_pilot_replay(raw,v->width,d->replayed,d->replay_cap,v->n);
        free(raw);
        if (!ok) return 0;
        out->text=d->replayed;
    } else {
        const char* raw=d->token ? d->token : d->bytes ? d->bytes+v->off : NULL;
        v->text=(char*)malloc(v->n+1);
        if (!v->text || !cfi_json_pilot_replay(raw,v->width,v->text,v->n+1,v->n)) return 0;
        v->state=VALUE;
        free(d->token); d->token=NULL;
        free(d->bytes); d->bytes=NULL;
        out->text=v->text;
    }
    out->state=VALUE;
    return 1;
}
static void emit(const entry* v,unsigned slot) {
    if (v->state!=VALUE) {
        puts(v->state==MISSING?"missing":"wrong");
    } else if (slot==NPORT) {
        char buf[32];
        cf_fmt(buf,sizeof buf,"%I",v->i);
        printf("integer:%s\n",buf);
    } else {
        printf("text:%lu\n",(unsigned long)v->n);
        if (v->n) (void)fwrite(v->text,1,v->n,stdout);
    }
}
static size_t held(const data* d) {
    return d->dom_bytes+
        (d->field[NNOTE].text ? d->field[NNOTE].n+1 : 0)+
        (d->bytes ? d->length+1 : 0)+
        (d->token ? d->field[NNOTE].width : 0)+d->replay_cap;
}
static double ms(clock_t a,clock_t b) { return (double)(b-a)*1000.0/CLOCKS_PER_SEC; }
int main(int argc,char** argv) {
    static const char* modes[]={"dom","sax","select","index","typed","lazy-token","lazy-source"};
    data d;
    cf_error error=CF_ERROR_INIT;
    entry v[SLOTS], check;
    FILE* in=NULL;
    long bytes;
    unsigned i, count;
    size_t keep_before, keep_first;
    int rc=2, mode;
    volatile cf_u64 consume=0;
    clock_t start,loaded,decoded,ready,first,warm;
    memset(&d,0,sizeof d);
    if (argc!=4) return 2;
    for (mode=0;mode<7 && strcmp(argv[1],modes[mode])!=0;++mode) {}
    if (mode==7) return 2;
    d.mode=mode; d.need_note=strcmp(argv[3],"both")==0;
    if (!d.need_note && strcmp(argv[3],"int")!=0) return 2;
    in=fopen(argv[2],"rb");
    if (!in || fseek(in,0,SEEK_END) || (bytes=ftell(in))<0 ||
        (unsigned long)bytes>MAX_INPUT || fseek(in,0,SEEK_SET)) goto done;
    d.length=(size_t)bytes;
    start=clock();
    d.bytes=(char*)malloc(d.length+1);
    if (!d.bytes || fread(d.bytes,1,d.length,in)!=d.length) goto done;
    d.bytes[d.length]=0;
    loaded=clock();
    if (d.mode==DOM && !(d.ar=cf_arena_new(NULL,0))) goto done;
    if (!read_doc(&d,&error)) {
        printf("error:%d:%d:%u:%u:%lu:%s\n",error.code,error.reason,error.where.line,
               error.where.col,(unsigned long)error.offset,error.message);
        rc=1; goto done;
    }
    decoded=clock();
    if (!finish(&d)) goto done;
    keep_before=held(&d);
    ready=clock();
    if (!query(&d,NPORT,&v[NPORT]) || (d.need_note && !query(&d,NNOTE,&v[NNOTE]))) goto done;
    first=clock();
    keep_first=held(&d);
    count=d.need_note?SLOTS:1u;
    for (i=0;i<WARM_QUERIES;++i) {
        unsigned slot=i%count;
        if (!query(&d,slot,&check) || check.state!=v[slot].state) goto done;
        if (check.state==VALUE && slot==NPORT) {
            if (check.i!=v[slot].i) goto done;
            consume+=(cf_u64)check.i;
        } else if (check.state==VALUE && check.n) {
            if (check.n!=v[slot].n) goto done;
            /* Constant work for all modes, without masking lookup with a full rescan. */
            consume+=(unsigned char)check.text[(size_t)i%check.n];
        }
    }
    warm=clock();
    for (i=0;i<count;++i) emit(&v[i],i);
    fprintf(stderr,"stage %lu %.6f %.6f %.6f %.6f %.6f %lu %lu %lu %u %lu\n",
            (unsigned long)d.length,ms(start,loaded),ms(loaded,decoded),ms(decoded,ready),
            ms(ready,first),ms(first,warm), (unsigned long)keep_before,
            (unsigned long)keep_first,(unsigned long)(d.snap?d.length:0),d.range_reads,
            (unsigned long)consume);
    rc=ferror(stdout) ? 2 : 0;
done:
    if(in) fclose(in);
    if(d.snap) fclose(d.snap);
    free(d.bytes); free(d.scratch); free(d.token); free(d.replayed);
    for (i=0;i<SLOTS;++i) free(d.field[i].text);
    cf_arena_free(d.ar);
    cf_error_clear(&error);
    return rc;
}
