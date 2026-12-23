#define main yaml_read_pilot_main
#include "rival.c"
#undef main
typedef struct {
    char*  p;
    size_t used, cap;
} buffer;
typedef struct {
    char key[24], val[128];
} item;
static int written(buffer* b, const char* p, size_t n) {
    if (n > b->cap - b->used)
        return 0;
    memcpy(b->p + b->used, p, n);
    b->used += n;
    return 1;
}
static int cf_write_yaml(buffer* b, const item* a, size_t n) {
    const cf_codec* c     = cf_codec_by_name("yaml");
    void*           state = malloc(c->encoder_state_size);
    cf_sink         out;
    cf_doc_sink     s;
    cf_sink_init(&out, b->p, b->cap);
    if (!state)
        return 0;
    int ok = c->encoder(&out, state, &s) && s.begin_table(s.ctx, NULL, 0);
    for (size_t i = 0; i < n && ok; i++) {
        cf_value v;
        cf_value_text(&v, a[i].val, strlen(a[i].val));
        ok = s.scalar(s.ctx, a[i].key, strlen(a[i].key), &v, CF_TRUE, NULL);
    }
    if (ok)
        ok = s.end(s.ctx) && !cf_sink_overflowed(&out);
    free(state);
    b->used = out.len;
    return ok;
}
static int ly_output(void* data, unsigned char* p, size_t n) {
    return written(data, (const char*)p, n);
}
static int ly_scalar(yaml_emitter_t* e, const char* z, yaml_scalar_style_t style) {
    yaml_event_t v;
    return yaml_scalar_event_initialize(&v, NULL, NULL, (const unsigned char*)z,
                                        (int)strlen(z), 1, 1, style) &&
           yaml_emitter_emit(e, &v);
}
static int ly_write_yaml(buffer* b, const item* a, size_t n) {
    yaml_emitter_t e;
    yaml_event_t   v;
    if (!yaml_emitter_initialize(&e))
        return 0;
    yaml_emitter_set_output(&e, ly_output, b);
    yaml_emitter_set_unicode(&e, 1);
    yaml_emitter_set_width(&e, -1);
    int ok = yaml_stream_start_event_initialize(&v, YAML_UTF8_ENCODING) &&
             yaml_emitter_emit(&e, &v) &&
             yaml_document_start_event_initialize(&v, NULL, NULL, NULL, 1) &&
             yaml_emitter_emit(&e, &v) &&
             yaml_mapping_start_event_initialize(&v, NULL, NULL, 1,
                                                 YAML_BLOCK_MAPPING_STYLE) &&
             yaml_emitter_emit(&e, &v);
    for (size_t i = 0; i < n && ok; i++)
        ok = ly_scalar(&e, a[i].key, YAML_PLAIN_SCALAR_STYLE) &&
             ly_scalar(&e, a[i].val, YAML_DOUBLE_QUOTED_SCALAR_STYLE);
    if (ok)
        ok = yaml_mapping_end_event_initialize(&v) && yaml_emitter_emit(&e, &v) &&
             yaml_document_end_event_initialize(&v, 1) && yaml_emitter_emit(&e, &v) &&
             yaml_stream_end_event_initialize(&v) && yaml_emitter_emit(&e, &v) &&
             yaml_emitter_flush(&e);
    yaml_emitter_delete(&e);
    return ok;
}
static int fy_output(struct fy_emitter* e, enum fy_emitter_write_type type,
                     const char* p, int n, void* data) {
    (void)e;
    (void)type;
    return n >= 0 && written(data, p, (size_t)n) ? n : -1;
}
static int fy_write_yaml(buffer* b, const item* a, size_t n) {
    struct fy_emitter_cfg cfg = {.flags    = FYECF_MODE_BLOCK | FYECF_WIDTH_INF,
                                 .output   = fy_output,
                                 .userdata = b};
    struct fy_emitter*    e   = fy_emitter_create(&cfg);
    if (!e)
        return 0;
    int ok =
        !fy_emit_eventf(e, FYET_STREAM_START) &&
        !fy_emit_eventf(e, FYET_DOCUMENT_START, 1, (void*)NULL, (void*)NULL) &&
        !fy_emit_eventf(e, FYET_MAPPING_START, FYNS_BLOCK, (void*)NULL, (void*)NULL);
    for (size_t i = 0; i < n && ok; i++)
        ok = !fy_emit_eventf(e, FYET_SCALAR, FYSS_PLAIN, a[i].key, strlen(a[i].key),
                             (void*)NULL, (void*)NULL) &&
             !fy_emit_eventf(e, FYET_SCALAR, FYSS_DOUBLE_QUOTED, a[i].val,
                             strlen(a[i].val), (void*)NULL, (void*)NULL);
    if (ok)
        ok = !fy_emit_eventf(e, FYET_MAPPING_END) &&
             !fy_emit_eventf(e, FYET_DOCUMENT_END, 1) &&
             !fy_emit_eventf(e, FYET_STREAM_END);
    fy_emitter_destroy(e);
    return ok;
}
static uint32_t rng_word(uint32_t* x) {
    *x = *x * UINT32_C(1664525) + UINT32_C(1013904223);
    return *x;
}
int main(int argc, char** argv) {
    if (argc < 6 || argc > 7)
        return 2;
    int (*writer)(buffer*, const item*, size_t) = NULL;
    if (!strcmp(argv[1], "cf"))
        writer = cf_write_yaml;
    else if (!strcmp(argv[1], "ly"))
        writer = ly_write_yaml;
    else if (!strcmp(argv[1], "fy"))
        writer = fy_write_yaml;
    size_t   n     = strtoul(argv[2], NULL, 10);
    uint32_t seed  = (uint32_t)strtoul(argv[3], NULL, 10);
    int      style = atoi(argv[4]), repeats = atoi(argv[5]);
    if (!writer || !n || n > 20000 || repeats < 1)
        return 2;
    item*  a = calloc(n, sizeof(*a));
    buffer b = {.p = malloc(n * 170 + 128), .cap = n * 170 + 128};
    if (!a || !b.p)
        return 2;
    for (size_t i = 0; i < n; i++) {
        snprintf(a[i].key, sizeof(a[i].key), "k%05zu", i);
        size_t z = rng_word(&seed) % 61 + 24;
        for (size_t j = 0; j < z; j++)
            a[i].val[j] = (char)('a' + rng_word(&seed) % 26);
        if (style) {
            a[i].val[7]  = '\t';
            a[i].val[8]  = '\xC3';
            a[i].val[9]  = '\xBC';
            a[i].val[10] = '"';
            a[i].val[11] = '\\';
        }
    }
    for (size_t i = n - 1; i > 0; i--) {
        size_t j = rng_word(&seed) % (i + 1);
        item   v = a[i];
        a[i]     = a[j];
        a[j]     = v;
    }
    if (repeats > 1 && !writer(&b, a, n))
        return 1;
    uint64_t cpu = clock_ns(CLOCK_PROCESS_CPUTIME_ID), wall = clock_ns(CLOCK_MONOTONIC);
    for (int i = 0; i < repeats; i++) {
        b.used = 0;
        if (!writer(&b, a, n))
            return 1;
    }
    wall       = clock_ns(CLOCK_MONOTONIC) - wall;
    cpu        = clock_ns(CLOCK_PROCESS_CPUTIME_ID) - cpu;
    long  peak = -1;
    FILE* s    = fopen("/proc/self/status", "r");
    char  line[128];
    if (s) {
        while (fgets(line, sizeof(line), s))
            if (sscanf(line, "VmHWM: %ld kB", &peak) == 1)
                break;
        fclose(s);
    }
    fprintf(stderr, "%llu %llu %ld %zu\n", (unsigned long long)cpu,
            (unsigned long long)wall, peak, b.used);
    if (argc == 7 && !strcmp(argv[6], "yaml")) {
        if (fwrite(b.p, 1, b.used, stdout) != b.used)
            return 2;
    } else if (argc == 7 && !strcmp(argv[6], "expected")) {
        out o = {.dump = 1};
        for (size_t i = 0; i < n; i++)
            emit(&o, (str){a[i].key, strlen(a[i].key)},
                 (str){a[i].val, strlen(a[i].val)});
    } else {
        out o = {0};
        bytes(&o, (str){b.p, b.used});
        printf("%016llx\n", (unsigned long long)o.sum);
    }
    free(b.p);
    free(a);
    return 0;
}
