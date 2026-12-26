/* What a program does not know of a file stays in it when its struct is saved, and what
   the file says as "${...}" stays that (D-297). */

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_edit.h"
#include "configforge/cf_fields.h"
#include "configforge/cf_platform_file.h"
#include "cf_test.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#include <sys/stat.h>
#include <sys/types.h>
#define make_dir(p) mkdir(p, 0755)
#endif

#if CF_WITH_JSON && CF_WITH_EMIT && CF_WITH_WRITEBACK && CF_WITH_MEMBERS &&            \
    !CF_PLATFORM_NONE

typedef struct worker {
    char     key[16];
    char     tags[3][8];
    unsigned ntags;
} worker;

typedef struct site {
    char name[8];
    char key[8];
} site;

typedef struct settings {
    char     other[8];
    worker   w[4];
    unsigned nw;
    site     m[3];
    unsigned nm;
    char     s[4][16];
    unsigned ns;
    char     path[4][CF_PATH_MAX];
    unsigned npath;
} settings;

static const cf_field worker_fields[]     = {CF_FIELD_TEXT(worker, key, "k", NULL),
                                             CF_FIELD_TEXT(worker, tags[0], "t", NULL),
                                             CF_FIELD_LIST(worker, tags, ntags)};
static const cf_field_table worker_table  = {CF_FIELDS_OF(worker_fields)};
static const cf_field       site_fields[] = {CF_FIELD_NAME(site, name),
                                             CF_FIELD_TEXT(site, key, "k", NULL)};
static const cf_field_table site_table    = {CF_FIELDS_OF(site_fields)};

static const cf_field fields[] = {
    CF_FIELD_TEXT(settings, other, "o", NULL),
    CF_FIELD_TABLES(settings, w, nw, "w", worker_table),
    CF_FIELD_TABLES(settings, m, nm, "m.<name>", site_table),
    CF_FIELD_TEXT_WITH(settings, s[0], "s", NULL, CF_SENSITIVE, NULL),
    CF_FIELD_LIST(settings, s, ns),
    CF_FIELD_TEXT_WITH(settings, path[0], "p", NULL, CF_FILE_RELATIVE, NULL),
    CF_FIELD_LIST(settings, path, npath)};

static const char* const user_file = "cf_fields_save.d/user.json";
static const char* const low_file  = "cf_fields_save.low.json";

/* "${dec::terces}" is "secret". */
static cf_bool backwards(const char* text, size_t n, char* out, size_t cap,
                         size_t* need, void* user, char* why, size_t whycap) {
    size_t i;

    (void)user;
    (void)why;
    (void)whycap;
    *need = n;
    for (i = 0; (n <= cap) && (i < n); ++i) {
        out[i] = text[n - 1u - i];
    }
    return CF_TRUE;
}

static unsigned    low_ext  = CF_EXT_REF; /* what the file below the user's may have */
static const char* low_name = "cf_fields_save.low.json"; /* as the program has it */
static cf_bool     over     = CF_FALSE; /* whether a source above both has s.0 */

static cf_config* load(settings* s, const char* low) {
    static const cf_pair   above[] = {{"s.0", "new"}};
    cf_error               err     = CF_ERROR_INIT;
    cf_builder*            b       = cf_build(NULL);
    cf_config*             c;
    cf_file_source_options o;

    (void)cf_fields_define(b, CF_FIELDS_OF(fields));
    (void)cf_builder_text(b, "w.*.dflt", "unsaid", 0);
    (void)cf_builder_decoder(b, "dec", backwards, NULL, 0);
    cf_builder_unknown(b, CF_UNKNOWN_IGNORE);
    if (low != NULL) {
        (void)spill(low_file, low);
        cf_file_source_options_init(&o);
        o.extensions = low_ext;
        (void)cf_builder_file_with(b, "low", CF_RANK_SYS_FILE, low_name, &o);
    }
    check(cf_builder_overrides(b, "user", CF_RANK_USER_FILE, user_file), "a file");
    (void)cf_builder_writable(b, "user");
    if (over != CF_FALSE) {
        (void)cf_builder_memory(b, "over", CF_RANK_ENV, above, 1u);
    }
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_fields_read(c, CF_FIELDS_OF(fields), s, &err), err.message);
    return c;
}

/* The user's file without its white space. */
static const char* slurp(void) {
    static char buf[2048];
    FILE*       f = fopen(user_file, "rb");
    size_t      n = 0;
    int         c;

    while ((f != NULL) && ((c = fgetc(f)) != EOF) && (n < (sizeof buf - 1u))) {
        if ((c != ' ') && (c != '\n')) {
            buf[n] = (char)c;
            ++n;
        }
    }
    if (f != NULL) {
        (void)fclose(f);
    }
    buf[n] = '\0';
    return buf;
}

static void copy(char* to, const char* from) {
    (void)memcpy(to, from, strlen(from) + 1u);
}

/* What a user does to the settings. */
typedef enum act {
    NOTHING,
    OTHER,       /* another field */
    CHANGE_1,    /* the second worker's key */
    DROP_0,      /* the first worker */
    DROP_LAST,   /* the last */
    INSERT_0,    /* one before the first */
    SWAP,        /* the first two */
    DROP_CHANGE, /* the first gone and the second changed */
    TAG_0,       /* the first tag of the first worker gone */
    SITE,        /* a site's key */
    SITE_GONE,   /* the first site */
    SECRET,      /* one more secret */
    SECRET_0,    /* the first secret gone */
    PATH,        /* one more path */
    PATH_0       /* the first path gone */
} act;

/* The first of `count` elements goes, and the others move up. */
static void drop_first(void* all, size_t each, size_t count) {
    char* at = (char*)all;

    (void)memmove(at, at + each, (count - 1u) * each);
}

static void apply(settings* s, act what) {
    worker one;

    switch (what) {
    case NOTHING:
        break;
    case OTHER:
        copy(s->other, "new");
        break;
    case CHANGE_1:
        copy(s->w[1].key, "B");
        break;
    case DROP_CHANGE:
        copy(s->w[1].key, "B");
        (void)memmove(&s->w[0], &s->w[1], 3u * sizeof s->w[0]);
        --s->nw;
        break;
    case DROP_0:
        (void)memmove(&s->w[0], &s->w[1], 3u * sizeof s->w[0]);
        --s->nw;
        break;
    case DROP_LAST:
        --s->nw;
        (void)memset(&s->w[s->nw], 0, sizeof s->w[0]);
        break;
    case INSERT_0:
        (void)memmove(&s->w[1], &s->w[0], 3u * sizeof s->w[0]);
        (void)memset(&s->w[0], 0, sizeof s->w[0]);
        copy(s->w[0].key, "n");
        ++s->nw;
        break;
    case SWAP:
        one     = s->w[0];
        s->w[0] = s->w[1];
        s->w[1] = one;
        break;
    case TAG_0:
        drop_first(s->w[0].tags, sizeof s->w[0].tags[0], 3u);
        --s->w[0].ntags;
        break;
    case SITE:
        copy(s->m[0].key, "K");
        break;
    case SITE_GONE:
        s->m[0] = s->m[1];
        --s->nm;
        (void)memset(&s->m[1], 0, sizeof s->m[1]);
        break;
    case SECRET:
        copy(s->s[s->ns], "n");
        ++s->ns;
        break;
    case SECRET_0:
        drop_first(s->s, sizeof s->s[0], 4u);
        --s->ns;
        break;
    case PATH:
        copy(s->path[s->npath], "/abs");
        ++s->npath;
        break;
    case PATH_0:
    default:
        drop_first(s->path, sizeof s->path[0], 4u);
        --s->npath;
        break;
    }
}

/* One change: the user's file before it and after, "" for a refusal. */
static void one(const char* low, const char* before, act what, const char* after) {
    static settings s;
    static settings again;
    cf_error        err = CF_ERROR_INIT;
    cf_error        why = CF_ERROR_INIT;
    cf_config*      c;
    cf_edit*        e;
    cf_bool         ok;

    (void)spill(user_file, before);
    c = load(&s, low);
    apply(&s, what);
    e  = cf_edit_begin(c, "user", &err);
    ok = cf_fields_edit(e, NULL, CF_FIELDS_OF(fields), &s, &why);
    if (what == NOTHING) {
        check(ok && (cf_edit_count(e) == 0u), "nothing changed is no change");
    }
    ok = cf_edit_commit(e, NULL, &err);
    cf_config_free(c);
    if (after[0] == '\0') {
        check(!ok, "refused");
        has(err.message, "does not know", err.message);
        check(why.code == err.code, "the edit is refused with the same error");
        check_text(why.message, err.message, "and the same words");
        check_text(slurp(), before, "and the file is as it was");
        return;
    }
    check(ok, err.message);
    check_text(slurp(), after, before);
    c = load(&again, low);
    check(memcmp(&s, &again, sizeof s) == 0,
          "the struct is read again as it was saved");
    cf_config_free(c);
}

/* A member that the struct has not, q, in an element of a list. */
static void test_list(void) {
    static const char* const two =
        "{\"w\":[{\"k\":\"a\",\"q\":1},{\"k\":\"b\",\"q\":2}]}";

    one(NULL, two, NOTHING, two);
    one(NULL, two, OTHER,
        "{\"o\":\"new\",\"w\":[{\"k\":\"a\",\"q\":1},{\"k\":\"b\",\"q\":2}]}");
    one(NULL, two, CHANGE_1, "{\"w\":[{\"k\":\"a\",\"q\":1},{\"k\":\"B\",\"q\":2}]}");
    one(NULL, two, DROP_LAST, "{\"w\":[{\"k\":\"a\",\"q\":1}]}");
    one(NULL, two, DROP_0, "{\"w\":[{\"k\":\"b\",\"q\":2}]}");
    one(NULL, two, INSERT_0,
        "{\"w\":[{\"k\":\"n\",\"t\":[]},{\"k\":\"a\",\"q\":1},{\"k\":\"b\",\"q\":2}]}");
    one(NULL, two, SWAP, "{\"w\":[{\"k\":\"b\",\"q\":2},{\"k\":\"a\",\"q\":1}]}");
    /* Which of both is left cannot be told, but where nothing depends on it. */
    one(NULL, two, DROP_CHANGE, "");
    one(NULL, "{\"w\":[{\"k\":\"a\"},{\"k\":\"b\"}]}", DROP_CHANGE,
        "{\"w\":[{\"k\":\"B\"}]}");
}

/* Lists in a list, known and not. */
static void test_deeper(void) {
    one(NULL, "{\"w\":[{\"k\":\"a\",\"q\":[1,2],\"t\":[\"x\",\"y\"]},{\"k\":\"b\"}]}",
        TAG_0, "{\"w\":[{\"k\":\"a\",\"q\":[1,2],\"t\":[\"y\"]},{\"k\":\"b\"}]}");
    one(NULL, "{\"w\":[{\"k\":\"a\"},{\"k\":\"b\",\"q\":[1,2]}]}", DROP_0,
        "{\"w\":[{\"k\":\"b\",\"q\":[1,2]}]}");
    one(NULL, "{\"w\":[{\"k\":\"a\"},{\"k\":\"b\",\"q\":{\"r\":[{\"z\":1}]}}]}",
        INSERT_0,
        "{\"w\":[{\"k\":\"n\",\"t\":[]},{\"k\":\"a\"},{\"k\":\"b\",\"q\":{\"r\":[{"
        "\"z\":1}]}}]"
        "}");
}

/* A list of a source below: whole into the user's file, with what it has. */
static void test_below(void) {
    static const char* const low =
        "{\"w\":[{\"k\":\"a\",\"q\":\"${o}!\"},{\"k\":\"b\"}],"
        "\"p\":[\"x\"],\"o\":\"old\"}";

    one(low, "{}", NOTHING, "{}");
    one(low, "{}", OTHER, "{\"o\":\"new\"}");
    one(low, "{}", CHANGE_1, "{\"w\":[{\"k\":\"a\",\"q\":\"${o}!\"},{\"k\":\"B\"}]}");
}

static void test_map(void) {
    static const char* const two =
        "{\"m\":{\"a\":{\"k\":\"1\",\"q\":\"KEEP\"},\"b\":{\"k\":\"2\",\"q\":[3]}}}";

    one(NULL, two, NOTHING, two);
    one(NULL, two, SITE,
        "{\"m\":{\"a\":{\"k\":\"K\",\"q\":\"KEEP\"},\"b\":{\"k\":\"2\",\"q\":[3]}}}");
    one(NULL, two, SITE_GONE, "{\"m\":{\"b\":{\"k\":\"2\",\"q\":[3]}}}");
}

/* What a file has as a reference, a decoder's text or a path beside it. */
static void test_written(void) {
    static const char* const s = "{\"s\":[\"${dec::terces}\",\"${dec::owt}\"]}";
    static const char* const p = "{\"p\":[\"a\",\"b\"]}";

    one(NULL, s, SECRET, "{\"s\":[\"${dec::terces}\",\"${dec::owt}\",\"n\"]}");
    one(NULL, s, SECRET_0, "{\"s\":[\"${dec::owt}\"]}");
    one("{\"s\":[\"${dec::terces}\"]}", "{}", SECRET,
        "{\"s\":[\"${dec::terces}\",\"n\"]}");
    /* The value of a source above is not what the list's own source wrote there. */
    over = CF_TRUE;
    one("{\"s\":[\"${dec::dlo}\"]}", "{}", SECRET, "{\"s\":[\"new\",\"n\"]}");
    one("{\"s\":[\"${dec::dlo}\",\"${dec::wen}\"]}", "{}", SECRET,
        "{\"s\":[\"${dec::wen}\",\"${dec::wen}\",\"n\"]}");
    over = CF_FALSE;
    one(NULL, p, PATH, "{\"p\":[\"a\",\"b\",\"/abs\"]}");
    one(NULL, p, PATH_0, "{\"p\":[\"b\"]}");
    one(NULL, "{\"o\":\"o\",\"w\":[{\"k\":\"a\",\"t\":[\"x\",\"${o}y\"]}]}", TAG_0,
        "{\"o\":\"o\",\"w\":[{\"k\":\"a\",\"t\":[\"${o}y\"]}]}");
}

/* A file that may have expressions: a text with none in it goes on as it was written,
   and one with an expression as its value, for the user's file has none. */
static void test_expressions(void) {
    low_ext = CF_EXT_REF | CF_EXT_EXPR;
    one("{\"s\":[\"${dec::terces}\"]}", "{}", SECRET,
        "{\"s\":[\"${dec::terces}\",\"n\"]}");
    one("{\"s\":[\"${o}!\"]}", "{\"o\":\"old\"}", SECRET,
        "{\"o\":\"old\",\"s\":[\"${o}!\",\"n\"]}");
    one("{\"s\":[\"a${=1+1}\"]}", "{}", SECRET, "{\"s\":[\"a2\",\"n\"]}");
    low_ext = CF_EXT_REF;
}

/* The paths that the file below gives, one more and the user's file written. */
static void path_moved(const char* low, const char* first) {
    static settings s;
    static settings again;
    char            was[CF_PATH_MAX];
    cf_error        err = CF_ERROR_INIT;
    cf_config*      c;
    cf_edit*        e;
    size_t          n;

    (void)spill(user_file, "{}");
    c = load(&s, low);
    check_text(s.path[0], first, "beside its file");
    copy(was, s.path[0]);
    apply(&s, PATH);
    e = cf_edit_begin(c, "user", &err);
    check(cf_fields_edit(e, NULL, CF_FIELDS_OF(fields), &s, NULL) &&
              cf_edit_commit(e, NULL, &err),
          err.message);
    cf_config_free(c);
    c = load(&again, NULL);
    n = strlen(again.path[0]);
    check(again.npath == 2u && n >= strlen(was) &&
              strcmp(&again.path[0][n - strlen(was)], was) == 0 &&
              strstr(again.path[0], "cf_fields_save.d") == NULL,
          again.path[0]);
    cf_config_free(c);
}

/* A path of a file elsewhere is the same file in the user's. */
static void test_path_below(void) {
    static char low[CF_PATH_MAX];
    static char first[CF_PATH_MAX];
    size_t      n;

    path_moved("{\"p\":[\"x\"]}", "x");
    /* The same of a file that the program names by its whole path. */
    if (cf_platform_cwd(low, sizeof low - sizeof "/cf_fields_save.low.json")) {
        n = strlen(low);
        copy(first, low);
        copy(&first[n], "/x");
        copy(&low[n], "/cf_fields_save.low.json");
        low_name = low;
        path_moved("{\"p\":[\"x\"]}", first);
        path_moved("{\"o\":\"x\",\"p\":[\"${o}\"]}", first);
        low_name = low_file;
        /* One that no directory was put before stays as it was written. */
        one("{\"p\":[\"${o}/k\"]}", "{\"o\":\"/r\"}", PATH,
            "{\"o\":\"/r\",\"p\":[\"${o}/k\",\"/abs\"]}");
    }
}

#endif

int main(void) {
#if CF_WITH_JSON && CF_WITH_EMIT && CF_WITH_WRITEBACK && CF_WITH_MEMBERS &&            \
    !CF_PLATFORM_NONE
    (void)make_dir("cf_fields_save.d");
    test_list();
    test_deeper();
    test_below();
    test_map();
    test_written();
    test_expressions();
    test_path_below();
    (void)remove(user_file);
    (void)remove(low_file);
#endif
    return cf_test_done();
}
