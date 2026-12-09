// ConfigForge: cf_codec_by_name(<format>) and cf_codec_decode into a
// cf_doc_sink whose callbacks touch the value, supplying reserve_text from
// one buffer kept between documents and, in strict mode, reserve_work from
// blocks freed between documents.
#include "touch.h"

#include <configforge/cf_serialize.h>
#ifdef CFB_CONFIG_LOOKUP
#include <configforge/configforge.h>
#endif

#include <cstdlib>
#include <cstring>

namespace {

struct Ctx {
    Touch* t    = nullptr;
    char*  room = nullptr;
    size_t cap  = 0;
    void*  work = nullptr; // reserve_work's blocks, freed together
    int    depth =
        0; // containers open: the root, and YAML's empty second one, are not counted
};

union Align {
    double d;
    long   l;
    void*  p;
};

void name_of(Ctx* c, size_t n) {
    if (n > 0)
        touch_string(*c->t, n);
}

cf_bool open_table(void* c, const char*, size_t n) {
    Ctx* x = static_cast<Ctx*>(c);
    if (x->depth > 0) {
        ++x->t->containers;
        name_of(x, n);
    }
    ++x->depth;
    return CF_TRUE;
}

cf_bool scalar(void* c, const char*, size_t n, const cf_value* v, cf_bool,
               const cf_loc*) {
    Ctx*   x = static_cast<Ctx*>(c);
    Touch& t = *x->t;
    name_of(x, n);
    switch (v->type) {
    case CF_TYPE_TEXT:
        touch_string(t, v->u.t.n);
        break;
    case CF_TYPE_INT:
        touch_int(t, (int64_t)v->u.i);
        break;
    case CF_TYPE_REAL:
        touch_real(t, v->u.r);
        break;
    case CF_TYPE_BOOL:
        ++t.bools;
        break;
    default:
        ++t.nulls;
        break;
    }
    return CF_TRUE;
}

cf_bool close_it(void* c) {
    --static_cast<Ctx*>(c)->depth;
    return CF_TRUE;
}

char* reserve_text(void* c, size_t n) {
    Ctx* x = static_cast<Ctx*>(c);
    if (n > x->cap) {
        std::free(x->room);
        x->room = static_cast<char*>(std::malloc(n));
        x->cap  = x->room ? n : 0;
    }
    return x->room;
}

void* reserve_work(void* c, size_t n) {
    Ctx*  x = static_cast<Ctx*>(c);
    char* b = static_cast<char*>(std::malloc(sizeof(Align) * 2 + n));
    if (!b)
        return nullptr;
    *reinterpret_cast<void**>(b) = x->work;
    x->work                      = b;
    return b + sizeof(Align) * 2;
}

void release_work(Ctx& x) {
    while (x.work) {
        void* next = *static_cast<void**>(x.work);
        std::free(x.work);
        x.work = next;
    }
}

Ctx g_ctx;

bool run(const char* format, const char* p, size_t n, bool strict, Touch& t) {
    const cf_codec* codec = cf_codec_by_name(format);
    cf_blob         blob;
    cf_doc_sink     sink;
    cf_error        err = CF_ERROR_INIT;
    if (!codec)
        return false;
    cf_blob_mem(&blob, p, n, format);
    std::memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = open_table;
    sink.begin_array  = open_table;
    sink.scalar       = scalar;
    sink.end          = close_it;
    g_ctx.t           = &t;
    g_ctx.depth       = 0;
    sink.ctx          = &g_ctx;
    sink.reserve_text = reserve_text;
    // TOML checks what it defined twice only when it is given room; YAML cannot
    // read without it
    if (strict || std::strcmp(format, "yaml") == 0)
        sink.reserve_work = reserve_work;
    bool ok = cf_codec_decode(codec, &blob, &sink, &err) != 0;
    release_work(g_ctx);
    return ok;
}

bool parse_json(const char* p, size_t n, bool s, Touch& t) {
    return run("json", p, n, s, t);
}
bool parse_yaml(const char* p, size_t n, bool s, Touch& t) {
    return run("yaml", p, n, s, t);
}
bool parse_toml(const char* p, size_t n, bool s, Touch& t) {
    return run("toml", p, n, s, t);
}
bool parse_cbor(const char* p, size_t n, bool s, Touch& t) {
    return run("cbor", p, n, s, t);
}
bool parse_ini(const char* p, size_t n, bool s, Touch& t) {
    return run("ini", p, n, s, t);
}
#if CFB_WITH_XML
bool parse_xml(const char* p, size_t n, bool s, Touch& t) {
    return run("xml", p, n, s, t);
}
#endif

#ifdef CFB_CONFIG_LOOKUP
// This measures the ordinary snapshot used by clients, not the raw event
// reader above. A build includes all the work needed to serve lookups.
bool lookup_scalar(const cf_config* c, const LookupKey& key, Touch& t) {
    const char* path = key.path.c_str();
    switch (key.kind) {
    case SK_STR: {
        const char* value;
        size_t      len;
        if (cf_try_text(c, path, &value, &len) != CF_OK)
            return false;
        touch_string(t, len);
        return true;
    }
    case SK_INT: {
        cf_i64 value;
        if (cf_try_int(c, path, &value) != CF_OK)
            return false;
        touch_int(t, (int64_t)value);
        return true;
    }
    case SK_REAL: {
        double value;
        if (cf_try_real(c, path, &value) != CF_OK)
            return false;
        touch_real(t, value);
        return true;
    }
    case SK_BOOL: {
        cf_bool value;
        if (cf_try_bool(c, path, &value) != CF_OK)
            return false;
        ++t.bools;
        return true;
    }
    case SK_NULL:
        if (cf_type_of(c, path) != CF_TYPE_NULL || !cf_has(c, path))
            return false;
        ++t.nulls;
        return true;
    }
    return false;
}

template <const char* Format>
size_t lookup(const char* p, size_t n, bool, const LookupKey* keys, size_t nkeys,
              Touch& t) {
    cf_builder* b = cf_build(nullptr);
    if (!b || !cf_builder_document(b, "bench", CF_RANK_USER_FILE, p, n, Format, 0)) {
        cf_builder_abort(b);
        return SIZE_MAX;
    }
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = cf_builder_create(b, &err);
    if (!c)
        return SIZE_MAX;
    size_t found = 0;
    for (size_t i = 0; i < nkeys; ++i)
        if (lookup_scalar(c, keys[i], t))
            ++found;
    cf_config_free(c);
    return found;
}

constexpr char fmt_json[] = "json";
constexpr char fmt_yaml[] = "yaml";
constexpr char fmt_toml[] = "toml";
constexpr char fmt_cbor[] = "cbor";
#define CFB_LOOKUP(format) , lookup<fmt_##format>
#else
#define CFB_LOOKUP(format)
#endif

const Adapter a_json = {"configforge", "configforge", "json", CFB_CF_VERSION,
                        parse_json CFB_LOOKUP(json)};
const Adapter a_yaml = {"configforge", "configforge", "yaml", CFB_CF_VERSION,
                        parse_yaml CFB_LOOKUP(yaml)};
const Adapter a_toml = {"configforge", "configforge", "toml", CFB_CF_VERSION,
                        parse_toml CFB_LOOKUP(toml)};
const Adapter a_cbor = {"configforge", "configforge", "cbor", CFB_CF_VERSION,
                        parse_cbor CFB_LOOKUP(cbor)};
// INI/XML codecs expose text; a normal snapshot infers untyped values, so
// it cannot be compared against the leaf kinds from those document codecs.
const Adapter a_ini = {"configforge", "configforge", "ini", CFB_CF_VERSION, parse_ini};
Registrar     r1(&a_json), r2(&a_yaml), r3(&a_toml), r4(&a_cbor), r5(&a_ini);
#if CFB_WITH_XML
const Adapter a_xml = {"configforge", "configforge", "xml", CFB_CF_VERSION, parse_xml};
Registrar     r6(&a_xml);
#endif

} // namespace
