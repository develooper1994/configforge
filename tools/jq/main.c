#include "../args.h"
#include "jq_limits.h"
#include "configforge/cf_serialize.h"

#include <float.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <jq.h>

#define JQ_OUTPUT_LIMIT (32UL * 1024UL * 1024UL)
#define JQ_EXACT_INTEGER 9007199254740992.0

typedef struct jq_frame {
    jv value;
    jv key;
} jq_frame;

typedef struct jq_document {
    cf_arena* arena;
    jq_frame  frames[CF_MAX_DEPTH];
    size_t    depth;
    jv        root;
    cf_bool   infer;
} jq_document;

static jv key_value(const char* name, size_t size) {
    return name != NULL ? jv_string_sized(name, (int)size) : jv_invalid();
}

/* Both arguments are owned here, including when an event is refused. */
static cf_bool append(jq_document* doc, jv key, jv value) {
    if (doc->depth == 0u && !jv_is_valid(doc->root)) {
        jv_free(doc->root);
        jv_free(key);
        doc->root = value;
        return CF_TRUE;
    }
    if (doc->depth != 0u) {
        jv* parent = &doc->frames[doc->depth - 1u].value;

        if (jv_get_kind(*parent) == JV_KIND_ARRAY && !jv_is_valid(key)) {
            jv_free(key);
            *parent = jv_array_append(*parent, value);
            return CF_TRUE;
        }
        if (jv_get_kind(*parent) == JV_KIND_OBJECT && jv_is_valid(key)) {
            *parent = jv_object_set(*parent, key, value);
            return CF_TRUE;
        }
    }
    jv_free(key);
    jv_free(value);
    return CF_FALSE;
}

static cf_bool begin(jq_document* doc, const char* name, size_t size, jv value) {
    jq_frame* frame;

    if (doc->depth == CF_MAX_DEPTH || size > (size_t)INT_MAX) {
        jv_free(value);
        return CF_FALSE;
    }
    frame        = &doc->frames[doc->depth++];
    frame->key   = key_value(name, size);
    frame->value = value;
    return CF_TRUE;
}

static cf_bool table(void* ctx, const char* name, size_t size) {
    return begin((jq_document*)ctx, name, size, jv_object());
}

static cf_bool array(void* ctx, const char* name, size_t size) {
    return begin((jq_document*)ctx, name, size, jv_array());
}

static cf_bool end(void* ctx) {
    jq_document* doc = (jq_document*)ctx;
    jq_frame*    frame;

    if (doc->depth == 0u) {
        return CF_FALSE;
    }
    frame = &doc->frames[--doc->depth];
    return append(doc, frame->key, frame->value);
}

static jv read_value(const cf_value* value) {
    switch (value->type) {
    case CF_TYPE_NULL:
        return jv_null();
    case CF_TYPE_BOOL:
        return jv_bool(value->u.b);
    case CF_TYPE_INT: {
        const double number = (double)value->u.i;
        char         literal[32];

        if (number > -JQ_EXACT_INTEGER && number < JQ_EXACT_INTEGER) {
            return jv_number(number);
        }
        if (cf_value_to_text(value, literal, sizeof literal) != 0u) {
            return jv_number_with_literal(literal);
        }
        return jv_invalid();
    }
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        return jv_number(value->u.r);
#else
        return jv_invalid();
#endif
    case CF_TYPE_TEXT:
        if (value->u.t.n <= (size_t)INT_MAX) {
            return jv_string_sized(value->u.t.p, (int)value->u.t.n);
        }
        return jv_invalid();
    }
    return jv_invalid();
}

static cf_bool scalar(void* ctx, const char* name, size_t size, const cf_value* value,
                      cf_bool textual, const cf_loc* where) {
    jq_document* doc = (jq_document*)ctx;
    cf_value     inferred;
    jv           element;

    (void)where;
    if (size > (size_t)INT_MAX) {
        return CF_FALSE;
    }
    if (doc->infer && textual && value->type == CF_TYPE_TEXT &&
        cf_value_infer(value->u.t.p, value->u.t.n, &inferred)) {
        value = &inferred;
    }
    element = read_value(value);
    if (!jv_is_valid(element)) {
        jv_free(element);
        return CF_FALSE;
    }
    return append(doc, key_value(name, size), element);
}

static cf_bool number(void* ctx, const char* name, size_t size, const cf_value* value,
                      const char* literal, size_t digits, const cf_loc* where) {
    jq_document* doc = (jq_document*)ctx;
    char*        decimal;
    size_t       from;
    size_t       to = 0u;
    jv           element;

    if (value->type != CF_TYPE_TEXT) {
        return scalar(ctx, name, size, value, CF_FALSE, where);
    }
    if (size > (size_t)INT_MAX || digits > (size_t)INT_MAX) {
        return CF_FALSE;
    }
    decimal = (char*)cf_arena_alloc(doc->arena, digits + 1u);
    if (decimal == NULL) {
        return CF_FALSE;
    }
    for (from = (digits != 0u && literal[0] == '+') ? 1u : 0u; from < digits; ++from) {
        const char byte = literal[from];

        if (byte == '_') {
            continue;
        }
        if ((byte < '0' || byte > '9') && byte != '-' && byte != '+' && byte != '.' &&
            byte != 'e' && byte != 'E') {
            return CF_FALSE;
        }
        decimal[to++] = byte;
    }
    decimal[to] = '\0';
    element     = jv_number_with_literal(decimal);
    if (!jv_is_valid(element)) {
        jv_free(element);
        return CF_FALSE;
    }
    return append(doc, key_value(name, size), element);
}

static void* work(void* ctx, size_t bytes) {
    return cf_arena_alloc(((jq_document*)ctx)->arena, bytes);
}

static char* text_buffer(void* ctx, size_t bytes) {
    return (char*)work(ctx, bytes);
}

static jv decode(const cf_codec* codec, const cf_blob* blob, cf_arena* arena,
                 cf_error* error) {
    jq_document doc;
    cf_doc_sink sink;

    memset(&sink, 0, sizeof sink);
    doc.arena         = arena;
    doc.depth         = 0u;
    doc.root          = jv_invalid();
    doc.infer         = strcmp(codec->name, "yaml") == 0 ? CF_TRUE : CF_FALSE;
    sink.size         = sizeof sink;
    sink.ctx          = &doc;
    sink.begin_table  = table;
    sink.begin_array  = array;
    sink.scalar       = scalar;
    sink.end          = end;
    sink.reserve_text = text_buffer;
    sink.reserve_work = work;
    sink.number       = number;
    sink.numbers      = CF_SINK_TEXT_LENT | CF_NUMBERS_TEXT;
    if (cf_codec_decode(codec, blob, &sink, error) && doc.depth == 0u) {
        return doc.root;
    }
    while (doc.depth != 0u) {
        jq_frame* frame = &doc.frames[--doc.depth];

        jv_free(frame->key);
        jv_free(frame->value);
    }
    jv_free(doc.root);
    return jv_invalid();
}

static cf_bool output_number(jv input, cf_bool accepts_literal, cf_value* value,
                             cf_bool* textual) {
    const char* literal = jv_number_get_literal(input);
    double      numeric;

    if (literal != NULL) {
        const size_t size = strlen(literal);

        if (cf_value_from_text(CF_TYPE_INT, literal, size, value)) {
            return CF_TRUE;
        }
        if (accepts_literal) {
            cf_value_text(value, literal, size);
            *textual = CF_TEXTUAL_NUMBER;
            return CF_TRUE;
        }
        if (strpbrk(literal, ".eE") == NULL) {
            return CF_FALSE; /* this writer cannot represent the integer exactly */
        }
    }
    numeric = jv_number_value(input);
    if (numeric >= (double)CF_I64_MIN && numeric < (double)CF_I64_MAX) {
        const cf_i64 integer = (cf_i64)numeric;

        if ((double)integer == numeric) {
            cf_value_int(value, integer);
            return CF_TRUE;
        }
    }
#if CF_WITH_REAL
    if (numeric >= -DBL_MAX && numeric <= DBL_MAX) {
        cf_value_real(value, numeric);
        return CF_TRUE;
    }
#endif
    return CF_FALSE;
}

static cf_bool emit(const cf_doc_sink* sink, const char* name, size_t size, jv input,
                    size_t depth, cf_bool accepts_literal) {
    const jv_kind kind = jv_get_kind(input);
    int           i;
    cf_value      value;
    cf_loc        where   = {0};
    cf_bool       textual = CF_FALSE;

    switch (kind) {
    case JV_KIND_OBJECT:
        if (depth == CF_MAX_DEPTH || !sink->begin_table(sink->ctx, name, size)) {
            return CF_FALSE;
        }
        for (i = jv_object_iter(input); jv_object_iter_valid(input, i);
             i = jv_object_iter_next(input, i)) {
            jv            key   = jv_object_iter_key(input, i);
            jv            child = jv_object_iter_value(input, i);
            const cf_bool ok = emit(sink, jv_string_value(key),
                                    (size_t)jv_string_length_bytes(jv_copy(key)), child,
                                    depth + 1u, accepts_literal);

            jv_free(child);
            jv_free(key);
            if (!ok) {
                return CF_FALSE;
            }
        }
        return sink->end(sink->ctx);
    case JV_KIND_ARRAY:
        if (depth == CF_MAX_DEPTH || !sink->begin_array(sink->ctx, name, size)) {
            return CF_FALSE;
        }
        for (i = 0; i < jv_array_length(jv_copy(input)); ++i) {
            jv            element = jv_array_get(jv_copy(input), i);
            const cf_bool ok =
                emit(sink, NULL, 0, element, depth + 1u, accepts_literal);

            jv_free(element);
            if (!ok) {
                return CF_FALSE;
            }
        }
        return sink->end(sink->ctx);
    case JV_KIND_NULL:
        cf_value_null(&value);
        break;
    case JV_KIND_FALSE:
    case JV_KIND_TRUE:
        cf_value_bool(&value, kind == JV_KIND_TRUE ? CF_TRUE : CF_FALSE);
        break;
    case JV_KIND_STRING:
        cf_value_text(&value, jv_string_value(input),
                      (size_t)jv_string_length_bytes(jv_copy(input)));
        break;
    case JV_KIND_NUMBER:
        if (!output_number(input, accepts_literal, &value, &textual)) {
            return CF_FALSE;
        }
        break;
    case JV_KIND_INVALID:
        return CF_FALSE;
    }
    return sink->scalar(sink->ctx, name, size, &value, textual, &where);
}

static cf_bool encode(const cf_codec* codec, cf_sink* output, jv value) {
    union {
        cf_i64          align;
        cf_encoder_head head;
        char            bytes[CF_ENCODER_STATE_MAX];
    } state;
    cf_doc_sink   sink;
    const cf_bool accepts_literal =
        (strcmp(codec->name, "json") == 0 || strcmp(codec->name, "yaml") == 0)
            ? CF_TRUE
            : CF_FALSE;

    memset(&sink, 0, sizeof sink);
    if (!codec->encoder(output, state.bytes, &sink)) {
        return CF_FALSE;
    }
    if (strcmp(codec->name, "json") == 0 && (codec->caps & CF_CODEC_COMPACT) != 0u) {
        state.head.flags |= CF_ENCODE_COMPACT;
    }
    return emit(&sink, NULL, 0, value, 0, accepts_literal);
}

static int stage_result(const cf_codec* codec, FILE* stage, jv value, size_t* left) {
    cf_sink sink;
    char*   bytes;
    int     ok;

    cf_sink_init(&sink, NULL, 0);
    if (!encode(codec, &sink, value) || sink.len >= *left) {
        fprintf(stderr,
                "configforge jq: result does not fit the %s output or its size limit\n",
                codec->name);
        return 0;
    }
    bytes = (char*)malloc(sink.len + 1u);
    if (bytes == NULL) {
        jq_memory_exhausted(NULL);
    }
    cf_sink_init(&sink, bytes, sink.len + 1u);
    ok = encode(codec, &sink, value) && !cf_sink_overflowed(&sink) &&
         fwrite(bytes, 1, sink.len, stage) == sink.len;
    if (ok && strcmp(codec->name, "json") == 0 &&
        (sink.len == 0u || bytes[sink.len - 1u] != '\n')) {
        ok = fputc('\n', stage) != EOF;
        --*left;
    }
    if (ok) {
        *left -= sink.len;
    }
    free(bytes);
    return ok;
}

static void error_message(void* unused, jv error) {
    (void)unused;
    if (jv_is_valid(error) && jv_get_kind(error) != JV_KIND_STRING) {
        error = jv_dump_string(error, 0);
    }
    if (jv_get_kind(error) == JV_KIND_STRING) {
        fprintf(stderr, "configforge jq: %s\n", jv_string_value(error));
    }
    jv_free(error);
}

static int execute(jq_state* jq, jv value, const cf_codec* codec, FILE* stage) {
    size_t left = (size_t)JQ_OUTPUT_LIMIT;
    int    seen = 0;
    jv     result;

    jq_start(jq, value, 0);
    result = jq_next(jq);
    while (jv_is_valid(result)) {
        int ok;

        if (seen && strcmp(codec->name, "json") != 0) {
            fputs("configforge jq: this output format requires one result\n", stderr);
            jv_free(result);
            return 0;
        }
        ok = stage_result(codec, stage, result, &left);
        jv_free(result);
        if (!ok) {
            return 0;
        }
        seen   = 1;
        result = jq_next(jq);
    }
    if (jv_invalid_has_msg(jv_copy(result))) {
        error_message(NULL, jv_invalid_get_msg(result));
        return 0;
    }
    jv_free(result);
    if (jq_halted(jq)) {
        jv  code = jq_get_exit_code(jq);
        int ok   = jv_get_kind(code) != JV_KIND_NUMBER || jv_number_value(code) == 0.0;

        jv_free(code);
        if (!ok) {
            error_message(NULL, jq_get_error_message(jq));
            fputs("configforge jq: filter halted with an error\n", stderr);
            return 0;
        }
    }
    return 1;
}

/* Apart from run, whose frame would have the buffer too. */
static CF_NOINLINE int publish(FILE* stage) {
    char   chunk[1024];
    size_t count;

    jq_time_end();
    if (fflush(stage) != 0 || fseek(stage, 0, SEEK_SET) != 0) {
        return 0;
    }
    while ((count = fread(chunk, 1, sizeof chunk, stage)) != 0u) {
        if (fwrite(chunk, 1, count, stdout) != count) {
            return 0;
        }
    }
    return !ferror(stage) && fflush(stdout) == 0;
}

static int run(const char* filter, const char* path, const char* as, const char* to) {
    cf_arena*       arena;
    cf_error        error = CF_ERROR_INIT;
    cf_blob         blob;
    const cf_codec* reader;
    const cf_codec* writer;
    jq_state*       jq;
    jv              value;
    FILE*           stage;
    int             ok = 0;

    if (!jq_limits_start()) {
        fputs("configforge jq: cannot install time and memory limits\n", stderr);
        return 0;
    }
    jv_nomem_handler(jq_memory_exhausted, NULL);
    arena = cf_arena_new(NULL, 0);
    if (arena == NULL || !cf_blob_file(&blob, arena, path, &error)) {
        fprintf(stderr, "configforge jq: %s: %s\n", path,
                arena != NULL ? error.message : "no room for input");
        cf_arena_free(arena);
        return 0;
    }
    reader = as != NULL ? cf_codec_by_name(as)
                        : cf_codec_detect(NULL, 0, &blob, path, NULL, NULL);
    writer = to != NULL ? cf_codec_by_name(to) : reader;
    if (reader == NULL || writer == NULL || writer->encoder == NULL ||
        (writer->caps & CF_CODEC_WRITE) == 0u) {
        fputs("configforge jq: unknown input or unsupported output format\n", stderr);
        cf_arena_free(arena);
        return 0;
    }
    jq = jq_init();
    if (jq == NULL) {
        jq_memory_exhausted(NULL);
    }
    jq_set_nomem_handler(jq, jq_memory_exhausted, NULL);
    jq_set_error_cb(jq, error_message, NULL);
    value = jv_number_with_literal("9007199254740993");
    if (!jv_number_has_literal(value)) {
        fputs("configforge jq: libjq lacks exact number literals\n", stderr);
    } else if (!jq_compile(jq, filter)) {
        fputs("configforge jq: could not compile filter\n", stderr);
    } else {
        jv_free(value);
        value = decode(reader, &blob, arena, &error);
        if (!jv_is_valid(value)) {
            fprintf(stderr, "configforge jq: %s: could not read document: %s\n", path,
                    error.message);
        } else {
            stage = tmpfile();
            if (stage == NULL) {
                fputs("configforge jq: cannot stage output\n", stderr);
            } else {
                ok = execute(jq, jv_copy(value), writer, stage) && publish(stage);
                if (fclose(stage) != 0) {
                    ok = 0;
                }
            }
        }
    }
    jv_free(value);
    jq_teardown(&jq);
    cf_arena_free(arena);
    return ok;
}

int tool_main(int argc, char** argv) {
    const char*       as = NULL;
    const char*       to = NULL;
    int               i;
    static const char usage[] =
        "usage: configforge jq FILTER FILE [--as FORMAT] [--to FORMAT]\n";

    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        return fputs(usage, stdout) == EOF ? 2 : 0;
    }
    if (argc < 3 || argc > 7 || argc % 2 == 0) {
        fputs(usage, stderr);
        return 2;
    }
    for (i = 3; i < argc; i += 2) {
        if (strcmp(argv[i], "--as") == 0 && as == NULL) {
            as = argv[i + 1];
        } else if (strcmp(argv[i], "--to") == 0 && to == NULL) {
            to = argv[i + 1];
        } else {
            fputs(usage, stderr);
            return 2;
        }
    }
    fputs("configforge jq: the output is rewritten; comments are not preserved\n",
          stderr);
    return run(argv[1], argv[2], as, to) ? 0 : 2;
}
