// msgpack-c: msgpack_unpack_next into its zone, a tree whose strings point into the
// document, and a walk over the tree; the zone is freed with it. It has no check of
// UTF-8 or of a key given twice; strict refuses bytes after the document.
#include "touch.h"

#include <msgpack.h>

namespace {

bool walk(const msgpack_object& o, int depth, Touch& t) {
    switch (o.type) {
    case MSGPACK_OBJECT_NIL:
        ++t.nulls;
        return true;
    case MSGPACK_OBJECT_BOOLEAN:
        ++t.bools;
        return true;
    case MSGPACK_OBJECT_POSITIVE_INTEGER:
        touch_int(t, (int64_t)o.via.u64);
        return true;
    case MSGPACK_OBJECT_NEGATIVE_INTEGER:
        touch_int(t, o.via.i64);
        return true;
    case MSGPACK_OBJECT_FLOAT32:
    case MSGPACK_OBJECT_FLOAT64:
        touch_real(t, o.via.f64);
        return true;
    case MSGPACK_OBJECT_STR:
        touch_string(t, o.via.str.size);
        return true;
    case MSGPACK_OBJECT_BIN:
        return true;
    case MSGPACK_OBJECT_ARRAY:
        if (depth > 0)
            ++t.containers;
        for (uint32_t i = 0; i < o.via.array.size; ++i)
            if (!walk(o.via.array.ptr[i], depth + 1, t))
                return false;
        return true;
    case MSGPACK_OBJECT_MAP:
        if (depth > 0)
            ++t.containers;
        for (uint32_t i = 0; i < o.via.map.size; ++i)
            if (!walk(o.via.map.ptr[i].key, depth + 1, t) ||
                !walk(o.via.map.ptr[i].val, depth + 1, t))
                return false;
        return true;
    default:
        return false;
    }
}

bool parse(const char* p, size_t n, bool strict, Touch& t) {
    msgpack_unpacked u;
    size_t           at = 0;
    msgpack_unpacked_init(&u);
    bool ok = msgpack_unpack_next(&u, p, n, &at) == MSGPACK_UNPACK_SUCCESS &&
              (!strict || at == n) && walk(u.data, 0, t);
    msgpack_unpacked_destroy(&u);
    return ok;
}

const Adapter a = {"msgpack-c", "msgpack-c", "msgpack", CFB_VERSION, parse};
Registrar     r(&a);

} // namespace
