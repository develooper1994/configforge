/*
 * test_xml_text.c - XML's own reader (D-306), byte by byte: the events of a
 * document as text, with a sink that has work memory and with one that has
 * none, and where each refusal is.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_XML

/* What a document gave: "{", "[", "}" and "name=value", a space after each. */
typedef struct trace {
    char   text[8192];
    size_t n;
    char   room[2048];
    void*  work[32];
    size_t nwork;
    size_t places; /* of the values, one number of them all */
} trace;

static void put(trace* t, const char* p, size_t n) {
    if (n < sizeof t->text - t->n) {
        memcpy(t->text + t->n, p, n);
        t->n += n;
        t->text[t->n] = '\0';
    }
}

static void put_name(trace* t, const char* name, size_t n, const char* mark) {
    if (name != NULL) {
        put(t, name, n);
    }
    put(t, mark, strlen(mark));
}

static cf_bool on_table(void* ctx, const char* name, size_t n) {
    put_name((trace*)ctx, name, n, "{ ");
    return CF_TRUE;
}

static cf_bool on_array(void* ctx, const char* name, size_t n) {
    put_name((trace*)ctx, name, n, "[ ");
    return CF_TRUE;
}

static cf_bool on_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool is_text, const cf_loc* at) {
    trace* t = (trace*)ctx;

    t->places =
        ((t->places & 0xFFFFFFu) * 31u) + ((size_t)at->line * 1000u) + (size_t)at->col;
    check(is_text != CF_FALSE && v->type == CF_TYPE_TEXT, "every value is text");
    put_name(t, name, n, "=");
    put(t, v->u.t.p, v->u.t.n);
    put(t, " ", 1);
    return CF_TRUE;
}

static cf_bool on_end(void* ctx) {
    put((trace*)ctx, "} ", 2);
    return CF_TRUE;
}

static char* room_text(void* ctx, size_t n) {
    trace* t = (trace*)ctx;

    return (n <= sizeof t->room) ? t->room : NULL;
}

static void* room_work(void* ctx, size_t n) {
    trace* t = (trace*)ctx;
    void*  p;

    if (t->nwork == sizeof t->work / sizeof t->work[0]) {
        return NULL;
    }
    p = malloc((n != 0u) ? n : 1u);
    if (p != NULL) {
        t->work[t->nwork] = p;
        ++t->nwork;
    }
    return p;
}

static trace g_trace;

static cf_bool decode(const char* doc, size_t n, cf_bool work, cf_error* err) {
    const cf_codec* codec = cf_codec_by_name("xml");
    cf_doc_sink     out;
    cf_blob         in;
    char*           exact = (char*)malloc((n != 0u) ? n : 1u);
    cf_bool         ok;

    check(codec != NULL && exact != NULL, "the reader and room for the document");
    if (codec == NULL || exact == NULL) {
        free(exact);
        return CF_FALSE;
    }
    memcpy(exact, doc, n); /* so that a byte read past the end is seen */
    memset(&g_trace, 0, sizeof g_trace);
    memset(&out, 0, sizeof out);
    memset(&in, 0, sizeof in);
    in.p             = exact;
    in.n             = n;
    in.name          = "d";
    out.size         = sizeof out;
    out.ctx          = &g_trace;
    out.begin_table  = on_table;
    out.begin_array  = on_array;
    out.scalar       = on_scalar;
    out.end          = on_end;
    out.reserve_text = room_text;
    out.reserve_work = work ? room_work : NULL;
    ok               = cf_codec_decode(codec, &in, &out, err);
    while (g_trace.nwork > 0u) {
        --g_trace.nwork;
        free(g_trace.work[g_trace.nwork]);
    }
    free(exact);
    return ok;
}

/* With work memory, and from `least` 0 on without it too. */
static void gives_from(int least, const char* doc, const char* want) {
    int work;

    for (work = least; work < 2; ++work) {
        cf_error err = CF_ERROR_INIT;

        check(decode(doc, strlen(doc), work ? CF_TRUE : CF_FALSE, &err), err.message);
        check_text(g_trace.text, want, doc);
        cf_error_clear(&err);
    }
}

static void gives(const char* doc, const char* want) {
    gives_from(0, doc, want);
}

static void test_values(void) {
    gives("<c><a> x  y </a></c>", "{ a=x  y } ");
    gives("<c><a>1</a>\n<b/>\n<d></d><e> \n </e></c>", "{ a=1 b= d= e= } ");
    gives("<c><a>&lt;&gt;&amp;&quot;&apos;</a></c>", "{ a=<>&\"' } ");
    gives("<c><a>&#65;&#x42;&#x20AC;&#x1F600;</a></c>",
          "{ a=AB\xE2\x82\xAC\xF0\x9F\x98\x80 } ");
    gives("<c><a>x&amp;y</a></c>", "{ a=x&y } ");
    gives("<c><a>1\r\n2\r3\n4</a></c>", "{ a=1\n2\n3\n4 } ");
    gives("<c><a>x<!-- - -->y<?p q?>z</a></c>", "{ a=xyz } ");
    gives("<c><a><![CDATA[<x>&amp;]]]]><![CDATA[>]]></a></c>", "{ a=<x>&amp;]]> } ");
    gives("<c><a>p <![CDATA[ q\r\nr ]]> s</a></c>", "{ a=p  q\nr  s } ");
    gives("<c><a>] ]] ]</a></c>", "{ a=] ]] ] } ");
    /* A blank by its number is as blank as the others at an end. */
    gives("<c><a>&#32;x&#10;</a></c>", "{ a=x } ");
    gives("<c><a>\xEF\xBC\x81</a></c>", "{ a=\xEF\xBC\x81 } ");
}

static void test_attributes(void) {
    gives("<c a='1' b = \"2\"\n\td='\"'/>", "{ a=1 b=2 d=\" } ");
    gives("<c a=' x\ty\r\nz '/>", "{ a= x y z  } ");
    gives("<c a='&#10;&lt;>'/>", "{ a=\n<> } ");
    gives("<c><s p='1' q=''></s></c>", "{ s{ p=1 q= } } ");
    gives("<c><s p='1'><t>2</t></s></c>", "{ s{ p=1 t=2 } } ");
    gives("<?xml version='1.0' encoding='utf-8' standalone='yes' ?>\n<!--c--><?p?>"
          "<c \xC3\xA9='1'/>\n<!--d--> <?p?>\n",
          "{ \xC3\xA9=1 } ");
}

static void test_lists(void) {
    gives("<c><l>1</l><l>2</l><m>3</m></c>", "{ l[ =1 =2 } m=3 } ");
    gives("<c><m>3</m><l>1</l><!-- --> <l/></c>", "{ m=3 l[ =1 = } } ");
    /* A value first and a table after it, and the other way around. */
    gives("<c><l>1</l><l><x>2</x></l><l y='3'/></c>", "{ l[ =1 { x=2 } { y=3 } } } ");
    gives("<c><l><x>2</x></l><l>1</l></c>", "{ l[ { x=2 } =1 } } ");
    gives("<c><l y='3'/><l/></c>", "{ l[ { y=3 } = } } ");
    /* One alone is none. */
    gives("<c><l><x>2</x></l><k>1</k></c>", "{ l{ x=2 } k=1 } ");
    /* A list in a list's tables, each of which is asked for itself. */
    gives("<c><s><t><u>1</u></t><t><u>2</u></t></s><s><t><u>3</u></t></s></c>",
          "{ s[ { t[ { u=1 } { u=2 } } } { t{ u=3 } } } } ");
    gives("<c><a><b><d><e>1</e></d><d q='2'/></b><b z='1'/></a><f><g>1</g></f></c>",
          "{ a{ b[ { d[ { e=1 } { q=2 } } } { z=1 } } } f{ g=1 } } ");
    /* What looks like a tag and is none, between the two. */
    gives("<c><l><x>1</x></l><!-- <l> --><?l </l>?><l><x><![CDATA[</l>]]></x></l></c>",
          "{ l[ { x=1 } { x=</l> } } } ");
    gives("<c><l a='>' b=\"'/>\"/><l a='/l>'/></c>",
          "{ l[ { a=> b='/> } { a=/l> } } } ");
}

/* More names in one element than the reader has room for by itself: with work memory it
   asks for more, and without it says so. */
static void test_many_notes(void) {
    cf_error    err = CF_ERROR_INIT;
    static char doc[8192];
    static char want[8192];
    int         i;
    char*       d = doc;
    char*       w = want;

    d += sprintf(d, "<c><o>");
    w += sprintf(w, "{ o[ { ");
    for (i = 0; i < 150; ++i) {
        if ((i % 3) == 1) {
            d += sprintf(d, "<t%d><x>1</x></t%d><t%d y='2'/>", i, i, i);
            w += sprintf(w, "t%d[ { x=1 } { y=2 } } ", i);
        } else {
            d += sprintf(d, "<t%d><x>1</x></t%d>", i, i);
            w += sprintf(w, "t%d{ x=1 } ", i);
        }
    }
    sprintf(d, "</o><o>1</o></c>");
    sprintf(w, "} =1 } } ");
    gives_from(1, doc, want);
    check(!decode(doc, strlen(doc), CF_FALSE, &err) && err.reason == CF_REASON_STORAGE,
          "too many names for a sink that lends no memory");
    cf_error_clear(&err);
}

/* Few names and many tables, one in the other: without work memory the notes of the
   look ahead run out, and what comes after them is looked at again. */
static void test_look_again(void) {
    static char doc[8192];
    static char want[8192];
    int         i;
    char*       d = doc;
    char*       w = want;

    d += sprintf(d, "<c><o>");
    w += sprintf(w, "{ o[ { t[ ");
    for (i = 0; i < 100; ++i) {
        d += sprintf(d, "<t><u v='1'/>%s</t>", ((i % 3) == 1) ? "<u v='2'/>" : "");
        w += sprintf(w, "%s",
                     ((i % 3) == 1) ? "{ u[ { v=1 } { v=2 } } } " : "{ u{ v=1 } } ");
    }
    sprintf(d, "</o><o/></c>");
    sprintf(w, "} } = } } ");
    gives(doc, want);
}

static void bad(const char* doc, size_t n, int reason, unsigned line, unsigned col) {
    int work;

    for (work = 0; work < 2; ++work) {
        cf_error err = CF_ERROR_INIT;

        check(!decode(doc, n, work ? CF_TRUE : CF_FALSE, &err), doc);
        if (err.reason != reason || err.where.line != line || err.where.col != col) {
            printf("  %.60s: %s at %u:%u, %s\n", doc, cf_reason_name(err.reason),
                   err.where.line, err.where.col, err.message);
        }
        check(err.reason == reason, "its reason");
        check(err.where.line == line && err.where.col == col, "its place");
        cf_error_clear(&err);
    }
}

#define BAD(doc, reason, line, col) bad(doc, sizeof(doc) - 1u, reason, line, col)

static void test_refused(void) {
    BAD("", CF_REASON_EMPTY, 1, 1);
    BAD("  \n ", CF_REASON_TRUNCATED, 2, 2);
    BAD("x", CF_REASON_SYNTAX, 1, 1);
    BAD("<c>", CF_REASON_TRUNCATED, 1, 4);
    BAD("<c", CF_REASON_TRUNCATED, 1, 3);
    BAD("<", CF_REASON_TRUNCATED, 1, 1);
    BAD("<c a", CF_REASON_TRUNCATED, 1, 5);
    BAD("<c a='1", CF_REASON_TRUNCATED, 1, 8);
    BAD("<c a=1/>", CF_REASON_SYNTAX, 1, 6);
    BAD("<c a='1'b='2'/>", CF_REASON_SYNTAX, 1, 9);
    BAD("<c a='<'/>", CF_REASON_SYNTAX, 1, 7);
    BAD("<c a='1' a='2'/>", CF_REASON_DUPLICATE_KEY, 1, 10);
    BAD("<c / >", CF_REASON_SYNTAX, 1, 4);
    BAD("<c/><d/>", CF_REASON_TRAILING, 1, 5);
    BAD("<c/>x", CF_REASON_TRAILING, 1, 5);
    BAD("<c></d>", CF_REASON_SYNTAX, 1, 4);
    BAD("<c></cc>", CF_REASON_SYNTAX, 1, 4);
    BAD("<c></c x>", CF_REASON_SYNTAX, 1, 8);
    BAD("</c>", CF_REASON_SYNTAX, 1, 1);
    BAD("<1c/>", CF_REASON_SYNTAX, 1, 2);
    BAD("<c>\n<a>&x;</a></c>", CF_REASON_SYNTAX, 2, 4);
    BAD("<c><a>&#0;</a></c>", CF_REASON_SYNTAX, 1, 7);
    BAD("<c><a>&#xD800;</a></c>", CF_REASON_SYNTAX, 1, 7);
    BAD("<c><a>&#x110000;</a></c>", CF_REASON_SYNTAX, 1, 7);
    BAD("<c><a>&#99999999999999999999;</a></c>", CF_REASON_SYNTAX, 1, 7);
    BAD("<c><a>&#;</a></c>", CF_REASON_SYNTAX, 1, 7);
    BAD("<c><a>]]></a></c>", CF_REASON_SYNTAX, 1, 7);
    BAD("<c><a>\x01</a></c>", CF_REASON_SYNTAX, 1, 7);
    BAD("<c><a>\0</a></c>", CF_REASON_SYNTAX, 1, 7);
    BAD("<c><a>12345678\xEF\xBF\xBE</a></c>", CF_REASON_SYNTAX, 1, 15);
    BAD("<c><!-- a -- b --></c>", CF_REASON_SYNTAX, 1, 13);
    BAD("<c><!-- a", CF_REASON_TRUNCATED, 1, 8);
    BAD("<c><![CDATA[x", CF_REASON_TRUNCATED, 1, 13);
    BAD("<c><?xml v?></c>", CF_REASON_SYNTAX, 1, 4);
    BAD(" <?xml version='1.0'?><c/>", CF_REASON_SYNTAX, 1, 2);
    BAD("<?xml version='1.0' standalone='1'?><c/>", CF_REASON_SYNTAX, 1, 35);
    BAD("<c><a>\xFF</a></c>", CF_REASON_ENCODING, 1, 7);
}

static void test_encodings(void) {
    static const char latin5[] = "<?xml version='1.0' encoding='ISO-8859-9'?>"
                                 "<c><a>\xFE\xE9</a></c>";
    static const char ascii[]  = "<?xml version='1.0' encoding='us-ascii'?><c a='1'/>";
    static const char high[]   = "<?xml version='1.0' encoding='US-ASCII'?>"
                                 "<c a='\xC3\xA9'/>";
    static const char none[]   = "<?xml version='1.0' encoding='x-no-such'?><c/>";
    static const char wrong[]  = "<?xml version='1.0' encoding='UTF-16'?><c/>";
    static const char text[]   = "<?xml version='1.0' encoding='UTF-16'?><c a='1'/>";
    static const char zero[] = "<?xml version='1.0' encoding='UTF-8\0\0}'?><c a='1'/>";
    static const char odd[]  = "<?xml version='1.0' encoding='UTF-8 '?><c a='1'/>";
    char              wide[2u * sizeof text + 2u];
    int               kind;

    gives_from(1, latin5, "{ a=\xC5\x9F\xC3\xA9 } ");
    gives(ascii, "{ a=1 } ");
    gives("\xEF\xBB\xBF<c a='1'/>", "{ a=1 } ");
    bad(high, sizeof high - 1u, CF_REASON_ENCODING, 1, 48);
    bad(none, sizeof none - 1u, CF_REASON_ENCODING, 1, 43);
    bad(wrong, sizeof wrong - 1u, CF_REASON_ENCODING, 1, 40);
    /* a name goes on to its quote, past a zero byte too */
    bad(zero, sizeof zero - 1u, CF_REASON_ENCODING, 1, 20);
    bad(odd, sizeof odd - 1u, CF_REASON_ENCODING, 1, 20);
    /* UTF-16 in either order, with a mark and without. */
    for (kind = 0; kind < 4; ++kind) {
        const size_t mark = ((kind & 1) != 0) ? 2u : 0u;
        const size_t low  = ((kind & 2) != 0) ? 1u : 0u;
        cf_error     err  = CF_ERROR_INIT;
        size_t       i;

        memset(wide, 0, sizeof wide);
        if (mark != 0u) {
            wide[low]      = '\xFF';
            wide[1u - low] = '\xFE';
        }
        for (i = 0; i + 1u < sizeof text; ++i) {
            wide[mark + 2u * i + low] = text[i];
        }
        check(decode(wide, mark + 2u * (sizeof text - 1u), CF_TRUE, &err), err.message);
        check_text(g_trace.text, "{ a=1 } ", "a document in UTF-16");
        cf_error_clear(&err);
    }
}

/* Every beginning of a document is refused, and none is read past its end. */
static void cut(const char* doc, size_t len) {
    cf_error whole = CF_ERROR_INIT;
    size_t   n;

    check(decode(doc, len, CF_TRUE, &whole), whole.message);
    cf_error_clear(&whole);
    for (n = 0; n < len; ++n) {
        cf_error err = CF_ERROR_INIT;

        check(!decode(doc, n, (n & 1u) != 0u ? CF_TRUE : CF_FALSE, &err),
              "a document that is cut is refused");
        check(err.reason == CF_REASON_TRUNCATED || err.reason == CF_REASON_EMPTY ||
                  err.reason == CF_REASON_ENCODING,
              err.message);
        cf_error_clear(&err);
    }
}

static void test_cut(void) {
    static const char doc[] =
        "<?xml version='1.0' encoding='UTF-8'?><!--c--><c a='&#65;'><?p q?>"
        "<l><x>&amp;\r\n</x></l><l y=\"2\"/><t><![CDATA[z]]>\xE2\x82\xAC</t></c>";
    static const char named[] =
        "<!DOCTYPE p:c PUBLIC '-//a' \"b>c\" ><p:c p:a='1' xmlns:p='u'><p:s "
        "q:b='2' xmlns:q='u'>t</p:s><p:s/></p:c>";

    cut(doc, sizeof doc - 1u);
    cut(named, sizeof named - 1u);
}

/* What is read at once: long runs of blanks and their lines, references one after
   another, and names past those that are asked one by one. */
static void test_runs(void) {
    /* A table's text after a child whose value was gathered and waits. */
    gives("<c><a>&lt;x</a>&#32;&#32;<a>&#65;&amp;&#x42;</a>\r\n                    "
          "<b/></c>",
          "{ a[ =<x =A&B } b= } ");
    gives(
        "<c><a>\n                    \n\t\t\t x&#10;&#10;y\n                 </a></c>",
        "{ a=x\n\ny } ");
    BAD("<c><a>\n \t \n\n                    \r\n  \n                 &x;</a></c>",
        CF_REASON_SYNTAX, 6, 18);
    BAD("<c\n\n                  \n   a='1'\n\n      1/>", CF_REASON_SYNTAX, 6, 7);
    BAD("<c><a>&lt;&gt;&quot</a></c>", CF_REASON_SYNTAX, 1, 15);
    BAD("<c><a>&apos;&apos", CF_REASON_TRUNCATED, 1, 13);
    BAD("<c><a>&lt", CF_REASON_TRUNCATED, 1, 7);
    BAD("<c><a>&#x1g;</a></c>", CF_REASON_SYNTAX, 1, 7);
    BAD("<c><a>&#4294967361;</a></c>", CF_REASON_SYNTAX, 1, 7);
    BAD("<c a='1' b='' d='' e='' f='' g='' h='' i='' j='' k='' l='' b=''/>",
        CF_REASON_DUPLICATE_KEY, 1, 60);
    BAD("<c><a/><b/><d/><e/><f/><g/><h/><i/><j/><k/><l/><d/></c>", CF_REASON_STRUCTURE,
        1, 48);
    BAD("<c><\xC2\xB7/></c>", CF_REASON_SYNTAX, 1, 5);
}

/* Refused as `reason` at the place, the message naming `says`. */
static void says(const char* doc, int reason, unsigned line, unsigned col,
                 const char* said) {
    cf_error err = CF_ERROR_INIT;

    bad(doc, strlen(doc), reason, line, col);
    check(!decode(doc, strlen(doc), CF_TRUE, &err), doc);
    has(err.message, said, doc);
    cf_error_clear(&err);
}

static void test_prefixes(void) {
    gives("<c xmlns:p='u'><p:x>1</p:x></c>", "{ xmlns:p=u p:x=1 } ");
    gives("<c p:a='1' xmlns:p='u'/>", "{ p:a=1 xmlns:p=u } ");
    gives("<p:c p:b='2' xmlns:p='u'></p:c >", "{ p:b=2 xmlns:p=u } ");
    gives("<c><p:s p:a='1' xmlns:p='u'><p:t>1</p:t></p:s></c>",
          "{ p:s{ p:a=1 xmlns:p=u p:t=1 } } ");
    gives("<c><p:s xmlns:p='u'/></c>", "{ p:s{ xmlns:p=u } } ");
    gives("<c xml:lang='en'><xml:x>1</xml:x></c>", "{ xml:lang=en xml:x=1 } ");
    gives("<c xmlns='d' xmlns:xml='x' xmlns:a='u' xmlns:b='u'><s a:k='1' b:k='2'/></c>",
          "{ xmlns=d xmlns:xml=x xmlns:a=u xmlns:b=u s{ a:k=1 b:k=2 } } ");
    gives("<c xmlns:a='u' xmlns:b='u'><a:l>1</a:l><b:l>2</b:l></c>",
          "{ xmlns:a=u xmlns:b=u a:l=1 b:l=2 } ");
    gives("<c xmlns:p='u'><p:l>1</p:l><p:l>2</p:l></c>", "{ xmlns:p=u p:l[ =1 =2 } } ");
    /* The look ahead takes a name with its prefix. */
    gives("<c xmlns:p='u'><p:l><x>1</x></p:l><p:l><x>2</x></p:l></c>",
          "{ xmlns:p=u p:l[ { x=1 } { x=2 } } } ");
    gives("<c xmlns:p='u'><s><p:l a='1'/><p:l p:a='2'/></s><s><p:m/></s></c>",
          "{ xmlns:p=u s[ { p:l[ { a=1 } { p:a=2 } } } { p:m= } } } ");
    gives("<c xmlns:p='u'><s><p:a q='1'/><p:b q='2'/><p:b/></s></c>",
          "{ xmlns:p=u s{ p:a{ q=1 } p:b[ { q=2 } = } } } ");
    gives("<c xmlns:p='u'><s xmlns:p='v'/><p:x>1</p:x></c>",
          "{ xmlns:p=u s{ xmlns:p=v } p:x=1 } ");
    gives("<c><\xC3\xA9:\xC3\xA9 xmlns:\xC3\xA9='u'/></c>",
          "{ \xC3\xA9:\xC3\xA9{ xmlns:\xC3\xA9=u } } ");
    /* A processing instruction's target is as it was. */
    gives("<c><?a:b:c x?></c>", "{ } ");

    says("<c><p:x/></c>", CF_REASON_SYNTAX, 1, 5, "declares (p:x)");
    says("<p:c/>", CF_REASON_SYNTAX, 1, 2, "declares (p:c)");
    says("<c p:a='1'/>", CF_REASON_SYNTAX, 1, 4, "declares (p:a)");
    says("<c>\n<s a='1'\n q:b='2'/></c>", CF_REASON_SYNTAX, 3, 2, "(q:b)");
    says("<c xmlns:p='u'><p:x q:y='1'></p:x></c>", CF_REASON_SYNTAX, 1, 21, "(q:y)");
    /* A prefix is not seen after its element has closed. */
    says("<c><s xmlns:p='u'/><p:x/></c>", CF_REASON_SYNTAX, 1, 21, "(p:x)");
    says("<c><s xmlns:p='u'></s><t p:a='1'/></c>", CF_REASON_SYNTAX, 1, 26, "(p:a)");
    /* found declared once, and its element ended: at the same depth, and in a list */
    says("<c><s xmlns:p='u'><p:x/></s><t><p:y/></t></c>", CF_REASON_SYNTAX, 1, 33,
         "(p:y)");
    says("<c><s xmlns:p='u'><p:x/><p:x/></s><s><p:x/></s></c>", CF_REASON_SYNTAX, 1, 39,
         "(p:x)");
    gives("<c><s xmlns:p='u'><p:x/></s><t xmlns:p='v'><p:y/></t></c>",
          "{ s{ xmlns:p=u p:x= } t{ xmlns:p=v p:y= } } ");
    /* A declaration is the whole prefix's. */
    says("<c xmlns:pq='u' xmlns:q='u'><p:x/></c>", CF_REASON_SYNTAX, 1, 30, "(p:x)");
    says("<a:b:c/>", CF_REASON_SYNTAX, 1, 2, "two colons (a:b:c)");
    says("<c xmlns:a:b='u'/>", CF_REASON_SYNTAX, 1, 4, "two colons");
    says("<:a/>", CF_REASON_SYNTAX, 1, 2, "empty side of its colon (:a)");
    says("<a:/>", CF_REASON_SYNTAX, 1, 2, "empty side of its colon (a:)");
    says("<c :a='1'/>", CF_REASON_SYNTAX, 1, 4, "empty side of its colon (:a)");
    says("<c a:='1'/>", CF_REASON_SYNTAX, 1, 4, "empty side of its colon (a:)");
    says("<c xmlns:='1'/>", CF_REASON_SYNTAX, 1, 4, "empty side of its colon");
    says("<c xmlns:p='u' p:1='1'/>", CF_REASON_SYNTAX, 1, 16, "(p:1)");
    says("<c xmlns:xmlns='u'/>", CF_REASON_SYNTAX, 1, 4, "xmlns:xmlns");
    says("<c xmlns:p=''/>", CF_REASON_SYNTAX, 1, 4, "nothing (xmlns:p)");
    says("<xmlns:c/>", CF_REASON_SYNTAX, 1, 2, "xmlns (xmlns:c)");
    says("<c><xmlns:a></xmlns:a></c>", CF_REASON_SYNTAX, 1, 5, "xmlns (xmlns:a)");
    says("<c xmlns:a='u' xmlns:b='u'><a:x></b:x></c>", CF_REASON_SYNTAX, 1, 33,
         "end tag");
    says("<c><a></a:b></c>", CF_REASON_SYNTAX, 1, 7, "end tag");
    BAD("<c xmlns:p='u'><p:x", CF_REASON_TRUNCATED, 1, 20);
    BAD("<c p:", CF_REASON_TRUNCATED, 1, 6);
}

static void test_doctype(void) {
    static const char* const read[] = {
        "<!DOCTYPE c><c a='1'/>",
        "<!DOCTYPE c ><c a='1'/>",
        ("<?xml version='1.0'?>\n<!--a-->\n<?p q?><!DOCTYPE\n\tc\r\n><!--b--> <?r?>\n"
         "<c a='1'/>"),
        "<!DOCTYPE c SYSTEM 'x.dtd'><c a='1'/>",
        "<!DOCTYPE c SYSTEM \"a>[<'b\" ><c a='1'/>",
        "<!DOCTYPE c PUBLIC \"-//A//DTD B 1.0//EN\" \"http://a/b.dtd\"><c a='1'/>",
        "<!DOCTYPE c\nPUBLIC\n'a b\r\n-()+,./:=?;!*#@$_%'\n''\n><c a='1'/>"};
    size_t i;

    for (i = 0; i < sizeof read / sizeof read[0]; ++i) {
        gives(read[i], "{ a=1 } ");
    }
    gives("<!DOCTYPE p:c SYSTEM ''><p:c xmlns:p='u'/>", "{ xmlns:p=u } ");

    says("<!DOCTYPE c [<!ENTITY x 'y'>]><c>&x;</c>", CF_REASON_UNSUPPORTED, 1, 1,
         "entities");
    says("<!DOCTYPE c[]><c/>", CF_REASON_UNSUPPORTED, 1, 1, "entities");
    says("<!DOCTYPE c SYSTEM 'a' []><c/>", CF_REASON_UNSUPPORTED, 1, 1, "entities");
    says("<!DOCTYPE c><!DOCTYPE c><c/>", CF_REASON_SYNTAX, 1, 13, "a second DOCTYPE");
    says("<c/><!DOCTYPE c>", CF_REASON_SYNTAX, 1, 5, "before the root");
    says("<c><!DOCTYPE c></c>", CF_REASON_SYNTAX, 1, 4, "before the root");
    says("<!DOCTYPE d><c/>", CF_REASON_SYNTAX, 1, 13, "DOCTYPE's (c)");
    says("<!DOCTYPE cc><c/>", CF_REASON_SYNTAX, 1, 14, "DOCTYPE's (c)");
    says("<!DOCTYPE c><cc/>", CF_REASON_SYNTAX, 1, 13, "DOCTYPE's (cc)");
    says("<!DOCTYPEc><c/>", CF_REASON_SYNTAX, 1, 10, "DOCTYPE");
    says("<!DOCTYPE ><c/>", CF_REASON_SYNTAX, 1, 11, "DOCTYPE");
    says("<!DOCTYPE 1><c/>", CF_REASON_SYNTAX, 1, 11, "DOCTYPE");
    says("<!DOCTYPE c x><c/>", CF_REASON_SYNTAX, 1, 13, "DOCTYPE");
    says("<!DOCTYPE c SYSTEM'a'><c/>", CF_REASON_SYNTAX, 1, 19, "DOCTYPE");
    says("<!DOCTYPE c SYSTEM><c/>", CF_REASON_SYNTAX, 1, 19, "DOCTYPE");
    says("<!DOCTYPE c SYSTEM a><c/>", CF_REASON_SYNTAX, 1, 20, "DOCTYPE");
    says("<!DOCTYPE c PUBLIC 'a'><c/>", CF_REASON_SYNTAX, 1, 23, "DOCTYPE");
    says("<!DOCTYPE c PUBLIC 'a''b'><c/>", CF_REASON_SYNTAX, 1, 23, "DOCTYPE");
    says("<!DOCTYPE c PUBLIC '<' 'b'><c/>", CF_REASON_SYNTAX, 1, 21,
         "public identifier");
    says("<!DOCTYPE c PUBLIC 'a\tb' 'c'><c/>", CF_REASON_SYNTAX, 1, 22,
         "public identifier");
    says("<!DOCTYPE c SYSTEM 'a' 'b'><c/>", CF_REASON_SYNTAX, 1, 24, "DOCTYPE");
    says("<!DOCTYPE c SYSTEM '\x01'><c/>", CF_REASON_SYNTAX, 1, 21, "character");
    BAD("<!DOCTYPE c", CF_REASON_TRUNCATED, 1, 12);
    BAD("<!DOCTYPE c SYSTEM 'a", CF_REASON_TRUNCATED, 1, 21);
    BAD("<!DOCTYPE c>", CF_REASON_TRUNCATED, 1, 13);
}

static void test_text_beside(void) {
    gives("<c><conn driver='pg'>host</conn></c>", "{ conn{ driver=pg #text=host } } ");
    gives("<c a='1'>t</c>", "{ a=1 #text=t } ");
    gives("<c><s a='1'>  x  y \n </s></c>", "{ s{ a=1 #text=x  y } } ");
    gives("<c><s a='1'>  \n </s></c>", "{ s{ a=1 } } ");
    gives("<c><s a='1'>&#32;&#10;<![CDATA[ ]]></s></c>", "{ s{ a=1 } } ");
    gives("<c><s a='1'>&#32;x&#32;</s></c>", "{ s{ a=1 #text=x } } ");
    gives("<c><s a='q&amp;r'>a &lt; b\r\nc</s></c>", "{ s{ a=q&r #text=a < b\nc } } ");
    gives("<c><s a='1'>x<!-- -->y<?p?><![CDATA[<z>]]></s></c>",
          "{ s{ a=1 #text=xy<z> } } ");
    gives("<c><s a='1'>&#65;&#66;</s><t>2</t></c>", "{ s{ a=1 #text=AB } t=2 } ");
    gives("<c><l a='1'>x</l><l>y</l><l/></c>", "{ l[ { a=1 #text=x } =y = } } ");
    gives("<c><l>y</l><l a='1'>x</l></c>", "{ l[ =y { a=1 #text=x } } } ");
    gives("<c><p w='1'>a</p><p w='2'>b</p><p w='3'/></c>",
          "{ p[ { w=1 #text=a } { w=2 #text=b } { w=3 } } } ");
    says("<c a='1'>t<x/></c>", CF_REASON_STRUCTURE, 1, 11, "beside child elements");
    says("<c><s a='1'><x/>t</s></c>", CF_REASON_STRUCTURE, 1, 18,
         "beside child elements");
    says("<c a='1'><x/>&#65;</c>", CF_REASON_STRUCTURE, 1, 19, "beside child elements");
    says("<c><a>1</a>t</c>", CF_REASON_STRUCTURE, 1, 13, "beside child elements");
}

/* The head of a Maven project and of a Spring one. */
static void test_heads(void) {
    gives("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
          "<project xmlns=\"urn:pom\"\n"
          "         xmlns:xsi=\"urn:xsi\"\n"
          "         xsi:schemaLocation=\"urn:pom http://x/maven-4.0.0.xsd\">\n"
          "  <modelVersion>4.0.0</modelVersion>\n"
          "  <groupId>a.b</groupId>\n"
          "</project>\n",
          "{ xmlns=urn:pom xmlns:xsi=urn:xsi "
          "xsi:schemaLocation=urn:pom http://x/maven-4.0.0.xsd modelVersion=4.0.0 "
          "groupId=a.b } ");
    gives("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
          "<beans xmlns=\"urn:beans\"\n"
          "       xmlns:xsi=\"urn:xsi\"\n"
          "       xmlns:context=\"urn:context\"\n"
          "       xsi:schemaLocation=\"urn:beans beans.xsd\">\n"
          "  <context:annotation-config/>\n"
          "  <bean id=\"a\" class=\"x.Y\"><property name=\"p\" value=\"1\"/></bean>\n"
          "</beans>\n",
          "{ xmlns=urn:beans xmlns:xsi=urn:xsi xmlns:context=urn:context "
          "xsi:schemaLocation=urn:beans beans.xsd context:annotation-config= "
          "bean{ id=a class=x.Y property{ name=p value=1 } } } ");
}

/* Many prefixed names, many declarations, and prefixes declared again level under
   level. A quadratic look for a declaration would not end here in time. */
static void test_many_prefixes(void) {
    static char doc[1024 * 1024];
    cf_error    err = CF_ERROR_INIT;
    char*       d   = doc;
    int         i;
    int         k;

    d += sprintf(d, "<c xmlns:p='u'>");
    for (i = 0; i < 10000; ++i) {
        d += sprintf(d, "<p:n%05d p:a='1'/>", i);
    }
    sprintf(d, "</c>");
    check(decode(doc, strlen(doc), CF_TRUE, &err), err.message);
    cf_error_clear(&err);
    check(!decode(doc, strlen(doc), CF_FALSE, &err) && err.reason == CF_REASON_STORAGE,
          "too many names for a sink that lends no memory");
    cf_error_clear(&err);

    d = doc;
    d += sprintf(d, "<c");
    for (i = 0; i < 10000; ++i) {
        d += sprintf(d, " xmlns:p%05d='u'", i);
    }
    d += sprintf(d, ">");
    for (i = 0; i < 10000; ++i) {
        d += sprintf(d, "<p%05d:a/>", i);
    }
    sprintf(d, "</c>");
    check(decode(doc, strlen(doc), CF_TRUE, &err), err.message);
    cf_error_clear(&err);
    sprintf(d, "<p99999:a/></c>");
    check(!decode(doc, strlen(doc), CF_TRUE, &err) && err.reason == CF_REASON_SYNTAX,
          "one more that none declares");
    cf_error_clear(&err);

    /* Each level declares p again and one of its own, past the few names too. */
    for (k = 0; k < 2; ++k) {
        d = doc;
        d += sprintf(d, "<c>");
        for (i = 0; i < CF_MAX_DEPTH - 2; ++i) {
            d += sprintf(
                d, "<p:s%d xmlns:p='u' xmlns:q%d='u'%s q0:a='1'>", i, i,
                ((i % 2) != 0) ? " a='' b='' c='' d='' e='' f='' g='' h='' i=''" : "");
        }
        d += sprintf(d, "<p:x q0:y='1' q%d:z='1'/>", CF_MAX_DEPTH - 3);
        for (i = CF_MAX_DEPTH - 3; i >= 0; --i) {
            d += sprintf(d, "</p:s%d>", i);
        }
        sprintf(d, (k == 0) ? "</c>" : "<q1:x/></c>");
        check(decode(doc, strlen(doc), CF_TRUE, &err) ==
                  ((k == 0) ? CF_TRUE : CF_FALSE),
              (k == 0) ? err.message : "a prefix after its element has closed");
        cf_error_clear(&err);
    }
}

/* One byte at a time. */
static size_t drip(void* ctx, char* buf, size_t cap, cf_error* err) {
    const char** p = (const char**)ctx;

    (void)err;
    if ((**p == '\0') || (cap == 0u)) {
        return 0u;
    }
    *buf = **p;
    ++*p;
    return 1u;
}

static void test_in_pieces(void) {
    const char* left = "<!DOCTYPE p:c PUBLIC 'a' 'b'><p:c xmlns:p='u' p:a='1'>t</p:c>";
    cf_doc_sink out;
    cf_feed     feed;
    cf_error    err = CF_ERROR_INIT;

    memset(&g_trace, 0, sizeof g_trace);
    memset(&out, 0, sizeof out);
    memset(&feed, 0, sizeof feed);
    out.size         = sizeof out;
    out.ctx          = &g_trace;
    out.begin_table  = on_table;
    out.begin_array  = on_array;
    out.scalar       = on_scalar;
    out.end          = on_end;
    out.reserve_text = room_text;
    out.reserve_work = room_work;
    feed.size        = sizeof feed;
    feed.read        = drip;
    feed.ctx         = (void*)&left;
    feed.name        = "d";
    check(cf_codec_decode_stream(cf_codec_by_name("xml"), &feed, &out, &err),
          err.message);
    check_text(g_trace.text, "{ xmlns:p=u p:a=1 #text=t } ", "a document in pieces");
    while (g_trace.nwork > 0u) {
        --g_trace.nwork;
        free(g_trace.work[g_trace.nwork]);
    }
    cf_error_clear(&err);
}

/* An element that is one piece of text is read in one step (D-306), and one whose end
   tag has a blank before its '>' is not: they give the same. A '~' is where that blank
   is. */
static void test_leaves(void) {
    static const char* const lines[] = {"<a>1</a~>\n",
                                        "<b>two words</b~>\n",
                                        "<b>3</b~>\n",
                                        "<c> 4</c~>\n",
                                        "<d>5 </d~>\n",
                                        "<e></e~>\n",
                                        "<f>&amp;6</f~>\n",
                                        "<g>7&#56;</g~>\n",
                                        "<h>a]b</h~>\n",
                                        "<i>a]]>b</i~>\n",
                                        "<j>x\ny</j~>\n",
                                        "<k>x\r\ny</k~>\n",
                                        "<l k='1'>8</l~>\n",
                                        "<m><n>9</n~>\n</m>\n",
                                        "<o>1<p>2</p~>\n</o>\n",
                                        "<q>\xc3\xa9</q~>\n",
                                        "<r>\x01</r~>\n",
                                        "<s>1</t~>\n",
                                        "<u>1</uu~>\n",
                                        "<uu>1</u~>\n",
                                        "<v>1<!-- c --></v~>\n",
                                        "<w><![CDATA[1]]></w~>\n",
                                        "<x:y>1</x:y~>\n",
                                        "text\n",
                                        "<z>\xef\xbf\xbe</z~>\n",
                                        "<a >1</a~>\n",
                                        "<aa>1</aa~>\n"};
    const size_t             count   = sizeof lines / sizeof lines[0];
    static trace             one_step;
    size_t                   i;
    int                      bad_ones = 0;

    for (i = 0; i < (count * count * count); ++i) {
        cf_bool  ok[2];
        int      reason[2];
        unsigned line[2];
        int      way;

        for (way = 0; way < 2; ++way) {
            const char* part[5];
            char        doc[256] = "";
            size_t      n        = 0;
            size_t      k;
            cf_error    err = CF_ERROR_INIT;

            part[0] = "<root>\n";
            part[1] = lines[i % count];
            part[2] = lines[(i / count) % count];
            part[3] = lines[i / (count * count)];
            part[4] = "</root>\n";
            for (k = 0; k < 5u; ++k) {
                const char* p = part[k];

                for (; *p != '\0'; ++p) {
                    if (*p != '~') {
                        doc[n++] = *p;
                    } else if (way != 0) {
                        doc[n++] = ' ';
                    } else {
                        /* no blank */
                    }
                }
            }
            ok[way]     = decode(doc, n, CF_TRUE, &err);
            reason[way] = (int)err.reason;
            line[way]   = (unsigned)err.where.line;
            cf_error_clear(&err);
            if (way == 0) {
                one_step = g_trace;
            }
        }
        bad_ones += ((ok[0] != ok[1]) || (reason[0] != reason[1]) ||
                     (line[0] != line[1]) || (one_step.places != g_trace.places) ||
                     (strcmp(one_step.text, g_trace.text) != 0))
                        ? 1
                        : 0;
    }
    check(bad_ones == 0, "an element of one text gives what any other gives");
    gives("<r><a>1</a><b>2</b><b>3</b><c>4</c></r>", "{ a=1 b[ =2 =3 } c=4 } ");
}

#endif /* CF_WITH_XML */

int main(void) {
#if CF_WITH_XML
    test_values();
    test_attributes();
    test_lists();
    test_many_notes();
    test_look_again();
    test_refused();
    test_encodings();
    test_cut();
    test_runs();
    test_prefixes();
    test_doctype();
    test_text_beside();
    test_heads();
    test_many_prefixes();
    test_in_pieces();
    test_leaves();
#endif
    return cf_test_done();
}
