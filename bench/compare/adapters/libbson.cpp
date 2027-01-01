// libbson: bson_init_static over the document and its iterators, which give a string
// in place. Strict calls bson_validate with BSON_VALIDATE_UTF8 first, which is where
// it looks at the text; the default does not. It has no check for a key given twice.
#include "events.h"

#include <bson/bson.h>

namespace {

bool walk(bson_iter_t* it, bool map, Touch& t) {
    while (bson_iter_next(it)) {
        if (map)
            touch_string(t, bson_iter_key_len(it));
        switch (bson_iter_type(it)) {
        case BSON_TYPE_UTF8: {
            uint32_t n = 0;
            (void)bson_iter_utf8(it, &n);
            touch_string(t, n);
            break;
        }
        case BSON_TYPE_INT32:
            touch_int(t, bson_iter_int32(it));
            break;
        case BSON_TYPE_INT64:
            touch_int(t, bson_iter_int64(it));
            break;
        case BSON_TYPE_DOUBLE:
            touch_real(t, bson_iter_double(it));
            break;
        case BSON_TYPE_BOOL:
            ++t.bools;
            break;
        case BSON_TYPE_NULL:
            ++t.nulls;
            break;
        case BSON_TYPE_DOCUMENT:
        case BSON_TYPE_ARRAY: {
            bson_iter_t in;
            ++t.containers;
            if (!bson_iter_recurse(it, &in) ||
                !walk(&in, bson_iter_type(it) == BSON_TYPE_DOCUMENT, t))
                return false;
            break;
        }
        default:
            return false;
        }
    }
    return it->err_off == 0;
}

bool parse(const char* p, size_t n, bool strict, Touch& t) {
    bson_t      b;
    bson_iter_t it;
    if (!bson_init_static(&b, reinterpret_cast<const uint8_t*>(p), n))
        return false;
    if (strict && !bson_validate(&b, BSON_VALIDATE_UTF8, nullptr))
        return false;
    return bson_iter_init(&it, &b) && walk(&it, true, t);
}

#ifndef CFB_PARSE_ONLY
bool list(bson_iter_t* it, std::vector<Item>& to) {
    while (bson_iter_next(it)) {
        const char*  key = bson_iter_key(it);
        const size_t n   = bson_iter_key_len(it);
        switch (bson_iter_type(it)) {
        case BSON_TYPE_UTF8: {
            Item& e = cfb_item(to, IT_TEXT, key, n);
            e.v.p   = bson_iter_utf8(it, &e.n);
            break;
        }
        case BSON_TYPE_INT32:
        case BSON_TYPE_INT64:
            cfb_item(to, IT_INT, key, n).v.i = bson_iter_as_int64(it);
            break;
        case BSON_TYPE_DOUBLE:
            cfb_item(to, IT_REAL, key, n).v.d = bson_iter_double(it);
            break;
        case BSON_TYPE_BOOL:
            cfb_item(to, IT_BOOL, key, n).v.i = bson_iter_bool(it);
            break;
        case BSON_TYPE_NULL:
            cfb_item(to, IT_NULL, key, n);
            break;
        case BSON_TYPE_DOCUMENT:
        case BSON_TYPE_ARRAY: {
            const bool  map = bson_iter_type(it) == BSON_TYPE_DOCUMENT;
            bson_iter_t in;
            cfb_item(to, map ? IT_MAP : IT_LIST, key, n);
            if (!bson_iter_recurse(it, &in) || !list(&in, to))
                return false;
            cfb_item(to, IT_END, nullptr, 0).n = map;
            break;
        }
        default:
            return false;
        }
    }
    return it->err_off == 0;
}

// bson_append_* over a list, into a document that it grows. The key of a list's member
// is its index, which libbson is given ready, and ConfigForge's encoder makes.
bool write(const char* p, size_t n, void (*begin)(), void (*end)(), WriteResult& out) {
    bson_t            b;
    bson_iter_t       it;
    std::vector<Item> items;
    static bson_t     open[1026];
    int               depth = 0;
    bool              ok    = true;
    if (!bson_init_static(&b, reinterpret_cast<const uint8_t*>(p), n) ||
        !bson_iter_init(&it, &b) || !list(&it, items))
        return false;
    begin();
    bson_init(&open[0]);
    for (const Item& e : items) {
        bson_t*   to = &open[depth];
        const int k  = static_cast<int>(e.nlen);
        switch (e.kind) {
        case IT_MAP:
            ok = bson_append_document_begin(to, e.name, k, &open[++depth]);
            break;
        case IT_LIST:
            ok = bson_append_array_unsafe_begin(to, e.name, k, &open[++depth]);
            break;
        case IT_END:
            --depth;
            ok = e.n ? bson_append_document_end(&open[depth], to)
                     : bson_append_array_end(&open[depth], to);
            break;
        case IT_TEXT:
            ok = bson_append_utf8(to, e.name, k, e.v.p, static_cast<int>(e.n));
            break;
        case IT_INT:
            ok = e.v.i == static_cast<int32_t>(e.v.i)
                     ? bson_append_int32(to, e.name, k, static_cast<int32_t>(e.v.i))
                     : bson_append_int64(to, e.name, k, e.v.i);
            break;
        case IT_REAL:
            ok = bson_append_double(to, e.name, k, e.v.d);
            break;
        case IT_BOOL:
            ok = bson_append_bool(to, e.name, k, e.v.i != 0);
            break;
        case IT_NULL:
            ok = bson_append_null(to, e.name, k);
            break;
        }
        if (!ok || depth > 1024)
            break;
    }
    end();
    if (ok)
        cfb_count_written(out, reinterpret_cast<const char*>(bson_get_data(&open[0])),
                          open[0].len);
    bson_destroy(&open[0]);
    return ok;
}
#endif

const Adapter a = {"libbson", "libbson", "bson", CFB_VERSION,
                   parse CFB_WRITE_NO_LOOKUP(write)};
Registrar     r(&a);

} // namespace
