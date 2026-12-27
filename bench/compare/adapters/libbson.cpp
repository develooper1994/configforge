// libbson: bson_init_static over the document and its iterators, which give a string
// in place. Strict calls bson_validate with BSON_VALIDATE_UTF8 first, which is where
// it looks at the text; the default does not. It has no check for a key given twice.
#include "touch.h"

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

const Adapter a = {"libbson", "libbson", "bson", CFB_VERSION, parse};
Registrar     r(&a);

} // namespace
