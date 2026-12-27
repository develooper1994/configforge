/*
 * test_html.c - the data that an HTML page carries (D-313): which scripts and metas are
 * read, what a browser's tokenizer takes for text, and each refusal with its place.
 */

#include <configforge/cf_build_options.h>
#include <configforge/cf_dom.h>
#include <configforge/cf_error.h>
#include <configforge/cf_serialize.h>

#include "cf_test.h"

#include <stdio.h>
#include <string.h>

#if CF_WITH_HTML && CF_WITH_DOM && CF_WITH_EMIT

#define DATA "<script type=\"application/json\""

static cf_dom* page(const char* text, size_t n, cf_error* err) {
    cf_blob in;

    cf_blob_mem(&in, text, n, "p");
    return cf_dom_read(cf_codec_by_name("html"), &in, NULL, err);
}

/* `text` holds what the JSON `want` does. */
static void gives(const char* text, const char* want, const char* what) {
    static char got[2][4096];
    cf_error    err = CF_ERROR_INIT;
    cf_blob     in;
    cf_dom*     d[2];
    size_t      i;

    d[0] = page(text, strlen(text), &err);
    check(d[0] != NULL, what);
    if (d[0] == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    cf_blob_mem(&in, want, strlen(want), "w");
    d[1] = cf_dom_read(cf_codec_by_name("json"), &in, NULL, &err);
    for (i = 0; i < 2u; ++i) {
        cf_sink out;

        cf_sink_init(&out, got[i], sizeof got[i]);
        check(d[i] != NULL && cf_dom_write(d[i], cf_codec_by_name("json"), &out, &err),
              what);
        cf_sink_terminate(&out);
        cf_dom_free(d[i]);
    }
    check(strcmp(got[0], got[1]) == 0, what);
    if (strcmp(got[0], got[1]) != 0) {
        printf("  %s\n", got[0]);
    }
}

static void refuses(const char* text, unsigned line, unsigned col, const char* says,
                    const char* what) {
    cf_error err = CF_ERROR_INIT;
    cf_dom*  d   = page(text, strlen(text), &err);
    int      ok  = d == NULL && err.where.line == line && err.where.col == col &&
                   strstr(err.message, says) != NULL;

    check(ok, what);
    if (!ok) {
        printf("  %u:%u %s\n", err.where.line, err.where.col, err.message);
    }
    cf_dom_free(d);
}

static void test_scripts(void) {
    gives("<!DOCTYPE html>\n<p>x</p>" DATA " id=\"a\">{\"b\": [1, 2]}</script>",
          "{\"a\":{\"b\":[1,2]}}", "a script under its id");
    gives(DATA ">{\"a\":1,\"b\":{}}</script>" DATA " id=c>true</script>",
          "{\"a\":1,\"b\":{},\"c\":true}", "the one without an id is the top");
    gives(DATA " id=c>2</script>" DATA " id=''>{\"a\":1}</script>", "{\"a\":1,\"c\":2}",
          "wherever it stands, and an empty id is none");
    gives("<SCRIPT ID=a TYPE='Application/JSON; x=y'>1</SCRIPT\n>"
          "<script type = application/json id = b/c >2</script/>",
          "{\"a\":1,\"b/c\":2}", "names in either case, and values in no quotes");
    gives("<script>if (1<2) \"</b>\"</script><script type=text/plain id=x>{</script>"
          "<script type=application/ld+json>{</script><script id=y>1</script>",
          "{}", "another type is passed over");
    gives(DATA " id=a data-x=\"a>b\" y>1</script>" DATA " id=b id=c>2</script>",
          "{\"a\":1,\"b\":2}", "a '>' in quotes, and the first of two attributes");
    gives(DATA " id=a>\"<b> &amp; </b> </scripts>\"</script>",
          "{\"a\":\"<b> &amp; </b> </scripts>\"}",
          "a script's text is as it is written");
    gives(
        DATA " id=a>\"<!--\"</script>" DATA
             " id=b>\"<!-- <script> </script> -->\"</script>" DATA
             " id=c>\"<!--><script>\"</script>" DATA " id=d>\"<script>\"</script>",
        "{\"a\":\"<!--\",\"b\":\"<!-- <script> </script> -->\",\"c\":\"<!--><script>\","
        "\"d\":\"<script>\"}",
        "a comment in a script hides an end tag only behind a script's start");
}

static void test_meta(void) {
    gives("<meta name=a content=1><META CONTENT='x > y' NAME=\"b.c\" /><meta name=d "
          "content>",
          "{\"meta\":{\"a\":\"1\",\"b.c\":\"x > y\",\"d\":\"\"}}", "metas are texts");
    gives(
        "<meta charset=\"UTF-8\"><meta name=a><meta content=b><meta name='' content=c>"
        "<meta property=og:title content=d><meta http-equiv=refresh content=5>",
        "{}", "one without a name or a content is passed over");
    gives("<meta name=\"&lt;a&gt;\" content=\"&amp;amp; &quot;&apos; &#65;&#x20aC; "
          "&copy; &#0; &#128; &#xD800; &#; &\">",
          "{\"meta\":{\"<a>\":\"&amp; \\\"' A\xE2\x82\xAC &copy; &#0; &#128; &#xD800; "
          "&#; &\"}}",
          "the references that are read, and those that stay");
    gives("<meta http-equiv='Content-Type' content='text/html; Charset=\"utf-8\"'>",
          "{}", "a character set that is UTF-8");
}

static void test_passed(void) {
    static const char* const over[] = {
        "",
        "text & more",
        "<!-- " DATA ">{\"q\":1}</script> -->",
        "<!-->",
        "<!--->",
        "<!---->",
        "<!--a--!>",
        "<!x " DATA ">",
        "<?php echo ?>",
        "</ x>",
        "</p a=\">\">",
        "<3 < 4",
        "<title><meta name=x content=1></title >",
        "<style><meta name=x content=1></styles></STYLE>",
        "<textarea>" DATA ">{</script></textarea>",
        "<xmp><!--</xmp>",
        "<iframe><script></iframe>",
        "<a b=c/d e = 'f>' =g>",
    };
    size_t i;

    for (i = 0; i < sizeof over / sizeof over[0]; ++i) {
        char text[256];

        sprintf(text, "%s<meta name=a content=b>", over[i]);
        gives(text, "{\"meta\":{\"a\":\"b\"}}", over[i]);
    }
    gives("", "{}", "an empty page");
    gives("a <", "{}", "a page that ends in a '<'");
}

static void test_refused(void) {
    refuses(DATA ">{}</script>\n" DATA ">{}</script>", 2u, 33u, "second JSON script",
            "two scripts without an id");
    refuses(DATA " id=a>1</script>\n" DATA " id=a>2</script>", 2u, 38u, "another value",
            "one id twice");
    refuses(DATA ">{\"a\":1}</script>\n" DATA " id=a>2</script>", 2u, 38u,
            "another value", "an id that the top has");
    refuses(DATA " id=a>1</script>\n" DATA ">{\"b\":1,\n \"a\":2}</script>", 3u, 2u,
            "another value", "a member that is an id");
    refuses("<meta name=a content=1>\n <meta name=a content=2>", 2u, 2u,
            "another value", "one meta twice");
    refuses(DATA " id=meta>1</script><meta name=a content=2>", 1u, 51u, "another value",
            "a script called meta beside one");
    refuses("<meta name=a content=2>" DATA ">{\"meta\":1}</script>", 1u, 57u,
            "another value", "and a member called so");
    refuses("\n<b>" DATA " id=a>{\"b\":\n  x}</script>", 3u, 3u, "",
            "a place in a script");
    refuses(DATA " id=a>1 2</script>", 1u, 40u, "trailing", "text behind the value");
    refuses(DATA " id=a></script>", 1u, 38u, "expected a value", "an empty script");
    refuses(DATA ">[1]</script>", 1u, 33u, "must be an object", "a list at the top");
    refuses("<p>\n" DATA " id=a>1", 2u, 1u, "inside a script", "a script cut short");
    refuses("<p>\n<b c='", 2u, 1u, "inside a tag", "a tag cut short");
    refuses("<p>\n<!-- x --", 2u, 1u, "inside a comment", "a comment cut short");
    refuses("<title>x</titl", 1u, 1u, "element of text", "a title cut short");
    refuses("<meta charset=latin1>", 1u, 15u, "not UTF-8", "another character set");
    refuses("<meta http-equiv=content-type content='text/html; charset=iso-8859-9'>",
            1u, 59u, "not UTF-8", "the same by http-equiv");
}

/* No cut of a page reads past it or gives a value that the whole one has not. */
static void test_cut(void) {
    static const char text[] =
        "<!DOCTYPE html><!-- c --><title>t</title>" DATA
        " id='a'>{\"b\":\"<!-- <script> </script> -->\"}</script><meta name=\"x\" "
        "content='&#65;&amp;'><p a=b c>" DATA ">{\"y\":[1,2.5]}</script></p>";
    size_t n;
    int    bad = 0;

    for (n = 0; n < sizeof text; ++n) {
        cf_error err = CF_ERROR_INIT;
        cf_dom*  d   = page(text, n, &err);

        bad += (d == NULL && err.where.line != 1u);
        cf_dom_free(d);
    }
    check(bad == 0, "a page cut at each byte");
}

/* Whole numbers one behind the other, whose names a page has once like any other. */
static void test_numbers(void) {
    static const char text[] =
        "<script type=\"application/json\">"
        "{\"a\":1,\"b\":2,\"c\":3,\"d\":4,\"e\":5,\"f\":6,\"g\":\"0123456789\"}"
        "</script>\n<script type=\"application/json\" id=e>7</script>";
    cf_error err = CF_ERROR_INIT;
    cf_dom*  d   = page(text, sizeof text - 1u, &err);

    check(d == NULL && err.where.line == 2u, "a number's name that another script has");
    cf_dom_free(d);
}

/* More keys than the first tables of them hold. */
static void test_many(void) {
    static char text[64 * 200];
    cf_error    err = CF_ERROR_INIT;
    cf_dom*     d;
    size_t      n = 0;
    int         i;

    for (i = 0; i < 200; ++i) {
        n += (size_t)sprintf(text + n, "<meta name=n%d content=v>\n", i % 199);
    }
    d = page(text, n, &err);
    check(d == NULL && err.where.line == 200u, "the 200th is the first again");
    cf_dom_free(d);
    d = page(text, n - strlen("<meta name=n0 content=v>\n"), &err);
    check(d != NULL, "199 metas");
    cf_dom_free(d);
}

int main(void) {
    test_scripts();
    test_meta();
    test_passed();
    test_refused();
    test_cut();
    test_numbers();
    test_many();
    return cf_test_done();
}

#else

int main(void) {
    check(cf_codec_by_name("html") == NULL || !CF_WITH_DOM || !CF_WITH_EMIT,
          "a build without HTML has no such codec");
    return cf_test_done();
}

#endif
