/*
 * whole_configforge.c - the settings with ConfigForge (D-281): a table of fields,
 * and a file between the defaults and the sources that cf_app_builder has.
 */
#include "whole.h"

#include <configforge/configforge.h>

#include <stdio.h>

static const cf_field fields[] = {
#define WHOLE_INT(s, n, d, lo, hi)                                                     \
    CF_FIELD_INT(whole_settings, s##_##n, #s "." #n, d, lo, hi),
#define WHOLE_BOOL(s, n, d) CF_FIELD_BOOL(whole_settings, s##_##n, #s "." #n, d),
#define WHOLE_REAL(s, n, d) CF_FIELD_REAL(whole_settings, s##_##n, #s "." #n, d, 0, 0),
#define WHOLE_TEXT(s, n, d) CF_FIELD_TEXT(whole_settings, s##_##n, #s "." #n, d),
#define WHOLE_BEGIN(s)
#define WHOLE_END(s)
#include "whole_keys.def"
};

int whole_load(const char* file, int argc, char** argv, whole_settings* out,
               void** kept) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_app_builder("whole", argc, argv);
    cf_config*  c;

    cf_fields_define(b, CF_FIELDS_OF(fields));
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    cf_builder_file(b, file, CF_RANK_USER_FILE, file, "toml", 0);
    c = cf_builder_create(b, &err);
    if (c == NULL || !cf_fields_read(c, CF_FIELDS_OF(fields), out, &err)) {
        fprintf(stderr, "whole: %s\n", err.message);
        cf_config_free(c);
        return 0;
    }
    *kept = c;
    return 1;
}

int whole_lookup(void* kept, const char* key, whole_kind kind, whole_value* v) {
    const cf_config* c = (const cf_config*)kept;
    cf_i64           i = 0;
    cf_bool          b = CF_FALSE;
    size_t           n = 0;
    int              ok;

    switch (kind) {
    case WHOLE_KIND_INT:
        ok   = cf_try_int(c, key, &i) == CF_OK;
        v->i = (long)i;
        return ok;
    case WHOLE_KIND_BOOL:
        ok   = cf_try_bool(c, key, &b) == CF_OK;
        v->i = b;
        return ok;
    case WHOLE_KIND_REAL:
        return cf_try_real(c, key, &v->r) == CF_OK;
    case WHOLE_KIND_TEXT:
        return cf_try_text(c, key, &v->t, &n) == CF_OK;
    }
    return 0;
}

void whole_free(void* kept) {
    cf_config_free((cf_config*)kept);
}
