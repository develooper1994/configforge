// mpack: its reader over the document in memory, an element at a time, as its
// documentation reads one without a tree; a string is given in place. Strict reads
// each string with mpack_read_utf8_inplace, which checks it, and refuses bytes after
// the document; the default takes the bytes. It has no check for a key given twice.
#include "touch.h"

#include <mpack.h>

namespace {

void text(mpack_reader_t* r, uint32_t n, bool strict, Touch& t) {
    if (strict)
        (void)mpack_read_utf8_inplace(r, n);
    else
        (void)mpack_read_bytes_inplace(r, n);
    touch_string(t, n);
    mpack_done_str(r);
}

bool walk(mpack_reader_t* r, int depth, bool strict, Touch& t) {
    mpack_tag_t tag = mpack_read_tag(r);
    if (mpack_reader_error(r) != mpack_ok || depth > 1024)
        return false;
    switch (mpack_tag_type(&tag)) {
    case mpack_type_nil:
        ++t.nulls;
        break;
    case mpack_type_bool:
        ++t.bools;
        break;
    case mpack_type_int:
        touch_int(t, mpack_tag_int_value(&tag));
        break;
    case mpack_type_uint:
        touch_int(t, (int64_t)mpack_tag_uint_value(&tag));
        break;
    case mpack_type_float:
        touch_real(t, (double)mpack_tag_float_value(&tag));
        break;
    case mpack_type_double:
        touch_real(t, mpack_tag_double_value(&tag));
        break;
    case mpack_type_str:
        text(r, mpack_tag_str_length(&tag), strict, t);
        break;
    case mpack_type_bin:
        mpack_skip_bytes(r, mpack_tag_bin_length(&tag));
        mpack_done_bin(r);
        break;
    case mpack_type_array: {
        uint32_t n = mpack_tag_array_count(&tag);
        if (depth > 0)
            ++t.containers;
        while (n-- > 0)
            if (!walk(r, depth + 1, strict, t))
                return false;
        mpack_done_array(r);
        break;
    }
    case mpack_type_map: {
        uint32_t n = mpack_tag_map_count(&tag);
        if (depth > 0)
            ++t.containers;
        while (n-- > 0) {
            if (!walk(r, depth + 1, strict, t) || !walk(r, depth + 1, strict, t))
                return false;
        }
        mpack_done_map(r);
        break;
    }
    default:
        return false;
    }
    return mpack_reader_error(r) == mpack_ok;
}

bool parse(const char* p, size_t n, bool strict, Touch& t) {
    mpack_reader_t r;
    mpack_reader_init_data(&r, p, n);
    bool ok = walk(&r, 0, strict, t);
    if (strict && mpack_reader_remaining(&r, nullptr) != 0)
        ok = false;
    return mpack_reader_destroy(&r) == mpack_ok && ok;
}

const Adapter a = {"mpack", "mpack", "msgpack", CFB_VERSION, parse};
Registrar     r(&a);

} // namespace
