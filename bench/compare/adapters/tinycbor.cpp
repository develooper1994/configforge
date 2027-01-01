// tinycbor: cbor_parser_init and the iteration calls, with cbor_value_validate
// first. Strict sets the flags whose check ConfigForge's CBOR reader also
// makes: valid UTF-8 in every text string, and no byte after the item. The map
// check for unique keys exists only with sorted keys (CborValidateMapIsSorted),
// which a document is not, so a duplicate key is not checked (bench/compare/
// probes.expected shows it).
#include "events.h"

#include <cbor.h>

namespace {

bool walk(CborValue* it, int depth, Touch& t) {
    switch (cbor_value_get_type(it)) {
    case CborMapType:
    case CborArrayType: {
        bool      map = cbor_value_is_map(it);
        CborValue rec;
        if (depth > 0)
            ++t.containers;
        if (cbor_value_enter_container(it, &rec) != CborNoError)
            return false;
        while (!cbor_value_at_end(&rec)) {
            if (map) {
                size_t len = 0;
                if (cbor_value_is_text_string(&rec)) {
                    if (cbor_value_get_string_length(&rec, &len) != CborNoError)
                        return false;
                    touch_string(t, len);
                }
                if (cbor_value_advance(&rec) != CborNoError)
                    return false;
            }
            if (!walk(&rec, depth + 1, t))
                return false;
        }
        return cbor_value_leave_container(it, &rec) == CborNoError;
    }
    case CborTextStringType: {
        size_t len = 0;
        if (cbor_value_get_string_length(it, &len) != CborNoError)
            return false;
        touch_string(t, len);
        return cbor_value_advance(it) == CborNoError;
    }
    case CborIntegerType: {
        uint64_t raw = 0;
        cbor_value_get_raw_integer(it, &raw);
        touch_int(t, cbor_value_is_negative_integer(it) ? (int64_t)(-1 - (int64_t)raw)
                                                        : (int64_t)raw);
        return cbor_value_advance_fixed(it) == CborNoError;
    }
    case CborDoubleType: {
        double d = 0;
        cbor_value_get_double(it, &d);
        touch_real(t, d);
        return cbor_value_advance_fixed(it) == CborNoError;
    }
    case CborFloatType: {
        float f = 0;
        cbor_value_get_float(it, &f);
        touch_real(t, (double)f);
        return cbor_value_advance_fixed(it) == CborNoError;
    }
    case CborHalfFloatType: {
        float f = 0;
        cbor_value_get_half_float_as_float(it, &f);
        touch_real(t, (double)f);
        return cbor_value_advance_fixed(it) == CborNoError;
    }
    case CborBooleanType:
        ++t.bools;
        return cbor_value_advance_fixed(it) == CborNoError;
    case CborNullType:
        ++t.nulls;
        return cbor_value_advance_fixed(it) == CborNoError;
    default:
        return cbor_value_advance(it) == CborNoError;
    }
}

bool parse(const char* p, size_t n, bool strict, Touch& t) {
    CborParser parser;
    CborValue  it;
    if (cbor_parser_init(reinterpret_cast<const uint8_t*>(p), n, 0, &parser, &it) !=
        CborNoError)
        return false;
    uint32_t flags = strict ? (CborValidateUtf8 | (uint32_t)CborValidateCompleteData)
                            : (uint32_t)CborValidateBasic;
    if (cbor_value_validate(&it, flags) != CborNoError)
        return false;
    return walk(&it, 0, t);
}

#ifndef CFB_PARSE_ONLY
// The bytes of a text that is in one piece, and the value after it.
bool text(CborValue* it, const char** p, size_t* n) {
    CborValue next;
    if (!cbor_value_is_text_string(it) || !cbor_value_is_length_known(it) ||
        cbor_value_get_string_length(it, n) != CborNoError)
        return false;
    next = *it;
    if (cbor_value_advance(&next) != CborNoError)
        return false;
    *p  = reinterpret_cast<const char*>(cbor_value_get_next_byte(&next)) - *n;
    *it = next;
    return true;
}

bool list(CborValue* it, const char* name, size_t nlen, std::vector<Item>& to) {
    switch (cbor_value_get_type(it)) {
    case CborMapType:
    case CborArrayType: {
        const bool   map = cbor_value_is_map(it);
        const size_t at  = to.size();
        uint32_t     n   = 0;
        CborValue    in;
        cfb_item(to, map ? IT_MAP : IT_LIST, name, nlen);
        if (cbor_value_enter_container(it, &in) != CborNoError)
            return false;
        for (; !cbor_value_at_end(&in); ++n) {
            const char* key = nullptr;
            size_t      len = 0;
            if ((map && !text(&in, &key, &len)) || !list(&in, key, len, to))
                return false;
        }
        to[at].n = n;
        cfb_item(to, IT_END, nullptr, 0);
        return cbor_value_leave_container(it, &in) == CborNoError;
    }
    case CborTextStringType: {
        Item&  e = cfb_item(to, IT_TEXT, name, nlen);
        size_t n = 0;
        if (!text(it, &e.v.p, &n))
            return false;
        e.n = static_cast<uint32_t>(n);
        return true;
    }
    case CborIntegerType:
        cbor_value_get_int64(it, &cfb_item(to, IT_INT, name, nlen).v.i);
        break;
    case CborDoubleType:
        cbor_value_get_double(it, &cfb_item(to, IT_REAL, name, nlen).v.d);
        break;
    case CborFloatType:
    case CborHalfFloatType: {
        float f = 0;
        if (cbor_value_is_float(it))
            cbor_value_get_float(it, &f);
        else
            cbor_value_get_half_float_as_float(it, &f);
        cfb_item(to, IT_REAL, name, nlen).v.d = (double)f;
        break;
    }
    case CborBooleanType: {
        bool b = false;
        cbor_value_get_boolean(it, &b);
        cfb_item(to, IT_BOOL, name, nlen).v.i = b;
        break;
    }
    case CborNullType:
        cfb_item(to, IT_NULL, name, nlen);
        break;
    default:
        return false;
    }
    return cbor_value_advance_fixed(it) == CborNoError;
}

// cbor_encode_* over a list, into a buffer of the document's size and a little more,
// for it grows none; it is told how many members a map has.
bool write(const char* p, size_t n, void (*begin)(), void (*end)(), WriteResult& out) {
    CborParser           parser;
    CborValue            it;
    std::vector<Item>    items;
    std::vector<uint8_t> buf(2 * n + 64);
    CborEncoder          enc[1026];
    int                  depth = 0;
    bool                 ok    = true;
    if (cbor_parser_init(reinterpret_cast<const uint8_t*>(p), n, 0, &parser, &it) !=
            CborNoError ||
        !list(&it, nullptr, 0, items))
        return false;
    begin();
    cbor_encoder_init(&enc[0], buf.data(), buf.size(), 0);
    for (const Item& e : items) {
        CborEncoder* to = &enc[depth];
        CborError    rc = CborNoError;
        if (e.name != nullptr)
            rc = cbor_encode_text_string(to, e.name, e.nlen);
        switch (e.kind) {
        case IT_MAP:
            rc = cbor_encoder_create_map(to, &enc[++depth], e.n);
            break;
        case IT_LIST:
            rc = cbor_encoder_create_array(to, &enc[++depth], e.n);
            break;
        case IT_END:
            --depth;
            rc = cbor_encoder_close_container(&enc[depth], to);
            break;
        case IT_TEXT:
            rc = cbor_encode_text_string(to, e.v.p, e.n);
            break;
        case IT_INT:
            rc = cbor_encode_int(to, e.v.i);
            break;
        case IT_REAL:
            rc = cbor_encode_double(to, e.v.d);
            break;
        case IT_BOOL:
            rc = cbor_encode_boolean(to, e.v.i != 0);
            break;
        case IT_NULL:
            rc = cbor_encode_null(to);
            break;
        }
        if (rc != CborNoError || depth > 1024) {
            ok = false;
            break;
        }
    }
    end();
    if (ok)
        cfb_count_written(out, reinterpret_cast<const char*>(buf.data()),
                          cbor_encoder_get_buffer_size(&enc[0], buf.data()));
    return ok;
}
#endif

const Adapter a = {"tinycbor", "tinycbor", "cbor", CFB_VERSION,
                   parse CFB_WRITE_NO_LOOKUP(write)};
Registrar     r(&a);

} // namespace
