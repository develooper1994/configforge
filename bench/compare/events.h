// A document as a flat list, for the libraries that write one value after another and
// hold no tree: ConfigForge's encoders are timed over such a list too, so that what is
// compared is the writing (docs/Performance.md, "Writing against other libraries").
#ifndef CFB_EVENTS_H
#define CFB_EVENTS_H

#include "touch.h"

#ifndef CFB_PARSE_ONLY
#include <vector>

enum ItemKind : unsigned char {
    IT_MAP,
    IT_LIST,
    IT_END,
    IT_TEXT,
    IT_INT,
    IT_REAL,
    IT_BOOL,
    IT_NULL
};

// The names and the texts lie in the document, which outlives the list.
struct Item {
    union {
        int64_t     i;
        double      d;
        const char* p;
    } v;
    const char* name; // nullptr: the document itself, or a member of a list
    uint32_t    nlen;
    uint32_t    n; // the bytes of a text, the members of a map or a list
    ItemKind    kind;
};

inline Item& cfb_item(std::vector<Item>& out, ItemKind kind, const char* name,
                      size_t nlen) {
    Item it;
    it.v.i  = 0;
    it.name = name;
    it.nlen = static_cast<uint32_t>(nlen);
    it.n    = 0;
    it.kind = kind;
    out.push_back(it);
    return out.back();
}
#endif
#endif
