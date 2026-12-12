// libconfig: config_read_string, then every setting touched through
// config_setting_get_elem (a group's members, a list's elements). The document
// is the `mixed` JSON one converted to libconfig's own syntax by
// scripts/bench/json_to_libconfig.py (objects are groups, arrays lists). Only
// the C API is used. A group's member names count as strings; the root group is
// not counted. Strict and loose are the same: the library has no option that
// checks more. Lookup is config_lookup with the key's dotted path, in
// libconfig's own path syntax (an array index is written [n]). (L-15b)
#include "touch.h"

#include <libconfig.h>

#include <string>

namespace {

void walk(const config_setting_t* s, Touch& t) {
    switch (config_setting_type(s)) {
    case CONFIG_TYPE_GROUP:
    case CONFIG_TYPE_LIST:
    case CONFIG_TYPE_ARRAY: {
        ++t.containers;
        const bool group = config_setting_type(s) == CONFIG_TYPE_GROUP;
        const int  n     = config_setting_length(s);
        for (int i = 0; i < n; ++i) {
            const config_setting_t* e =
                config_setting_get_elem(s, static_cast<unsigned>(i));
            if (group)
                touch_string(t, std::strlen(config_setting_name(e)));
            walk(e, t);
        }
        break;
    }
    case CONFIG_TYPE_STRING:
        touch_string(t, std::strlen(config_setting_get_string(s)));
        break;
    case CONFIG_TYPE_INT:
        touch_int(t, config_setting_get_int(s));
        break;
    case CONFIG_TYPE_INT64:
        touch_int(t, config_setting_get_int64(s));
        break;
    case CONFIG_TYPE_FLOAT:
        touch_real(t, config_setting_get_float(s));
        break;
    case CONFIG_TYPE_BOOL:
        ++t.bools;
        break;
    default:
        break;
    }
}

// config_read_string wants a NUL after the text: a slice without one is copied.
bool read(config_t* cfg, const char* p, size_t n) {
    config_init(cfg);
    config_set_option(cfg, CONFIG_OPTION_ALLOW_SCIENTIFIC_NOTATION, 1);
    int ok;
    if (p[n] == '\0') {
        ok = config_read_string(cfg, p);
    } else {
        std::string copy(p, n);
        ok = config_read_string(cfg, copy.c_str());
    }
    if (ok != CONFIG_TRUE) {
        if (std::getenv("CFB_DEBUG"))
            std::fprintf(stderr, "libconfig: line %d: %s\n", config_error_line(cfg),
                         config_error_text(cfg));
        config_destroy(cfg);
        return false;
    }
    return true;
}

bool parse(const char* p, size_t n, bool, Touch& t) {
    config_t cfg;
    if (!read(&cfg, p, n))
        return false;
    const config_setting_t* root = config_root_setting(&cfg);
    const int               cnt  = config_setting_length(root);
    for (int i = 0; i < cnt; ++i) {
        const config_setting_t* e =
            config_setting_get_elem(root, static_cast<unsigned>(i));
        touch_string(t, std::strlen(config_setting_name(e)));
        walk(e, t);
    }
    config_destroy(&cfg);
    return true;
}

bool matches(const config_setting_t* s, ScalarKind k) {
    switch (config_setting_type(s)) {
    case CONFIG_TYPE_STRING:
        return k == SK_STR;
    case CONFIG_TYPE_BOOL:
        return k == SK_BOOL;
    case CONFIG_TYPE_INT:
    case CONFIG_TYPE_INT64:
        return k == SK_INT;
    case CONFIG_TYPE_FLOAT:
        return k == SK_REAL;
    default:
        return false; // libconfig has no null
    }
}

// "a.0.b" -> "a.[0].b": a decimal component is an index (a libconfig name
// never starts with a digit).
std::string native_path(const std::string& path) {
    std::string out;
    size_t      pos = 0;
    while (pos <= path.size()) {
        size_t           dot = path.find('.', pos);
        size_t           end = dot == std::string::npos ? path.size() : dot;
        size_t           idx;
        std::string_view part(path.data() + pos, end - pos);
        if (!out.empty())
            out += '.';
        if (cfb_lookup_index(part, idx)) {
            out += '[';
            out.append(part);
            out += ']';
        } else {
            out.append(part);
        }
        if (dot == std::string::npos)
            break;
        pos = dot + 1;
    }
    return out;
}

size_t lookup(const char* p, size_t n, bool, const LookupKey* keys, size_t nkeys,
              Touch& t) {
    config_t cfg;
    if (!read(&cfg, p, n))
        return SIZE_MAX;
    size_t found = 0;
    for (size_t i = 0; i < nkeys; ++i) {
        const config_setting_t* s =
            config_lookup(&cfg, native_path(keys[i].path).c_str());
        if (s != nullptr && matches(s, keys[i].kind)) {
            walk(s, t);
            ++found;
        }
    }
    config_destroy(&cfg);
    return found;
}

const Adapter a = {"libconfig", "libconfig", "libconfig", CFB_VERSION,
                   parse CFB_LOOKUP_CALLBACK(lookup)};
Registrar     r(&a);

} // namespace
