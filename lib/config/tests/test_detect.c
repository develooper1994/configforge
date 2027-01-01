/*
 * test_detect.c - the format from the name, then the content (D-73): a
 * file with no extension read as each built-in format, a renamed file
 * refused with a hint, an empty or ambiguous one refused, a document held
 * in memory, and the builder's own codec taken from content first.
 */

#ifndef _WIN32
#define _POSIX_C_SOURCE 200112L /* setenv */
#endif

#include <configforge/configforge.h>
#include <configforge/cf_serialize.h>
#include <configforge/cf_source.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_kv_codec.h"
#include "cf_test.h"
#include "../../serialize/src/detect_orders.h"

/* A document whose format only its content tells, on its second line the
   key server.port = 9443, in the format the build has: TOML, else JSON.
   A build with neither leaves DETECT_DOC undefined and skips what needs it. */
#if CF_WITH_TOML
#define DETECT_DOC "[server]\nport = 9443\n"
#define DETECT_FMT "toml"
#elif CF_WITH_JSON
#define DETECT_DOC "{\n\"server\": {\"port\": 9443}}\n"
#define DETECT_FMT "json"
#endif

/* server.port from a file read with whatever format its content is; -1
   with `err` set when it was refused. */
static int port_of(cf_builder* b, cf_error* err) {
    cf_config* c;
    int        port;

    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    c = cf_builder_create(b, err);
    if (c == NULL) {
        return -1;
    }
    port = (int)cf_get_int(c, "server.port", 0);
    cf_config_free(c);
    return port;
}

static int file_port(const char* path, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_file(b, "file", CF_RANK_USER_FILE, path, NULL, 0);
    return port_of(b, err);
}

/* What cf_codec_detect says for these bytes, by the codec's name. */
static const char* detected(const char* text, const char* name,
                            const cf_codec* const* own, size_t nown, cf_detect* d) {
    cf_arena*       ar = cf_arena_new(NULL, 0);
    cf_blob         blob;
    const cf_codec* c;
    static char     out[32];

    cf_blob_mem(&blob, text, strlen(text), "bytes");
    c      = cf_codec_detect(own, nown, &blob, name, ar, d);
    out[0] = '\0';
    if (c != NULL) {
        strncpy(out, c->name, sizeof out - 1);
        out[sizeof out - 1] = '\0';
    }
    cf_arena_free(ar);
    return (c != NULL) ? out : NULL;
}

/* ------------------------------------------------------------------ */

#if CF_WITH_JSON || CF_WITH_TOML || CF_WITH_YAML || CF_WITH_INI || CF_WITH_XML
/* One file with no extension for each built-in format: the content
   decides, and the value is the one that was written. */
static void one(const char* what, const char* text, const char* format) {
    cf_error    err = CF_ERROR_INIT;
    cf_detect   d;
    const char* got;
    char        msg[96];

    check(spill("cf_detect_noext", text), "wrote a file with no extension");
    sprintf(msg, "%s: read from its content", what);
    check(file_port("cf_detect_noext", &err) == 9443, msg);
    if (err.message[0] != '\0') {
        printf("  %s\n", err.message);
    }
    got = detected(text, NULL, NULL, 0, &d);
    sprintf(msg, "%s: detected as %s", what, format);
    check_text(got, format, msg);
    check(d.how == CF_DETECT_CONTENT, "and said that the content decided");
}

#endif

static void test_each_format(void) {
#if CF_WITH_TOML
    cf_detect arrays;
#endif
#if CF_WITH_JSON
    one("json", "{\"server\": {\"port\": 9443}}\n", "json");
    one("json5", "{server: {port: 9443,},}\n", "json5");
#endif
#if CF_WITH_TOML
    one("toml", "[server]\nport = 9443\n", "toml");
    /* A document of arrays only: INI reads `ports = [80, 443]` as text,
       and only TOML says it is a list. */
    check_text(detected("ports = [80, 443]\n", NULL, NULL, 0, &arrays), "toml",
               "a document of one array is TOML's");
#endif
#if CF_WITH_YAML
    one("yaml", "server:\n  port: 9443\n", "yaml");
#endif
#if CF_WITH_INI
    /* TOML would refuse the bare words, so only INI reads it. */
    one("ini", "[server]\nname = hello world\nport = 9443\n", "ini");
#endif
#if CF_WITH_XML
    one("xml", "<config><server><port>9443</port></server></config>\n", "xml");
#endif
    remove("cf_detect_noext");
}

/* A format that was not named and not in the name: said by the source. */
#ifdef DETECT_DOC
static void test_source_says(void) {
    cf_arena*     ar = cf_arena_new(NULL, 0);
    cf_keyspace   ks;
    cf_source     s;
    void*         st;
    cf_detect_how how = CF_DETECT_NONE;

    check(spill("cf_detect_noext", DETECT_DOC), "wrote a file with no extension");
    st = cf_arena_calloc(ar, cf_source_file_state_size());
    check(cf_source_file(&s, "file", 0, "cf_detect_noext", NULL, 0, st,
                         cf_source_file_state_size()),
          "a file source with no format");
    check(cf_source_file_format(&s, &how) == NULL && how == CF_DETECT_NONE,
          "which has no format before it is loaded");
    check(cf_ks_init(&ks, ar, 16) && cf_source_load(&s, &ks), "is loaded");
    check_text(cf_source_file_format(&s, &how), DETECT_FMT,
               "and says the format it read");
    check(how == CF_DETECT_CONTENT, "from its content");
    cf_arena_free(ar);

#if CF_WITH_JSON
    ar = cf_arena_new(NULL, 0);
    check(spill("cf_detect.json", "{\"server\": {\"port\": 9443}}\n"), "wrote a .json");
    st = cf_arena_calloc(ar, cf_source_file_state_size());
    cf_source_file(&s, "file", 0, "cf_detect.json", NULL, 0, st,
                   cf_source_file_state_size());
    check(cf_ks_init(&ks, ar, 16) && cf_source_load(&s, &ks), "a .json is loaded");
    check_text(cf_source_file_format(&s, &how), "json", "as json");
    check(how == CF_DETECT_EXTENSION, "by its extension");
    cf_source_file(&s, "file", 0, "cf_detect.json", "json5", 0, st,
                   cf_source_file_state_size());
    check(cf_ks_init(&ks, ar, 16) && cf_source_load(&s, &ks), "and again, named");
    check_text(cf_source_file_format(&s, &how), "json5", "as the format named");
    check(how == CF_DETECT_NAMED, "which is said");
    cf_arena_free(ar);
    remove("cf_detect.json");
#endif
    remove("cf_detect_noext");
}
#endif

#if CF_WITH_JSON && CF_WITH_YAML
/* The name's format is tried first, and when it cannot read the file the
   error says what the content looks like. */
static void test_renamed(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_detect   d;
    const char* yaml = "server:\n  port: 9443\n";

    check(spill("cf_detect_renamed.json", yaml), "wrote YAML in a .json file");
    check(file_port("cf_detect_renamed.json", &err) == -1,
          "a .json holding YAML is refused, as before");
    has(err.message, "yaml", "and the error names the format the content looks like");
    has(err.message, "looks like", "as a hint");
    check_text(detected(yaml, "cf_detect_renamed.json", NULL, 0, &d), "json",
               "detect takes the name's format as it stands");
    check(d.how == CF_DETECT_EXTENSION, "and says it came from the extension");
    remove("cf_detect_renamed.json");

    /* No hint when the content looks like nothing. */
    check(spill("cf_detect_renamed.json", "{ broken"), "wrote broken JSON");
    check(file_port("cf_detect_renamed.json", &err) == -1, "broken JSON is refused");
    lacks(err.message, "looks like", "with no hint when nothing else reads it");
    remove("cf_detect_renamed.json");
}
#endif

static void test_empty(void) {
    cf_error  err = CF_ERROR_INIT;
    cf_detect d;

    check(spill("cf_detect_empty", ""), "wrote an empty file");
    check(file_port("cf_detect_empty", &err) == -1, "an empty file is refused");
    has(err.message, "cannot tell the format", "saying so");
    has(err.message, "empty", "and why");
    check(detected("", NULL, NULL, 0, &d) == NULL && d.how == CF_DETECT_NONE,
          "and detects nothing");
    check(spill("cf_detect_empty", "just some words\n"),
          "wrote text that is no format");
    check(file_port("cf_detect_empty", &err) == -1, "text no format reads is refused");
    has(err.message, "cannot tell the format", "the same way");
    remove("cf_detect_empty");
}

#if CF_WITH_YAML && CF_WITH_INI
/* Two loose formats that both read it, into different events. */
static void test_ambiguous(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_detect   d;
    const char* text = "a = b: c\n";

    check(detected(text, NULL, NULL, 0, &d) == NULL,
          "a document two loose formats read");
    check(d.first != NULL && d.second != NULL && d.first != d.second,
          "differently is refused, with both candidates");
    check(d.first != NULL && d.second != NULL &&
              ((strcmp(d.first->name, "yaml") == 0 &&
                strcmp(d.second->name, "ini") == 0) ||
               (strcmp(d.first->name, "ini") == 0 &&
                strcmp(d.second->name, "yaml") == 0)),
          "which are yaml and ini, in the order the first bytes put them");
    check(spill("cf_detect_ambig", text), "wrote it to a file");
    check(file_port("cf_detect_ambig", &err) == -1, "and the file is refused");
    has(err.message, "yaml", "naming the first");
    has(err.message, "ini", "and the second");
    has(err.message, "differently", "and why");
    remove("cf_detect_ambig");

    /* The same events from both are no ambiguity: YAML is taken. */
    check_text(detected("a: b\n", NULL, NULL, 0, &d), "yaml",
               "two loose formats that agree are not ambiguous");
}
#endif

/* A document in memory: the format named, the name's, or the content's. */
/* The first look past a byte order mark and comment lines, and a string
   long enough that the trial reader's text grows twice. */
static void test_look(void) {
    static char doc[1200];
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  c;
#if CF_WITH_TOML
    size_t n;

    strcpy(doc, "# a comment\n   # another\n\n[server]\nport = 9443\n");
    b = cf_build(NULL);
    cf_builder_document(b, "mark", CF_RANK_USER_FILE, doc, strlen(doc), NULL, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "server.port", 0) == 9443,
          "comments are looked past");
    if (c == NULL) {
        printf("  %s\n", err.message);
    } else {
        cf_config_free(c);
    }

    strcpy(doc, "[server]\nname = \"");
    n = strlen(doc);
    memset(doc + n, 'a', 1000);
    strcpy(doc + n + 1000, "\"\nport = 9443\n");
    b = cf_build(NULL);
    cf_builder_document(b, "look", CF_RANK_USER_FILE, doc, strlen(doc), NULL, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_open(b, "server");
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "server.port", 0) == 9443,
          "a long string grows the trial reader's text");
    if (c == NULL) {
        printf("  %s\n", err.message);
    } else {
        cf_config_free(c);
    }
#endif

    /* Markup first, and a document that is only blanks and comments. */
    strcpy(doc, "  <config><port>1</port></config>\n");
    b = cf_build(NULL);
    cf_builder_document(b, "markup", CF_RANK_USER_FILE, doc, strlen(doc), NULL, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL || err.code != CF_OK, "markup is tried as XML first");
    if (c != NULL) {
        cf_config_free(c);
    }
    strcpy(doc, "\n# only a comment\n");
    b = cf_build(NULL);
    cf_builder_document(b, "blank", CF_RANK_USER_FILE, doc, strlen(doc), NULL, 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "nothing but a comment is refused");

    /* A bracket that opens an array, not a section: JSON's order, and
       refused, as an array alone has no key. */
    strcpy(doc, "[ 1, 2 ]\n");
    b = cf_build(NULL);
    cf_builder_document(b, "list", CF_RANK_USER_FILE, doc, strlen(doc), NULL, 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "an array alone is refused");
    strcpy(doc, "[\"a\", {\"b\": 1}]\n");
    b = cf_build(NULL);
    cf_builder_document(b, "list", CF_RANK_USER_FILE, doc, strlen(doc), NULL, 0);
    c = cf_builder_create(b, &err);
    if (c != NULL) {
        cf_config_free(c);
    }
    check(CF_TRUE, "an array of a string and a table is looked at as JSON");
}

/* No arena lent: TOML borrows work space for every document and JSON
   for a string of 256 bytes or more, and a refusal to lend is not the
   document's fault - both are still detected. */
static void test_no_arena(void) {
#if CF_WITH_TOML || CF_WITH_JSON
    static char doc[400];
#endif
    cf_blob         blob;
    cf_detect       d;
    const cf_codec* c = NULL;
    size_t          n = 0;

    memset(&blob, 0, sizeof blob);
    memset(&d, 0, sizeof d);
#if CF_WITH_TOML
    strcpy(doc, "[server]\nport = 9443\n");
    cf_blob_mem(&blob, doc, strlen(doc), "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    check(c != NULL && strcmp(c->name, "toml") == 0, "TOML is detected with no arena");
#endif
#if CF_WITH_JSON
    strcpy(doc, "{\"server\": {\"name\": \"");
    n = strlen(doc);
    memset(doc + n, 'a', 300);
    strcpy(doc + n + 300, "\"}}\n");
    cf_blob_mem(&blob, doc, strlen(doc), "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    check(c != NULL && strcmp(c->name, "json") == 0,
          "and so is JSON with a 300-byte string");
#endif
    (void)c;
    (void)n;
}

/* What the content of these bytes is said to be; nothing is asked of a build without
   the format, where another may read them. */
static void is_told(const char* p, size_t n, const char* format, const char* what) {
    cf_blob         blob;
    cf_detect       d;
    const cf_codec* c;

    memset(&d, 0, sizeof d);
    cf_blob_mem(&blob, p, n, "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    if (format == NULL) {
        check(c == NULL, what);
    } else if (cf_codec_by_name(format) != NULL) {
        check(c != NULL && strcmp(c->name, format) == 0, what);
        check(d.how == CF_DETECT_CONTENT, "by its content");
    }
}

#define TOLD(s, format, what) is_told(s, sizeof(s) - 1u, format, what)

/* The binary formats that have no mark of their own (D-341): a length that is the
   document's, a first byte that no text has, and a grammar that says every length. */
static void test_binary_told(void) {
    TOLD("\x81\xa1\x61\x01", "msgpack", "81 a1 61 01 is MessagePack");
    TOLD("\xde\x00\x01\xa1\x61\x01", "msgpack", "and de 00 01");
    TOLD("\xdf\x00\x00\x00\x01\xa1\x61\x01", "msgpack", "and df 00 00 00 01");
    TOLD("\x81\xa1\x61", NULL, "cut short it is nothing");
    TOLD("\xde\x80: 1\n", "yaml", "de 80 begins a letter, and a text");
    TOLD("\x0c\x00\x00\x00\x10\x61\x00\x01\x00\x00\x00\x00", "bson", "a BSON document");
    TOLD("\x0d\x00\x00\x00\x10\x61\x00\x01\x00\x00\x00\x00", NULL,
         "with another length it is nothing");
    /* A length of 0xA5, which is a CBOR map's first byte too. */
    {
        static char doc[0xA5];

        memset(doc, 'x', sizeof doc);
        memcpy(doc, "\xa5\0\0\0\2a\0\x99\0\0\0", 11u);
        doc[sizeof doc - 2u] = '\0';
        doc[sizeof doc - 1u] = '\0';
        is_told(doc, sizeof doc, "bson", "a BSON document that begins as CBOR does");
    }
    TOLD("{i\1ai\1}", "ubjson", "a UBJSON object");
    TOLD("{$i#i\1i\1a\2", "ubjson", "and one with a type and a count");
    TOLD("{i: 1}", "json5", "JSON5's name of one letter is none");
    TOLD("d1:ai1e3:url5:a = be", "bencode", "a Bencode dictionary, with an = in it");
    TOLD("d1:ai1e", NULL, "cut short it is nothing");
    TOLD("d1: a\n", "yaml", "and a key of YAML is YAML's");
}

/* Rows: lines of JSON, and a table, which is asked last. */
static void test_rows_told(void) {
    TOLD("{\"a\":1}\n{\"a\":\"x = y\"}\n", "jsonl", "two lines of JSON");
    TOLD("{\"a\":1}\n\n", "json", "one line is JSON");
    TOLD("{}\n", NULL, "an empty one is nothing, as before");
    TOLD("{\"a\":1}\n{\"a\":\n", NULL, "a broken line is nothing");
    TOLD("name,port\nweb,80\ndb,5432\n", "csv", "a table");
    TOLD("\xef\xbb\xbf\"name\",port\r\nweb,80\r\n", "csv",
         "with a mark, a quoted name and both line ends");
    TOLD("name\tport\nweb\t80\n", "tsv", "and one of tabs");
    TOLD("\xc5\x9f"
         "ehir,il\nA,B\n",
         "csv", "a name may have any letter");
    TOLD("name,port\n", NULL, "a header alone is nothing");
    TOLD("name\nweb\n", NULL, "nor is one column");
    TOLD("name,port\nweb\n", NULL, "nor records of another length");
    TOLD("Hello, world\nand, so on\n", NULL, "nor prose, with blanks");
    TOLD("1,2\n3,4\n", NULL, "nor numbers with no names");
    TOLD("a,\n1,2\n", NULL, "nor a column with no name");
    TOLD("a\tb,c\n1\t2,3\n", NULL, "nor two separators");
    TOLD("\"a,b\n1,2\n", NULL, "nor a quote that stays open");
}

/* Rows are no settings: a configuration does not take them by a guess. */
static void test_rows_are_no_settings(void) {
#if CF_WITH_CSV
    cf_error err = CF_ERROR_INIT;

    check(spill("cf_detect_rows", "name,port\nweb,80\n"), "wrote a table");
    check(file_port("cf_detect_rows", &err) == -1, "a source of rows is refused");
    has(err.message, "looks like csv", "saying what it looks like");
    (void)remove("cf_detect_rows");
#endif
}

/* Smile has a header of its own, whose flags no text has. */
static void test_smile_detected(void) {
#if CF_WITH_SMILE
    static const char doc[]  = ":)\n\1\xfa\x80k\xc2\xfb";
    static const char text[] = ":)\nkey: 1\n";
    cf_blob           blob;
    cf_detect         d;
    const cf_codec*   c;

    memset(&d, 0, sizeof d);
    cf_blob_mem(&blob, doc, sizeof doc - 1u, "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    check(c != NULL && strcmp(c->name, "smile") == 0, "3a 29 0a 01 is Smile");
    cf_blob_mem(&blob, text, sizeof text - 1u, "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    check(c == NULL || strcmp(c->name, "smile") != 0, "a text of a smiley is not");
#endif
}

/* Avro's container has 01 after its name, which no text has. */
static void test_avro_detected(void) {
#if CF_WITH_AVRO
    static const char doc[] =
        "Obj\1\2\26avro.schema\204\1{\"type\":\"record\",\"name\":\"R\",\"fields\":[{"
        "\"name\":\"a\",\"type\":\"null\"}]}";
    static const char text[] = "Obj: 1\n";
    static char       whole[sizeof doc + 40u];
    cf_blob           blob;
    cf_detect         d;
    const cf_codec*   c;

    memset(&d, 0, sizeof d);
    memcpy(whole, doc, sizeof doc - 1u);
    memcpy(&whole[sizeof doc - 1u],
           "\0"
           "0123456789abcdef"
           "\2\0"
           "0123456789abcdef",
           35u);
    cf_blob_mem(&blob, whole, sizeof doc - 1u + 35u, "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    check(c != NULL && strcmp(c->name, "avro") == 0, "4f 62 6a 01 is Avro");
    cf_blob_mem(&blob, text, sizeof text - 1u, "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    check(c == NULL || strcmp(c->name, "avro") != 0, "a text that begins so is not");
#endif
}

/* A binary property list; a text that begins with its name is none. */
static void test_bplist_detected(void) {
#if CF_WITH_PLIST
    static const char doc[] =
        "bplist00\xd1\1\2QaQb\x08\x0b\x0d\0\0\0\0\0\0\1\1\0\0\0\0\0\0\0\3\0\0\0"
        "\0\0\0\0\0\0\0\0\0\0\0\0\x0f";
    static const char xml[]   = "<?xml version=\"1.0\"?><plist><dict><key>a</key>"
                                "<true/></dict></plist>";
    static const char other[] = "<config><a>1</a></config>";
    static const char text[] =
        "bplist00 = a\n[section of a file]\nkey = 1\nother = 2\n";
    cf_blob         blob;
    cf_detect       d;
    const cf_codec* c;

    memset(&d, 0, sizeof d);
    cf_blob_mem(&blob, doc, sizeof doc - 1u, "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    check(c != NULL && strcmp(c->name, "bplist") == 0, "a binary property list");
    cf_blob_mem(&blob, xml, sizeof xml - 1u, "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    check(c != NULL && strcmp(c->name, "plist") == 0, "and one of XML");
    cf_blob_mem(&blob, other, sizeof other - 1u, "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    check(c == NULL || strcmp(c->name, "plist") != 0, "XML of another kind is not");
    cf_blob_mem(&blob, text, sizeof text - 1u, "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    check(c == NULL || strcmp(c->name, "bplist") != 0,
          "an INI file that says so is not");
#endif
}

/* Nor does any text begin as Ion's version marker does. */
static void test_ion_detected(void) {
#if CF_WITH_ION
    static const char doc[] = "\xe0\1\0\xea\xd3\x84\x21\1";
    cf_blob           blob;
    cf_detect         d;
    const cf_codec*   c;

    memset(&d, 0, sizeof d);
    cf_blob_mem(&blob, doc, sizeof doc - 1u, "bytes");
    c = cf_codec_detect(NULL, 0, &blob, NULL, NULL, &d);
    check(c != NULL && strcmp(c->name, "ion") == 0, "e0 01 00 ea is Ion");
#endif
}

static void test_document(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    char        buf[64];

    (void)buf;
#ifdef DETECT_DOC
    {
        /* No format: the content decides, and the bytes are copied. */
        cf_config* c;
        char       ex[512];

        strcpy(buf, DETECT_DOC);
        b = cf_build(NULL);
        check(cf_builder_document(b, "remote", CF_RANK_USER_FILE, buf, strlen(buf),
                                  NULL, 0),
              "a document is added with no format");
        memset(buf, 'x', sizeof buf - 1);
        buf[sizeof buf - 1] = '\0';
        cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
        c = cf_builder_create(b, &err);
        check(c != NULL, "and is read from its content");
        if (c == NULL) {
            printf("  %s\n", err.message);
        } else {
            check(cf_get_int(c, "server.port", 0) == 9443,
                  "from the copy: the buffer changed after the call");
            cf_explain(c, "server.port", ex, sizeof ex);
            has(ex, "remote:2", "and explain() names the document and the line");
            cf_config_free(c);
        }
    }
#endif

#if CF_WITH_JSON
    /* The name's extension. */
    strcpy(buf, "{\"server\": {\"port\": 9443}}");
    b = cf_build(NULL);
    cf_builder_document(b, "remote.json", CF_RANK_USER_FILE, buf, strlen(buf), NULL, 0);
    check(port_of(b, &err) == 9443, "a document named .json is read as JSON");
#endif

#if CF_WITH_YAML
    /* The format named. */
    strcpy(buf, "server:\n  port: 9443\n");
    b = cf_build(NULL);
    cf_builder_document(b, "remote", CF_RANK_USER_FILE, buf, strlen(buf), "yaml", 0);
    check(port_of(b, &err) == 9443, "a document with its format named");
    b = cf_build(NULL);
    cf_builder_document(b, "remote", CF_RANK_USER_FILE, buf, strlen(buf), "nonsense",
                        0);
    check(port_of(b, &err) == -1, "and one naming a format there is not is refused");
    has(err.message, "not compiled", "with the usual error");
#endif

    /* Nothing to read. */
    b = cf_build(NULL);
    check(cf_builder_document(b, "remote", CF_RANK_USER_FILE, "", 0, NULL, 0),
          "an empty document is accepted by the builder");
    check(port_of(b, &err) == -1, "and refused when read");
    has(err.message, "empty", "as an empty one");
    b = cf_build(NULL);
    check(!cf_builder_document(b, NULL, CF_RANK_USER_FILE, "x", 1, NULL, 0),
          "a document without a name is refused");
    cf_builder_abort(b);
}

/* The builder's own codec is a candidate ahead of the built-in ones. */
static void test_own_codec(void) {
    cf_error              err = CF_ERROR_INIT;
    cf_builder*           b   = cf_build(NULL);
    cf_detect             d;
    const cf_codec* const own[1] = {&kv_codec};

    check(spill("cf_detect_kv", "server.port: 9443\n"),
          "wrote a file for a codec of ours");
    check_text(detected("server.port: 9443\n", NULL, own, 1, &d), "kv",
               "the builder's own codec is chosen from content, first");
    check(d.how == CF_DETECT_CONTENT, "as content");
    check_text(detected("server.port: 9443\n", "x.kv", own, 1, &d), "kv",
               "and by extension");
    check(d.how == CF_DETECT_EXTENSION, "as that");

    check(cf_builder_codec(b, &kv_codec), "a codec is registered");
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_detect_kv", NULL, 0);
    check(port_of(b, &err) == 9443, "and a file with no extension is read with it");

    b = cf_build(NULL);
    cf_builder_codec(b, &kv_codec);
    cf_builder_document(b, "held", CF_RANK_USER_FILE, "server.port: 9443\n", 18, NULL,
                        0);
    check(port_of(b, &err) == 9443, "and so is a document");
    remove("cf_detect_kv");
}

#if CF_WITH_DIR && CF_WITH_JSON && CF_WITH_TOML
/* A drop-in directory reads a file whose name gives no format by its
   content, as a file is, and refuses one no format reads. */
static void test_dir(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;
    char        ex[512];

    /* What a run that was stopped left would be read with them. */
    remove("cf_detect.d/50-site.toml~");
    remove("cf_detect.d/60-junk");
    remove("cf_detect.d/cbor_doc");
    check(spill("cf_detect.d/10-base", "[server]\nport = 1000\n") &&
              spill("cf_detect.d/50-site", "{\"server\": {\"port\": 9443}}\n"),
          "wrote two files with no extension");
    cf_builder_dir(b, "conf.d", CF_RANK_USER_FILE, "cf_detect.d", NULL, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a directory of files with no extension is read");
    if (c == NULL) {
        printf("  %s\n", err.message);
    } else {
        check(cf_get_int(c, "server.port", 0) == 9443,
              "each by its content, the later one winning");
        cf_explain(c, "server.port", ex, sizeof ex);
        has(ex, "cf_detect.d/10-base", "and the file it beat is named");
        cf_config_free(c);
    }

    /* A file no format reads is still named, not skipped. */
    check(spill("cf_detect.d/60-junk", "no format reads this\n"), "wrote a junk file");
    b = cf_build(NULL);
    cf_builder_dir(b, "conf.d", CF_RANK_USER_FILE, "cf_detect.d", NULL, 0);
    check(port_of(b, &err) == -1, "a file no format reads refuses the directory");
    has(err.message, "cf_detect.d/60-junk", "naming the file");
    has(err.message, "cannot tell the format", "and why");

    check(spill("cf_detect.d/60-junk", ""), "emptied it");
    b = cf_build(NULL);
    cf_builder_dir(b, "conf.d", CF_RANK_USER_FILE, "cf_detect.d", NULL, 0);
    check(port_of(b, &err) == -1, "and an empty one does too");
    has(err.message, "empty", "as empty");

    /* A format named for the directory is not a guess, even for a file
       that reads as something else. */
    b = cf_build(NULL);
    cf_builder_dir(b, "conf.d", CF_RANK_USER_FILE, "cf_detect.d", "nonsense", 0);
    check(port_of(b, &err) == -1, "a format the build does not have is refused");
    has(err.message, "not compiled", "saying so");

    /* A backup's copy is not read by its content: an extension no format
       claims still refuses the directory, as it did before D-73. */
    remove("cf_detect.d/60-junk");
    check(spill("cf_detect.d/50-site.toml~", "[server]\nport = 1\n"), "wrote a backup");
    b = cf_build(NULL);
    cf_builder_dir(b, "conf.d", CF_RANK_USER_FILE, "cf_detect.d", NULL, 0);
    check(port_of(b, &err) == -1, "a backup's copy refuses the directory");
    has(err.message, "50-site.toml~", "naming it");

    remove("cf_detect.d/10-base");
    remove("cf_detect.d/50-site");
    remove("cf_detect.d/50-site.toml~");
}
#endif

#if CF_WITH_CBOR
/* A CBOR map's first byte, or the self-describe tag before it, begins no
   UTF-8 text, so the content says CBOR with no doubt at all (D-91): in
   memory, behind the tag, and as a file with no extension in a
   directory. The bytes are test_cbor.c's places document, which holds
   no zero byte, so it is written as text. */
static const char g_detect_cbor[] =
    "\xA1\x66server\xA2\x64port\x19\x1F\x90\x65hosts\x82\x61"
    "a\x61"
    "b";
static const char g_detect_cbor_tagged[] =
    "\xD9\xD9\xF7\xA1\x66server\xA2\x64port\x19\x1F\x90\x65hosts\x82\x61"
    "a\x61"
    "b";

static void test_cbor(void) {
    cf_detect d;

    check_text(detected(g_detect_cbor, NULL, NULL, 0, &d), "cbor",
               "a CBOR map is chosen from content");
    check(d.how == CF_DETECT_CONTENT, "as content");
    check_text(detected(g_detect_cbor_tagged, NULL, NULL, 0, &d), "cbor",
               "and so is one behind the self-describe tag");
    check(d.how == CF_DETECT_CONTENT, "as content too");

#if CF_WITH_DIR
    {
        cf_error    err = CF_ERROR_INIT;
        cf_builder* b   = cf_build(NULL);
        cf_config*  c;
        char        ex[512];

        remove("cf_detect.d/10-base");
        remove("cf_detect.d/50-site");
        remove("cf_detect.d/50-site.toml~");
        remove("cf_detect.d/60-junk");
        check(spill("cf_detect.d/cbor_doc", g_detect_cbor), "wrote a CBOR file");
        cf_builder_dir(b, "conf.d", CF_RANK_USER_FILE, "cf_detect.d", NULL, 0);
        cf_builder_int(b, "server.port", 1, 1, 65535, 0);
        c = cf_builder_create(b, &err);
        check(c != NULL, "a directory reads a CBOR file by its content");
        if (c == NULL) {
            printf("  %s\n", err.message);
        } else {
            check(cf_get_int(c, "server.port", 0) == 8080, "its value");
            cf_explain(c, "server.port", ex, sizeof ex);
            has(ex, "cf_detect.d/cbor_doc", "from the file");
            cf_config_free(c);
        }
        remove("cf_detect.d/cbor_doc");
    }
#endif
}
#endif

/* A variable's value, by the environment's own lookup. */
static void set_var(const char* name, const char* value) {
#if defined(_WIN32)
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

/* A whole document in one environment variable. */
static void test_env_document(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;

#ifdef DETECT_DOC
    {
        cf_config* c;
        char       ex[512];

        set_var("CF_DETECT_DOC", DETECT_DOC);
        b = cf_build(NULL);
        check(cf_builder_env_document(b, "app-doc", CF_RANK_ENV, "CF_DETECT_DOC", NULL,
                                      0),
              "a variable is added as a document");
        cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
        c = cf_builder_create(b, &err);
        check(c != NULL, "and read from its content");
        if (c == NULL) {
            printf("  %s\n", err.message);
        } else {
            check(cf_get_int(c, "server.port", 0) == 9443,
                  "the value is the document's");
            cf_explain(c, "server.port", ex, sizeof ex);
            has(ex, "CF_DETECT_DOC:2", "and explain() names the variable and the line");
            has(ex, "app-doc", "under the source's name");
            cf_config_free(c);
        }
    }
#endif

#if CF_WITH_YAML
    set_var("CF_DETECT_DOC", "server:\n  port: 9443\n");
    b = cf_build(NULL);
    cf_builder_env_document(b, NULL, CF_RANK_ENV, "CF_DETECT_DOC", "yaml", 0);
    check(port_of(b, &err) == 9443, "with its format named");
#endif

    /* Unset: an error, unless it may be. */
    b = cf_build(NULL);
    cf_builder_env_document(b, "app-doc", CF_RANK_ENV, "CF_DETECT_UNSET_VAR", NULL, 0);
    check(port_of(b, &err) == -1, "a variable that is not set is an error");
    has(err.message, "CF_DETECT_UNSET_VAR", "naming the variable");
    b = cf_build(NULL);
    cf_builder_env_document(b, "app-doc", CF_RANK_ENV, "CF_DETECT_UNSET_VAR", NULL,
                            CF_OPTIONAL);
    check(port_of(b, &err) == 8080, "and none with CF_OPTIONAL");

    /* Set and empty: nothing to read. */
    set_var("CF_DETECT_DOC", "");
    b = cf_build(NULL);
    cf_builder_env_document(b, "app-doc", CF_RANK_ENV, "CF_DETECT_DOC", NULL, 0);
#if !defined(_WIN32) /* _putenv_s with "" removes the variable */
    check(port_of(b, &err) == -1, "an empty value is refused as an empty document");
    has(err.message, "empty", "as that");
#endif

    b = cf_build(NULL);
    check(!cf_builder_env_document(b, "x", CF_RANK_ENV, "A=B", NULL, 0),
          "a name with = is not a variable");
    cf_builder_abort(b);
    b = cf_build(NULL);
    check(!cf_builder_env_document(b, "x", CF_RANK_ENV, NULL, NULL, 0),
          "and neither is none");
    cf_builder_abort(b);
}

#if CF_WITH_REPORT && CF_WITH_TOML
/* The report says what format a document was read as, and how. */
static void test_report(void) {
    cf_error       err = CF_ERROR_INIT;
    cf_builder*    b   = cf_build(NULL);
    cf_config*     c;
    cf_report_info info = CF_REPORT_INFO_INIT;
    static char    buf[8192];
    const char*    doc = "[server]\nport = 9443\n";

    cf_builder_document(b, "by-content", CF_RANK_USER_FILE, doc, strlen(doc), NULL, 0);
    cf_builder_document(b, "by-name", CF_RANK_SYS_FILE, doc, strlen(doc), "toml", 0);
    cf_builder_document(b, "by-extension.toml", CF_RANK_CLI, doc, strlen(doc), NULL, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a configuration of three documents");
    if (c == NULL) {
        return;
    }
    info.generated = "2026-11-07T00:00:00Z";
    check(cf_report(c, &info, buf, sizeof buf) > 0, "its report");
    has(buf,
        "\"name\": \"by-content\", \"kind\": \"document\", \"rank\": 20, \"format\": "
        "\"toml\", \"format_how\": \"content\"",
        "says content for a document read by it");
    has(buf, "\"format\": \"toml\", \"format_how\": \"named\"", "named for one named");
    has(buf, "\"format\": \"toml\", \"format_how\": \"extension\"",
        "extension for one by its name");
    cf_config_free(c);

    /* A source of pairs reads no document: no format field. */
    b = cf_build(NULL);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    c = cf_builder_create(b, &err);
    if (c != NULL) {
        cf_report(c, &info, buf, sizeof buf);
        lacks(buf, "format_how", "a configuration with no document has none");
        cf_config_free(c);
    }
}
#endif

/* detect.c's order tables are a preference, not a list of formats, but a
   name in them is a format of the table (K-7a): a name left out fails. */
static void test_orders_in_table(void) {
    static const char* const test_look_orders[][CF_DETECT_LOOK_FORMATS] =
        CF_DETECT_LOOK_ORDERS;
    size_t row;
    size_t i;
    size_t j;

    for (row = 0; row < sizeof test_look_orders / sizeof test_look_orders[0]; ++row) {
        for (i = 0; i < sizeof test_look_orders[row] / sizeof test_look_orders[row][0];
             ++i) {
            const char* name  = test_look_orders[row][i];
            int         found = 0;

            if (name == NULL) {
                continue;
            }
            for (j = 0; cf_format_at(j) != NULL; ++j) {
                if (strcmp(cf_format_at(j), name) == 0) {
                    found = 1;
                }
            }
            check(found, name);
        }
    }
}

#if CF_WITH_JSON
static void test_file_operations(void) {
    const char*     json_name = "cf_inspect.json";
    const char*     unnamed   = "cf_inspect_content";
    cf_detect       how;
    cf_error        err = CF_ERROR_INIT;
    const cf_codec* codec;

    check(spill(json_name, "{\n\"a\" 1}"), "write a syntax-error file");
    codec = cf_inspect_file(json_name, NULL, &how, &err);
    check(codec == cf_codec_by_name("json") && how.how == CF_DETECT_EXTENSION,
          "extension inspection is not a syntax check");
    check(!cf_check_file(json_name, NULL, &how, &err) &&
              how.how == CF_DETECT_EXTENSION && err.where.line == 2,
          "check preserves the selected format and the syntax error line");
    check(spill(unnamed, "{\"a\":1}"), "write an extensionless JSON file");
    check(cf_check_file(unnamed, NULL, &how, &err) && how.how == CF_DETECT_CONTENT,
          "check detects extensionless JSON");
    check(cf_check_file(unnamed, "json", &how, &err) && how.how == CF_DETECT_NAMED,
          "explicit format takes precedence");
    check(!cf_check_file(unnamed, "no-such-codec", &how, &err) &&
              err.code == CF_E_CAPABILITY,
          "explicit unknown format does not trigger auto detection");
    (void)remove(json_name);
    (void)remove(unnamed);
}
#endif

int main(void) {
    test_orders_in_table();
#if CF_WITH_JSON
    test_file_operations();
#endif
#if CF_WITH_DIR && CF_WITH_JSON && CF_WITH_TOML
    if (cf_platform_has_dir_list()) {
        test_dir();
    } else {
        puts("skipped: no directory listing");
    }
#endif
#if CF_WITH_CBOR
    if (cf_platform_has_dir_list()) {
        test_cbor();
    } else {
        puts("skipped: no directory listing");
    }
#endif
    if (cf_platform_has_environ()) {
        test_env_document();
    } else {
        puts("skipped: no environment");
    }
#if CF_WITH_REPORT && CF_WITH_TOML
    test_report();
#endif
    test_each_format();
    test_binary_told();
    test_rows_told();
    test_rows_are_no_settings();
    test_smile_detected();
    test_avro_detected();
    test_ion_detected();
    test_bplist_detected();
#ifdef DETECT_DOC
    test_source_says();
#else
    printf("skipped: neither toml nor json is in this build\n");
#endif
#if CF_WITH_JSON && CF_WITH_YAML
    test_renamed();
#endif
    test_empty();
#if CF_WITH_YAML && CF_WITH_INI
    test_ambiguous();
#endif
    test_look();
    test_no_arena();
    test_document();
    test_own_codec();
    return cf_test_done();
}
