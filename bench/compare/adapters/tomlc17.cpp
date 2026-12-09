// tomlc17: toml_parse over the bytes and their length. Strict turns on its
// UTF-8 check (a global option, off by default). Dates and times are not in
// the documents.
#include "touch.h"

#include <tomlc17.h>

#include <cstdio>

namespace {

void walk(const toml_datum_t& d, Touch& t) {
    switch (d.type) {
    case TOML_TABLE:
        ++t.containers;
        for (int i = 0; i < d.u.tab.size; ++i) {
            touch_string(t, (size_t)d.u.tab.len[i]);
            walk(d.u.tab.value[i], t);
        }
        break;
    case TOML_ARRAY:
        ++t.containers;
        for (int i = 0; i < d.u.arr.size; ++i)
            walk(d.u.arr.elem[i], t);
        break;
    case TOML_STRING:
        touch_string(t, (size_t)d.u.str.len);
        break;
    case TOML_INT64:
        touch_int(t, d.u.int64);
        break;
    case TOML_FP64:
        touch_real(t, d.u.fp64);
        break;
    case TOML_BOOLEAN:
        ++t.bools;
        break;
    default:
        break;
    }
}

void set_strict(bool strict) {
    static bool have = false, was = false;
    if (!have || was != strict) {
        toml_option_t opt = toml_default_option();
        opt.check_utf8    = strict;
        toml_set_option(opt);
        have = true;
        was  = strict;
    }
}

bool parse(const char* p, size_t n, bool strict, Touch& t) {
    set_strict(strict);
    toml_result_t r = toml_parse(p, (int)n);
    if (!r.ok) {
        if (std::getenv("CFB_DEBUG"))
            std::fprintf(stderr, "tomlc17: %s\n", r.errmsg);
        toml_free(r);
        return false;
    }
    // the root container is not counted
    for (int i = 0; i < r.toptab.u.tab.size; ++i) {
        touch_string(t, (size_t)r.toptab.u.tab.len[i]);
        walk(r.toptab.u.tab.value[i], t);
    }
    toml_free(r);
    return true;
}

toml_datum_t find(toml_datum_t d, std::string_view path) {
    for (;;) {
        size_t dot  = path.find('.');
        auto   part = path.substr(0, dot);
        if (part.empty())
            return {};
        if (d.type == TOML_TABLE) {
            const std::string name(part);
            d = toml_get(d, name.c_str());
        } else if (d.type == TOML_ARRAY) {
            size_t index;
            if (!cfb_lookup_index(part, index) ||
                index >= static_cast<size_t>(d.u.arr.size))
                return {};
            d = d.u.arr.elem[index];
        } else {
            return {};
        }
        if (dot == std::string_view::npos)
            return d;
        path.remove_prefix(dot + 1);
    }
}

size_t lookup(const char* p, size_t n, bool strict, const LookupKey* keys, size_t nkeys,
              Touch& t) {
    if (n > static_cast<size_t>(std::numeric_limits<int>::max()))
        return SIZE_MAX;
    set_strict(strict);
    toml_result_t r     = toml_parse(p, static_cast<int>(n));
    size_t        found = r.ok ? 0 : SIZE_MAX;
    if (r.ok) {
        for (size_t i = 0; i < nkeys; ++i) {
            const auto d    = find(r.toptab, keys[i].path);
            const auto kind = keys[i].kind;
            if ((kind == SK_STR && d.type == TOML_STRING) ||
                (kind == SK_BOOL && d.type == TOML_BOOLEAN) ||
                (kind == SK_INT && d.type == TOML_INT64) ||
                (kind == SK_REAL && d.type == TOML_FP64)) {
                ++found;
                walk(d, t); // proven scalar, so no traversal
            }
        }
    }
    toml_free(r);
    return found;
}

const Adapter a = {"tomlc17", "tomlc17", "toml", CFB_VERSION,
                   parse CFB_LOOKUP_CALLBACK(lookup)};
Registrar     r(&a);

} // namespace
