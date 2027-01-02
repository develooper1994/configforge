// ConfigForge: cf_codec_by_name(<format>), once, and cf_codec_decode into a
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
#include <string>
#include <vector>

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

bool run(const cf_codec* codec, const char* format, const char* p, size_t n, bool work,
         Touch& t) {
    // Made once, as the parsers of simdjson and rapidjson are: a program that reads
    // many documents has one sink and one error for them.
    static cf_doc_sink sink;
    static cf_error    err = CF_ERROR_INIT;
    cf_blob            blob;
    if (!codec)
        return false;
    cf_blob_mem(&blob, p, n, format);
    sink.size         = sizeof sink;
    sink.begin_table  = open_table;
    sink.begin_array  = open_table;
    sink.scalar       = scalar;
    sink.end          = close_it;
    g_ctx.t           = &t;
    g_ctx.depth       = 0;
    sink.ctx          = &g_ctx;
    sink.reserve_text = reserve_text;
#ifdef CF_SINK_TEXT_LENT
    sink.numbers = CF_SINK_TEXT_LENT;
#endif
#ifdef CF_SINK_NO_PLACES
    // This program reads no place, and no other library here is asked for one.
    sink.numbers |= CF_SINK_NO_PLACES;
#endif
    sink.reserve_work = work ? reserve_work : nullptr;
    bool ok           = cf_codec_decode(codec, &blob, &sink, &err) != 0;
    release_work(g_ctx);
    return ok;
}

bool parse_json(const char* p, size_t n, bool s, Touch& t) {
    static const cf_codec* const codec = cf_codec_by_name("json");
    return run(codec, "json", p, n, s, t);
}
bool parse_yaml(const char* p, size_t n, bool s, Touch& t) {
    (void)s; // it cannot read without room to work in
    static const cf_codec* const codec = cf_codec_by_name("yaml");
    return run(codec, "yaml", p, n, true, t);
}
// TOML checks what it defined twice only when it is given room.
bool parse_toml(const char* p, size_t n, bool s, Touch& t) {
    static const cf_codec* const codec = cf_codec_by_name("toml");
    return run(codec, "toml", p, n, s, t);
}
bool parse_cbor(const char* p, size_t n, bool s, Touch& t) {
    static const cf_codec* const codec = cf_codec_by_name("cbor");
    return run(codec, "cbor", p, n, s, t);
}
bool parse_ini(const char* p, size_t n, bool s, Touch& t) {
    static const cf_codec* const codec = cf_codec_by_name("ini");
    return run(codec, "ini", p, n, s, t);
}
// The formats of D-149, read strictly whatever is asked.
#define CFB_ALONE(format)                                                                \
    bool parse_##format(const char* p, size_t n, bool, Touch& t) {                       \
        static const cf_codec* const codec = cf_codec_by_name(#format);                  \
        return run(codec, #format, p, n, true, t);                                       \
    }                                                                                    \
    const Adapter   a_##format = {"configforge", "configforge", #format, CFB_CF_VERSION, \
                                  parse_##format};                                       \
    const Registrar r_##format(&a_##format);
CFB_ALONE(ubjson)
CFB_ALONE(smile)
CFB_ALONE(bencode)
CFB_ALONE(bplist)
CFB_ALONE(ion)
CFB_ALONE(avro)
CFB_ALONE(hcl)
CFB_ALONE(hocon)
CFB_ALONE(kdl)
CFB_ALONE(plist)
#undef CFB_ALONE
#if CFB_WITH_XML
bool parse_xml(const char* p, size_t n, bool s, Touch& t) {
    static const cf_codec* const codec = cf_codec_by_name("xml");
    return run(codec, "xml", p, n, s, t);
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

#ifndef CFB_PARSE_ONLY
// Writing speed (D-167, D-242): the document is read once, outside the timer, into
// a list of events; the timed part replays them into the format's encoder with
// CF_ENCODE_COMPACT. A cf_sink does not grow: a first untimed pass into no
// buffer measures, and the timed pass writes into a buffer of that size.
enum EvKind : unsigned char { EV_TABLE, EV_ARRAY, EV_SCALAR, EV_END };

// As small as it can be, as the trees of the others are: the names and the texts lie
// behind each other in one block, which no longer moves when the clock runs.
struct Ev {
    cf_value v;
    size_t   name; // where in the block, and how long
    unsigned nlen;
    EvKind   kind;
    bool     named;
};

// The decoder hands a string of 256 bytes or more to reserve_text's buffer
// (js_text); the recorder owns one, reused, and copies each value out of it.
struct Rec {
    std::vector<Ev>     events;
    std::string         block;
    std::vector<size_t> texts; // where the text of each text value lies, in their order
    std::vector<char>   scratch;
    std::vector<char>   work; // what a reader of nested lengths keeps them in
};

char* rec_reserve(void* c, size_t n) {
    std::vector<char>& s = static_cast<Rec*>(c)->scratch;
    if (s.size() < n)
        s.resize(n);
    return s.data();
}

void* rec_work(void* c, size_t n) {
    std::vector<char>& w = static_cast<Rec*>(c)->work;
    w.resize(n);
    return w.data();
}

cf_bool rec_open(Rec& r, EvKind k, const char* name, size_t n) {
    Ev e;
    e.kind  = k;
    e.named = name != nullptr;
    e.name  = r.block.size();
    e.nlen  = static_cast<unsigned>(n);
    if (name)
        r.block.append(name, n);
    std::memset(&e.v, 0, sizeof e.v);
    r.events.push_back(e);
    return CF_TRUE;
}

cf_bool rec_table(void* c, const char* name, size_t n) {
    return rec_open(*static_cast<Rec*>(c), EV_TABLE, name, n);
}

cf_bool rec_array(void* c, const char* name, size_t n) {
    return rec_open(*static_cast<Rec*>(c), EV_ARRAY, name, n);
}

cf_bool rec_scalar(void* c, const char* name, size_t n, const cf_value* v, cf_bool,
                   const cf_loc*) {
    Rec& r = *static_cast<Rec*>(c);
    rec_open(r, EV_SCALAR, name, n);
    r.events.back().v = *v;
    if (v->type == CF_TYPE_TEXT) {
        r.texts.push_back(r.block.size());
        r.block.append(v->u.t.p, v->u.t.n);
    }
    return CF_TRUE;
}

cf_bool rec_end(void* c) {
    return rec_open(*static_cast<Rec*>(c), EV_END, nullptr, 0);
}

// Runs the encoder over the events into `out`; false when it refuses one.
bool replay(const cf_codec* codec, const Rec& rec, cf_sink* out) {
    union {
        cf_i64          align;
        cf_encoder_head head;
        char            b[CF_ENCODER_STATE_MAX];
    } state;
    cf_doc_sink enc;
    std::memset(&enc, 0, sizeof enc);
    if (!codec->encoder(out, &state, &enc))
        return false;
    state.head.flags |= CF_ENCODE_COMPACT;
    for (const Ev& e : rec.events) {
        const char* name = e.named ? rec.block.data() + e.name : nullptr;
        bool        ok   = true;
        switch (e.kind) {
        case EV_TABLE:
            ok = enc.begin_table(enc.ctx, name, e.nlen) != 0;
            break;
        case EV_ARRAY:
            ok = enc.begin_array(enc.ctx, name, e.nlen) != 0;
            break;
        case EV_SCALAR:
            ok = enc.scalar(enc.ctx, name, e.nlen, &e.v, CF_FALSE, nullptr) != 0;
            break;
        case EV_END:
            ok = enc.end(enc.ctx) != 0;
            break;
        }
        if (!ok)
            return false;
    }
    return true;
}

// The pass the clock sees, by a name of its own: a tool that counts instructions can be
// told to leave the measuring pass out (valgrind --toggle-collect='*replay_timed*').
#if defined(__GNUC__)
__attribute__((noinline))
#endif
bool replay_timed(const cf_codec* codec, const Rec& rec, cf_sink* out) {
    return replay(codec, rec, out);
}

template <const char* Format>
bool write_doc(const char* p, size_t n, void (*begin)(), void (*end)(),
               WriteResult& out) {
    const cf_codec* codec = cf_codec_by_name(Format);
    if (!codec || !codec->encoder)
        return false;
    Rec         rec;
    cf_blob     blob;
    cf_doc_sink sink;
    cf_error    err = CF_ERROR_INIT;
    cf_blob_mem(&blob, p, n, Format);
    std::memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = rec_table;
    sink.begin_array  = rec_array;
    sink.scalar       = rec_scalar;
    sink.end          = rec_end;
    sink.reserve_text = rec_reserve;
    sink.reserve_work = rec_work;
    sink.ctx          = &rec;
    if (!cf_codec_decode(codec, &blob, &sink, &err))
        return false;
    size_t text = 0;
    for (Ev& e : rec.events)
        if (e.kind == EV_SCALAR && e.v.type == CF_TYPE_TEXT)
            e.v.u.t.p = rec.block.data() + rec.texts[text++];
    cf_sink measure;
    cf_sink_init(&measure, nullptr, 0);
    if (!replay(codec, rec, &measure))
        return false;
    // a sink keeps one byte for the NUL it may write
    std::string buf(measure.len + 1, '\0');
    cf_sink     o;
    cf_sink_init(&o, &buf[0], buf.size());
    begin();
    bool ok = replay_timed(codec, rec, &o);
    end();
    if (!ok || o.len != measure.len)
        return false;
    cfb_count_written(out, buf.data(), measure.len);
    return true;
}
#endif

constexpr char fmt_json[]    = "json";
constexpr char fmt_yaml[]    = "yaml";
constexpr char fmt_toml[]    = "toml";
constexpr char fmt_cbor[]    = "cbor";
constexpr char fmt_msgpack[] = "msgpack";
constexpr char fmt_bson[]    = "bson";
#define CFB_LOOKUP(format) , lookup<fmt_##format>
#else
#define CFB_LOOKUP(format)
#endif

#ifdef CFB_CONFIG_LOOKUP
#define CFB_CF_WRITE(fn) CFB_WRITE_CALLBACK(fn)
#else
#define CFB_CF_WRITE(fn) CFB_WRITE_NO_LOOKUP(fn)
#endif
#define CFB_CF_WRITE_ALONE(fn) CFB_WRITE_NO_LOOKUP(fn)
const Adapter a_json = {"configforge", "configforge", "json", CFB_CF_VERSION,
                        parse_json CFB_LOOKUP(json) CFB_CF_WRITE(write_doc<fmt_json>)};
const Adapter a_yaml = {"configforge", "configforge", "yaml", CFB_CF_VERSION,
                        parse_yaml CFB_LOOKUP(yaml)};
const Adapter a_toml = {"configforge", "configforge", "toml", CFB_CF_VERSION,
                        parse_toml CFB_LOOKUP(toml)};
const Adapter a_cbor = {"configforge", "configforge", "cbor", CFB_CF_VERSION,
                        parse_cbor CFB_LOOKUP(cbor) CFB_CF_WRITE(write_doc<fmt_cbor>)};
bool          parse_msgpack(const char* p, size_t n, bool, Touch& t) {
    static const cf_codec* const codec = cf_codec_by_name("msgpack");
    return run(codec, "msgpack", p, n, true, t);
}
bool parse_bson(const char* p, size_t n, bool, Touch& t) {
    static const cf_codec* const codec = cf_codec_by_name("bson");
    return run(codec, "bson", p, n, true, t);
}
const Adapter a_msgpack = {"configforge", "configforge", "msgpack", CFB_CF_VERSION,
                           parse_msgpack CFB_CF_WRITE_ALONE(write_doc<fmt_msgpack>)};
const Adapter a_bson    = {"configforge", "configforge", "bson", CFB_CF_VERSION,
                           parse_bson CFB_CF_WRITE_ALONE(write_doc<fmt_bson>)};
Registrar     r7(&a_msgpack), r8(&a_bson);
// INI/XML codecs expose text; a normal snapshot infers untyped values, so
// it cannot be compared against the leaf kinds from those document codecs.
const Adapter a_ini = {"configforge", "configforge", "ini", CFB_CF_VERSION, parse_ini};
Registrar     r1(&a_json), r2(&a_yaml), r3(&a_toml), r4(&a_cbor), r5(&a_ini);
#if CFB_WITH_XML
const Adapter a_xml = {"configforge", "configforge", "xml", CFB_CF_VERSION, parse_xml};
Registrar     r6(&a_xml);
#endif

} // namespace
