// yyjson: yyjson_read with no flag (it validates structure and UTF-8, and reads
// a copy of the input), then every value touched. Strict and loose are the same:
// the library has no option that checks more.
#include "touch.h"

#include <yyjson.h>

namespace {

void walk(yyjson_val* v, Touch& t) {
    switch (yyjson_get_type(v)) {
    case YYJSON_TYPE_OBJ: {
        ++t.containers;
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val*     key;
        while ((key = yyjson_obj_iter_next(&it))) {
            touch_string(t, yyjson_get_len(key));
            walk(yyjson_obj_iter_get_val(key), t);
        }
        break;
    }
    case YYJSON_TYPE_ARR: {
        ++t.containers;
        yyjson_arr_iter it = yyjson_arr_iter_with(v);
        yyjson_val*     e;
        while ((e = yyjson_arr_iter_next(&it)))
            walk(e, t);
        break;
    }
    case YYJSON_TYPE_STR:
        touch_string(t, yyjson_get_len(v));
        break;
    case YYJSON_TYPE_NUM:
        if (yyjson_is_real(v))
            touch_real(t, yyjson_get_real(v));
        else
            touch_int(t, yyjson_is_uint(v) ? (int64_t)yyjson_get_uint(v)
                                           : yyjson_get_sint(v));
        break;
    case YYJSON_TYPE_BOOL:
        ++t.bools;
        break;
    case YYJSON_TYPE_NULL:
        ++t.nulls;
        break;
    default:
        break;
    }
}

bool parse(const char* p, size_t n, bool, Touch& t) {
    yyjson_doc* doc = yyjson_read(p, n, 0);
    if (!doc)
        return false;
    yyjson_val* root = yyjson_doc_get_root(doc);
    // the root container is not counted
    if (yyjson_is_obj(root)) {
        yyjson_obj_iter it = yyjson_obj_iter_with(root);
        yyjson_val*     key;
        while ((key = yyjson_obj_iter_next(&it))) {
            touch_string(t, yyjson_get_len(key));
            walk(yyjson_obj_iter_get_val(key), t);
        }
    } else {
        walk(root, t);
    }
    yyjson_doc_free(doc);
    return true;
}

yyjson_val* find_leaf(yyjson_val* v, std::string_view path) {
    while (v != nullptr) {
        const auto dot  = path.find('.');
        const auto part = path.substr(0, dot);
        if (part.empty())
            return nullptr;
        if (yyjson_is_obj(v)) {
            v = yyjson_obj_getn(v, part.data(), part.size());
        } else if (yyjson_is_arr(v)) {
            size_t index;
            if (!cfb_lookup_index(part, index))
                return nullptr;
            v = yyjson_arr_get(v, index);
        } else {
            return nullptr;
        }
        if (dot == std::string_view::npos)
            return v;
        path.remove_prefix(dot + 1);
    }
    return nullptr;
}

bool matches(yyjson_val* v, ScalarKind k) {
    switch (k) {
    case SK_STR:
        return yyjson_is_str(v);
    case SK_NULL:
        return yyjson_is_null(v);
    case SK_BOOL:
        return yyjson_is_bool(v);
    case SK_INT:
        return yyjson_is_int(v);
    case SK_REAL:
        return yyjson_is_real(v);
    }
    return false;
}

size_t lookup(const char* p, size_t n, bool, const LookupKey* keys, size_t nkeys,
              Touch& t) {
    yyjson_doc* doc = yyjson_read(p, n, 0);
    if (!doc)
        return SIZE_MAX;
    yyjson_val* root  = yyjson_doc_get_root(doc);
    size_t      found = 0;
    for (size_t i = 0; i < nkeys; ++i) {
        if (auto* v = find_leaf(root, keys[i].path); v && matches(v, keys[i].kind)) {
            walk(v, t);
            ++found;
        }
    }
    yyjson_doc_free(doc);
    return found;
}

#ifndef CFB_PARSE_ONLY
// Print speed (D-167): yyjson_read outside the timer, then yyjson_write with no
// flag (compact) of the document it holds, into the buffer it allocates.
bool write(const char* p, size_t n, void (*begin)(), void (*end)(), WriteResult& out) {
    yyjson_doc* doc = yyjson_read(p, n, 0);
    if (!doc)
        return false;
    size_t len = 0;
    begin();
    char* s = yyjson_write(doc, YYJSON_WRITE_NOFLAG, &len);
    end();
    bool ok = s != nullptr;
    if (ok)
        cfb_count_written(out, s, len);
    std::free(s);
    yyjson_doc_free(doc);
    return ok;
}
#endif

const Adapter a = {"yyjson", "yyjson", "json", CFB_VERSION,
                   parse CFB_LOOKUP_CALLBACK(lookup) CFB_WRITE_CALLBACK(write)};
Registrar     r(&a);

} // namespace
