/*
 * test_textformat.c - a text of a format: cf_def.format (Y-66, D-288).
 *
 * The examples are those of the RFCs and what JSON-Schema-Test-Suite asks for in
 * its optional/format, written anew.
 */

#include <configforge/cf_define.h>
#include <configforge/cf_fields.h>
#include <configforge/cf_report.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

typedef struct sample {
    cf_text_format format;
    int            good;
    const char*    text;
} sample;

static const sample samples[] = {
    {CF_FORMAT_IPV4, 1, "192.168.0.1"},
    {CF_FORMAT_IPV4, 1, "0.0.0.0"},
    {CF_FORMAT_IPV4, 1, "255.255.255.255"},
    {CF_FORMAT_IPV4, 0, ""},
    {CF_FORMAT_IPV4, 0, "127.0.0.0.1"},
    {CF_FORMAT_IPV4, 0, "256.0.0.1"},
    {CF_FORMAT_IPV4, 0, "127.0"},
    {CF_FORMAT_IPV4, 0, "0x7f000001"},
    {CF_FORMAT_IPV4, 0, "2130706433"},
    {CF_FORMAT_IPV4, 0, "087.10.0.1"},
    {CF_FORMAT_IPV4, 0, "1.2.3."},
    {CF_FORMAT_IPV4, 0, "1.2.3.4 "},
    {CF_FORMAT_IPV4, 0, "192.168.1.0/24"},

    {CF_FORMAT_IPV6, 1, "::"},
    {CF_FORMAT_IPV6, 1, "::1"},
    {CF_FORMAT_IPV6, 1, "1::"},
    {CF_FORMAT_IPV6, 1, "::42:ff:1"},
    {CF_FORMAT_IPV6, 1, "1:2:3:4:5:6:7:8"},
    {CF_FORMAT_IPV6, 1, "2:3:4:5:6:7:8::"},
    {CF_FORMAT_IPV6, 1, "::2:3:4:5:6:7:8"},
    {CF_FORMAT_IPV6, 1, "1::d6:192.168.0.1"},
    {CF_FORMAT_IPV6, 1, "1000:1000:1000:1000:1000:1000:255.255.255.255"},
    {CF_FORMAT_IPV6, 0, ""},
    {CF_FORMAT_IPV6, 0, ":"},
    {CF_FORMAT_IPV6, 0, ":::"},
    {CF_FORMAT_IPV6, 0, "12345::"},
    {CF_FORMAT_IPV6, 0, "1:1:1:1:1:1:1:1:1"},
    {CF_FORMAT_IPV6, 0, "1:2:3:4:5:6:7"},
    {CF_FORMAT_IPV6, 0, "1:2:3:4::5:6:7:8"},
    {CF_FORMAT_IPV6, 0, "::laptop"},
    {CF_FORMAT_IPV6, 0, ":2:3:4:5:6:7:8"},
    {CF_FORMAT_IPV6, 0, "1:2:3:4:5:6:7:"},
    {CF_FORMAT_IPV6, 0, "1::d6::42"},
    {CF_FORMAT_IPV6, 0, "1::2:192.168.256.1"},
    {CF_FORMAT_IPV6, 0, "1:2:3:4:5:6:7:1.2.3.4"},
    {CF_FORMAT_IPV6, 0, "1.2.3.4::1"},
    {CF_FORMAT_IPV6, 0, "fe80::a%eth1"},
    {CF_FORMAT_IPV6, 0, "fe80::/64"},

    {CF_FORMAT_HOSTNAME, 1, "www.example.com"},
    {CF_FORMAT_HOSTNAME, 1, "hostname"},
    {CF_FORMAT_HOSTNAME, 1, "h0stn4me"},
    {CF_FORMAT_HOSTNAME, 1, "1host"},
    {CF_FORMAT_HOSTNAME, 1, "xn--4gbwdl.xn--wgbh1c"},
    {CF_FORMAT_HOSTNAME, 1,
     "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijk.com"},
    {CF_FORMAT_HOSTNAME, 0,
     "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijkl.com"},
    {CF_FORMAT_HOSTNAME, 0, ""},
    {CF_FORMAT_HOSTNAME, 0, "."},
    {CF_FORMAT_HOSTNAME, 0, ".example"},
    {CF_FORMAT_HOSTNAME, 0, "example."},
    {CF_FORMAT_HOSTNAME, 0, "a..b"},
    {CF_FORMAT_HOSTNAME, 0, "-a-host-name-that-starts-with--"},
    {CF_FORMAT_HOSTNAME, 0, "hostname-"},
    {CF_FORMAT_HOSTNAME, 0, "host_name"},
    {CF_FORMAT_HOSTNAME, 0, "not_a_valid host"},

    {CF_FORMAT_URI, 1, "http://foo.bar/?baz=qux#quux"},
    {CF_FORMAT_URI, 1, "http://foo.com/blah_(wikipedia)_blah#cite-1"},
    {CF_FORMAT_URI, 1, "http://foo.bar/?q=Test%20URL-encoded%20stuff"},
    {CF_FORMAT_URI, 1, "http://-.~_!$&'()*+,;=:%40:80%2f::::::@example.com"},
    {CF_FORMAT_URI, 1, "http://223.255.255.254:80"},
    {CF_FORMAT_URI, 1, "ldap://[2001:db8::7]/c=GB?objectClass?one"},
    {CF_FORMAT_URI, 1, "http://[v7.a:b]:8080/"},
    {CF_FORMAT_URI, 1, "mailto:John.Doe@example.com"},
    {CF_FORMAT_URI, 1, "news:comp.infosystems.www.servers.unix"},
    {CF_FORMAT_URI, 1, "tel:+1-816-555-1212"},
    {CF_FORMAT_URI, 1, "urn:oasis:names:specification:docbook:dtd:xml:4.1.2"},
    {CF_FORMAT_URI, 1, "file:///etc/hosts"},
    {CF_FORMAT_URI, 0, ""},
    {CF_FORMAT_URI, 0, "//foo.bar/?baz=qux#quux"},
    {CF_FORMAT_URI, 0, "/abc"},
    {CF_FORMAT_URI, 0, "abc"},
    {CF_FORMAT_URI, 0, "1http://a"},
    {CF_FORMAT_URI, 0, "://a"},
    {CF_FORMAT_URI, 0, "\\\\WINDOWS\\fileshare"},
    {CF_FORMAT_URI, 0, "http:// shouldfail.com"},
    {CF_FORMAT_URI, 0, "http://foo.bar/a b"},
    {CF_FORMAT_URI, 0, "http://foo.bar/<a>"},
    {CF_FORMAT_URI, 0, "http://foo.bar/%4"},
    {CF_FORMAT_URI, 0, "http://foo.bar/%zz"},
    {CF_FORMAT_URI, 0, "http://foo.bar/[a]"},
    {CF_FORMAT_URI, 0, "http://foo.bar#a#b"},
    {CF_FORMAT_URI, 0, "http://foo.bar:80a/"},
    {CF_FORMAT_URI, 0, "http://u@v@foo.bar/"},
    {CF_FORMAT_URI, 0, "http://[1::2::3]/"},
    {CF_FORMAT_URI, 0, "http://[::1/"},
    {CF_FORMAT_URI, 0, "http://[::1]a/"},
    {CF_FORMAT_URI, 0, "http://[v.a]/"},
    {CF_FORMAT_URI, 0, "http://[v1.]/"},

    {CF_FORMAT_UUID, 1, "2EB8AA08-AA98-11EA-B4AA-73B441D16380"},
    {CF_FORMAT_UUID, 1, "2eb8aa08-aa98-11ea-b4aa-73b441d16380"},
    {CF_FORMAT_UUID, 1, "00000000-0000-0000-0000-000000000000"},
    {CF_FORMAT_UUID, 0, ""},
    {CF_FORMAT_UUID, 0, "2eb8aa08-aa98-11ea-b4aa-73b441d1638"},
    {CF_FORMAT_UUID, 0, "2eb8aa08-aa98-11ea-73b441d16380"},
    {CF_FORMAT_UUID, 0, "2eb8aa08-aa98-11ea-b4ga-73b441d16380"},
    {CF_FORMAT_UUID, 0, "2eb8aa08aa9811eab4aa73b441d16380"},
    {CF_FORMAT_UUID, 0, "2eb8aa08aa98-11ea-b4aa73b441d16380----"},
    {CF_FORMAT_UUID, 0, "{2eb8aa08-aa98-11ea-b4aa-73b441d163}"},

    {CF_FORMAT_DATE, 1, "1963-06-19"},
    {CF_FORMAT_DATE, 1, "2020-01-31"},
    {CF_FORMAT_DATE, 1, "2020-02-29"},
    {CF_FORMAT_DATE, 1, "2000-02-29"},
    {CF_FORMAT_DATE, 1, "0000-02-29"},
    {CF_FORMAT_DATE, 0, ""},
    {CF_FORMAT_DATE, 0, "2021-02-29"},
    {CF_FORMAT_DATE, 0, "1900-02-29"},
    {CF_FORMAT_DATE, 0, "2020-04-31"},
    {CF_FORMAT_DATE, 0, "2020-13-01"},
    {CF_FORMAT_DATE, 0, "2020-00-01"},
    {CF_FORMAT_DATE, 0, "2020-01-00"},
    {CF_FORMAT_DATE, 0, "2020-01-32"},
    {CF_FORMAT_DATE, 0, "06/19/1963"},
    {CF_FORMAT_DATE, 0, "2013-350"},
    {CF_FORMAT_DATE, 0, "1998-1-20"},
    {CF_FORMAT_DATE, 0, "20230328"},
    {CF_FORMAT_DATE, 0, "2020-11-28Z"},

    {CF_FORMAT_DATE_TIME, 1, "1963-06-19T08:30:06.283185Z"},
    {CF_FORMAT_DATE_TIME, 1, "1963-06-19T08:30:06Z"},
    {CF_FORMAT_DATE_TIME, 1, "1937-01-01T12:00:27.87+00:20"},
    {CF_FORMAT_DATE_TIME, 1, "1990-12-31T15:59:50.123-08:00"},
    {CF_FORMAT_DATE_TIME, 1, "1998-12-31T23:59:60Z"},
    {CF_FORMAT_DATE_TIME, 1, "1998-12-31T15:59:60.123-08:00"},
    {CF_FORMAT_DATE_TIME, 1, "1999-01-01T05:29:60+05:30"},
    {CF_FORMAT_DATE_TIME, 1, "1963-06-19t08:30:06.283185z"},
    {CF_FORMAT_DATE_TIME, 0, ""},
    {CF_FORMAT_DATE_TIME, 0, "1998-12-31T23:59:61Z"},
    {CF_FORMAT_DATE_TIME, 0, "1998-12-31T23:58:60Z"},
    {CF_FORMAT_DATE_TIME, 0, "1998-12-31T22:59:60Z"},
    {CF_FORMAT_DATE_TIME, 0, "1990-02-31T15:59:59.123-08:00"},
    {CF_FORMAT_DATE_TIME, 0, "1990-12-31T15:59:59-24:00"},
    {CF_FORMAT_DATE_TIME, 0, "1990-12-31T15:59:59+01:60"},
    {CF_FORMAT_DATE_TIME, 0, "1963-06-19T08:30:06.28123+01:00Z"},
    {CF_FORMAT_DATE_TIME, 0, "1963-06-19T08:30:06"},
    {CF_FORMAT_DATE_TIME, 0, "1963-06-19T08:30:06.Z"},
    {CF_FORMAT_DATE_TIME, 0, "1963-06-19 08:30:06Z"},
    {CF_FORMAT_DATE_TIME, 0, "1963-06-19T24:00:00Z"},
    {CF_FORMAT_DATE_TIME, 0, "1963-06-19T08:60:00Z"},
    {CF_FORMAT_DATE_TIME, 0, "2013-350T01:01:01"},
    {CF_FORMAT_DATE_TIME, 0, "11963-06-19T08:30:06Z"},
};

/* "at" of `format`, given `text` by a pair: the configuration, or NULL. */
static cf_config* given(cf_text_format format, cf_type type, unsigned flags,
                        const char* text, cf_error* err) {
    cf_builder* b = cf_build(NULL);
    cf_pair     pair;
    cf_def      d;

    pair.key   = "at";
    pair.value = text;
    cf_def_init(&d, type, "at");
    d.format = format;
    d.flags  = flags;
    (void)cf_builder_define(b, &d);
    (void)cf_builder_memory(b, "given", CF_RANK_USER_FILE, &pair, 1);
    return cf_builder_create(b, err);
}

static void test_samples(void) {
    static cf_error err = CF_ERROR_INIT;
    size_t          i;

    for (i = 0; i < sizeof samples / sizeof samples[0]; ++i) {
        const sample* s = &samples[i];
        cf_config*    c = given(s->format, CF_TYPE_TEXT, 0u, s->text, &err);

        if ((c != NULL) != (s->good != 0)) {
            printf("  format %d, '%s'\n", (int)s->format, s->text);
        }
        check((c != NULL) == (s->good != 0), "a sample is what it is");
        if (c != NULL) {
            check_text(cf_get_text(c, "at", ""), s->text, "and stays as written");
            cf_config_free(c);
        } else {
            has(err.message, "not in the format", "with the reason");
        }
    }
}

static void test_longest_host(void) {
    static cf_error err = CF_ERROR_INIT;
    char            name[256];
    cf_config*      c;
    size_t          i;

    for (i = 0; i < 254u; ++i) {
        name[i] = ((i % 50u) == 49u) ? '.' : 'a';
    }
    name[254] = '\0';
    check(given(CF_FORMAT_HOSTNAME, CF_TYPE_TEXT, 0u, name, &err) == NULL, "254 bytes");
    name[253] = '\0';
    c         = given(CF_FORMAT_HOSTNAME, CF_TYPE_TEXT, 0u, name, &err);
    check(c != NULL, "and the 253 there may be");
    cf_config_free(c);
}

static void test_refusals(void) {
    static cf_error err = CF_ERROR_INIT;
    cf_builder*     b;
    cf_def          d;

    check(given(CF_FORMAT_IPV4, CF_TYPE_TEXT, 0u, "10.0.0.300", &err) == NULL,
          "refused");
    has(err.message, "at", "by its key");
    has(err.message, "not in the format ipv4", "and the format");
    check(err.code == CF_E_VALIDATE, "as a value out of its range is");
    check(given(CF_FORMAT_IPV4, CF_TYPE_TEXT, CF_SENSITIVE, "10.0.0.300", &err) == NULL,
          "a secret too");
    has(err.message, "not in its format", "in fixed words");
    lacks(err.message, "ipv4", "that do not say which");
    lacks(err.message, "300", "nor the value");
    check(given(CF_FORMAT_IPV4, CF_TYPE_INT, 0u, "1", &err) == NULL, "of an int");
    has(err.message, "a format applies only to text", "is refused");

    b = cf_build(NULL);
    cf_def_init(&d, CF_TYPE_TEXT, "at");
    (void)memset(&d.format, 0x7F, sizeof d.format);
    (void)cf_builder_define(b, &d);
    check(cf_builder_create(b, &err) == NULL, "a format that there is not");
    has(err.message, "its format is none that there is", "is refused");

    b = cf_build(NULL);
    cf_def_init(&d, CF_TYPE_TEXT, "at");
    d.format      = CF_FORMAT_DATE;
    d.has_default = CF_TRUE;
    cf_value_text(&d.default_value, "yesterday", 9);
    (void)cf_builder_define(b, &d);
    check(cf_builder_create(b, &err) == NULL, "a default that is none");
    has(err.message, "the default is not in the format date", "is refused");
    check(err.code == CF_E_DEFINITION, "as a definition");
}

/* A caller of 2.7 has a shorter descriptor, and what is behind it is not read. */
static void test_older_caller(void) {
    static cf_error err = CF_ERROR_INIT;
    cf_builder*     b   = cf_build(NULL);
    cf_def          d;
    cf_config*      c;

    cf_def_init(&d, CF_TYPE_TEXT, "at");
    d.format      = CF_FORMAT_IPV4;
    d.size        = offsetof(cf_def, format);
    d.has_default = CF_TRUE;
    cf_value_text(&d.default_value, "here", 4);
    (void)cf_builder_define(b, &d);
    c = cf_builder_create(b, &err);
    check(c != NULL, "its format is none");
    cf_config_free(c);
}

/* Each element of a list; a reference is replaced before the look. */
static void test_list_and_reference(void) {
    static cf_error err = CF_ERROR_INIT;
    cf_builder*     b;
    cf_pair         pairs[3];
    cf_value        dflt[2];
    cf_def          d;
    cf_config*      c;
    int             bad;

    for (bad = 0; bad < 2; ++bad) {
        b              = cf_build(NULL);
        pairs[0].key   = "peers.0";
        pairs[0].value = "10.0.0.1";
        pairs[1].key   = "peers.1";
        pairs[2].key   = "peers.count";
        pairs[2].value = "2";
        pairs[1].value = (bad != 0) ? "10.0.0" : "10.0.0.2";
        cf_def_init(&d, CF_TYPE_TEXT, "peers");
        d.list_mode = CF_LIST_REPLACE;
        d.format    = CF_FORMAT_IPV4;
        (void)cf_builder_define(b, &d);
        (void)cf_builder_memory(b, "given", CF_RANK_USER_FILE, pairs, 3);
        c = cf_builder_create(b, &err);
        check((c != NULL) == (bad == 0), "each element is looked at");
        if (bad != 0) {
            has(err.message, "peers: not in", "with its list");
        }
        cf_config_free(c);

        b = cf_build(NULL);
        cf_def_init(&d, CF_TYPE_TEXT, "peers");
        d.list_mode   = CF_LIST_REPLACE;
        d.format      = CF_FORMAT_IPV4;
        d.has_default = CF_TRUE;
        cf_value_text(&dflt[0], "10.0.0.1", 8);
        cf_value_text(&dflt[1], (bad != 0) ? "10.0.0.x" : "10.0.0.2", 8);
        d.list_defaults      = dflt;
        d.list_default_count = 2;
        (void)cf_builder_define(b, &d);
        c = cf_builder_create(b, &err);
        check((c != NULL) == (bad == 0), "and each of the default");
        cf_config_free(c);
    }

#if CF_WITH_JSON
    b = cf_build(NULL);
    cf_def_init(&d, CF_TYPE_TEXT, "url");
    d.format = CF_FORMAT_URI;
    (void)cf_builder_define(b, &d);
    cf_def_init(&d, CF_TYPE_TEXT, "host");
    d.format = CF_FORMAT_HOSTNAME;
    (void)cf_builder_define(b, &d);
    (void)cf_builder_document(
        b, "a.json", CF_RANK_USER_FILE,
        "{\"host\": \"example.org\", \"url\": \"https://${host}/\"}", 50, NULL, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "the expanded value is what counts");
    if (c != NULL) {
        check_text(cf_get_text(c, "url", ""), "https://example.org/", "and is read");
    } else {
        printf("  %s\n", err.message);
    }
    cf_config_free(c);
#endif
}

typedef struct settings {
    char     url[64];
    char     peers[4][16];
    int      has_peers;
    unsigned n;
} settings;

static const cf_field fields[] = {
    CF_FIELD_TEXT(settings, url, "url", "https://example.org/"),
    CF_FIELD_FORMAT(settings, CF_FORMAT_URI),
    CF_FIELD_TEXT(settings, peers[0], "peers", ""),
    CF_FIELD_FORMAT(settings, CF_FORMAT_IPV4),
    CF_FIELD_LIST(settings, peers, n),
};

static void test_fields(void) {
    static const cf_field wrong[]  = {CF_FIELD_TEXT(settings, url, "url", ""),
                                      CF_FIELD_FORMAT(settings, 99)};
    static const cf_field number[] = {CF_FIELD_INT(settings, has_peers, "n", 0, 0, 1),
                                      CF_FIELD_FORMAT(settings, CF_FORMAT_URI)};
    static cf_error       err      = CF_ERROR_INIT;
    cf_builder*           b        = cf_build(NULL);
    settings              s;
    cf_config*            c;

    (void)cf_fields_define(b, fields, sizeof fields / sizeof fields[0],
                           sizeof fields[0]);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a table of fields has formats");
    if (c != NULL) {
        check(cf_fields_read(c, fields, sizeof fields / sizeof fields[0],
                             sizeof fields[0], &s, &err),
              "and is read");
        check_text(s.url, "https://example.org/", "with its default");
    } else {
        printf("  %s\n", err.message);
    }
    cf_config_free(c);

    b = cf_build(NULL);
    (void)cf_fields_define(b, wrong, 2, sizeof wrong[0]);
    check(cf_builder_create(b, &err) == NULL, "a format that there is not");
    has(err.message, "its format is none that there is", "is refused");
    b = cf_build(NULL);
    (void)cf_fields_define(b, number, 2, sizeof number[0]);
    check(cf_builder_create(b, &err) == NULL, "one of a number");
    has(err.message, "a format applies only to text", "is refused");
}

#if CF_WITH_SCHEMA && CF_WITH_JSON
static void test_schema(void) {
    static const char text[] =
        "{\"type\": \"object\", \"properties\": {"
        "\"at\": {\"type\": \"string\", \"format\": \"date-time\"},"
        "\"n\": {\"type\": \"integer\", \"format\": \"int32\"},"
        "\"p\": {\"type\": \"string\", \"format\": \"password\"},"
        "\"l\": {\"type\": \"array\", \"items\": {\"type\": \"string\","
        " \"format\": \"ipv6\"}}}}";
    static cf_error err = CF_ERROR_INIT;
#if CF_WITH_REPORT
    static char out[4096];
#endif
    cf_builder*   b = cf_build(NULL);
    cf_config*    c;
    const cf_def* d;

    check(cf_builder_schema(b, text, sizeof text - 1u, "s.json"), "reads");
    c = cf_builder_create(b, &err);
    check(c != NULL, "a schema with formats");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    d = cf_defset_find(cf_defs(c), "at", 2);
    check((d != NULL) && (d->format == CF_FORMAT_DATE_TIME), "one of the seven");
    d = cf_defset_find(cf_defs(c), "n", 1);
    check((d != NULL) && (d->format == CF_FORMAT_NONE), "a number's says nothing");
    d = cf_defset_find(cf_defs(c), "p", 1);
    check((d != NULL) && (d->format == CF_FORMAT_NONE), "nor one that is not known");
#if CF_WITH_REPORT
    check(cf_schema_write(cf_defs(c), "t", CF_TRUE, out, sizeof out, &err) < sizeof out,
          "written");
    has(out, "\"format\": \"date-time\"", "with its format");
    has(out, "\"format\": \"ipv6\"", "and an element's");
    lacks(out, "int32", "and not what is not known");
#endif
    cf_config_free(c);
}
#endif

int main(void) {
    test_samples();
    test_longest_host();
    test_refusals();
    test_older_caller();
    test_list_and_reference();
    test_fields();
#if CF_WITH_SCHEMA && CF_WITH_JSON
    test_schema();
#endif
    return cf_test_done();
}
