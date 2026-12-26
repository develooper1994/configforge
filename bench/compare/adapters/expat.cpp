// expat: XML_Parse in one call over a parser kept between documents
// (XML_ParserReset), handlers for start, end and character data. The structure
// ConfigForge reports (D-23) is rebuilt by xml_shape.h; the glue allocates
// nothing per element. expat does not process namespaces here (a prefixed name
// is a name as written).
#include "xml_shape.h"

#include <expat.h>

#include <cstring>

namespace {

// expat's names are only good during the call: the run's name is copied, into a
// string that keeps its room.
struct Name {
    using Kept = std::string;
    const char*   s;
    static size_t length(const Kept& k) {
        return k.size();
    }
    bool same(const Kept& k) const {
        return std::strcmp(k.c_str(), s) == 0;
    }
    void keep(Kept& k) const {
        k.assign(s);
    }
};

using Shape = XmlShape<Name>;

void XMLCALL on_start(void* ud, const XML_Char*, const XML_Char** atts) {
    Shape* s = static_cast<Shape*>(ud);
    s->start();
    for (; *atts; atts += 2)
        s->attribute(std::strlen(atts[0]), std::strlen(atts[1]));
}

void XMLCALL on_text(void* ud, const XML_Char* p, int n) {
    static_cast<Shape*>(ud)->characters(p, (size_t)n);
}

void XMLCALL on_end(void* ud, const XML_Char* name) {
    static_cast<Shape*>(ud)->end(Name{name});
}

bool parse(const char* p, size_t n, bool, Touch& t) {
    static XML_Parser parser = XML_ParserCreate(nullptr);
    static Shape      shape;
    if (!parser || !XML_ParserReset(parser, nullptr))
        return false;
    shape.begin(t);
    XML_SetUserData(parser, &shape);
    XML_SetElementHandler(parser, on_start, on_end);
    XML_SetCharacterDataHandler(parser, on_text);
    return XML_Parse(parser, p, (int)n, 1) != XML_STATUS_ERROR;
}

const Adapter a = {"expat", "expat", "xml", CFB_VERSION, parse};
Registrar     r(&a);

} // namespace
