#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <rapidjson/reader.h>
#include <rapidjson/document.h>
#include <configforge/cf_serialize.h>
typedef struct {
    const char* p;
    size_t      n;
} str;
typedef struct {
    str k, v;
} row;
typedef struct {
    uint64_t  sum;
    size_t    count, used, cap;
    row*      data;
    cf_arena* work;
    int       mode, dump;
} out;
static void bytes(out* o, str t) {
    size_t i;
    if (o->dump) {
        printf("%zu:", t.n);
        fwrite(t.p, 1, t.n, stdout);
        putchar('\n');
    }
    o->sum = (o->sum ^ t.n) * UINT64_C(1099511628211);
    for (i = 0; i < t.n; i++)
        o->sum = (o->sum ^ (unsigned char)t.p[i]) * UINT64_C(1099511628211);
}
static int emit(out* o, str k, str v) {
    bytes(o, k);
    bytes(o, v);
    o->count++;
    return 1;
}
static int select_row(out* o, str k, str v) {
    return k.n != 6 || memcmp(k.p, "target", 6) || emit(o, k, v);
}
static int append(out* o, str k, str v) {
    if (o->used == o->cap) {
        size_t c = o->cap ? 2 * o->cap : 64;
        row*   p = (row*)realloc(o->data, c * sizeof(*p));
        if (!p)
            return 0;
        o->data = p;
        o->cap  = c;
    }
    char* p = (char*)malloc(k.n + v.n + 1);
    if (!p)
        return 0;
    memcpy(p, k.p, k.n);
    memcpy(p + k.n, v.p, v.n);
    o->data[o->used++] = row{{p, k.n}, {p + k.n, v.n}};
    return 1;
}
static int cmp(const void* a, const void* b) {
    const row *x = (const row*)a, *y = (const row*)b;
    size_t     n = x->k.n < y->k.n ? x->k.n : y->k.n;
    int        d = memcmp(x->k.p, y->k.p, n);
    return d ? d : (x->k.n > y->k.n) - (x->k.n < y->k.n);
}
static int push(out* o, str k, str v) {
    switch (o->mode) {
    case 0:
        return emit(o, k, v);
    case 2:
        return select_row(o, k, v);
    default:
        return append(o, k, v);
    }
}
static void finish(out* o, int ok) {
    size_t i;
    if (ok && o->mode == 3 && o->used) {
        const row key = {{"target", 6}, {NULL, 0}};
        qsort(o->data, o->used, sizeof(row), cmp);
        const row* r = (const row*)bsearch(&key, o->data, o->used, sizeof(row), cmp);
        if (r)
            emit(o, r->k, r->v);
    } else if (ok && o->mode == 1) {
        for (i = 0; i < o->used; i++)
            emit(o, o->data[i].k, o->data[i].v);
    }
    for (i = 0; i < o->used; i++)
        free((void*)o->data[i].k.p);
    free(o->data);
}
static cf_bool table(void* ctx, const char* p, size_t n) {
    (void)ctx;
    (void)n;
    return p == NULL ? CF_TRUE : CF_FALSE;
}
static cf_bool scalar(void* ctx, const char* k, size_t n, const cf_value* v,
                      cf_bool textual, const cf_loc* at) {
    (void)textual;
    (void)at;
    return k && v->type == CF_TYPE_TEXT &&
                   push((out*)ctx, (str){k, n}, (str){v->u.t.p, v->u.t.n})
               ? CF_TRUE
               : CF_FALSE;
}
static cf_bool end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}
static cf_bool array(void* ctx, const char* p, size_t n) {
    (void)ctx;
    (void)p;
    (void)n;
    return CF_FALSE;
}
static void* reserve(void* ctx, size_t n) {
    out* o = (out*)ctx;
    return cf_arena_alloc(o->work, n);
}
static char* reserve_text(void* ctx, size_t n) {
    return (char*)reserve(ctx, n);
}
static const char* format;
static int configforge_parse(const char* p, size_t n, out* o) {
    cf_doc_sink s   = {0};
    cf_error    err = CF_ERROR_INIT;
    cf_blob     b;
    o->work = cf_arena_new(NULL, 4096);
    if (!o->work)
        return 0;
    s.size         = sizeof(s);
    s.ctx          = o;
    s.reserve_work = reserve;
    s.reserve_text = reserve_text;
    s.begin_table  = table;
    s.begin_array  = array;
    s.scalar       = scalar;
    s.end          = end;
    cf_blob_mem(&b, p, n, "test.yaml");
    int ok = cf_codec_decode(cf_codec_by_name(format), &b, &s, &err);
    if (!ok)
        fprintf(stderr, "%s\n", err.message);
    cf_error_clear(&err);
    cf_arena_free(o->work);
    return ok;
}
struct Handler : rapidjson::BaseReaderHandler<rapidjson::UTF8<>, Handler> {
    out *o;
    char key[256];
    size_t len;
    int objects=0;
    Handler(out *p):o(p){}
    bool StartObject(){return ++objects==1;}
    bool EndObject(rapidjson::SizeType){return objects==1;}
    bool StartArray(){return false;}
    bool Key(const char *p,rapidjson::SizeType n,bool){if(n>=sizeof key)return false;memcpy(key,p,n);len=n;return true;}
    bool String(const char *p,rapidjson::SizeType n,bool){return push(o,{key,len},{p,n});}
    bool Default(){return false;}
};
template<unsigned F> static int rp_run(const char*p,size_t n,out*o){
    if(o->mode==1) {
       rapidjson::Document d;
       d.Parse<F>(p,n);
       if(d.HasParseError()||!d.IsObject())return 0;
       for(auto i=d.MemberBegin();i!=d.MemberEnd();++i) {
           if(!i->value.IsString())return 0;
           emit(o,{i->name.GetString(),i->name.GetStringLength()},{i->value.GetString(),i->value.GetStringLength()});
       }
       return 1;
    }
    rapidjson::MemoryStream in(p,n);
    rapidjson::Reader r;
    Handler h(o);
    return !!r.Parse<F>(in,h);
}
static int rp_parse(const char*p,size_t n,out*o){
    if(!strcmp(format,"json5")) return rp_run<rapidjson::kParseValidateEncodingFlag|rapidjson::kParseCommentsFlag|rapidjson::kParseTrailingCommasFlag>(p,n,o);
    return rp_run<rapidjson::kParseValidateEncodingFlag>(p,n,o);
}
static uint64_t clock_ns(clockid_t id) {
    struct timespec t;
    if (clock_gettime(id, &t) != 0)
        abort();
    return (uint64_t)t.tv_sec * 1000000000u + t.tv_nsec;
}
int main(int argc, char** argv) {
    format=getenv("FORMAT"); if(!format)format="json";
    if (argc != 5 && argc != 6)
        return 2;
    int (*parse)(const char*, size_t, out*) = NULL;
    if (!strcmp(argv[1], "cf"))
        parse = configforge_parse;
    if (!strcmp(argv[1], "rapid"))
        parse = rp_parse;
    
    if (!parse)
        return 2;
    int         mode    = -1;
    const char* names[] = {"sax", "dom", "select", "index"};
    for (int i = 0; i < 4; i++)
        if (!strcmp(names[i], argv[2]))
            mode = i;
    int repeats = atoi(argv[4]), dump = argc == 6;
    if (mode < 0 || repeats < 1 || (dump && repeats != 1))
        return 2;
    FILE* f = fopen(argv[3], "rb");
    if (!f || fseek(f, 0, SEEK_END))
        return 2;
    long n = ftell(f);
    if (n < 0 || n > 8000000 || fseek(f, 0, SEEK_SET))
        return 2;
    char* p = (char*)malloc((size_t)n + 1);
    if (!p || fread(p, 1, n, f) != (size_t)n)
        return 2;
    fclose(f);
    p[n] = 0;
    if (repeats > 1) {
        out warm = {.mode = mode};
        int ok   = parse(p, n, &warm);
        finish(&warm, ok);
        if (!ok) {
            free(p);
            return 1;
        }
    }
    uint64_t cpu = clock_ns(CLOCK_PROCESS_CPUTIME_ID), wall = clock_ns(CLOCK_MONOTONIC);
    out      o = {0};
    for (int i = 0; i < repeats; i++) {
        o = out{.sum = UINT64_C(14695981039346656037), .mode = mode, .dump = dump};
        int ok = parse(p, n, &o);
        finish(&o, ok);
        if (!ok) {
            free(p);
            return 1;
        }
    }
    wall         = clock_ns(CLOCK_MONOTONIC) - wall;
    cpu          = clock_ns(CLOCK_PROCESS_CPUTIME_ID) - cpu;
    long  peak   = -1;
    FILE* status = fopen("/proc/self/status", "r");
    char  line[128];
    if (status) {
        while (fgets(line, sizeof(line), status))
            if (sscanf(line, "VmHWM: %ld kB", &peak) == 1)
                break;
        fclose(status);
    }
    fprintf(stderr, "%llu %llu %ld\n", (unsigned long long)cpu,
            (unsigned long long)wall, peak);
    if (!dump)
        printf("%zu %016llx\n", o.count, (unsigned long long)o.sum);
    free(p);
    return 0;
}
