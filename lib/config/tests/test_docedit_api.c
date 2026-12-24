/*
 * test_docedit_api.c - cf_docedit.h (F-3j, D-226): a document's bytes and a
 * file changed by a program, and the comments kept or cut.
 *
 * What an editor does to each format is test_docedit.c's; here are the calls,
 * and every place a comment may be and may not be.
 */

#include <configforge/cf_docedit.h>
#include <configforge/cf_file.h>
#include <configforge/configforge.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "cf_oom.h"
#include "cf_test.h"

#define PATH "docedit_api.toml"

/* The document after `ch`, or the error's message. */
static char   got[4096];
static size_t got_n;

static void say(int ok, const char* fmt, ...) CF_PRINTFLIKE(2, 3);

static void say(int ok, const char* fmt, ...) {
    static char what[9000];
    va_list     ap;

    va_start(ap, fmt);
    (void)vsprintf(what, fmt, ap);
    va_end(ap);
    check(ok, what);
}

static cf_bool run(const char* format, const char* in, const cf_doc_change* ch,
                   size_t count, cf_comments comments) {
    cf_docedit_options o;
    cf_error           err = CF_ERROR_INIT;
    char*              out = NULL;
    cf_bool            ok;

    cf_docedit_options_init(&o);
    o.comments = comments;
    got[0]     = '\0';
    ok = cf_docedit_bytes(format, in, strlen(in), ch, count, &out, &got_n, &o, &err);
    say(ok == (out != NULL), "%s: out is set on success alone", format);
    (void)sprintf(got, "%.4000s", (ok && out != NULL) ? out : err.message);
    if (ok && out != NULL) {
        say(out[got_n] == '\0', "%s: a NUL after the bytes", format);
    }
    cf_docedit_free(out);
    cf_error_clear(&err);
    return ok;
}

#if CF_WITH_DOCEDIT

/* `in` with its comments cut is `want`. */
static void bare(const char* format, const char* in, const char* want) {
    if (cf_codec_by_name(format) == NULL) {
        return;
    }
#if defined(CF_YAML_LIBYAML) || defined(CF_YAML_LIBFYAML)
    if (strcmp(format, "yaml") == 0) {
        return; /* its editor is the built-in parser's */
    }
#endif
    say(run(format, in, NULL, 0u, CF_COMMENTS_DROP), "%s: cut: %s\n%s", format, got,
        in);
    check_text(got, want, format);
    /* A second time there is nothing to cut. */
    say(run(format, want, NULL, 0u, CF_COMMENTS_DROP), "%s: again: %s", format, got);
    check_text(got, want, format);
}

static void test_comments(void) {
    bare("toml",
         "# top\n\n# of a\n  # indented\na = 1 # one\r\nb = '# no' # yes\n[t] # t\n"
         "c = \"\\\"# no\" #\nl = [ # open\n  1, # one\n  # alone\n  2 ]\n"
         "m = \"\"\"\n# no \\\"\"\"\" # x\nn = '''# no''''# y\nd = 2 # last",
         "\na = 1\r\nb = '# no'\n[t]\nc = \"\\\"# no\"\nl = [\n  1,\n  2 ]\n"
         "m = \"\"\"\n# no \\\"\"\"\"\nn = '''# no''''\nd = 2");
    bare("json5",
         "// top\n{ /* a */ a: 1, // one\n  /* b */\n  /* c */ b: '// no', /* two\n"
         "  lines */ c: \"/* no */\", d/**/:2, /* x */ /* y */\n  e: [1,/* z */2]\n}\n"
         "/* end */",
         "{ a: 1,\n  b: '// no', c: \"/* no */\", d:2,\n  e: [1,2]\n}\n");
    bare("ini",
         "; top\nk = v ; no\n  # two\n[s] ; three\n\n[t;u]#four\na = \"b # no\"\n#",
         "k = v ; no\n[s]\n\n[t;u]\na = \"b # no\"\n");
    bare("properties",
         "# top\\\na = 1 # no\\\n  # no, it goes on\n ! two\r\nb = 2\\\\\n# "
         "three\rc=3\n",
         "a = 1 # no\\\n  # no, it goes on\nb = 2\\\\\nc=3\n");
    bare("yaml",
         "# top\n--- # start\na: 1 # one\nb: \"# no\" # yes\nc: x#y # z\nd: | # block\n"
         "  # no\n  text\n# after\ne: [1, # in\n  2] # out\nf: &an # anchor\n  g: 3\n"
         "h: # none\n'i # no': 'it''s # no'\nj: k\n  l # tail\n# end",
         "---\na: 1\nb: \"# no\"\nc: x#y\nd: |\n  # no\n  text\ne: [1,\n  2]\n"
         "f: &an\n  g: 3\nh:\n'i # no': 'it''s # no'\nj: k\n  l\n");
    /* The first line after a byte order mark is a line. */
    bare("yaml", "\xEF\xBB\xBF# top\na: 1 # x\n",
         "\xEF\xBB\xBF"
         "a: 1\n");
    /* JSON5 ends a line at a CR and at U+2028, too. */
    bare("json5", "{//c\r\"a\":1}", "{\r\"a\":1}");
    bare("json5", "// top\r{//c\xE2\x80\xA8\"a\":1}", "{\xE2\x80\xA8\"a\":1}");
    /* What follows the comment is not the block scalar's before it. */
    bare("yaml", "a: |+\n  t\n\n# c\n\n \n# d\nb: 1\n", "a: |+\n  t\n\nb: 1\n");
    bare("yaml", "a: >2+ # h\n  t\n# c\n\n", "a: >2+\n  t\n");
    bare("yaml", "a: |\n  t\n# c\n\nb: 1\n", "a: |\n  t\n\nb: 1\n");
    /* A strict JSON document has none, and is left as it is. */
    bare("json", "{ \"a\" : \"// no\" }", "{ \"a\" : \"// no\" }");
}

#endif /* CF_WITH_DOCEDIT */

static void test_bytes(void) {
    static const char doc[] = "# c\n[s]\nport = 80 # http\nhost = 'a'\n";
    cf_doc_change     ch[2];
    cf_error          err = CF_ERROR_INIT;
    char*             out;
    size_t            n;

    ch[0].key = "s.port";
    ch[0].op  = CF_DOC_SET;
    cf_value_int(&ch[0].value, 81);
    ch[1].key = "s.host";
    ch[1].op  = CF_DOC_UNSET;
    if (cf_codec_by_name("toml") != NULL && cf_has_feature("docedit")) {
        say(run("toml", doc, ch, 2u, CF_COMMENTS_KEEP), "%s", got);
        check_text(got, "# c\n[s]\nport = 81 # http\n", "kept");
        say(run("toml", doc, ch, 2u, CF_COMMENTS_DROP), "%s", got);
        check_text(got, "[s]\nport = 81\n", "cut");
        ch[0].key = "s";
        say(!run("toml", doc, ch, 2u, CF_COMMENTS_KEEP), "a table is set");
        has(got, "'s' is a table", "in those words");
        ch[0].key = NULL;
        say(!run("toml", doc, ch, 2u, CF_COMMENTS_KEEP), "no key");
        has(got, "without a key", "in those words");
        say(!run("toml", "a = ", NULL, 0u, CF_COMMENTS_KEEP), "no document");
    }
    say(!run("nosuch", doc, NULL, 0u, CF_COMMENTS_KEEP), "no format");
    has(got,
        cf_has_feature("docedit") ? "no format called 'nosuch'" : "CF_WITH_DOCEDIT",
        "in those words");
    say(!cf_docedit_bytes("toml", NULL, 3u, NULL, 0u, &out, &n, NULL, &err),
        "no bytes");
    say(!cf_docedit_bytes("toml", "a=1", 3u, NULL, 0u, NULL, &n, NULL, &err),
        "no place");
    {
        cf_docedit_options o;

        (void)memset(&o, 0, sizeof o);
        say(!cf_docedit_bytes("toml", "a=1", 3u, NULL, 0u, &out, &n, &o, &err),
            "options of size 0");
    }
    cf_docedit_options_init(NULL);
    cf_docedit_free(NULL);
    cf_error_clear(&err);
}

#if CF_WITH_DOCEDIT && CF_WITH_TLV
/* A codec with no name in the build: a layout's. */
static void test_codec(void) {
    static const cf_tlv_tag tags[] = {
        {0x01u, "port", CF_TLV_UINT, 2u, 0, 0, NULL, 0, 0}};
    cf_tlv_layout      l = CF_TLV_LAYOUT_INIT;
    cf_docedit_options o;
    cf_error           err = CF_ERROR_INIT;
    cf_codec           c;
    cf_doc_change      ch;
    char*              out = NULL;
    size_t             n   = 0u;

    l.name         = "frame";
    l.kind         = CF_TLV_FIXED;
    l.tag_width    = 1u;
    l.length_width = 1u;
    l.order        = CF_TLV_BIG;
    l.tags         = tags;
    l.ntags        = 1u;
    say(cf_tlv_codec(&c, &l, &err), "%s", err.message);
    cf_docedit_options_init(&o);
    o.codec = &c;
    ch.key  = "port";
    ch.op   = CF_DOC_SET;
    cf_value_int(&ch.value, 0x1234);
    say(cf_docedit_bytes(NULL, "\001\002\000\120", 4u, &ch, 1u, &out, &n, &o, &err) &&
            n == 4u && memcmp(out, "\001\002\022\064", 4u) == 0,
        "a layout's document: %s", err.message);
    cf_docedit_free(out);
    cf_error_clear(&err);

    /* A length after its value is read, and has no editor (D-147). */
    l.field_order = CF_TLV_ORDER_TVL;
    say(cf_tlv_codec(&c, &l, &err), "%s", err.message);
    out = NULL;
    say(!cf_docedit_bytes(NULL, "\001\000\120\002", 4u, &ch, 1u, &out, &n, &o, &err) &&
            out == NULL &&
            strstr(err.message, "'frame' cannot be edited in place") != NULL,
        "a layout with no editor: %s", err.message);
    cf_error_clear(&err);
}
#endif

#if CF_WITH_TOML && CF_WITH_DOCEDIT && !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)

static void file_is(const char* what, const char* want) {
    char   buf[512];
    FILE*  f = fopen(PATH, "rb");
    size_t n = (f != NULL) ? fread(buf, 1u, sizeof buf - 1u, f) : 0u;

    if (f != NULL) {
        (void)fclose(f);
    }
    buf[n] = '\0';
    check_text(buf, want, what);
}

/* A file opened, changed and committed with every allocation refused in turn. */
static int try_file(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    cf_docedit_options o;
    cf_docedit*        e;

    (void)ctx;
    spill(PATH, "a = 1 # one\nb = 2\n");
    cf_docedit_options_init(&o);
    o.comments  = CF_COMMENTS_DROP;
    o.allocator = a;
    e           = cf_docedit_open(PATH, NULL, &o, err);
    if (e == NULL) {
        return CF_OOM_FAILED;
    }
    (void)cf_docedit_set_text(e, "c", "three");
    (void)cf_docedit_unset(e, "b");
    if (!cf_docedit_commit(e, err)) {
        file_is("a refused commit", "a = 1 # one\nb = 2\n");
        return CF_OOM_FAILED;
    }
    file_is("a commit", "a = 1\nc = \"three\"\n");
    *digest = 1;
    return CF_OOM_DONE;
}

static void test_file(void) {
    static const char  doc[] = "# mine\n[s]\nport = 80 # http\nold = 1\n";
    cf_error           err   = CF_ERROR_INIT;
    cf_docedit_options o;
    cf_docedit*        e;

    spill(PATH, doc);
    e = cf_docedit_open(PATH, NULL, NULL, &err);
    say(e != NULL, "open: %s", err.message);
    say(cf_docedit_set_int(e, "s.port", 81) &&
            cf_docedit_set_text(e, "s.host", "web") &&
            cf_docedit_set_bool(e, "s.on", CF_TRUE) && cf_docedit_unset(e, "s.old") &&
            cf_docedit_count(e) == 4u,
        "four changes");
#if CF_WITH_REAL
    say(cf_docedit_set_real(e, "s.r", 1.5), "a real");
#else
    say(cf_docedit_set_text(e, "s.r", "1.5"), "a real as text");
#endif
    file_is("nothing is written before commit", doc);
    say(cf_docedit_commit(e, &err), "commit: %s", err.message);
#if CF_WITH_REAL
    file_is("committed", "# mine\n[s]\nport = 81 # http\nhost = \"web\"\non = true\n"
                         "r = 1.5\n");
#endif

    /* More changes than the first room for them, and the last one wins. */
    {
        int i;

        spill(PATH, "a = 0 # n\n");
        e = cf_docedit_open(PATH, "toml", NULL, &err);
        for (i = 1; i <= 40; ++i) {
            say(cf_docedit_set_int(e, "a", i), "change %d", i);
        }
        say(cf_docedit_commit(e, &err), "commit: %s", err.message);
        file_is("the last", "a = 40 # n\n");
    }

    /* The comments cut. */
    cf_docedit_options_init(&o);
    o.comments = CF_COMMENTS_DROP;
    e          = cf_docedit_open(PATH, NULL, &o, &err);
    say(cf_docedit_commit(e, &err), "commit: %s", err.message);
    file_is("no comment", "a = 40\n");

    /* Refused: the file is as it was, and the first reason is the one given. */
    e = cf_docedit_open(PATH, NULL, NULL, &err);
    say(cf_docedit_set_int(e, "a", 1) && !cf_docedit_set_text(e, "b", NULL) &&
            !cf_docedit_unset(e, NULL),
        "NULL is refused");
    say(!cf_docedit_commit(e, &err), "a commit with a refused change");
    has(err.message, "NULL", "in those words");
    e = cf_docedit_open(PATH, NULL, NULL, &err);
    say(cf_docedit_set_int(e, "a.b", 1), "found at commit");
    say(!cf_docedit_commit(e, &err) && err.code == (int)CF_E_KEY, "inside a value");
    e = cf_docedit_open(PATH, NULL, NULL, &err);
    say(cf_docedit_set_int(e, "a", 1), "a change");
    cf_docedit_abort(e);
    file_is("as it was", "a = 40\n");

    /* What another program wrote in the meantime is not written over. */
    e = cf_docedit_open(PATH, NULL, NULL, &err);
    check(cf_docedit_set_int(e, "a", 1), "a change");
    spill(PATH, "a = 41\n");
    check(!cf_docedit_commit(e, &err), "written since");
    has(err.message, "changed while", "in those words");
    file_is("the other program's", "a = 41\n");

    (void)cf_oom_sweep("cf_docedit_commit", try_file, NULL);

    /* What is no document is refused at open. */
    say(cf_docedit_open("nosuch.toml", NULL, NULL, &err) == NULL, "no file");
    say(cf_docedit_open(NULL, NULL, NULL, &err) == NULL, "no name");
    say(cf_docedit_open(PATH, "nosuch", NULL, &err) == NULL, "no format");
    spill(PATH, "{ bad");
    say(cf_docedit_open(PATH, NULL, NULL, &err) == NULL, "not TOML");
    has(err.message, PATH, "in those words");
    (void)remove(PATH);
    cf_error_clear(&err);
}
#endif

static void test_null(void) {
    cf_error err = CF_ERROR_INIT;

    say(!cf_docedit_set_int(NULL, "a", 1) && !cf_docedit_set_text(NULL, "a", NULL) &&
            !cf_docedit_unset(NULL, "a") && cf_docedit_count(NULL) == 0u &&
            !cf_docedit_commit(NULL, &err),
        "a NULL edit");
    cf_docedit_abort(NULL);
    cf_error_clear(&err);
}

#if !CF_WITH_DOCEDIT
/* The calls are there and say which option is off. */
static void test_without(void) {
    cf_doc_change ch;

    ch.key = "a";
    ch.op  = CF_DOC_UNSET;
    check(!run("json", "{}", &ch, 1u, CF_COMMENTS_KEEP), "an edit without the engine");
    has(got, "CF_WITH_DOCEDIT", "the option is named");
    check(!run("json", "{}", &ch, 1u, CF_COMMENTS_DROP), "a cut without the engine");
    has(got, "CF_WITH_DOCEDIT", "the option is named");
}
#endif

int main(void) {
    test_null();
#if !CF_WITH_DOCEDIT
    if (cf_codec_by_name("json") != NULL) {
        test_without();
    }
#endif
    test_bytes();
#if CF_WITH_DOCEDIT
    test_comments();
#if CF_WITH_TLV
    test_codec();
#endif
#endif
#if CF_WITH_TOML && CF_WITH_DOCEDIT && !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)
    test_file();
#endif
    (void)&cf_oom_sweep;
    return cf_test_done();
}
