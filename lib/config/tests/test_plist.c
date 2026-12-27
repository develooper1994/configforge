/*
 * test_plist.c - Apple's property list written as XML (D-143), read: each element,
 * what stands for something else in a text, what a document type may not do, the places
 * and the refusals, and a file of either form by its extension.
 */

#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_PLIST

static cf_config* read_as(const char* format, const char* p, size_t n, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, p, n, format, 0);
    return cf_builder_create(b, err);
}

static cf_config* reads(const char* text) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_as("plist", text, strlen(text), &err);

    check(c != NULL, err.message);
    cf_error_clear(&err);
    return c;
}

static void refused(const char* text, const char* words) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_as("plist", text, strlen(text), &err);

    check(c == NULL, words);
    has(err.message, words, words);
    cf_config_free(c);
    cf_error_clear(&err);
}

/* The value under the key a, in a property list. */
static const char* with(const char* value) {
    static char doc[1024];

    sprintf(doc, "<plist><dict><key>a</key>%s</dict></plist>", value);
    return doc;
}

static void one_text(const char* value, const char* want) {
    cf_config* c = reads(with(value));

    check_text(cf_get_text(c, "a", "?"), want, value);
    cf_config_free(c);
}

static void one_int(const char* value, cf_i64 want) {
    cf_config* c = reads(with(value));

    check(c != NULL && cf_type_of(c, "a") == CF_TYPE_INT &&
              cf_get_int(c, "a", 7) == want,
          value);
    cf_config_free(c);
}

static void test_launch_agent(void) {
    static const char doc[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                              "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                              "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                              "<plist version=\"1.0\">\n"
                              "<dict>\n"
                              "\t<key>label</key>\n"
                              "\t<string>org.example.agent</string>\n"
                              "\t<key>arguments</key>\n"
                              "\t<array>\n"
                              "\t\t<string>/usr/local/bin/agent</string>\n"
                              "\t\t<string>--log=&quot;a &amp; b&quot;</string>\n"
                              "\t</array>\n"
                              "\t<key>keep</key> <dict><key>exit</key><false/></dict>\n"
                              "\t<key>every</key>\n"
                              "\t<integer>300</integer>\n"
                              "</dict>\n"
                              "</plist>\n";
    static char       ex[256];
    cf_config*        c = reads(doc);

    if (c == NULL) {
        return;
    }
    check_text(cf_get_text(c, "label", ""), "org.example.agent", "a string");
    check_text(cf_get_text(c, "arguments.1", ""), "--log=\"a & b\"", "entities");
    check(!cf_get_bool(c, "keep.exit", CF_TRUE), "false in a dictionary");
    check(cf_get_int(c, "every", 0) == 300, "an integer");
    cf_explain(c, "every", ex, sizeof ex);
    has(ex, "doc:14:2", "a value is placed by its element");
    cf_config_free(c);
}

static void test_text(void) {
    one_text("<string/>", "");
    one_text("<date>2026-12-24T00:00:00Z</date>", "2026-12-24T00:00:00Z");
    one_text("<string></string>", "");
    one_text("<string> as it stands </string>", " as it stands ");
    one_text("<string>&lt;&gt;&amp;&quot;&apos;</string>", "<>&\"'");
    one_text("<string>&#65;&#x20ac;&#x1D11E;&#10;</string>",
             "A\xe2\x82\xac\xf0\x9d\x84\x9e\n");
    one_text("<string>a<![CDATA[<b> & ]] ]]>c</string>", "a<b> & ]] c");
    one_text("<string><![CDATA[]]></string>", "");
    one_text("<string>a<!-- not - this -->b<?nor this?>c</string>", "abc");
    one_text("<string>one\r\ntwo\rthree\n</string>", "one\ntwo\nthree\n");
    one_text("<string>a]]b]>c</string>", "a]]b]>c");
    one_text("<string  xml:lang = 'tr' >g\xc3\xbcl</string >", "g\xc3\xbcl");
    refused(with("<string>&foo;</string>"),
            "doc:1:34: an entity that is not one of XML's");
    refused(with("<string>a & b</string>"), "an entity that is not one of XML's");
    refused(with("<string>&#0;</string>"), "a number that is no character of XML");
    refused(with("<string>&#xD800;</string>"), "a number that is no character of XML");
    refused(with("<string>&#99999999999;</string>"), "a number that is no character");
    refused(with("<string>&#;</string>"), "a character by number that is not");
    refused(with("<string>&#x;</string>"), "a character by number that is not");
    refused(with("<string>&#a;</string>"), "a character by number that is not");
    refused(with("<string>&#65</string>"), "a character by number that is not");
    refused(with("<string>a\1</string>"),
            "a control character, which XML does not have");
    refused(with("<string>a]]>b</string>"), "]]> outside of a CDATA section");
    refused(with("<string>a<b/></string>"),
            "an element that its end does not follow, <st");
    refused(with("<string>a<!X></string>"), "a declaration inside of an element");
    refused(with("<string>a<!-- b -- c --></string>"), "a comment with -- in it");
    refused(with("<string>a</array>"),
            "an element that its end does not follow, <string>");
    refused("<plist><dict><key>a</key><string>b", "the document ends inside <string>");
    refused("<plist><dict><key>a</key><string><![CDATA[b", "the document ends inside");
    refused("<plist><dict><key>a</key><string><!-- b", "a comment that does not end");
}

static void test_numbers(void) {
    one_int("<integer>0</integer>", 0);
    one_int("<integer>\n -42\t</integer>", -42);
    one_int("<integer>+7</integer>", 7);
    one_int("<integer>007</integer>", 7);
    one_int("<integer>0x1F</integer>", 31);
    one_int("<integer>-0Xff</integer>", -255);
    one_int("<integer>9223372036854775807</integer>", CF_I64_MAX);
    one_int("<integer>-9223372036854775808</integer>", CF_I64_MIN);
    one_int("<integer>-0</integer>", 0);
    refused(with("<integer>9223372036854775808</integer>"), "an integer past 64 bits");
    refused(with("<integer>-9223372036854775809</integer>"), "an integer past 64 bits");
    refused(with("<integer>0xFFFFFFFFFFFFFFFF</integer>"), "an integer past 64 bits");
    refused(with("<integer></integer>"), "an <integer> without digits");
    refused(with("<integer>-</integer>"), "an <integer> without digits");
    refused(with("<integer>0x</integer>"), "something in it that is no digit");
    refused(with("<integer>1 2</integer>"), "something in it that is no digit");
    refused(with("<integer>1.5</integer>"), "something in it that is no digit");
    one_text("<real>nan</real>", "nan");
    one_text("<real> +Infinity </real>", "inf");
    one_text("<real>-inf</real>", "-inf");
#if CF_WITH_REAL
    {
        cf_config* c = reads(with("<real> -1.25e1 </real>"));

        check(c != NULL && cf_get_real(c, "a", 0.0) == -12.5, "a real");
        cf_config_free(c);
    }
    refused(with("<real></real>"), "a real that is no number");
    refused(with("<real>0x10</real>"), "a real that is no number");
    refused(with("<real>1,5</real>"), "a real that is no number");
    refused(with("<real>-nan</real>"), "a real that is no number");
    refused(with("<real>1e999</real>"), "a real out of a double's range");
#else
    refused(with("<real>1</real>"), "no floating point support");
#endif
    refused(with("<true>yes</true>"), "text inside <true>");
}

static void test_structure(void) {
    cf_config* c =
        reads("\xef\xbb\xbf<plist><dict><key>a</key><true></true><key>a</key>"
              "<false /></dict></plist><!-- after --> <?pi?>\n");

    check(c != NULL && !cf_get_bool(c, "a", CF_TRUE),
          "of two of a name the later wins");
    cf_config_free(c);
    c = reads("<?xml version='1.0' encoding='us-ascii' standalone='no'?>"
              "<plist version='1.0'><dict/></plist>");
    check(c != NULL, "an empty dictionary");
    cf_config_free(c);
    refused("", "the document is empty");
    refused("  <!-- a -->\n", "doc:2:1: the document is empty");
    refused("key = 1", "a property list is XML, and this is not");
    refused("<config/>", "a property list begins with <plist>, and this with <...>");
    refused("</plist>", "a property list begins with <plist>, and this with");
    refused("<plist version=\"2.0\"><dict/></plist>", "a version that is not 1.0");
    refused("<plist/>", "a configuration is a <dict> at the top");
    refused("<plist></plist>", "a configuration is a <dict> at the top");
    refused("<plist><array/></plist>", "a configuration is a <dict> at the top");
    refused("<plist><dict/><dict/></plist>", "a property list with two values");
    refused("<plist><dict/></plist><plist/>", "data after the document");
    refused("<plist><dict/></plist>x", "data after the document");
    refused("<plist>", "the document ends inside <plist>");
    refused("<plist><dict/>", "the document ends inside <plist>");
    refused("<plist><dict>", "the document ends inside <dict>");
    refused(with("<array>"), "an end that nothing began, <dict>");
    refused("<plist><dict><key>a</key><array>", "the document ends inside <array>");
    refused("<plist><dict><true/></dict></plist>", "doc:1:14: a value with no <key>");
    refused("<plist><dict><key>a</key></dict></plist>",
            "a <key> with no value after it");
    refused("<plist><dict><key>a</key><key>b</key></dict></plist>",
            "a <key> with no value");
    refused(with("<array><key>b</key></array>"), "a <key> where a value belongs");
    refused(with("<b/>"), "an element that a property list does not have here, <...>");
    refused(with("<plist/>"), "does not have here, <plist>");
    refused(with("text"), "text where an element belongs");
    refused(with("<date>2026-02-30T00:00:00Z</date>"), "a date that is not YYYY-MM-DD");
    refused(with("<date>2026-12-24</date>"), "a date that is not YYYY-MM-DD");
    refused(with("<date/>"), "a date that is not YYYY-MM-DD");
    refused(with("<data>AAAA</data>"), "data, which a configuration has no type for");
    /* A name with a capital is no key of a configuration, in every format. */
    refused("<plist><dict><key>Label</key><true/></dict></plist>",
            "'Label' is not a valid");
    refused("<plist><dict><key>a b</key><true/></dict></plist>",
            "'a b' is not a valid key");
    refused(with("< true/>"), "a tag without a name");
    refused(with("<true"), "a tag with something in it that is no attribute");
    refused(with("<true a/>"), "an attribute without a value");
    refused(with("<true a=b/>"), "an attribute whose value has no quotes");
    refused(with("<true a=\"b/>"), "an attribute that does not end");
    refused(with("<true a=\"b\"c=\"d\"/>"), "something in it that is no attribute");
    refused(with("<string>a</string a=\"b\">"), "something in it that is no attribute");
    refused("<plist", "a tag that does not end");
}

/* Nothing outside of a document, and nothing that it declares, is ever used. */
static void test_prolog(void) {
    cf_config* c = reads("<!DOCTYPE plist SYSTEM 'a > b'><plist><dict/></plist>");

    check(c != NULL, "a document type is read past, a > in its quotes");
    cf_config_free(c);
    refused("<!DOCTYPE plist [<!ENTITY a \"b\">]><plist><dict/></plist>",
            "a document type with an internal subset, which could declare entities");
    refused("<!DOCTYPE plist SYSTEM \"x\" [ ]><plist><dict/></plist>",
            "a document type with an internal subset");
    refused("<!DOCTYPE plist", "a document type that does not end");
    refused("<!DOCTYPE plist \"a", "a document type that does not end");
    refused("<!DOCTYPE a><!DOCTYPE b><plist/>",
            "a property list is XML, and this is not");
    refused("<plist><!DOCTYPE a><dict/></plist>", "text where an element belongs");
    refused("<?xml version=\"1.0\" encoding=\"iso-8859-9\"?><plist><dict/></plist>",
            "the encoding 'iso-8859-9': a property list is read as UTF-8");
    refused("\n<?xml version=\"1.0\" encoding=\"UTF-7\"?><plist><dict/></plist>",
            "2:1: an XML declaration that is not at the start");
    refused("<plist><dict><key>a</key><string>b<?xml version='1.0'?></string></dict>"
            "</plist>",
            "an XML declaration that is not at the start");
    refused("<?xml version=\"1.0\"", "a processing instruction that does not end");
    refused("<plist><dict/></plist>\xff", "is not valid UTF-8");
}

/* Its keys end in the count of the innermost array. */
#if CF_KEY_MAX > (CF_MAX_DEPTH * 2 + 8)
static void test_depth(void) {
    static char doc[CF_MAX_DEPTH * 24 + 64];
    int         levels, i;

    for (levels = CF_MAX_DEPTH; levels <= CF_MAX_DEPTH + 1; ++levels) {
        cf_error   err = CF_ERROR_INIT;
        cf_config* c;

        strcpy(doc, "<plist><dict><key>a</key>");
        for (i = 1; i < levels; ++i) {
            strcat(doc, "<array>");
        }
        for (i = 1; i < levels; ++i) {
            strcat(doc, "</array>");
        }
        strcat(doc, "</dict></plist>");
        c = read_as("plist", doc, strlen(doc), &err);
        if (levels > CF_MAX_DEPTH) {
            check(c == NULL, "one level more is refused");
            has(err.message, "nests deeper than", "and why");
        } else {
            check(c != NULL, err.message);
        }
        cf_config_free(c);
        cf_error_clear(&err);
    }
}
#endif

/* {"a": 1}, of either form, in a file whose name says neither. */
static void test_either(void) {
    static const char binary[] =
        "bplist00\xd1\1\2Qa\x10\1\x08\x0b\x0d\0\0\0\0\0\0\1\1\0\0\0\0\0\0\0\3\0\0\0"
        "\0\0\0\0\0\0\0\0\0\0\0\0\x0f";
    static const char* const text   = "<plist><dict><key>a</key><integer>1</integer>"
                                      "</dict></plist>";
    char                     path[] = "cf_test_either.plist";
    int                      i;

    for (i = 0; i < 2; ++i) {
        cf_error    err = CF_ERROR_INIT;
        cf_builder* b   = cf_build(NULL);
        cf_config*  c;

        if (i == 0) {
            spill_n(path, binary, sizeof binary - 1u);
        } else {
            spill(path, text);
        }
        cf_builder_file(b, "list", CF_RANK_USER_FILE, path, NULL, 0);
        c = cf_builder_create(b, &err);
        check(c != NULL && cf_get_int(c, "a", 0) == 1, err.message);
        cf_config_free(c);
        cf_error_clear(&err);
        remove(path);
    }
}

int main(void) {
    test_launch_agent();
    test_text();
    test_numbers();
    test_structure();
    test_prolog();
#if CF_KEY_MAX > (CF_MAX_DEPTH * 2 + 8)
    test_depth();
#endif
    test_either();
    return cf_test_done();
}

#else /* !CF_WITH_PLIST */

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, "<plist/>", 8, "plist", 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a build without property lists refuses one");
    has(err.message, "CF_WITH_PLIST", "by the option's name");
    cf_config_free(c);
    cf_error_clear(&err);
    return cf_test_done();
}

#endif
