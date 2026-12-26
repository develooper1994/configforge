/*
 * test_xml_emit.c - the writer of XML (D-308): the bytes it gives, what it
 * refuses, and that the reader gives back what it wrote.
 *
 * Most cases are a JSON document given to the XML encoder event by event, in
 * the document's order. The reader gives "#text" after the attributes, where the
 * writer takes it first, so what is read back of it is given apart.
 */

#include <configforge/configforge.h>
#include <configforge/cf_dom.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_XML && CF_WITH_EMIT && CF_WITH_JSON

#define OUT_MAX 8192

/* The XML that the events of the JSON document `json` give; CF_FALSE when the
   encoder refuses one of them. */
static cf_bool encode(const char* json, unsigned flags, char* out, size_t cap,
                      size_t* len) {
    const cf_codec* from = cf_codec_by_name("json");
    const cf_codec* to   = cf_codec_by_name("xml");
    cf_error        err  = CF_ERROR_INIT;
    cf_doc_sink     sink;
    cf_sink         s;
    cf_blob         in;
    cf_bool         ok;
    union {
        cf_i64          align;
        cf_encoder_head head;
        char            b[CF_ENCODER_STATE_MAX];
    } state;

    memset(&sink, 0, sizeof sink);
    cf_sink_init(&s, out, cap);
    if (to == NULL || to->encoder == NULL || to->encoder_state_size > sizeof state.b ||
        !to->encoder(&s, state.b, &sink)) {
        return CF_FALSE;
    }
    state.head.flags |= flags;
    cf_blob_mem(&in, json, strlen(json), "doc.json");
    ok = cf_codec_decode(from, &in, &sink, &err);
    cf_sink_terminate(&s);
    if (len != NULL) {
        *len = s.len;
    }
    return ok;
}

/* The events of a document as one line of text; a value is its text. */
typedef struct record {
    char   b[OUT_MAX];
    size_t n;
} record;

static void note(record* r, const char* p, size_t n) {
    if (n > sizeof r->b - 1u - r->n) {
        n = sizeof r->b - 1u - r->n;
    }
    if (n != 0u) { /* a name is NULL in an array */
        memcpy(r->b + r->n, p, n);
    }
    r->n += n;
    r->b[r->n] = '\0';
}

static cf_bool record_table(void* ctx, const char* name, size_t n) {
    note((record*)ctx, name, name != NULL ? n : 0u);
    note((record*)ctx, "{", 1u);
    return CF_TRUE;
}

static cf_bool record_array(void* ctx, const char* name, size_t n) {
    note((record*)ctx, name, name != NULL ? n : 0u);
    note((record*)ctx, "[", 1u);
    return CF_TRUE;
}

static cf_bool record_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    record* r                      = (record*)ctx;
    char    tmp[CF_VALUE_TEXT_MAX] = "";

    (void)textual;
    (void)at;
    note(r, name, name != NULL ? n : 0u);
    note(r, "=", 1u);
    if (v->type == CF_TYPE_TEXT) {
        note(r, v->u.t.p, v->u.t.n);
    } else if (v->type == CF_TYPE_NULL) {
        note(r, "null", 4u);
    } else {
        note(r, tmp, cf_value_to_text(v, tmp, sizeof tmp));
    }
    note(r, ";", 1u);
    return CF_TRUE;
}

static cf_bool record_end(void* ctx) {
    note((record*)ctx, "}", 1u);
    return CF_TRUE;
}

static cf_bool record_read(const char* codec, const char* doc, record* r,
                           cf_error* err) {
    cf_doc_sink sink;
    cf_blob     in;

    memset(&sink, 0, sizeof sink);
    sink.size        = sizeof sink;
    sink.begin_table = record_table;
    sink.begin_array = record_array;
    sink.scalar      = record_scalar;
    sink.end         = record_end;
    sink.ctx         = r;
    r->n             = 0;
    r->b[0]          = '\0';
    cf_blob_mem(&in, doc, strlen(doc), "doc");
    return cf_codec_decode(cf_codec_by_name(codec), &in, &sink, err);
}

/* The reader gives back the events that `json` has. */
static void round_trip(const char* json, const char* xml, const char* what) {
    static record a;
    static record b;
    cf_error      err = CF_ERROR_INIT;

    check(record_read("json", json, &a, &err), what);
    if (!record_read("xml", xml, &b, &err)) {
        check(0, what);
        printf("  %s\n%s\n", err.message, xml);
        return;
    }
    check_text(b.b, a.b, what);
}

/* `json` is written as exactly `want`, and read back when `back`. Every length of
   buffer too short for it holds its beginning. */
static void writes(const char* json, unsigned flags, const char* want, cf_bool back,
                   const char* what) {
    static char buf[OUT_MAX];
    static char cut[OUT_MAX];
    size_t      len  = 0;
    size_t      cap  = 0;
    size_t      have = 0;
    cf_bool     ok   = encode(json, flags, buf, sizeof buf, &len);

    check(ok, what);
    if (!ok) {
        return;
    }
    check_text(buf, want, what);
    check(len == strlen(want), what);
    check(encode(json, flags, NULL, 0, &have) && have == len, "measured first");
    for (cap = 1; cap <= len; ++cap) {
        if (!encode(json, flags, cut, cap, &have) || have != len ||
            memcmp(cut, want, cap - 1u) != 0 || cut[cap - 1u] != '\0') {
            check(0, what);
            printf("  cut at %lu\n", (unsigned long)cap);
            break;
        }
    }
    if (back) {
        round_trip(json, buf, what);
    }
}

static void refused(const char* json, const char* what) {
    static char buf[OUT_MAX];

    check(!encode(json, 0u, buf, sizeof buf, NULL), what);
}

static void test_bytes(void) {
    writes("{}", 0u, "<config></config>\n", CF_TRUE, "an empty document");
    writes("{\"title\":\"x\",\"server\":{\"port\":\"8\",\"tls\":{\"on\":\"y\"}},"
           "\"empty\":\"\"}",
           0u,
           "<config>\n"
           "  <title>x</title>\n"
           "  <server>\n"
           "    <port>8</port>\n"
           "    <tls>\n"
           "      <on>y</on>\n"
           "    </tls>\n"
           "  </server>\n"
           "  <empty></empty>\n"
           "</config>\n",
           CF_TRUE, "tables nest, and a text may be empty");
    writes("{\"peer\":[\"x\",\"\",\"x\"],\"up\":[{\"h\":\"a\"},{\"h\":\"b\","
           "\"p\":[\"1\",\"2\"]},\"c\"],\"z\":\"1\"}",
           0u,
           "<config>\n"
           "  <peer>x</peer>\n"
           "  <peer></peer>\n"
           "  <peer>x</peer>\n"
           "  <up>\n"
           "    <h>a</h>\n"
           "  </up>\n"
           "  <up>\n"
           "    <h>b</h>\n"
           "    <p>1</p>\n"
           "    <p>2</p>\n"
           "  </up>\n"
           "  <up>c</up>\n"
           "  <z>1</z>\n"
           "</config>\n",
           CF_TRUE, "an array is its name repeated");
    writes("{\"a\":\"1 < 2 & 3 > 0\\r.\\n\\t\\\"'\",\"b\":\"]]>\",\"c\":\"${x}\"}", 0u,
           "<config>\n"
           "  <a>1 &lt; 2 &amp; 3 &gt; 0&#13;.\n\t\"'</a>\n"
           "  <b>]]&gt;</b>\n"
           "  <c>${x}</c>\n"
           "</config>\n",
           CF_TRUE, "what is escaped, and a reference kept");
    writes("{\"\xc3\xa9l._-1\":\"\xe2\x82\xac\"}", 0u,
           "<config>\n"
           "  <\xc3\xa9l._-1>\xe2\x82\xac</\xc3\xa9l._-1>\n"
           "</config>\n",
           CF_TRUE, "names and texts past ASCII");
#if CF_WITH_REAL
    writes("{\"r\":1.5}", 0u, "<config>\n  <r>1.5</r>\n</config>\n", CF_TRUE, "a real");
#endif
    writes("{\"i\":-3,\"t\":true,\"f\":false,\"n\":null}", 0u,
           "<config>\n"
           "  <i>-3</i>\n"
           "  <t>true</t>\n"
           "  <f>false</f>\n"
           "  <n>null</n>\n"
           "</config>\n",
           CF_TRUE, "every value is its text");
    writes("{\"a\":{\"b\":\"1\"},\"l\":[\"x\",\"y\"]}", CF_ENCODE_COMPACT,
           "<config><a><b>1</b></a><l>x</l><l>y</l></config>", CF_TRUE, "compact");
    writes("{\"a\":\"${x}$$\"}", CF_ENCODE_ESCAPE_REFS,
           "<config>\n  <a>$${x}$$</a>\n</config>\n", CF_FALSE, "references escaped");
}

/* `json` is written as exactly `want`, and read back as the document `read`. */
static void writes_read(const char* json, unsigned flags, const char* want,
                        const char* read, const char* what) {
    static char buf[OUT_MAX];

    writes(json, flags, want, CF_FALSE, what);
    if (encode(json, flags, buf, sizeof buf, NULL)) {
        round_trip(read, buf, what);
    }
}

/* "#text", the first of its table: the other values are attributes. */
static void test_text(void) {
    writes_read("{\"conn\":{\"#text\":\"host\",\"driver\":\"pg\"},\"z\":\"1\"}", 0u,
                "<config>\n"
                "  <conn driver=\"pg\">host</conn>\n"
                "  <z>1</z>\n"
                "</config>\n",
                "{\"conn\":{\"driver\":\"pg\",\"#text\":\"host\"},\"z\":\"1\"}",
                "text beside an attribute");
    writes_read(
        "{\"c\":{\"#text\":\"a<b&c>\\r\\n d\",\"q\":\"<&>\\\"'\\r\\n\\t\","
        "\"e\":\"\",\"s\":\" x \",\"n\":null,\"i\":7,\"xml:lang\":\"en\"}}",
        0u,
        "<config>\n"
        "  <c q=\"&lt;&amp;&gt;&quot;'&#13;&#10;&#9;\" e=\"\" s=\" x \" n=\"null\""
        " i=\"7\" xml:lang=\"en\">a&lt;b&amp;c&gt;&#13;\n d</c>\n"
        "</config>\n",
        "{\"c\":{\"q\":\"<&>\\\"'\\r\\n\\t\",\"e\":\"\",\"s\":\" x \","
        "\"n\":\"null\",\"i\":\"7\",\"xml:lang\":\"en\",\"#text\":\"a<b&c>\\r\\n d\"}}",
        "attributes in their order, escaped");
    writes_read("{\"p\":[{\"#text\":\"a\",\"w\":\"1\"},{\"#text\":\"b\",\"w\":\"2\"}]}",
                CF_ENCODE_COMPACT, "<config><p w=\"1\">a</p><p w=\"2\">b</p></config>",
                "{\"p\":[{\"w\":\"1\",\"#text\":\"a\"},{\"w\":\"2\",\"#text\":\"b\"}]}",
                "in an array, compact");
    writes_read("{\"#text\":\"t\",\"a\":\"1\"}", 0u, "<config a=\"1\">t</config>\n",
                "{\"a\":\"1\",\"#text\":\"t\"}", "at the root");
    writes_read("{\"c\":{\"#text\":\"${t}\",\"d\":\"${a}\"}}", CF_ENCODE_ESCAPE_REFS,
                "<config>\n  <c d=\"$${a}\">$${t}</c>\n</config>\n",
                "{\"c\":{\"d\":\"$${a}\",\"#text\":\"$${t}\"}}",
                "references escaped in an attribute and beside it");
    writes("{\"xml:space\":\"x\"}", 0u,
           "<config>\n  <xml:space>x</xml:space>\n</config>\n", CF_TRUE,
           "xml needs no declaration");
}

/* D-311: a declaration is an attribute of its table, before the table's other members,
   and a name's prefix is one that an open element declares. */
static void test_prefixes(void) {
    writes("{\"xmlns:p\":\"u<\",\"p:port\":\"1\",\"l\":[\"1\",\"2\"]}", 0u,
           "<config xmlns:p=\"u&lt;\">\n"
           "  <p:port>1</p:port>\n"
           "  <l>1</l>\n"
           "  <l>2</l>\n"
           "</config>\n",
           CF_TRUE, "at the root, a value");
    writes("{\"xmlns\":\"\",\"a\":{\"xmlns\":\" d \",\"xmlns:q\":\"v\"}}",
           CF_ENCODE_COMPACT,
           "<config xmlns=\"\"><a xmlns=\" d \" xmlns:q=\"v\"></a></config>", CF_TRUE,
           "a namespace without a prefix, and declarations alone");
    writes(
        "{\"p:t\":{\"xmlns:p\":\"u\",\"p:a\":{\"p:b\":\"1\"},\"p:l\":[\"1\",\"2\"]}}",
        CF_ENCODE_COMPACT,
        "<config><p:t xmlns:p=\"u\"><p:a><p:b>1</p:b></p:a><p:l>1</p:l><p:l>2</p:l>"
        "</p:t></config>",
        CF_TRUE, "a table that declares its own prefix");
    writes("{\"p:m\":[{\"xmlns:p\":\"u\",\"p:a\":\"1\"},{\"xmlns:p\":\"v\"}]}",
           CF_ENCODE_COMPACT,
           "<config><p:m xmlns:p=\"u\"><p:a>1</p:a></p:m><p:m xmlns:p=\"v\"></p:m>"
           "</config>",
           CF_TRUE, "each table of a list declares it");
    writes_read(
        "{\"p:c\":{\"#text\":\"x\",\"xmlns:p\":\"u\",\"p:d\":\"1\"}}",
        CF_ENCODE_COMPACT, "<config><p:c xmlns:p=\"u\" p:d=\"1\">x</p:c></config>",
        "{\"p:c\":{\"xmlns:p\":\"u\",\"p:d\":\"1\",\"#text\":\"x\"}}", "beside a text");
    writes("{\"xmlns:p\":\"u\",\"a\":{\"xmlns:p\":\"v\"},\"p:b\":\"1\"}",
           CF_ENCODE_COMPACT,
           "<config xmlns:p=\"u\"><a xmlns:p=\"v\"></a><p:b>1</p:b></config>", CF_TRUE,
           "declared again below, and still declared after it");

    refused("{\"p:a\":\"1\"}", "a value's prefix");
    refused("{\"p:a\":{\"b\":\"1\"}}", "a table's prefix");
    refused("{\"p:a\":{\"xmlns:q\":\"u\"}}", "a table that declares another");
    refused("{\"p:a\":{\"b\":{\"xmlns:p\":\"u\"}}}", "declared too deep");
    refused("{\"p:a\":[\"1\",\"2\"]}", "a list's prefix");
    refused("{\"p:a\":[{\"xmlns:p\":\"u\"},{\"b\":\"1\"}]}",
            "the second table's prefix");
    refused("{\"a\":{\"xmlns:p\":\"u\"},\"p:b\":\"1\"}",
            "a prefix whose element has ended");
    refused("{\"xmlns:pq\":\"u\",\"p:b\":\"1\"}", "a prefix that begins another");
    refused("{\"c\":{\"#text\":\"x\",\"p:d\":\"1\"}}", "an attribute's prefix");
    refused("{\"a\":\"1\",\"xmlns:p\":\"u\"}", "a declaration after a value");
    refused("{\"c\":{\"xmlns:p\":\"u\",\"#text\":\"x\"}}", "#text after a declaration");
    refused("{\"xmlns:p\":\"\"}", "a prefix declared as nothing");
    refused("{\"xmlns:\":\"u\"}", "a declaration of no prefix");
    refused("{\"xmlns:xmlns\":\"u\"}", "xmlns declared");
    refused("{\"xmlns:a:b\":\"u\"}", "two colons in a declaration");
    refused("{\"xmlns:p\":\"\\u0001\"}", "a declaration's character");
    refused("{\"xmlns:p\":{\"a\":\"1\"}}", "a declaration that is a table");
    refused("{\"xmlns:p\":[\"1\",\"2\"]}", "a declaration that is a list");
}

static void test_refusals(void) {
    refused("{\"a b\":\"1\"}", "a name with a blank");
    refused("{\"\":\"1\"}", "an empty name");
    refused("{\"1a\":\"1\"}", "a name that begins with a digit");
    refused("{\"-a\":\"1\"}", "a name that begins with a hyphen");
    refused("{\"a<\":\"1\"}", "a name with markup");
    refused("{\"#a\":\"1\"}", "a name that is not #text");
    refused("{\"xml:\":\"u\"}", "a prefix with no name");
    refused("{\"xml:a:b\":\"u\"}", "two colons");
    refused("{\"a b\":{\"c\":\"1\"}}", "a table's name");
    refused("{\"a b\":[\"1\",\"2\"]}", "an array's name");
    refused("{\"#text\":{\"c\":\"1\"}}", "#text for a table");
    refused("{\"a\":\" x\"}", "a blank before");
    refused("{\"a\":\"x \"}", "a blank after");
    refused("{\"a\":\"x\\n\"}", "a line feed after");
    refused("{\"a\":\"\\tx\"}", "a tab before");
    refused("{\"a\":\"x\\r\"}", "a carriage return after");
    refused("{\"a\":\" \"}", "a blank alone");
    refused("{\"a\":\"\\u0001\"}", "a control character");
    refused("{\"a\":\"x\\u0000y\"}", "a NUL");
    refused("{\"a\":\"\\ufffe\"}", "U+FFFE");
    refused("{\"a\":[[\"1\",\"2\"],[\"3\",\"4\"]]}", "an array in an array");
    refused("{\"a\":[]}", "an empty array");
    refused("{\"a\":[\"1\"]}", "an array of one element");
    refused("{\"a\":[{\"b\":\"1\"}]}", "an array of one table");
    refused("{\"a\":{}}", "an empty table");
    refused("{\"a\":[{},{}]}", "empty tables in an array");
    refused("{\"c\":{\"#text\":\"x\"}}", "#text alone");
    refused("{\"c\":{\"#text\":\"\",\"d\":\"1\"}}", "an empty #text");
    refused("{\"c\":{\"#text\":\" x\",\"d\":\"1\"}}", "#text with a blank");
    refused("{\"c\":{\"#text\":\"x\",\"d\":{\"e\":\"1\"}}}", "#text beside a table");
    refused("{\"c\":{\"#text\":\"x\",\"d\":[\"1\",\"2\"]}}", "#text beside an array");
    refused("{\"c\":{\"d\":\"1\",\"#text\":\"x\"}}", "#text after another value");
    refused("{\"c\":{\"#text\":\"x\",\"d\":\"\\u0001\"}}", "an attribute's character");
}

/* `tables` tables below the document, one in the other, the last holding a
   value; names of `len` bytes. */
static void nested(char* out, int tables, int len) {
    int i;
    int j;

    *out++ = '{';
    for (i = 0; i < tables; ++i) {
        *out++ = '"';
        for (j = 0; j < len; ++j) {
            *out++ = 'a';
        }
        memcpy(out, "\":{", 3);
        out += 3;
    }
    memcpy(out, "\"k\":\"1\"", 7);
    out += 7;
    for (i = 0; i <= tables; ++i) {
        *out++ = '}';
    }
    *out = '\0';
}

/* What the reader has no room for is not written. */
static void test_limits(void) {
    static char json[CF_KEY_MAX * 2 + 1024];
    static char buf[OUT_MAX * 2];

    /* The document and the value are elements too. */
    nested(json, CF_MAX_DEPTH - 2, 1);
    check(encode(json, 0u, buf, sizeof buf, NULL), "the deepest the reader takes");
    round_trip(json, buf, "the deepest the reader takes");
    nested(json, CF_MAX_DEPTH - 1, 1);
    check(!encode(json, 0u, buf, sizeof buf, NULL), "one element deeper");

    nested(json, 1, CF_KEY_MAX + 1);
    check(!encode(json, 0u, buf, sizeof buf, NULL), "names past the key's length");
}

/* The document `json` as a configuration. */
static cf_config* load(const char* json) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    if (!spill("cf_xml_emit.json", json)) {
        cf_builder_abort(b);
        return NULL;
    }
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_xml_emit.json", NULL, 0);
    c = cf_builder_create(b, &err);
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    return c;
}

/* cf_emit refuses `json` and says which `key`. */
static void emit_refused(const char* json, const char* key, const char* what) {
    static char buf[OUT_MAX];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = load(json);

    check(c != NULL, what);
    if (c == NULL) {
        return;
    }
    check(cf_emit(c, "xml", CF_EMIT_ALL, 0, buf, sizeof buf, &err) == 0 &&
              buf[0] == '\0',
          what);
    has(err.message, key, what);
    cf_config_free(c);
}

/* Of a configuration's names the writer refuses those that begin with a digit or a
   hyphen, and a prefix that no table around them declares. */
static void test_emit_refusals(void) {
    emit_refused("{\"s\":{\"1a\":\"1\"}}", "'s.1a'", "a name, by its key");
    emit_refused("{\"s\":{\"-a\":{\"b\":\"1\"}}}", "'s.-a'", "a table, by its key");
    emit_refused("{\"s\":{\"p:a\":\"1\"}}", "'s.p:a'", "a prefix, by its key");
    emit_refused("{\"s\":{\"a\":\"x \"}}", "'s.a'", "a text, by its key");
    emit_refused("{\"s\":{\"a\":\"\\u0001\"}}", "'s.a'", "a character, by its key");
    emit_refused("{\"s\":{\"l\":[\"1\"]}}", "'s.l'", "one element, by its key");
    emit_refused("{\"s\":{\"l\":[[\"1\",\"2\"],[\"3\",\"4\"]]}}", "'s.l",
                 "an array in an array, by its key");
}

/* The keys of a configuration are sorted, so "p:a" is before "xmlns:p" there; and an
   attribute goes before the text that is written, with its "${" doubled all the same.
 */
static void test_emit_attributes(void) {
    static const char json[] =
        "{\"p:a\":\"1\",\"xmlns:p\":\"u\",\"a\":\"2\","
        "\"c\":{\"z\":\"$${z}\",\"y\":\"$${y}\",\"#text\":\"$${t}\"}}";
    static char buf[OUT_MAX];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = load(json);

    check(c != NULL, "prefixes and attributes in a configuration");
    if (c == NULL) {
        return;
    }
    check(cf_emit(c, "xml", CF_EMIT_ALL, 0, buf, sizeof buf, &err) != 0, err.message);
    check_text(buf,
               "<config xmlns:p=\"u\">\n"
               "  <a>2</a>\n"
               "  <p:a>1</p:a>\n"
               "  <c y=\"$${y}\" z=\"$${z}\">$${t}</c>\n"
               "</config>\n",
               "the declaration first, each reference doubled once");
    cf_config_free(c);
}

static void test_emit(void) {
    static const char json[] =
        "{\"b\":\"$${lit}\",\"a\":{\"n\":3,\"t\":true,\"l\":[\"x\",\"y\"]},"
        "\"u\":[{\"h\":\"1\"},{\"h\":\"2 < 3\"}]}";
    static const char want[] = "<config>\n"
                               "  <b>$${lit}</b>\n"
                               "  <u>\n"
                               "    <h>1</h>\n"
                               "  </u>\n"
                               "  <u>\n"
                               "    <h>2 &lt; 3</h>\n"
                               "  </u>\n"
                               "  <a>\n"
                               "    <n>3</n>\n"
                               "    <t>true</t>\n"
                               "    <l>x</l>\n"
                               "    <l>y</l>\n"
                               "  </a>\n"
                               "</config>\n";
    static char       buf[OUT_MAX];
    cf_error          err = CF_ERROR_INIT;
    cf_config*        c   = load(json);
    cf_config*        back;
    cf_builder*       b;

    check(c != NULL, "the configuration builds");
    if (c == NULL) {
        return;
    }
    check(cf_emit(c, "xml", CF_EMIT_ALL, 0, buf, sizeof buf, &err) == strlen(want),
          "cf_emit writes it");
    check_text(buf, want, "values, then arrays, then tables");
    cf_config_free(c);
    check(spill("cf_xml_emit.xml", buf), "what was written, as a file");
    b = cf_build(NULL);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_xml_emit.xml", NULL, 0);
    back = cf_builder_create(b, &err);
    check(back != NULL, "and read");
    if (back != NULL) {
        check(strcmp(cf_get_text(back, "b", ""), "${lit}") == 0, "the reference kept");
        check(cf_get_int(back, "a.n", 0) == 3, "the number");
        check(cf_array_count(back, "a.l") == 2, "the list");
        check(strcmp(cf_get_text(back, "u.1.h", ""), "2 < 3") == 0, "a list of tables");
    }
    cf_config_free(back);
    remove("cf_xml_emit.xml");
    remove("cf_xml_emit.json");
}

#if CF_WITH_DOM
/* A tree is walked with each table's "#text" first, as the writer asks. */
static void test_dom(void) {
    static const char json[] =
        "{\"c\":{\"d\":\"1\",\"#text\":\"x\",\"e\":\"2\"},\"p\":[{\"w\":\"1\","
        "\"#text\":\"a\"},\"b\"],\"q:e\":{\"q:f\":\"1\",\"xmlns:r\":\"v\","
        "\"g\":\"2\",\"xmlns:q\":\"u\"}}";
    static char buf[OUT_MAX];
    cf_error    err = CF_ERROR_INIT;
    cf_blob     in;
    cf_sink     s;
    cf_dom*     dom;

    cf_blob_mem(&in, json, strlen(json), "doc.json");
    dom = cf_dom_read(cf_codec_by_name("json"), &in, NULL, &err);
    check(dom != NULL, "a tree");
    if (dom == NULL) {
        return;
    }
    cf_sink_init(&s, buf, sizeof buf);
    check(cf_dom_write(dom, cf_codec_by_name("xml"), &s, &err), "a tree is written");
    cf_sink_terminate(&s);
    check_text(buf,
               "<config>\n"
               "  <c d=\"1\" e=\"2\">x</c>\n"
               "  <p w=\"1\">a</p>\n"
               "  <p>b</p>\n"
               "  <q:e xmlns:r=\"v\" xmlns:q=\"u\">\n"
               "    <q:f>1</q:f>\n"
               "    <g>2</g>\n"
               "  </q:e>\n"
               "</config>\n",
               "\"#text\" and declarations wherever they stand in the tree");
    cf_dom_free(dom);
}
#endif

#endif /* CF_WITH_XML && CF_WITH_EMIT && CF_WITH_JSON */

int main(void) {
#if CF_WITH_XML && CF_WITH_EMIT && CF_WITH_JSON
    test_bytes();
    test_text();
    test_prefixes();
    test_refusals();
    test_limits();
    test_emit_refusals();
    test_emit_attributes();
    test_emit();
#if CF_WITH_DOM
    test_dom();
#endif
#else
    printf("no XML writer, or no JSON to feed it, in this build\n");
#endif
    return cf_test_done();
}
