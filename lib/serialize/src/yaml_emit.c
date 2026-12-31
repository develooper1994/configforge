/*
 * yaml_emit.c - the writer of YAML, linked only where CF_WITH_EMIT is on
 * (D-150); the codec's table is in yaml.c with the reader. C89.
 */

#include "configforge/cf_serialize.h"
#include "configforge/cf_error.h"
#include "configforge/cf_text.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"
#include "number_internal.h"
#include "yaml_internal.h"
#include "sink_internal.h"

#include <string.h>
#include <stddef.h>

#if CF_WITH_YAML && CF_WITH_EMIT

/* What a double-quoted YAML scalar escapes, as data (D-102): the quote and
   the backslash, a line feed and a tab as letters, the C0 controls, DEL and
   the C1 controls as backslash, x and two digits, and U+FFFE and U+FFFF as
   backslash, u and four. */
static const cf_text_escaper yaml_escaper = {"\"\""
                                             "\\\\"
                                             "\nn"
                                             "\tt",
                                             0x20u, 0x7Fu, 0x9Fu,
                                             CF_ESCAPER_X | CF_ESCAPER_NONCHARS};

/* Whether a character that begins with `lead` and is escaped is in the n bytes, which
   are UTF-8. */
static cf_bool yaml_odd_from(const char* p, size_t n, char lead) {
    const char* const end = &p[n];
    const char*       at  = (const char*)memchr(p, (int)(unsigned char)lead, n);

    while (at != NULL) {
        const unsigned char second = (unsigned char)at[1];

        /* C2 80 to 9F; E2 80 A8 and A9; EF BB BF, EF BF BE and BF. */
        if (((lead == '\xC2') && (second < 0xA0u)) ||
            ((lead == '\xE2') && (second == 0x80u) &&
             (((unsigned char)at[2] & 0xFEu) == 0xA8u)) ||
            ((lead == '\xEF') &&
             ((second == 0xBBu) ||
              ((second == 0xBFu) && ((unsigned char)at[2] >= 0xBEu))))) {
            return CF_TRUE;
        }
        ++at;
        at = (const char*)memchr(at, (int)(unsigned char)lead, (size_t)(end - at));
    }
    return CF_FALSE;
}

/* From so many bytes on a text is asked first whether it has an escape past ASCII. */
#define YAML_LONG 32u

/* A long text whose escapes are all of ASCII, the first `plain` bytes none. */
static void yaml_quote_plain(cf_sink* out, const char* p, size_t n, size_t plain) {
    size_t i     = plain;
    size_t first = 0u;

    for (;;) {
        char   esc[8];
        size_t len;

        if (i < n) {
            i += cf_text_plain(&p[i], n - i, '"');
        }
        cf_sink_write(out, &p[first], i - first);
        if (i >= n) {
            break;
        }
        len = cf_text_escape(&yaml_escaper, (cf_u32)(unsigned char)p[i], esc);
        cf_sink_write(out, esc, len);
        ++i;
        first = i;
    }
}

/* One double-quoted scalar. Escaped is what a reader would not give
   back as written: the C0 controls, DEL, and the C1 controls, which
   libyaml refuses outright - but for U+0085, which it takes for a line
   break and folds into a space - and U+FFFE and U+FFFF, which it refuses
   as well; U+FEFF, a byte order mark, which YAML allows only before a
   document and the reader refuses inside one (YAML 1.2.2 5.2); and U+2028
   and U+2029, line breaks to a YAML 1.1 reader (libyaml, PyYAML), which
   folds them or refuses the line. False for a string that is not UTF-8,
   with the scalar left unfinished. */
static cf_bool yaml_quote(cf_sink* out, const char* p, size_t n) {
    size_t i     = 0u;
    size_t first = 0u;
    size_t look  = 0u;

    if (n < YAML_LONG) { /* most are short and have nothing to escape */
        while ((i < n) && ((unsigned char)p[i] >= 0x20u) &&
               ((unsigned char)p[i] < 0x7Fu) && (p[i] != '"') && (p[i] != '\\')) {
            ++i;
        }
        if (i == n) {
            cfi_sink_putc(out, '"');
            cfi_sink_put(out, p, n);
            cfi_sink_putc(out, '"');
            return CF_TRUE;
        }
    }
    if (cf_text_utf8_valid(p, n) != n) {
        return CF_FALSE;
    }
    cfi_sink_putc(out, '"');
    if (n >= YAML_LONG) {
        const size_t plain = cf_text_plain_ascii(p, n, '"');

        if ((plain == n) ||
            (!yaml_odd_from(p, n, '\xC2') && !yaml_odd_from(p, n, '\xE2') &&
             !yaml_odd_from(p, n, '\xEF'))) {
            yaml_quote_plain(out, p, n, plain);
            cfi_sink_putc(out, '"');
            return CF_TRUE;
        }
    }
    while (i < n) {
        const unsigned char c = (unsigned char)p[i];

        if ((c >= 0x20u) && (c < 0x7Fu) && (c != 0x22u) && (c != 0x5Cu)) {
            /* Behind an escape or past ASCII, a run is short as a rule. */
            const size_t close = ((n - i) > look) ? (i + look) : n;

            do {
                ++i;
            } while ((i < close) && ((unsigned char)p[i] >= 0x20u) &&
                     ((unsigned char)p[i] < 0x7Fu) && (p[i] != '"') && (p[i] != '\\'));
            if (i >= close) {
                i += cf_text_plain_ascii(&p[i], n - i, '"');
            }
        }
        /* Past ASCII, what is escaped begins with one of three bytes. */
        while ((i < n) && ((unsigned char)p[i] >= 0x80u) && (p[i] != '\xC2') &&
               (p[i] != '\xE2') && (p[i] != '\xEF')) {
            ++i;
        }
        if ((i < n) &&
            (((unsigned char)p[i] >= 0x80u) || ((unsigned char)p[i] < 0x20u) ||
             (p[i] == '"') || (p[i] == '\\') || (p[i] == '\x7F'))) {
            cf_u32       cp = (cf_u32)(unsigned char)p[i];
            char         esc[8];
            const size_t len =
                (cp < 0x80u) ? 1u : cf_text_utf8_decode(&p[i], &p[n], &cp);
            size_t elen = cf_text_escape(&yaml_escaper, cp, esc);

            if ((cp == 0xFEFFu) || (cp == 0x2028u) || (cp == 0x2029u)) {
                const char* const as = (cp == 0xFEFFu)   ? "\\uFEFF"
                                       : (cp == 0x2028u) ? "\\u2028"
                                                         : "\\u2029";

                for (elen = 0u; elen < 6u; ++elen) {
                    esc[elen] = as[elen];
                }
            }
            if (elen != 0u) {
                cf_sink_write(out, &p[first], i - first);
                cf_sink_write(out, esc, elen);
                first = i + len;
            }
            i += len;
            look = 3u;
        }
    }
    cf_sink_write(out, &p[first], n - first);
    cfi_sink_putc(out, '"');
    return CF_TRUE;
}

/* Words a YAML reader of either version takes for something other than
   a string, as a key or as a value. */
static cf_bool yaml_reserved(const char* p, size_t n) {
    static const char* const words[] = {"y",    "n",     "yes",  "no", "on", "off",
                                        "true", "false", "null", "~",  NULL};
    size_t                   i;

    if (n > 5u) { /* none is longer */
        return CF_FALSE;
    }
    for (i = 0; words[i] != NULL; ++i) {
        if ((n != 0u) &&
            (((unsigned char)p[0] | 0x20u) == (unsigned char)words[i][0] ||
             p[0] == words[i][0]) &&
            (cf_cmp_ascii_ci(p, n, words[i], strlen(words[i])) == 0)) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* False for a name that is not UTF-8, as yaml_quote says it. */
cf_bool cfi_yaml_put_key(cf_sink* out, const char* p, size_t n) {
    if ((n > 0u) && cf_is_alpha((unsigned char)p[0]) && cfi_name_bare(p, n) &&
        !yaml_reserved(p, n)) {
        cfi_sink_put(out, p, n);
        return CF_TRUE;
    }
    return yaml_quote(out, p, n);
}

static cf_bool yaml_compact(const yaml_enc* e) {
    return (e->head.flags & CF_ENCODE_COMPACT) != 0 ? CF_TRUE : CF_FALSE;
}

/* Compact (D-243): the document is one flow collection on one line. The
   document's own bracket is written before its first member, so that an
   empty document stays nothing at all. A member: a comma unless it is
   the first, then its key and ": " in a mapping. */
static cf_bool yaml_lead_flow(yaml_enc* e, const char* name, size_t n) {
    if (e->depth == 1 && e->empty[1]) {
        cfi_sink_putc(e->out, e->is_seq[1] ? '[' : '{');
    } else if (!e->empty[e->depth]) {
        cfi_sink_putc(e->out, ',');
    }
    e->empty[e->depth] = 0;
    if (!e->is_seq[e->depth]) {
        if (!cfi_yaml_put_key(e->out, name, n)) {
            return CF_FALSE;
        }
        cfi_sink_puts(e->out, ": ");
    }
    return CF_TRUE;
}

/* Where a member starts: its indentation, its name or its dash. A
   container that had nothing in it yet is given its line break first,
   since until now it might have been written as {} or []. */
static cf_bool yaml_lead(yaml_enc* e, const char* name, size_t n) {
    if (yaml_compact(e)) {
        return yaml_lead_flow(e, name, n);
    }
    if (e->depth > 1 && e->empty[e->depth]) {
        cfi_sink_putc(e->out, '\n');
    }
    e->empty[e->depth] = 0;
    if (e->depth > 1) {
        cfi_sink_indent(e->out, (size_t)e->depth - 1u);
    }
    if (e->is_seq[e->depth]) {
        cfi_sink_putc(e->out, '-');
    } else {
        if (!cfi_yaml_put_key(e->out, name, n)) {
            return CF_FALSE;
        }
        cfi_sink_putc(e->out, ':');
    }
    return CF_TRUE;
}

static cf_bool yaml_enc_open(yaml_enc* e, const char* name, size_t n, cf_bool seq) {
    if (e->depth >= e->most) {
        return CF_FALSE;
    }
    if (e->depth > 0) {
        if (!yaml_lead(e, name, n)) {
            return CF_FALSE;
        }
        if (yaml_compact(e)) {
            cfi_sink_putc(e->out, seq ? '[' : '{');
        }
    }
    ++e->depth;
    e->is_seq[e->depth] = (unsigned char)(seq ? 1 : 0);
    e->empty[e->depth]  = 1;
    return CF_TRUE;
}

static cf_bool yaml_enc_table(void* ctx, const char* name, size_t n) {
    return yaml_enc_open((yaml_enc*)ctx, name, n, CF_FALSE);
}

static cf_bool yaml_enc_array(void* ctx, const char* name, size_t n) {
    return yaml_enc_open((yaml_enc*)ctx, name, n, CF_TRUE);
}

/* Only in block-style writeback. A plain token is not equivalent to
   quoting it, and a token parsed in another context may not be safe
   in block style. Refuse values we cannot preserve there. */
static cf_bool yaml_write_plain(cf_sink* out, const char* p, size_t n, cf_bool flow) {
    size_t i;

    if (n == 0 || p[0] == ' ' || p[n - 1] == ' ' ||
        strchr("[]{}#,&*!|>'\"%@`", p[0]) != NULL ||
        ((p[0] == '-' || p[0] == '?' || p[0] == ':') && (n == 1 || p[1] == ' '))) {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)p[i];
        if (c < 0x20 || c == 0x7F || (flow && strchr(",[]{}", (int)c) != NULL) ||
            (c == ':' && (i + 1 == n || p[i + 1] == ' ')) ||
            (c == '#' && i != 0 && p[i - 1] == ' ') ||
            (c == 0xC2 && i + 1 < n && (unsigned char)p[i + 1] == 0x85) ||
            (c == 0xE2 && n - i > 2 && (unsigned char)p[i + 1] == 0x80 &&
             ((unsigned char)p[i + 2] == 0xA8 || (unsigned char)p[i + 2] == 0xA9))) {
            return CF_FALSE;
        }
    }
    cfi_sink_put(out, p, n);
    return CF_TRUE;
}

/* A value but text, or text quoted. */
cf_bool cfi_yaml_put_value(cf_sink* out, const cf_value* v) {
    switch (v->type) {
    case CF_TYPE_NULL:
        cfi_sink_puts(out, "null");
        break;
    case CF_TYPE_BOOL:
        cfi_sink_puts(out, v->u.b ? "true" : "false");
        break;
    case CF_TYPE_INT:
    case CF_TYPE_REAL:
        if (cfi_value_nonfinite(v)) { /* .inf, -.inf, .nan */
            char tmp[CF_VALUE_TEXT_MAX];

            (void)cf_value_to_text(v, tmp, sizeof tmp);
            cfi_sink_puts(out, (tmp[0] == '-') ? "-." : ".");
            cfi_sink_puts(out, (tmp[0] == '-') ? tmp + 1 : tmp);
            break;
        }
        cfi_sink_value(out, v);
        break;
    case CF_TYPE_TEXT:
        return yaml_quote(out, v->u.t.p, v->u.t.n);
    }
    return CF_TRUE;
}

static cf_bool yaml_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                               cf_bool textual, const cf_loc* at) {
    yaml_enc*     e         = (yaml_enc*)ctx;
    const cf_bool writeback = (e->head.flags & CFI_ENCODE_TEXT_WRITEBACK) != 0;

    (void)at;
    if (!yaml_lead(e, name, n)) {
        return CF_FALSE;
    }
    if (!yaml_compact(e)) {
        cfi_sink_putc(e->out, ' ');
    }
    if (writeback) {
        cfi_sink_puts(e->out, (v->type == CF_TYPE_BOOL)   ? "!!bool "
                              : (v->type == CF_TYPE_INT)  ? "!!int "
                              : (v->type == CF_TYPE_REAL) ? "!!float "
                                                          : "");
    }
    if ((v->type == CF_TYPE_TEXT) && (textual == CFI_TEXTUAL_NUMBER)) {
        if (!cfi_sink_literal(e->out, v->u.t.p, v->u.t.n)) {
            return CF_FALSE;
        }
    } else if ((v->type == CF_TYPE_TEXT) && writeback && textual) {
        if (!yaml_write_plain(e->out, v->u.t.p, v->u.t.n, yaml_compact(e))) {
            return CF_FALSE;
        }
    } else if (!cfi_yaml_put_value(e->out, v)) {
        return CF_FALSE;
    } else {
        /* written */
    }
    if (!yaml_compact(e)) {
        cfi_sink_putc(e->out, '\n');
    }
    return CF_TRUE;
}

static cf_bool yaml_enc_end(void* ctx) {
    yaml_enc* e = (yaml_enc*)ctx;

    if (e->depth <= 0) {
        return CF_FALSE;
    }
    if (yaml_compact(e)) {
        if (e->depth > 1 || !e->empty[1]) {
            cfi_sink_putc(e->out, e->is_seq[e->depth] ? ']' : '}');
        } else if (e->is_seq[1]) {
            cfi_sink_puts(e->out, "[]");
        } else {
            /* an empty table: nothing, as below */
        }
        --e->depth; /* no line feed after the root, as JSON's (D-242) */
        return CF_TRUE;
    }
    if (e->depth > 1 && e->empty[e->depth]) {
        cfi_sink_puts(e->out, e->is_seq[e->depth] ? " []\n" : " {}\n");
    } else if (e->empty[e->depth] && e->is_seq[e->depth]) {
        cfi_sink_puts(e->out, "[]\n"); /* a list is no empty document */
    } else {
        /* a member has been written, or it is an empty document */
    }
    /* An empty document is nothing at all, which the reader takes as an
       empty configuration: its own `{}` it refused as a single value. */
    --e->depth;
    return CF_TRUE;
}

cf_bool cfi_yaml_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    yaml_enc* e = (yaml_enc*)state;

    if (e == NULL || sink == NULL) {
        return CF_FALSE;
    }
    memset(e, 0, sizeof *e);
    e->out            = out;
    e->most           = CF_MAX_DEPTH;
    e->is_seq         = e->own_seq;
    e->empty          = e->own_empty;
    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = yaml_enc_table;
    sink->begin_array = yaml_enc_array;
    sink->scalar      = yaml_enc_scalar;
    sink->end         = yaml_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

size_t cfi_yaml_enc_room(size_t most) {
    return 2u * (most + 1u);
}

void cfi_yaml_enc_deepen(void* state, void* room, size_t most) {
    yaml_enc* const e = (yaml_enc*)state;

    (void)memset(room, 0, cfi_yaml_enc_room(most));
    e->is_seq = (unsigned char*)room;
    e->empty  = &((unsigned char*)room)[most + 1u];
    e->most   = (int)most;
}

#endif /* CF_WITH_YAML && CF_WITH_EMIT */
