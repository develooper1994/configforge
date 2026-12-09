// toml++: toml::parse of a string_view with TOML_EXCEPTIONS=0 and
// TOML_HEADER_ONLY=1, the parse_result checked. Strict and loose are the same:
// toml++ has no option that checks more.
#include "touch.h"

#include <toml++/toml.hpp>

namespace {

void walk(const toml::node& n, Touch& t) {
    switch (n.type()) {
    case toml::node_type::table: {
        ++t.containers;
        for (auto&& [k, v] : *n.as_table()) {
            touch_string(t, k.str().size());
            walk(v, t);
        }
        break;
    }
    case toml::node_type::array:
        ++t.containers;
        for (auto&& e : *n.as_array())
            walk(e, t);
        break;
    case toml::node_type::string:
        touch_string(t, n.as_string()->get().size());
        break;
    case toml::node_type::integer:
        touch_int(t, n.as_integer()->get());
        break;
    case toml::node_type::floating_point:
        touch_real(t, n.as_floating_point()->get());
        break;
    case toml::node_type::boolean:
        ++t.bools;
        break;
    default:
        break;
    }
}

bool parse(const char* p, size_t n, bool, Touch& t) {
    toml::parse_result r = toml::parse(std::string_view(p, n));
    if (!r)
        return false;
    // the root container is not counted
    for (auto&& [k, v] : r.table()) {
        touch_string(t, k.str().size());
        walk(v, t);
    }
    return true;
}

const toml::node* find(const toml::node* n, std::string_view path) {
    while (n != nullptr) {
        size_t dot  = path.find('.');
        auto   part = path.substr(0, dot);
        if (part.empty())
            return nullptr;
        if (const auto* tab = n->as_table()) {
            n = tab->get(part);
        } else if (const auto* arr = n->as_array()) {
            size_t index;
            if (!cfb_lookup_index(part, index))
                return nullptr;
            n = arr->get(index);
        } else {
            return nullptr;
        }
        if (dot == std::string_view::npos)
            return n;
        path.remove_prefix(dot + 1);
    }
    return nullptr;
}

size_t lookup(const char* p, size_t n, bool, const LookupKey* keys, size_t nkeys,
              Touch& t) {
    auto r = toml::parse(std::string_view(p, n));
    if (!r)
        return SIZE_MAX;
    size_t found = 0;
    for (size_t i = 0; i < nkeys; ++i) {
        const auto* node = find(&r.table(), keys[i].path);
        if (node == nullptr)
            continue;
        const auto kind = keys[i].kind;
        if ((kind == SK_STR && node->is_string()) ||
            (kind == SK_BOOL && node->is_boolean()) ||
            (kind == SK_INT && node->is_integer()) ||
            (kind == SK_REAL && node->is_floating_point())) {
            ++found;
            walk(*node, t); // proven scalar, so no traversal
        }
    }
    return found;
}

const Adapter a = {"tomlpp", "tomlpp", "toml", CFB_VERSION,
                   parse CFB_LOOKUP_CALLBACK(lookup)};
Registrar     r(&a);

} // namespace
