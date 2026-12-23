#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <yaml.h>
#include <libfyaml.h>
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
static void finish(out* o, int ok) {
    size_t i;
    if (ok && o->mode == 3 && o->used) {
        const row key = {{"target", 6}, {NULL, 0}};
        qsort(o->data, o->used, sizeof(row), cmp);
        const row* r = bsearch(&key, o->data, o->used, sizeof(row), cmp);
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
    int ok = cf_codec_decode(cf_codec_by_name("yaml"), &b, &s, &err);
    if (!ok)
        fprintf(stderr, "%s\n", err.message);
    cf_error_clear(&err);
    cf_arena_free(o->work);
    return ok;
}
typedef struct {
    char   k[256];
    size_t n;
    int    have, depth, roots, docs, done;
} flat;
static int tokens(flat* s, out* o, int type, const char* p, size_t n) {
    if (type == 0) {
        s->done = 1;
        return !s->have && !s->depth && s->roots == 1 && s->docs == 1;
    }
    if (type == 1)
        return ++s->docs == 1;
    if (type == 2)
        return (++s->depth == 1 && ++s->roots == 1);
    if (type == 3)
        return s->depth-- == 1 && !s->have;
    if (type == 4) {
        if (s->depth != 1)
            return 0;
        if (!s->have) {
            if (n >= sizeof(s->k))
                return 0;
            memcpy(s->k, p, n);
            s->n    = n;
            s->have = 1;
            return 1;
        }
        int ok  = push(o, (str){s->k, s->n}, (str){p, n});
        s->have = 0;
        return ok;
    }
    return type == 5;
}
static int ly_parse(const char* p, size_t n, out* o) {
    yaml_parser_t parser;
    if (!yaml_parser_initialize(&parser))
        return 0;
    yaml_parser_set_input_string(&parser, (const unsigned char*)p, n);
    int  ok = 1;
    flat s  = {0};
    if (o->mode == 1) {
        yaml_document_t doc;
        ok = yaml_parser_load(&parser, &doc);
        if (ok) {
            yaml_node_t* root = yaml_document_get_root_node(&doc);
            ok                = root && root->type == YAML_MAPPING_NODE;
            if (ok)
                for (yaml_node_pair_t* i = root->data.mapping.pairs.start;
                     ok && i < root->data.mapping.pairs.top; i++) {
                    yaml_node_t *k = yaml_document_get_node(&doc, i->key),
                                *v = yaml_document_get_node(&doc, i->value);
                    ok = k->type == YAML_SCALAR_NODE && v->type == YAML_SCALAR_NODE &&
                         emit(o,
                              (str){(const char*)k->data.scalar.value,
                                    k->data.scalar.length},
                              (str){(const char*)v->data.scalar.value,
                                    v->data.scalar.length});
                }
            yaml_document_delete(&doc);
            if (ok) {
                ok = yaml_parser_load(&parser, &doc);
                if (ok) {
                    ok = yaml_document_get_root_node(&doc) == NULL;
                    yaml_document_delete(&doc);
                }
            }
        }
    } else
        while (ok && !s.done) {
            yaml_event_t e;
            if (!(ok = yaml_parser_parse(&parser, &e)))
                break;
            switch (e.type) {
            case YAML_STREAM_END_EVENT:
                ok = tokens(&s, o, 0, NULL, 0);
                break;
            case YAML_DOCUMENT_START_EVENT:
                ok = tokens(&s, o, 1, NULL, 0);
                break;
            case YAML_MAPPING_START_EVENT:
                ok = tokens(&s, o, 2, NULL, 0);
                break;
            case YAML_MAPPING_END_EVENT:
                ok = tokens(&s, o, 3, NULL, 0);
                break;
            case YAML_SCALAR_EVENT:
                ok = tokens(&s, o, 4, (const char*)e.data.scalar.value,
                            e.data.scalar.length);
                break;
            case YAML_STREAM_START_EVENT:
            case YAML_DOCUMENT_END_EVENT:
                break;
            default:
                ok = 0;
                break;
            }
            yaml_event_delete(&e);
        }
    yaml_parser_delete(&parser);
    return ok;
}
static int fy_parse(const char* p, size_t n, out* o) {
    struct fy_parse_cfg cfg    = {.flags = FYPCF_QUIET | FYPCF_ALLOW_DUPLICATE_KEYS};
    flat                s      = {0};
    int                 ok     = 1;
    struct fy_parser*   parser = fy_parser_create(&cfg);
    if (!parser)
        return 0;
    ok = fy_parser_set_string(parser, p, n) == 0;
    if (o->mode == 1 && ok) {
        struct fy_document* doc  = fy_parse_load_document(parser);
        struct fy_node*     root = doc ? fy_document_root(doc) : NULL;
        ok                       = root && fy_node_is_mapping(root);
        if (ok) {
            void*                iter = NULL;
            struct fy_node_pair* pair;
            while (ok && (pair = fy_node_mapping_iterate(root, &iter)) != NULL) {
                str k = {0}, v = {0};
                k.p = fy_node_get_scalar(fy_node_pair_key(pair), &k.n);
                v.p = fy_node_get_scalar(fy_node_pair_value(pair), &v.n);
                ok  = k.p && v.p && emit(o, k, v);
            }
        }
        if (doc)
            fy_parse_document_destroy(parser, doc);
        if (ok) {
            doc = fy_parse_load_document(parser);
            ok  = !doc && !fy_parser_get_stream_error(parser);
            if (doc)
                fy_parse_document_destroy(parser, doc);
        }
    } else
        while (ok && !s.done) {
            struct fy_event* e = fy_parser_parse(parser);
            if (!e) {
                ok = 0;
                break;
            }
            switch (e->type) {
            case FYET_STREAM_END:
                ok = tokens(&s, o, 0, NULL, 0);
                break;
            case FYET_DOCUMENT_START:
                ok = tokens(&s, o, 1, NULL, 0);
                break;
            case FYET_MAPPING_START:
                ok = tokens(&s, o, 2, NULL, 0);
                break;
            case FYET_MAPPING_END:
                ok = tokens(&s, o, 3, NULL, 0);
                break;
            case FYET_SCALAR: {
                size_t      z;
                const char* q = fy_token_get_text(e->scalar.value, &z);
                ok            = q && tokens(&s, o, 4, q, z);
                break;
            }
            case FYET_STREAM_START:
            case FYET_DOCUMENT_END:
                break;
            default:
                ok = 0;
                break;
            }
            fy_parser_event_free(parser, e);
        }
    fy_parser_destroy(parser);
    return ok;
}
static uint64_t clock_ns(clockid_t id) {
    struct timespec t;
    if (clock_gettime(id, &t) != 0)
        abort();
    return (uint64_t)t.tv_sec * 1000000000u + t.tv_nsec;
}
int main(int argc, char** argv) {
    if (argc != 5 && argc != 6)
        return 2;
    int (*parse)(const char*, size_t, out*) = NULL;
    if (!strcmp(argv[1], "cf"))
        parse = configforge_parse;
    if (!strcmp(argv[1], "ly"))
        parse = ly_parse;
    if (!strcmp(argv[1], "fy"))
        parse = fy_parse;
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
