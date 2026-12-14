/* Public TOML decoder receipt driver; avoids unrelated converter code. */
#include <configforge/cf_serialize.h>
#include <stdio.h>
#include <string.h>

typedef struct receipt {
    char keys[8][32];
    cf_u64 values[8];
    size_t used;
} receipt;

static cf_bool scope(void* ctx, const char* key, size_t n) {
    (void)ctx;
    (void)key;
    (void)n;
    return CF_TRUE;
}

static cf_bool end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

static cf_bool scalar(void* ctx, const char* key, size_t n, const cf_value* v,
                      cf_bool textual, const cf_loc* loc) {
    receipt* r = (receipt*)ctx;
    (void)loc;
    if (textual || v->type != CF_TYPE_INT || v->u.i < 0 || key == NULL ||
        n >= sizeof r->keys[0] || r->used == 8u) {
        return CF_FALSE;
    }
    memcpy(r->keys[r->used], key, n);
    r->keys[r->used][n] = '\0';
    r->values[r->used++] = (cf_u64)v->u.i;
    return CF_TRUE;
}

static void print_decimal(cf_u64 x) {
    char d[24];
    size_t i = sizeof d;
    d[--i] = '\0';
    do {
        d[--i] = (char)('0' + (int)(x % 10u));
        x /= 10u;
    } while (x != 0u);
    fputs(d+i, stdout);
}

extern int cfi_toml_radix_backend(void);

int main(int argc, char** argv) {
    static char data[102400];
    cf_doc_sink sink;
    cf_error error = CF_ERROR_INIT;
    cf_blob blob;
    receipt r;
    FILE* file;
    size_t n, i;
    cf_toml_prepare();
    if (argc == 2 && strcmp(argv[1], "--backend") == 0) {
        printf("%d\n", cfi_toml_radix_backend());
        return 0;
    }
    if (argc != 8 || (file = fopen(argv[2], "rb")) == NULL) return 2;
    n = fread(data, 1u, sizeof data, file);
    if (ferror(file) || n == sizeof data) {
        fclose(file);
        return 2;
    }
    fclose(file);
    memset(&sink, 0, sizeof sink);
    memset(&r, 0, sizeof r);
    sink.size = sizeof sink;
    sink.ctx = &r;
    sink.begin_table = scope;
    sink.begin_array = scope;
    sink.end = end;
    sink.scalar = scalar;
    cf_blob_mem(&blob, data, n, "radix.toml");
    if (!cf_codec_decode(cf_codec_by_name("toml"), &blob, &sink, &error)) {
        if (error.message != NULL) fputs(error.message, stderr);
        cf_error_clear(&error);
        return 3;
    }
    putchar('{');
    for (i = 0u; i < r.used; ++i) {
        printf("%s\"%s\":", i == 0u ? "" : ",", r.keys[i]);
        print_decimal(r.values[i]);
    }
    puts("}");
    cf_error_clear(&error);
    return 0;
}
