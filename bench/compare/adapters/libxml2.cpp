// libxml2: xmlCtxtReadMemory over a SAX2 parser context kept between documents
// (its dictionary of names is reused), handlers only, no tree. NOENT, so that
// an attribute's &amp; arrives as &; NONET and NO_XXE, so that nothing is
// loaded from outside; HUGE, or a document deeper than 256 or with a text over
// 10 MB is refused. The structure ConfigForge reports (D-23) is rebuilt by
// xml_shape.h; the glue allocates nothing per element.
#include "xml_shape.h"

#include <libxml/parser.h>

#include <cstring>

namespace {

const char* text_of(const xmlChar* s) {
    return reinterpret_cast<const char*>(s);
}

size_t length_of(const xmlChar* prefix, const xmlChar* local) {
    size_t n = std::strlen(text_of(local));
    return prefix ? std::strlen(text_of(prefix)) + 1 + n : n;
}

// Names are interned in the context's dictionary: one name is one pointer.
struct Name {
    struct Kept {
        const xmlChar* prefix;
        const xmlChar* local;
    };
    Kept          k;
    static size_t length(const Kept& kept) {
        return length_of(kept.prefix, kept.local);
    }
    bool same(const Kept& kept) const {
        return kept.local == k.local && kept.prefix == k.prefix;
    }
    void keep(Kept& kept) const {
        kept = k;
    }
};

using Shape = XmlShape<Name>;

void on_start(void* ud, const xmlChar*, const xmlChar*, const xmlChar*, int nns,
              const xmlChar** ns, int natts, int, const xmlChar** atts) {
    Shape* s = static_cast<Shape*>(ud);
    s->start();
    // a namespace declaration is an attribute to ConfigForge: xmlns[:p]="uri"
    for (int i = 0; i < nns; ++i) {
        const xmlChar* prefix = ns[2 * i];
        const xmlChar* uri    = ns[2 * i + 1];
        s->attribute(prefix ? 6 + std::strlen(text_of(prefix)) : 5,
                     uri ? std::strlen(text_of(uri)) : 0);
    }
    for (int i = 0; i < natts; ++i, atts += 5)
        s->attribute(length_of(atts[1], atts[0]), (size_t)(atts[4] - atts[3]));
}

void on_end(void* ud, const xmlChar* local, const xmlChar* prefix, const xmlChar*) {
    static_cast<Shape*>(ud)->end(Name{{prefix, local}});
}

void on_text(void* ud, const xmlChar* p, int n) {
    static_cast<Shape*>(ud)->characters(text_of(p), (size_t)n);
}

xmlParserCtxtPtr context(Shape* shape) {
    static xmlSAXHandler sax;
    std::memset(&sax, 0, sizeof sax);
    sax.initialized         = XML_SAX2_MAGIC;
    sax.startElementNs      = on_start;
    sax.endElementNs        = on_end;
    sax.characters          = on_text;
    sax.cdataBlock          = on_text;
    sax.ignorableWhitespace = on_text;
    xmlInitParser();
    return xmlNewSAXParserCtxt(&sax, shape);
}

bool parse(const char* p, size_t n, bool, Touch& t) {
    static Shape            shape;
    static xmlParserCtxtPtr ctxt = context(&shape);
    if (!ctxt)
        return false;
    shape.begin(t);
    xmlDocPtr doc =
        xmlCtxtReadMemory(ctxt, p, (int)n, nullptr, nullptr,
                          XML_PARSE_NOENT | XML_PARSE_NONET | XML_PARSE_NO_XXE |
                              XML_PARSE_HUGE | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    xmlFreeDoc(doc); // the handlers build none
    return ctxt->wellFormed != 0;
}

const Adapter a = {"libxml2", "libxml2", "xml", CFB_VERSION, parse};
Registrar     r(&a);

} // namespace
