// pugixml: load_buffer_inplace over a copy of the input (the copy is timed, as
// yyjson's and rapidyaml's are; its buffer is kept, so it is not an
// allocation), parse_default (CDATA, escapes, line ends and attribute
// whitespace, which the same work needs), UTF-8 given; then the tree walked.
// The structure ConfigForge reports (D-23) is rebuilt as xml_shape.h says.
// pugixml checks neither UTF-8, names nor duplicate attributes.
#include "touch.h"

#include <pugixml.hpp>

#include <cstring>
#include <string>
#include <vector>

namespace {

using pugi::xml_node;

bool space(char c) {
    return c == ' ' || c == '\n' || c == '\t' || c == '\r';
}

std::string g_pieces; // the text of a value in several pieces (CDATA), kept

void element(xml_node e, Touch& t, bool root) {
    bool attrs = false, children = false;
    for (pugi::xml_attribute at = e.first_attribute(); at; at = at.next_attribute()) {
        attrs = true;
        touch_string(t, std::strlen(at.name()));
        touch_string(t, std::strlen(at.value()));
    }
    const char* run     = nullptr; // the name of the run that is open
    size_t      run_len = 0;
    const char* one     = nullptr; // the first piece of text
    size_t      pieces  = 0;
    auto        flush   = [&] {
        if (run_len == 0)
            return;
        touch_string(t, std::strlen(run));
        if (run_len >= 2)
            ++t.containers;
    };
    for (xml_node c = e.first_child(); c; c = c.next_sibling()) {
        if (c.type() == pugi::node_element) {
            children = true;
            element(c, t, false);
            if (run_len > 0 && std::strcmp(run, c.name()) == 0) {
                ++run_len;
            } else {
                flush();
                run     = c.name();
                run_len = 1;
            }
        } else if (!children) {
            if (++pieces == 1) {
                one = c.value();
            } else {
                if (pieces == 2)
                    g_pieces.assign(one);
                g_pieces += c.value();
            }
        }
    }
    flush();
    if (root)
        return;
    if (children) {
        ++t.containers;
        return;
    }
    const char* b = "";
    const char* z = b;
    if (pieces == 1) {
        b = one;
        z = b + std::strlen(b);
    } else if (pieces > 1) {
        b = g_pieces.data();
        z = b + g_pieces.size();
    }
    while (b < z && space(*b))
        ++b;
    while (z > b && space(z[-1]))
        --z;
    if (!attrs) {
        touch_string(t, (size_t)(z - b));
    } else {
        ++t.containers;
        if (z > b) {
            touch_string(t, 5); // "#text"
            touch_string(t, (size_t)(z - b));
        }
    }
}

bool parse(const char* p, size_t n, bool, Touch& t) {
    static std::vector<char>  copy;
    static pugi::xml_document doc;
    if (copy.size() < n)
        copy.resize(n);
    if (n)
        std::memcpy(copy.data(), p, n);
    if (!doc.load_buffer_inplace(copy.data(), n, pugi::parse_default,
                                 pugi::encoding_utf8))
        return false;
    element(doc.document_element(), t, true);
    return true;
}

const Adapter a = {"pugixml", "pugixml", "xml", CFB_VERSION, parse};
Registrar     r(&a);

} // namespace
