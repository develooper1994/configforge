#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <expat.h>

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
        row*   p = realloc(o->data, c * sizeof(*p));
        if (!p)
            return 0;
        o->data = p;
        o->cap  = c;
    }
    char* p = malloc(k.n + v.n + 1);
    if (!p)
        return 0;
    memcpy(p, k.p, k.n);
    memcpy(p + k.n, v.p, v.n);
    o->data[o->used++] = (row){{p, k.n}, {p + k.n, v.n}};
    return 1;
}
static int cmp(const void* a, const void* b) {
    const row *x = a, *y = b;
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
static const char* codec;
static void        finish(out* o, int ok) {
    size_t i;
    if (ok && o->mode == 3 && o->used) {
        const row key = {{"target", 6}, {NULL, 0}};
        qsort(o->data, o->used, sizeof(row), cmp);
        const row* r = bsearch(&key, o->data, o->used, sizeof(row), cmp);
        if (r)
            emit(o, r->k, r->v);
    } else if (ok && o->mode == 1) {
        if (!strcmp(codec, "properties"))
            qsort(o->data, o->used, sizeof(row), cmp);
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
                   push(ctx, (str){k, n}, (str){v->u.t.p, v->u.t.n})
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
    out* o = ctx;
    return cf_arena_alloc(o->work, n);
}
static char* reserve_text(void* ctx, size_t n) {
    return reserve(ctx, n);
}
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
    int ok = cf_codec_decode(cf_codec_by_name(codec), &b, &s, &err);
    if (!ok)
        fprintf(stderr, "%s\n", err.message);
    cf_error_clear(&err);
    cf_arena_free(o->work);
    return ok;
}
typedef struct {
    out*       o;
    XML_Parser p;
    int        depth, bad;
    char       key[256], value[4096];
    size_t     n;
} xml;
static void stop(xml* x) {
    x->bad = 1;
    XML_StopParser(x->p, XML_FALSE);
}
static void open_xml(void* v, const char* name, const char** attrs) {
    xml* x = v;
    x->depth++;
    if (x->depth > 2 || *attrs || strlen(name) >= sizeof(x->key)) {
        stop(x);
        return;
    }
    if (x->depth == 2) {
        strcpy(x->key, name);
        x->n = 0;
    }
}
static void text_xml(void* v, const char* s, int n) {
    xml* x = v;
    if (x->depth == 2) {
        if ((size_t)n > sizeof(x->value) - x->n) {
            stop(x);
            return;
        }
        memcpy(x->value + x->n, s, n);
        x->n += n;
    }
}
static void close_xml(void* v, const char* name) {
    xml* x = v;
    (void)name;
    if (x->depth == 2 &&
        !push(x->o, (str){x->key, strlen(x->key)}, (str){x->value, x->n}))
        stop(x);
    x->depth--;
}
static int xml_parse(const char* p, size_t n, out* o) {
    xml x = {.o = o};
    x.p   = XML_ParserCreate(NULL);
    if (!x.p)
        return 0;
    XML_SetUserData(x.p, &x);
    XML_SetElementHandler(x.p, open_xml, close_xml);
    XML_SetCharacterDataHandler(x.p, text_xml);
    int ok = XML_Parse(x.p, p, (int)n, 1) == XML_STATUS_OK && !x.bad;
    XML_ParserFree(x.p);
    return ok;
}
typedef struct _xmlTextReader* xr;
extern xr  xmlReaderForMemory(const char*, int, const char*, const char*, int);
extern int xmlTextReaderRead(xr), xmlTextReaderNodeType(xr), xmlTextReaderDepth(xr);
extern const unsigned char *xmlTextReaderConstValue(xr), *xmlTextReaderConstName(xr);
extern void                 xmlFreeTextReader(xr);
static int                  libxml_parse(const char* p, size_t n, out* o) {
    xr r = xmlReaderForMemory(p, (int)n, NULL, NULL, 2048);
    if (!r)
        return 0;
    xml x = {.o = o};
    int c, ok = 1;
    while ((c = xmlTextReaderRead(r)) == 1) {
        int depth = xmlTextReaderDepth(r), type = xmlTextReaderNodeType(r);
        if (depth > 2) {
            ok = 0;
            break;
        }
        if (type == 1 && depth == 1) {
            const char* k = (const char*)xmlTextReaderConstName(r);
            if (strlen(k) >= sizeof(x.key)) {
                ok = 0;
                break;
            }
            strcpy(x.key, k);
            x.n = 0;
        } else if ((type == 3 || type == 4) && depth == 2) {
            const char* v = (const char*)xmlTextReaderConstValue(r);
            size_t      z = strlen(v);
            if (z > sizeof(x.value) - x.n) {
                ok = 0;
                break;
            }
            memcpy(x.value + x.n, v, z);
            x.n += z;
        } else if (type == 15 && depth == 1 &&
                   !push(o, (str){x.key, strlen(x.key)}, (str){x.value, x.n})) {
            ok = 0;
            break;
        }
    }
    xmlFreeTextReader(r);
    return ok && c == 0;
}
static uint64_t clock_ns(clockid_t id) {
    struct timespec t;
    if (clock_gettime(id, &t) != 0)
        abort();
    return (uint64_t)t.tv_sec * 1000000000u + t.tv_nsec;
}
int main(int argc, char** argv) {
    if (argc != 6 && argc != 7)
        return 2;
    int (*parse)(const char*, size_t, out*) = NULL;
    if (!strcmp(argv[1], "cf"))
        parse = configforge_parse;
    if (!strcmp(argv[1], "expat"))
        parse = xml_parse;
    if (!strcmp(argv[1], "libxml2"))
        parse = libxml_parse;
    codec = argv[5];
    if (!parse)
        return 2;
    int         mode    = -1;
    const char* names[] = {"sax", "dom", "select", "index"};
    for (int i = 0; i < 4; i++)
        if (!strcmp(names[i], argv[2]))
            mode = i;
    int repeats = atoi(argv[4]), dump = argc == 7;
    if (mode < 0 || repeats < 1 || (dump && repeats != 1))
        return 2;
    FILE* f = fopen(argv[3], "rb");
    if (!f || fseek(f, 0, SEEK_END))
        return 2;
    long n = ftell(f);
    if (n < 0 || n > 8000000 || fseek(f, 0, SEEK_SET))
        return 2;
    char* p = malloc((size_t)n + 1);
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
        o = (out){.sum = UINT64_C(14695981039346656037), .mode = mode, .dump = dump};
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
