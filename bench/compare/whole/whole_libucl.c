/*
 * whole_libucl.c - the settings with libucl (D-281), after its manual: the file
 * read whole, what the environment and the command line set put into its objects,
 * and all of it held to a JSON Schema, which has the types, the ranges and the
 * keys there are. libucl has no defaults, environment or command line of its own.
 */
#include "whole.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucl.h>

static const char schema[] = "{\"type\":\"object\",\"additionalProperties\":false,"
                             "\"properties\":{"
#define WHOLE_BEGIN(s)                                                                 \
    "\"" #s "\":{\"type\":\"object\",\"additionalProperties\":false,\"properties\":{"
#define WHOLE_INT(s, n, d, lo, hi)                                                     \
    "\"" #n "\":{\"type\":\"integer\",\"minimum\":" #lo ",\"maximum\":" #hi "},"
#define WHOLE_BOOL(s, n, d) "\"" #n "\":{\"type\":\"boolean\"},"
#define WHOLE_REAL(s, n, d) "\"" #n "\":{\"type\":\"number\"},"
#define WHOLE_TEXT(s, n, d) "\"" #n "\":{\"type\":\"string\"},"
#define WHOLE_END(s) "}},"
#include "whole_keys.def"
                             "}}";

/* `section.key` of the objects as `text`, read as the kind the key is of; 0 when
   it is no key. */
static int set(ucl_object_t* top, const char* key, const char* text) {
    static const struct {
        const char*           key;
        enum ucl_string_flags as;
    } keys[] = {
#define WHOLE_BEGIN(s)
#define WHOLE_INT(s, n, d, lo, hi) {#s "." #n, UCL_STRING_PARSE_INT},
#define WHOLE_BOOL(s, n, d) {#s "." #n, UCL_STRING_PARSE_BOOLEAN},
#define WHOLE_REAL(s, n, d) {#s "." #n, UCL_STRING_PARSE_DOUBLE},
#define WHOLE_TEXT(s, n, d) {#s "." #n, UCL_STRING_RAW},
#define WHOLE_END(s)
#include "whole_keys.def"
    };
    size_t i;

    for (i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        if (strcmp(keys[i].key, key) == 0) {
            const char*         dot = strchr(key, '.');
            const ucl_object_t* s =
                ucl_object_lookup_len(top, key, (size_t)(dot - key));
            ucl_object_t* section = (ucl_object_t*)s;

            if (section == NULL) {
                section = ucl_object_typed_new(UCL_OBJECT);
                ucl_object_insert_key(top, section, key, (size_t)(dot - key), true);
            }
            return ucl_object_replace_key(
                section, ucl_object_fromstring_common(text, 0, keys[i].as), dot + 1, 0,
                true);
        }
    }
    return 0;
}

static int layers(ucl_object_t* top, int argc, char** argv) {
    static const char* const keys[] = {
#define WHOLE_BEGIN(s)
#define WHOLE_INT(s, n, d, lo, hi) #s "." #n,
#define WHOLE_BOOL(s, n, d) #s "." #n,
#define WHOLE_REAL(s, n, d) #s "." #n,
#define WHOLE_TEXT(s, n, d) #s "." #n,
#define WHOLE_END(s)
#include "whole_keys.def"
    };
    char   key[64];
    size_t i;
    int    a;

    for (i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        const char* text = whole_variable(keys[i]);
        if (text != NULL && !set(top, keys[i], text)) {
            return 0;
        }
    }
    for (a = 1; a < argc; ++a) {
        const char* text = whole_option(argv[a], key, sizeof key);
        if (text == NULL || !set(top, key, text)) {
            fprintf(stderr, "whole: '%s' is no option\n", argv[a]);
            return 0;
        }
    }
    return 1;
}

static int valid(const ucl_object_t* top) {
    struct ucl_parser*      p = ucl_parser_new(UCL_PARSER_NO_FILEVARS);
    struct ucl_schema_error err;
    ucl_object_t*           s;
    int                     ok = 0;

    (void)ucl_parser_add_string(p, schema, sizeof schema - 1);
    s = ucl_parser_get_object(p);
    if (s != NULL) {
        ok = ucl_object_validate(s, top, &err);
        if (!ok) {
            fprintf(stderr, "whole: %s\n", err.msg);
        }
        ucl_object_unref(s);
    }
    ucl_parser_free(p);
    return ok;
}

static int read_struct(const ucl_object_t* top, whole_settings* out) {
    const ucl_object_t* o;
    int64_t             i;
    bool                b;

#define WHOLE_BEGIN(s)
#define WHOLE_INT(s, n, d, lo, hi)                                                     \
    o = ucl_object_lookup_path(top, #s "." #n);                                        \
    if (o != NULL && ucl_object_toint_safe(o, &i)) {                                   \
        out->s##_##n = (long)i;                                                        \
    }
#define WHOLE_BOOL(s, n, d)                                                            \
    o = ucl_object_lookup_path(top, #s "." #n);                                        \
    if (o != NULL && ucl_object_toboolean_safe(o, &b)) {                               \
        out->s##_##n = b;                                                              \
    }
#define WHOLE_REAL(s, n, d)                                                            \
    o = ucl_object_lookup_path(top, #s "." #n);                                        \
    if (o != NULL) {                                                                   \
        (void)ucl_object_todouble_safe(o, &out->s##_##n);                              \
    }
#define WHOLE_TEXT(s, n, d)                                                            \
    o = ucl_object_lookup_path(top, #s "." #n);                                        \
    if (o != NULL && !whole_copy(out->s##_##n, ucl_object_tostring(o))) {              \
        return 0;                                                                      \
    }
#define WHOLE_END(s)
#include "whole_keys.def"
    return 1;
}

int whole_load(const char* file, int argc, char** argv, whole_settings* out,
               void** kept) {
    struct ucl_parser* p   = ucl_parser_new(UCL_PARSER_DEFAULT);
    ucl_object_t*      top = NULL;
    int                ok  = 0;

    whole_defaults(out);
    if (!ucl_parser_add_file(p, file)) {
        fprintf(stderr, "whole: %s: %s\n", file, ucl_parser_get_error(p));
    } else {
        top = ucl_parser_get_object(p);
        ok  = top != NULL && layers(top, argc, argv) && valid(top) &&
              read_struct(top, out);
    }
    ucl_parser_free(p);
    if (!ok && top != NULL) {
        ucl_object_unref(top);
    }
    *kept = ok ? top : NULL;
    return ok;
}

int whole_lookup(void* kept, const char* key, whole_kind kind, whole_value* v) {
    const ucl_object_t* o = ucl_object_lookup_path((const ucl_object_t*)kept, key);
    int64_t             i = 0;
    bool                b = false;
    int                 ok;

    if (o == NULL) {
        return 0;
    }
    switch (kind) {
    case WHOLE_KIND_INT:
        ok   = ucl_object_toint_safe(o, &i);
        v->i = (long)i;
        return ok;
    case WHOLE_KIND_BOOL:
        ok   = ucl_object_toboolean_safe(o, &b);
        v->i = b;
        return ok;
    case WHOLE_KIND_REAL:
        return ucl_object_todouble_safe(o, &v->r);
    case WHOLE_KIND_TEXT:
        return ucl_object_tostring_safe(o, &v->t);
    }
    return 0;
}

void whole_free(void* kept) {
    ucl_object_unref((ucl_object_t*)kept);
}
