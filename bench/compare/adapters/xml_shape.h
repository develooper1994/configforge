// xml_shape.h - ConfigForge's XML mapping (D-23) rebuilt from SAX events, for
// the adapters of the libraries that give events (expat, libxml2). The
// root's name is not a key; an attribute is a key and a value of its element;
// an element with attributes or children is a table; an element with only
// text is a value, trimmed; a run of elements of one name is an array, its
// elements without names. Text beside attributes is the key `#text` (D-308);
// text beside children is dropped (ConfigForge refuses it).
//
// The glue must not cost the library anything it would not cost a careful
// caller: nothing is allocated per element once the buffers have grown (one
// buffer of the open elements' text, one flat stack of frames).
//
// `Name` is how the library names an element: it says how long the name is and
// keeps the name of the run that is open, to compare the next one with.
#ifndef CFB_XML_SHAPE_H
#define CFB_XML_SHAPE_H

#include "touch.h"

#include <string>
#include <vector>

template <class Name> struct XmlShape {
    struct Frame {
        typename Name::Kept run{};
        size_t              run_len      = 0;
        size_t              text_at      = 0;
        bool                has_attrs    = false;
        bool                has_children = false;
    };

    Touch*             t = nullptr;
    std::vector<Frame> stack; // never shrinks: the run's name keeps its room
    size_t             depth = 0;
    std::string        text;

    void begin(Touch& touch) {
        t     = &touch;
        depth = 0;
        text.clear();
    }

    void start() {
        if (depth > 0)
            stack[depth - 1].has_children = true;
        if (depth == stack.size())
            stack.emplace_back();
        Frame& f       = stack[depth++];
        f.run_len      = 0;
        f.text_at      = text.size();
        f.has_attrs    = false;
        f.has_children = false;
    }

    void attribute(size_t name_len, size_t value_len) {
        stack[depth - 1].has_attrs = true;
        touch_string(*t, name_len);
        touch_string(*t, value_len);
    }

    void characters(const char* p, size_t n) {
        if (depth > 0 && !stack[depth - 1].has_children)
            text.append(p, n);
    }

    static bool space(char c) {
        return c == ' ' || c == '\n' || c == '\t' || c == '\r';
    }

    // A run ends: an array container when it has two or more, one key either way.
    void flush_run(Frame& f) {
        if (f.run_len == 0)
            return;
        touch_string(*t, Name::length(f.run));
        if (f.run_len >= 2)
            ++t->containers;
        f.run_len = 0;
    }

    void end(const Name& name) {
        Frame& f = stack[--depth];
        flush_run(f);
        if (depth == 0)
            return; // the root element
        if (f.has_children) {
            ++t->containers;
        } else {
            size_t b = f.text_at, e = text.size();
            while (b < e && space(text[b]))
                ++b;
            while (e > b && space(text[e - 1]))
                --e;
            if (!f.has_attrs) {
                touch_string(*t, e - b);
            } else {
                ++t->containers;
                if (e > b) {
                    touch_string(*t, 5); // "#text"
                    touch_string(*t, e - b);
                }
            }
        }
        text.resize(f.text_at);
        Frame& parent = stack[depth - 1];
        if (parent.run_len > 0 && name.same(parent.run)) {
            ++parent.run_len;
        } else {
            flush_run(parent);
            name.keep(parent.run);
            parent.run_len = 1;
        }
    }
};

#endif
