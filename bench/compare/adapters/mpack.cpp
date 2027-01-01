// mpack: its reader over the document in memory, an element at a time, as its
// documentation reads one without a tree; a string is given in place. Strict reads
// each string with mpack_read_utf8_inplace, which checks it, and refuses bytes after
// the document; the default takes the bytes. It has no check for a key given twice.
#include "events.h"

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

#ifndef CFB_PARSE_ONLY
bool list(mpack_reader_t* r, const char* name, uint32_t nlen, std::vector<Item>& to) {
    mpack_tag_t        tag  = mpack_read_tag(r);
    const mpack_type_t type = mpack_tag_type(&tag);
    if (mpack_reader_error(r) != mpack_ok)
        return false;
    switch (type) {
    case mpack_type_nil:
        cfb_item(to, IT_NULL, name, nlen);
        break;
    case mpack_type_bool:
        cfb_item(to, IT_BOOL, name, nlen).v.i = mpack_tag_bool_value(&tag);
        break;
    case mpack_type_int:
        cfb_item(to, IT_INT, name, nlen).v.i = mpack_tag_int_value(&tag);
        break;
    case mpack_type_uint:
        cfb_item(to, IT_INT, name, nlen).v.i = (int64_t)mpack_tag_uint_value(&tag);
        break;
    case mpack_type_float:
        cfb_item(to, IT_REAL, name, nlen).v.d = (double)mpack_tag_float_value(&tag);
        break;
    case mpack_type_double:
        cfb_item(to, IT_REAL, name, nlen).v.d = mpack_tag_double_value(&tag);
        break;
    case mpack_type_str: {
        Item& it = cfb_item(to, IT_TEXT, name, nlen);
        it.n     = mpack_tag_str_length(&tag);
        it.v.p   = mpack_read_bytes_inplace(r, it.n);
        mpack_done_str(r);
        break;
    }
    case mpack_type_array:
    case mpack_type_map: {
        const bool map = type == mpack_type_map;
        uint32_t   n   = map ? mpack_tag_map_count(&tag) : mpack_tag_array_count(&tag);
        cfb_item(to, map ? IT_MAP : IT_LIST, name, nlen).n = n;
        while (n-- > 0) {
            const char* key = nullptr;
            uint32_t    len = 0;
            if (map) {
                len = mpack_expect_str(r);
                key = mpack_read_bytes_inplace(r, len);
                mpack_done_str(r);
            }
            if (!list(r, key, len, to))
                return false;
        }
        map ? mpack_done_map(r) : mpack_done_array(r);
        cfb_item(to, IT_END, nullptr, 0).n = map;
        break;
    }
    default:
        return false;
    }
    return mpack_reader_error(r) == mpack_ok;
}

// mpack_write_* over a list, into a buffer that it grows; it is told how many members a
// map has, which ConfigForge's encoder is not.
bool write(const char* p, size_t n, void (*begin)(), void (*end)(), WriteResult& out) {
    mpack_reader_t    r;
    mpack_writer_t    w;
    std::vector<Item> items;
    char*             data = nullptr;
    size_t            size = 0;
    mpack_reader_init_data(&r, p, n);
    bool ok = list(&r, nullptr, 0, items);
    if (mpack_reader_destroy(&r) != mpack_ok || !ok)
        return false;
    begin();
    mpack_writer_init_growable(&w, &data, &size);
    for (const Item& it : items) {
        if (it.name != nullptr)
            mpack_write_str(&w, it.name, it.nlen);
        switch (it.kind) {
        case IT_MAP:
            mpack_start_map(&w, it.n);
            break;
        case IT_LIST:
            mpack_start_array(&w, it.n);
            break;
        case IT_END:
            it.n ? mpack_finish_map(&w) : mpack_finish_array(&w);
            break;
        case IT_TEXT:
            mpack_write_str(&w, it.v.p, it.n);
            break;
        case IT_INT:
            mpack_write_int(&w, it.v.i);
            break;
        case IT_REAL:
            mpack_write_double(&w, it.v.d);
            break;
        case IT_BOOL:
            mpack_write_bool(&w, it.v.i != 0);
            break;
        case IT_NULL:
            mpack_write_nil(&w);
            break;
        }
    }
    ok = mpack_writer_destroy(&w) == mpack_ok;
    end();
    if (ok)
        cfb_count_written(out, data, size);
    MPACK_FREE(data);
    return ok;
}
#endif

const Adapter a = {"mpack", "mpack", "msgpack", CFB_VERSION,
                   parse CFB_WRITE_NO_LOOKUP(write)};
Registrar     r(&a);

} // namespace
