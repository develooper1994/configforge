from pathlib import Path
p=Path('src/tools/codec/detect.c')
s=p.read_text()
idx=s.index('int codec_check(')
decl='''/* Scratch comparison only. Ordinary arena teardown still wipes data,
 * and neither pointer nor parsed content survives the per-file arena. */
typedef struct {
    const cf_allocator* base;
    void* block[2];
    size_t capacity[2];
    cf_bool busy[2];
} check_reuse;

static void* check_reuse_alloc(void* ctx, size_t n) {
    check_reuse* cache = (check_reuse*)ctx;
    unsigned i;
    void* p;
    for (i = 0; i < 2u; ++i) {
        if (!cache->busy[i] && cache->block[i] != NULL && n == cache->capacity[i]) {
            cache->busy[i] = CF_TRUE;
            return cache->block[i];
        }
    }
    p = cache->base->alloc(cache->base->ctx, n);
    if (p != NULL && n <= 8192u) {
        for (i = 0; i < 2u; ++i) {
            if (cache->block[i] == NULL) {
                cache->block[i] = p;
                cache->capacity[i] = n;
                cache->busy[i] = CF_TRUE;
                break;
            }
        }
    }
    return p;
}

static void check_reuse_release(void* ctx, void* p) {
    check_reuse* cache = (check_reuse*)ctx;
    unsigned i;
    for (i = 0; i < 2u; ++i) {
        if (p == cache->block[i]) {
            cache->busy[i] = CF_FALSE;
            return;
        }
    }
    cache->base->release(cache->base->ctx, p);
}

static void check_reuse_done(check_reuse* cache) {
    unsigned i;
    for (i = 0; i < 2u; ++i) {
        if (cache->block[i] != NULL) {
            cache->base->release(cache->base->ctx, cache->block[i]);
        }
    }
}

'''
tail=s[idx:]
tail=tail.replace('    int         a;\n','''    int         a;
    check_reuse reuse;
    cf_allocator alloc;
    memset(&reuse, 0, sizeof reuse);
    reuse.base = cf_default_allocator();
    alloc.alloc = check_reuse_alloc;
    alloc.release = check_reuse_release;
    alloc.ctx = &reuse;
''',1)
tail=tail.replace('ar = cf_arena_new(NULL, 0);','ar = cf_arena_new(reuse.base != NULL ? &alloc : NULL, 0);',1)
tail=tail.replace('''            fprintf(stderr, "codec: out of memory\\n");
            return 2;''','''            fprintf(stderr, "codec: out of memory\\n");
            check_reuse_done(&reuse);
            return 2;''',1)
tail=tail.replace('    return worst;','    check_reuse_done(&reuse);\n    return worst;',1)
p.write_text(s[:idx]+decl+tail)
