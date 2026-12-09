// rapidyaml: ryml::parse_in_arena (a copy of the input; parse_in_place destroys
// its input and is the in-situ row of a later card), then the tree walked. Every
// scalar is text. Errors throw instead of aborting, so that a refused document is
// an answer. Strict and loose are the same: rapidyaml has no option that checks
// more.
#include "touch.h"

#include <ryml.hpp>

#include <stdexcept>

namespace {

struct Refused {};

void on_error(ryml::csubstr, ryml::ErrorDataBasic const&, void*) {
    throw Refused();
}
void on_parse_error(ryml::csubstr, ryml::ErrorDataParse const&, void*) {
    throw Refused();
}
void on_visit_error(ryml::csubstr, ryml::ErrorDataVisit const&, void*) {
    throw Refused();
}

void install() {
    static bool done = false;
    if (done)
        return;
    done               = true;
    ryml::Callbacks cb = ryml::get_callbacks();
    cb.m_error_basic   = on_error;
    cb.m_error_parse   = on_parse_error;
    cb.m_error_visit   = on_visit_error;
    ryml::set_callbacks(cb);
}

void walk(const ryml::Tree& tr, ryml::id_type id, int depth, Touch& t) {
    if (tr.has_key(id))
        touch_string(t, tr.key(id).len);
    if (tr.is_container(id)) {
        // the root container is not counted
        if (depth > 0)
            ++t.containers;
        for (ryml::id_type c = tr.first_child(id); c != ryml::NONE;
             c               = tr.next_sibling(c))
            walk(tr, c, depth + 1, t);
    } else if (tr.has_val(id)) {
        touch_string(t, tr.val(id).len);
    }
}

bool parse(const char* p, size_t n, bool, Touch& t) {
    install();
    try {
        ryml::Tree tree = ryml::parse_in_arena(ryml::csubstr(p, n));
        if (tree.empty())
            return true;
        walk(tree, tree.root_id(), 0, t);
        return true;
    } catch (Refused&) {
        return false;
    }
}

ryml::id_type find(const ryml::Tree& tr, std::string_view path) {
    if (tr.empty() || path.empty())
        return ryml::NONE;
    ryml::id_type id = tr.root_id();
    while (id != ryml::NONE) {
        size_t dot  = path.find('.');
        auto   part = path.substr(0, dot);
        if (part.empty())
            return ryml::NONE;
        if (tr.is_map(id)) {
            id = tr.find_child(id, ryml::csubstr(part.data(), part.size()));
        } else if (tr.is_seq(id)) {
            size_t index;
            if (!cfb_lookup_index(part, index) || index >= ryml::NONE)
                return ryml::NONE;
            id = tr.child(id, static_cast<ryml::id_type>(index));
        } else {
            return ryml::NONE;
        }
        if (dot == std::string_view::npos)
            return id;
        path.remove_prefix(dot + 1);
    }
    return ryml::NONE;
}

size_t lookup(const char* p, size_t n, bool, const LookupKey* keys, size_t nkeys,
              Touch& t) {
    install();
    try {
        ryml::Tree tr    = ryml::parse_in_arena(ryml::csubstr(p, n));
        size_t     found = 0;
        for (size_t i = 0; i < nkeys; ++i) {
            const auto id = find(tr, keys[i].path);
            if (id == ryml::NONE || !tr.has_val(id) || tr.is_container(id) ||
                tr.is_val_ref(id) || tr.has_val_tag(id))
                continue;
            const auto val = tr.val(id);
            int64_t    iv  = 0;
            double     dv  = 0;
            const auto kind =
                tr.is_val_quoted(id)
                    ? SK_STR
                    : (tr.val_is_null(id) ? SK_NULL
                                          : resolve_plain(val.str, val.len, &iv, &dv));
            if (kind != keys[i].kind)
                continue;
            ++found;
            switch (kind) {
            case SK_STR:
                touch_string(t, val.len);
                break;
            case SK_NULL:
                ++t.nulls;
                break;
            case SK_BOOL:
                ++t.bools;
                break;
            case SK_INT:
                touch_int(t, iv);
                break;
            case SK_REAL:
                touch_real(t, dv);
                break;
            }
        }
        return found;
    } catch (Refused&) {
        return SIZE_MAX;
    }
}

const Adapter a = {"rapidyaml", "rapidyaml", "yaml", CFB_VERSION,
                   parse CFB_LOOKUP_CALLBACK(lookup)};
Registrar     r(&a);

} // namespace
