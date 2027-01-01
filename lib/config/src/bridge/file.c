/*
 * file.c - a configuration file as a source. C89.
 *
 * The source does not parse: it reads bytes, picks a codec - the format
 * named, else the extension's, else the content's (D-73) - and hands
 * the events to the flattener. A format that is not compiled in fails
 * loudly and names the option to turn on, which is the rule that
 * matters: a configuration system whose purpose is explaining where
 * values come from must not have a build option that makes a file
 * invisible.
 *
 * A document the program holds in memory is the same source with its
 * bytes given instead of a path (cf_source_document), so there is one
 * way of choosing a format and one of reading it.
 */

#include "encoding_mark.h"
#include "format_choice.h"
#include "unpack.h"

#include "configforge/configforge.h"
#include "configforge/cf_define.h"
#include "configforge/cf_emit.h"
#include "configforge/cf_entry.h"
#include "configforge/cf_platform.h"
#include "configforge/cf_platform_file.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_lock.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
/* iwyu asks for this include and against it by turns (cf_keyspace.h
   and cf_error.h carry each other's names): it is kept. */
/* IWYU pragma: begin_keep */
#include "configforge/cf_encoding.h"
/* IWYU pragma: end_keep */

typedef struct file_state {
    const char*            path;   /* a document's name */
    const char*            format; /* explicit override, or NULL */
    const cf_codec*        codec;  /* handed over by the caller, or NULL */
    const cf_codec* const* codecs; /* the program's own, looked at first */
    size_t                 ncodecs;
    const char*            bytes; /* a document's bytes */
    size_t                 nbytes;
    cf_bool                document;
    const char*            above;  /* cfi_source_file_trusted's, or NULL */
    const char*            envvar; /* a document held in this variable, or NULL */
    unsigned               flags;
    cf_error               err;
    cf_bool                failed;
    unsigned               read_attempts; /* reads in all of a stable read (Y-5) */
    const cf_codec*        used;          /* what the last load read with */
    cf_detect_how          how;           /* and how it was chosen */
    const char*            encoding;      /* the encoding it read, or NULL */
    const char*            unpacked;      /* the method that unpacked it, or NULL */
    cfi_unpackers          unpackers;     /* the program's own, borrowed */
    cfi_write_how          writes;        /* how an overrides file is written */
    cfi_include_opts       inc;   /* include and import (Y-42); none by default */
    cf_stamp               stamp; /* of the file as it was read; none is not present */
} file_state;

/* A file read and trusted only when it did not move while it was read: the
   stamp is taken before and after, and a read is made again when the two
   differ. A hint, as every stamp is (a rewrite of the same length inside one
   clock tick passes it); it catches most writers that write in place. */
static cf_bool read_stable(cf_blob* b, cf_arena* ar, const char* path,
                           unsigned attempts, void (*between)(void* user), void* user,
                           cf_stamp* got, cf_error* err) {
    unsigned tries = (attempts == 0u) ? 3U : attempts;
    cf_bool  whole = CF_TRUE; /* it is a plain file, read in one go */
    unsigned i;

    for (i = 0; i < tries; i++) {
        cf_stamp before = {0, 0, CF_FALSE}; /* MSVC C4701: set only when stamped */
        cf_stamp after;
        cf_bool  have;
        cf_bool  steady = CF_TRUE;
        void*    rest   = NULL;

        if (whole != CF_FALSE) {
            cfi_slurp in;

            whole = cfi_platform_slurp(path, ar, between, user, &in);
            if (whole != CF_FALSE) {
                if (cfi_stamp_same(&in.before, &in.after) != CF_FALSE) {
                    cf_blob_mem(b, in.p, in.n, path);
                    /* By its fields: no byte between them goes into the state. */
                    got->mtime   = in.before.mtime;
                    got->size    = in.before.size;
                    got->present = in.before.present;
                    return CF_TRUE;
                }
                continue;
            }
            rest   = in.rest;
            steady = ((rest == NULL) || (in.steady != CF_FALSE)) ? CF_TRUE : CF_FALSE;
        }
        have = (path != NULL) && cf_platform_stamp(path, &before);
        if (between != NULL) {
            between(user);
        }
        if ((rest != NULL) ? !cfi_blob_rest(b, ar, path, rest, err)
                           : !cf_blob_file(b, ar, path, err)) {
            return CF_FALSE;
        }
        /* A pipe is stamped by its writer and gives its bytes once. */
        if ((steady == CF_FALSE) || !have || !cf_platform_stamp(path, &after) ||
            cfi_stamp_same(&before, &after)) {
            *got = before;
            return CF_TRUE;
        }
    }
    return cf_error_set(err, CF_E_SOURCE, NULL, path, "'%s' changed while it was read",
                        path);
}

cf_bool cf_file_read_stable(cf_blob* b, cf_arena* ar, const char* path,
                            unsigned attempts, void (*between)(void* user), void* user,
                            cf_error* err) {
    cf_stamp got;

    return read_stable(b, ar, path, attempts, between, user, &got, err);
}

/* A document's bytes through its codec into the key space, at the
   source's rank. Shared with the drop-in directory (dir.c). */
cf_bool cf_source_read_blob(const cf_source* s, cf_keyspace* ks, const cf_codec* codec,
                            const cf_blob* blob, const char* path, cf_error* err) {
    cf_blob named = *blob;

    named.name = path;
    return cfi_source_read(s, ks, codec, &named, path, NULL, err);
}

/* A document to read: whole, or as a feed (D-174). */
typedef struct source_in {
    const cf_blob* blob; /* NULL: the feed */
    cf_feed*       feed;
    cf_arena*      work; /* the feed's: where its window goes */
    cf_bool        writeback;
} source_in;

/* The document through its codec, by the way it is given. */
static cf_bool source_decode(cf_flatten* flat, const cf_codec* codec,
                             const source_in* in, const char* path, cf_error* err) {
#if CF_WITH_STREAM
    if (in->blob == NULL) {
        return cfi_flatten_decode_stream(flat, codec, in->feed, in->work, path, err);
    }
#else
    (void)path;
#endif
#if CF_WITH_WRITEBACK
    if (in->writeback != CF_FALSE) {
        return cfi_flatten_decode_overrides(flat, codec, in->blob, in->blob->name, err);
    }
#endif
    return cf_flatten_decode(flat, codec, in->blob, in->blob->name, err);
}

/* `path` is the file; blob->name is what a location calls it, which says how
   its bytes were unpacked (D-200). */
static cf_bool source_read_with(const cf_source* s, cf_keyspace* ks,
                                const cf_codec* codec, const source_in* in,
                                const char* path, cfi_include_opts* io, cf_error* err) {
    cf_flatten flat;
#if CF_WITH_INCLUDE
    cfi_include* inc = NULL;
#endif
    cf_bool ok;

    if (in->blob != NULL) {
        /* Sizes the key space once; a guess. */
        cfi_ks_expect_lines(ks, in->blob->p, in->blob->n);
    }
    if (!cf_flatten_init(&flat, ks, s->rank)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, path, "cannot start reading '%s'",
                            path);
    }
    if (((codec->caps & CF_CODEC_TYPED) == 0u) && (s->ref != NULL)) {
        cf_flatten_lists(&flat, (const cf_defset*)s->ref); /* the definitions decide */
    }
    if ((io != NULL) && (io->under != NULL) && !cfi_flatten_under(&flat, io->under)) {
        return cf_error_set(err, CF_E_KEY, NULL, path,
                            "'%s': no key can be under '%s', it is too long", path,
                            io->under);
    }
#if CF_WITH_INCLUDE
    if ((io != NULL) && ((io->part != NULL) || (io->profiles != NULL))) {
        /* Not on the stack: few files have one, and it is large. */
        cfi_part* part = (cfi_part*)cf_arena_alloc(cf_ks_arena(ks), sizeof *part);

        if (part == NULL) {
            return cf_error_set(err, CF_E_MEMORY, NULL, path, "no room to read '%s'",
                                path);
        }
        cfi_flatten_part(&flat, part, io->part, io->profiles);
    }
#endif
    if ((io != NULL) && (io->folding != NULL) &&
        !cfi_flatten_fold(&flat, io->folding)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, path, "no room to read '%s'", path);
    }
    if (io != NULL) {
        if (io->again == CF_FALSE) {
            io->files  = NULL;
            io->nfiles = 0;
        }
#if CF_WITH_INCLUDE
        if ((io->extensions & (CF_EXT_INCLUDE | CF_EXT_IMPORT)) != 0u) {
            inc = cfi_include_open(cf_ks_arena(ks), &flat, path, io);
            if (inc == NULL) {
                return cf_error_set(err, CF_E_MEMORY, NULL, path,
                                    "no room to read '%s'", path);
            }
        }
#endif
    }
    ok = source_decode(&flat, codec, in, path, err);
#if CF_WITH_INCLUDE
    if (inc != NULL) {
        /* A budget or a key refused by the key space says so itself, naming
           this document; every other refusal is the include's own. */
        cfi_include_done(
            inc, ok,
            (flat.over_budget || flat.over_key || flat.over_text || flat.over_depth)
                ? NULL
                : err);
    }
#endif
    if (!ok) {
        return CF_FALSE;
    }
    if (cfi_arena_refused(cf_ks_arena(ks)) != CF_FALSE) {
        /* The length of the last array is added when no reader asks. */
        return cf_error_set(err, CF_E_MEMORY, NULL, path, "'%s': no room to read it",
                            path);
    }
    if (flat.failed || flat.overflow) {
        (void)cf_error_set(err, CF_E_KEY, NULL, path,
                           "'%s' contains a key this build cannot hold", path);
        cf_error_place(err, CF_REASON_TOO_LONG, 0, 0);
        return CF_FALSE;
    }
    return cfi_flatten_folded(&flat, path, err);
}

static cf_bool source_read_in(const cf_source* s, cf_keyspace* ks,
                              const cf_codec* codec, const source_in* in,
                              const char* path, cfi_include_opts* io, cf_error* err) {
    cf_bool was = ks->expr_on;
    cf_bool ok;

#if !CF_WITH_INCLUDE
    if (io != NULL &&
        (io->extensions & (CF_EXT_INCLUDE | CF_EXT_IMPORT | CF_EXT_EXPR)) != 0u) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                            "'%s' asks for include, import or expr, and this build was "
                            "compiled without CF_WITH_INCLUDE",
                            path);
    }
#endif
    /* The candidates of a source that has `expr` on say so (Y-41-m): its
       "${= ...}" is read, by the evaluator handed over here, after the
       references are in. Another source's are not marked. */
    ks->expr_on = CF_FALSE;
#if CF_WITH_INCLUDE
    if ((io != NULL) && ((io->extensions & CF_EXT_EXPR) != 0u)) {
        ks->expr_eval    = cfi_expr_eval;
        ks->expr_max_ops = io->expr_max_ops;
        ks->expr_on      = CF_TRUE;
    }
#endif
    ok          = source_read_with(s, ks, codec, in, path, io, err);
    ks->expr_on = was;
    return ok;
}

/* `blob` as source_read_in and source_read_with take it. */
static source_in source_whole(const cf_blob* blob, cf_bool writeback) {
    source_in in;

    in.blob      = blob;
    in.feed      = NULL;
    in.work      = NULL;
    in.writeback = writeback;
    return in;
}

cf_bool cfi_source_read(const cf_source* s, cf_keyspace* ks, const cf_codec* codec,
                        const cf_blob* blob, const char* path, cfi_include_opts* io,
                        cf_error* err) {
    const source_in in = source_whole(blob, CF_FALSE);
    cf_bool         ok = source_read_in(s, ks, codec, &in, path, io, err);

#if CF_WITH_INCLUDE
    if (ok && (io != NULL) && (io->active != NULL)) {
        /* The same bytes once more for the profile's table: what is read later at a
           rank is over what was read before (D-301). */
        const char* part     = io->part;
        const char* profiles = io->profiles;

        io->part     = io->active;
        io->profiles = NULL;
        io->again    = CF_TRUE;
        ok           = source_read_in(s, ks, codec, &in, path, io, err);
        io->part     = part;
        io->profiles = profiles;
        io->again    = CF_FALSE;
    }
#endif
    return ok;
}

/* The codec the name or the program chooses, and how: the codec handed
   over, the format named, or the extension's - the program's own first
   in each. CF_TRUE with *codec NULL when the name gives none, which is
   for the content to decide; CF_FALSE with the error set when it names a
   format this build lacks. `path` is the name without a compression's
   extension. */
static cf_bool file_named(file_state* st, const char* path, const cf_codec** codec) {
    *codec = NULL;
    if (st->codec != NULL) {
        *codec  = st->codec;
        st->how = CF_DETECT_NAMED;
    } else {
        *codec = cfi_bridge_codec(st->codecs, st->ncodecs, st->format, path);
        if (st->format != NULL) {
            if (*codec == NULL) {
                const char* option = cf_format_option(st->format);

                return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, st->path,
                                    "format '%s' is not compiled into this build%s%s",
                                    st->format, (option != NULL) ? "; turn on " : "",
                                    (option != NULL) ? option : "");
            }
            st->how = CF_DETECT_NAMED;
        } else if (*codec != NULL) {
            st->how = CF_DETECT_EXTENSION;
        } else {
            const char* fmt = cfi_bridge_format(NULL, path);
            if (fmt != NULL) {
                return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, st->path,
                                    "source '%s' requires %s support; this "
                                    "build was compiled without %s",
                                    st->path, fmt, cf_format_option(fmt));
            }
        }
    }
    return CF_TRUE;
}

/* The name gave no format: the content decides (D-73), or the load fails
   saying what was tried. `scratch` is the trial readers' work space.
   Shared with the drop-in directory (dir.c), whose files are chosen the
   same way. */
const cf_codec* cf_source_by_content(const cf_codec* const* own, size_t nown,
                                     const cf_blob* blob, const char* path,
                                     cf_arena* scratch, cf_error* err) {
    cf_detect       d;
    const cf_codec* codec = cf_codec_detect(own, nown, blob, NULL, scratch, &d);

    if ((codec != NULL) &&
        ((codec == cf_codec_by_name("csv")) || (codec == cf_codec_by_name("tsv")) ||
         (codec == cf_codec_by_name("jsonl")))) {
        /* Rows are data, and no key of a program is among them: read as settings by a
           guess, they would set nothing and say nothing. */
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                           "cannot tell the format of '%s': the content looks like %s, "
                           "rows and no settings; set one explicitly",
                           path, codec->name);
        return NULL;
    }
    if (codec != NULL) {
        return codec;
    }
    if (d.first != NULL) {
        (void)cf_error_set(
            err, CF_E_CAPABILITY, NULL, path,
            "cannot tell the format of '%s': %s and %s both read it, and "
            "differently; set one explicitly",
            path, d.first->name, d.second->name);
    } else if (blob->n == 0u) {
        (void)cf_error_set(
            err, CF_E_CAPABILITY, NULL, path,
            "cannot tell the format of '%s': it is empty; set one explicitly", path);
    } else {
        (void)cf_error_set(
            err, CF_E_CAPABILITY, NULL, path,
            "cannot tell the format of '%s' from its name or its content; "
            "set one explicitly",
            path);
    }
    return NULL;
}

/* ------------------------------------------------------------------ *
 * Another encoding (D-108)
 * ------------------------------------------------------------------ */

/* Whether a codec reads by an encoding of its own or has none: XML, which
   declares it, and the binary formats. Nothing is recoded for it. */
static cf_bool file_declares(const cf_codec* codec) {
    return ((codec != NULL) &&
            ((codec->caps & (CF_CODEC_BINARY | CF_CODEC_SELF_ENCODED)) != 0u))
               ? CF_TRUE
               : CF_FALSE;
}

/* `v`, `digits` hexadecimal digits in upper case: cf_fmt has no width. */
static void file_hex(unsigned v, size_t digits, char* out) {
    static const char hex[] = "0123456789ABCDEF";
    size_t            i;

    for (i = 0; i < digits; ++i) {
        out[i] = hex[(v >> (4u * (digits - 1u - i))) & 15u];
    }
    out[digits] = '\0';
}

/* The refusal of the byte at p[bad] in an encoding, as the readers write
   one: the origin, the line and the column in the original's units. */
static cf_bool file_refuse_at(cf_error* err, const char* path, unsigned enc,
                              const char* p, size_t n, size_t bad) {
    cf_u32   line = 1;
    cf_u32   col  = 1;
    unsigned unit;
    char     hex[8];

    if ((enc != (unsigned)CF_ENCODING_UTF16LE) &&
        (enc != (unsigned)CF_ENCODING_UTF16BE)) {
        cf_text_place(p, bad, 1, &line, &col);
        file_hex((unsigned)(unsigned char)p[bad], 2, hex);
        return cf_text_fail(err, CF_E_SOURCE, path, (unsigned int)line,
                            (unsigned int)col, CF_REASON_ENCODING,
                            "byte 0x%s has no character in %s", hex,
                            cf_encoding_name(enc));
    }
    if ((n - bad) < 2u) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                           "%s: ends in half a UTF-16 code unit", path);
        cf_error_place(err, CF_REASON_ENCODING, 0, 0);
        return CF_FALSE;
    }
    cf_text_place(p, bad, enc, &line, &col);
    if (enc == (unsigned)CF_ENCODING_UTF16BE) {
        unit = ((unsigned)(unsigned char)p[bad] << 8) |
               (unsigned)(unsigned char)p[bad + 1u];
    } else {
        unit = ((unsigned)(unsigned char)p[bad + 1u] << 8) |
               (unsigned)(unsigned char)p[bad];
    }
    file_hex(unit, 4, hex);
    return cf_text_fail(err, CF_E_SOURCE, path, (unsigned int)line, (unsigned int)col,
                        CF_REASON_ENCODING, "an unpaired UTF-16 surrogate 0x%s", hex);
}

/* D-128: ordinary sources may transcode; a writable text source
   accepts only the encoding it can write back. Binary codecs own the
   bytes and must not be subjected to text BOM detection. */
static cf_bool overrides_utf8(const cf_codec* codec, const cf_blob* raw,
                              cf_error* err) {
    unsigned enc;
    size_t   skip;
    cf_bool  ok = file_declares(codec);

    if (ok == CF_FALSE) {
        ok = (cfi_encoding_mark(raw->p, raw->n, &enc, &skip) &&
              (enc == CF_ENCODING_UTF8))
                 ? CF_TRUE
                 : CF_FALSE;
    }
    if (ok == CF_FALSE) {
        (void)cf_error_set(
            err, CF_E_CAPABILITY, NULL, raw->name,
            "'%s': a writable text override requires UTF-8; convert the file",
            raw->name);
        cf_error_place(err, CF_REASON_ENCODING, 0, 0);
    }
    return ok;
}

cf_bool cfi_source_recode(unsigned flags, const cf_codec* codec, const cf_blob* in,
                          cf_blob* out, unsigned* used, cf_arena* arena,
                          cf_error* err) {
    unsigned    enc  = flags & CF_ENCODING_MASK;
    const char* path = (in->name != NULL) ? in->name : "";
    size_t      skip = 0;
    size_t      units;
    size_t      cap;
    size_t      wrote;
    size_t      bad = 0;
    char*       buf;

    *out  = *in;
    *used = CF_ENCODING_UTF8;
    if (file_declares(codec) != CF_FALSE) {
        if (enc != 0u) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                               "'%s': %s declares its own encoding or has none; name "
                               "no encoding for it",
                               path, codec->name);
            cf_error_place(err, CF_REASON_ENCODING, 0, 0);
            return CF_FALSE;
        }
        return CF_TRUE;
    }
    if (enc == 0u) {
        if (!cfi_encoding_mark(in->p, in->n, &enc, &skip)) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                               "'%s' is UTF-32, which this library does not read; "
                               "convert it to UTF-8",
                               path);
            cf_error_place(err, CF_REASON_ENCODING, 0, 0);
            return CF_FALSE;
        }
        if (enc == 0u) {
            return CF_TRUE;
        }
    }
    units = in->n - skip;
    if ((enc == (unsigned)CF_ENCODING_UTF16LE) ||
        (enc == (unsigned)CF_ENCODING_UTF16BE)) {
        units /= 2u;
    }
    if (units > (((size_t)-1 - 1u) / 3u)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, path, "no room to read '%s'", path);
    }
    cap = units * 3u;
    buf = (char*)cf_arena_alloc(arena, cap + 1u);
    if (buf == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, path, "no room to read '%s'", path);
    }
    wrote = cf_encoding_recode(enc, in->p + skip, in->n - skip, buf, cap, &bad);
    if (wrote == (size_t)-1) {
        return file_refuse_at(err, path, enc, in->p + skip, in->n - skip, bad);
    }
    buf[wrote] = '\0';
    out->p     = buf;
    out->n     = wrote;
    *used      = enc;
    return CF_TRUE;
}

cf_bool cfi_source_text(unsigned flags, const cf_codec* const* own, size_t nown,
                        const cf_codec** codec, const cf_blob* raw, cf_blob* text,
                        unsigned* used, cf_bool* by_content, cf_arena* arena,
                        cf_error* err) {
    *by_content = CF_FALSE;
    if (!cfi_source_recode(flags, *codec, raw, text, used, arena, err)) {
        return CF_FALSE;
    }
    if (*codec == NULL) {
        /* Bytes that are not UTF-8 are refused before the content decides
           (D-108), unless a format that declares its own encoding or has
           none (XML, CBOR, TLV) reads them. */
        cf_bool utf8 = cf_encoding_check(raw->name, text->p, text->n, NULL);

        /* A recoded XML text still says encoding="UTF-16", which the
           reader refuses in UTF-8 bytes: XML is tried on what was given. */
        if (*used != CF_ENCODING_UTF8) {
            const cf_codec* xml = cf_codec_by_name("xml");
            cf_detect       d;

            if (cf_codec_can_read(xml) &&
                (cf_codec_detect(&xml, 1, raw, NULL, arena, &d) == xml)) {
                *codec = xml;
            }
        }
        if (*codec == NULL) {
            *codec = cf_source_by_content(own, nown, text, raw->name, arena, err);
        }
        if (!utf8 && !file_declares(*codec)) {
            return cf_encoding_check(raw->name, text->p, text->n, err);
        }
        if (*codec == NULL) {
            return CF_FALSE;
        }
        *by_content = CF_TRUE;
        /* The format declares its own encoding (XML in UTF-16): it reads
           what was given, as the XML reader reads a mark itself, and an encoding
           the program named for it is refused. */
        if ((*used != CF_ENCODING_UTF8) && file_declares(*codec)) {
            unsigned was = *used;

            if (!cfi_source_recode(flags, *codec, raw, text, used, arena, err)) {
                return CF_FALSE;
            }
            *used = was;
        }
    }
    return CF_TRUE;
}

/* A format the name chose could not read the bytes: the error stays as it
   was, and adds the format the content looks like - a renamed file is the
   commonest cause. */
static void file_hint(file_state* st, const cf_codec* tried, const cf_blob* blob,
                      cf_arena* scratch) {
    cf_detect       d;
    const cf_codec* like;
    char            message[CF_MESSAGE_MAX];
    char            key[CF_KEY_MAX];
    char            source[CF_SOURCE_MAX];
    int             code   = st->err.code;
    int             reason = st->err.reason;
    cf_loc          where  = st->err.where;
    size_t          offset = st->err.offset;

    if ((st->codec != NULL) || ((tried->caps & CF_CODEC_NAMED_ONLY) != 0u)) {
        return; /* the program chose this reader: no second opinion */
    }
    like = cf_codec_detect(st->codecs, st->ncodecs, blob, NULL, scratch, &d);
    if ((like == NULL) || (like == tried)) {
        return;
    }
    (void)cf_fmt(message, sizeof message, "%s", st->err.message);
    (void)cf_fmt(key, sizeof key, "%s", st->err.key);
    (void)cf_fmt(source, sizeof source, "%s", st->err.source);
    (void)cf_error_set(&st->err, (cf_code)code, (key[0] != '\0') ? key : NULL,
                       (source[0] != '\0') ? source : NULL,
                       "%s (the content looks like %s)", message, like->name);
    cf_error_place_at(&st->err, reason, where.line, where.col, offset);
}

cf_bool cfi_source_excused(unsigned flags, const char* path, cf_error* err) {
    cf_stamp st;
    cf_bool  excused = CF_FALSE;

    if (((flags & (unsigned)CF_OPTIONAL) != 0u) &&
        (cf_platform_stamp(path, &st) == CF_FALSE)) {
        cf_error_clear(err);
        excused = CF_TRUE;
    }
    return excused;
}

/* The bytes to read, into `bytes` or borrowed: the variable's, the
   document's or the file's. CF_FALSE with no error set for one that is
   optional and not there. */
static cf_bool file_bytes(file_state* st, cf_blob* blob, cf_arena* bytes) {
    if (st->envvar != NULL) {
        /* Looked up at every load: a reload sees what the variable holds
           now. The value is the process's own, and only read here. */
        size_t      n     = 0;
        const char* value = cf_env_value(cf_platform_environ(), st->envvar, &n);

        if (value == NULL) {
            if ((st->flags & CF_OPTIONAL) != 0u) {
                return CF_FALSE; /* not set, and allowed not to be */
            }
            return cf_error_set(&st->err, CF_E_SOURCE, NULL, st->path,
                                "the environment variable '%s' is not set", st->path);
        }
        cf_blob_mem(blob, value, n, st->path);
    } else if (st->document != CF_FALSE) {
        cf_blob_mem(blob, st->bytes, st->nbytes, st->path);
    } else if (!read_stable(blob, bytes, st->path, st->read_attempts, NULL, NULL,
                            &st->stamp, &st->err)) {
        (void)cfi_source_excused(st->flags, st->path, &st->err);
        return CF_FALSE;
    } else if ((st->above != NULL) &&
               !cf_platform_file_trusted(st->above, st->path, &st->err)) {
        /* Behind the read: what was not there to look at is then not read either. */
        return CF_FALSE;
    } else {
        /* every other case needs nothing */
    }
    return CF_TRUE;
}

/* The codec and the compression the name says, before anything is read. */
static cf_bool file_choose(file_state* st, cf_bool writable, unsigned packing,
                           const cf_codec** codec, cf_arena* bytes) {
    cf_bool     packed;
    const char* path =
        cfi_unpack_inner(packing, &st->unpackers, st->path, &packed, bytes);

    if (path == NULL) {
        return cf_error_set(&st->err, CF_E_MEMORY, NULL, st->path,
                            "no room to read '%s'", st->path);
    }
    if (writable &&
        (packed || ((st->flags & CF_COMPRESSED_MASK) > CF_COMPRESSED_NONE))) {
        return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, st->path,
                            "'%s' cannot be an overrides file: compressed bytes are "
                            "not written back",
                            st->path);
    }
    if (!file_named(st, path, codec)) {
        return CF_FALSE;
    }
    if ((*codec != NULL) && (((*codec)->caps & CF_CODEC_READ) == 0u)) {
        return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, st->path,
                            "format '%s' can be written but not read", (*codec)->name);
    }
    return CF_TRUE;
}

#if CF_WITH_STREAM
/* ------------------------------------------------------------------ *
 * As a stream (D-174)
 * ------------------------------------------------------------------ */

/* What is looked at before a file is read as a stream: enough for the first
   bytes of every compression's and every encoding's mark. */
#define FILE_HEAD 512u

/* The file, its first bytes given again before the rest. */
typedef struct file_feed {
    cf_feed     file;
    cf_feed     feed;
    const char* path;
    size_t      at;
    size_t      n;
    char        head[FILE_HEAD];
} file_feed;

static size_t file_feed_read(void* ctx, char* buf, size_t cap, cf_error* err) {
    file_feed* f   = (file_feed*)ctx;
    size_t     got = f->n - f->at;

    if (got != 0u) {
        got = (got < cap) ? got : cap;
        (void)memcpy(buf, f->head + f->at, got);
        f->at += got;
        return got;
    }
    got = f->file.read(f->file.ctx, buf, cap, err);
    if (got == (size_t)-1) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, f->path, "error while reading '%s'",
                           f->path);
    }
    return got;
}

/* Whether the first bytes are a document's own, as UTF-8 or as a format that
   declares its encoding, and no compression's. */
static cf_bool file_head_plain(const file_state* st, const cf_codec* codec,
                               unsigned packing, const file_feed* f) {
    cf_blob  head;
    unsigned enc;
    size_t   skip;

    cf_blob_mem(&head, f->head, f->n, f->path);
    if (cfi_unpack_seen(packing, &st->unpackers, &head) != CF_FALSE) {
        return CF_FALSE;
    }
    return (file_declares(codec) || (cfi_encoding_mark(f->head, f->n, &enc, &skip) &&
                                     (enc == (unsigned)CF_ENCODING_UTF8)))
               ? CF_TRUE
               : CF_FALSE;
}

/* The file opened to be read as a stream, or NULL when it has to be read whole:
   nothing is said then, since the whole read says it. */
static file_feed* file_feed_open(const file_state* st, const cf_codec* codec,
                                 unsigned packing, cf_arena* work) {
    file_feed* f;
    cf_error   quiet = CF_ERROR_INIT;
    size_t     got   = 1;

    if ((codec == NULL) ||
        (codec->size <
         offsetof(cf_codec, decode_stream) + sizeof codec->decode_stream) ||
        (codec->decode_stream == NULL) || ((st->flags & CF_ENCODING_MASK) != 0u) ||
        ((st->inc.extensions & (CF_EXT_INCLUDE | CF_EXT_IMPORT)) != 0u) ||
        (st->inc.active != NULL)) { /* which is read twice */
        return NULL;
    }
    f = (file_feed*)cf_arena_calloc(work, sizeof *f);
    if ((f == NULL) || !cfi_feed_open(&f->file, st->path, &quiet)) {
        return NULL;
    }
    f->path      = st->path;
    f->feed.size = sizeof f->feed;
    f->feed.read = file_feed_read;
    f->feed.ctx  = f;
    f->feed.name = st->path;
    while ((got != 0u) && (got != (size_t)-1) && (f->n < FILE_HEAD)) {
        got = f->file.read(f->file.ctx, f->head + f->n, FILE_HEAD - f->n, &quiet);
        f->n += (got != (size_t)-1) ? got : 0;
    }
    if ((got == (size_t)-1) || !file_head_plain(st, codec, packing, f)) {
        cfi_feed_close(&f->file);
        return NULL;
    }
    return f;
}

/* The file read as a stream: 1, 0 with the error set, or -1 when it has to be
   read whole. Only a file with a size is tried: a pipe cannot be read again. */
static int file_stream(file_state* st, const cf_source* s, cf_keyspace* ks,
                       const cf_codec* codec, unsigned packing, cf_arena* work) {
    cf_stamp   before = {0, 0, CF_FALSE};
    cf_stamp   after;
    source_in  in = source_whole(NULL, CF_FALSE);
    file_feed* f;
    cf_bool    ok;

    if (!cf_platform_stamp(st->path, &before) || !before.present ||
        (before.size <= 0)) {
        return -1;
    }
    f = file_feed_open(st, codec, packing, work);
    if (f == NULL) {
        return -1;
    }
    st->used        = codec;
    st->encoding    = cf_encoding_name(CF_ENCODING_UTF8);
    in.feed         = &f->feed;
    in.work         = work;
    st->inc.folding = ((st->flags & CF_FOLD_NAMES) != 0u) ? work : NULL;
    ok              = source_read_in(s, ks, codec, &in, st->path, &st->inc, &st->err);
    cfi_feed_close(&f->file);
    /* What was read is in the key space already: it cannot be read again. */
    if (cf_platform_stamp(st->path, &after) &&
        ((before.mtime != after.mtime) || (before.size != after.size) ||
         !after.present)) {
        ok = cf_error_set(&st->err, CF_E_SOURCE, NULL, st->path,
                          "'%s' changed while it was read", st->path);
    }
    return ok ? 1 : 0;
}
#endif

/* One load, with `bytes` for what is needed only while it is read (D-61). */
static cf_bool file_load_in(file_state* st, const cf_source* s, cf_keyspace* ks,
                            cf_bool writable, cf_arena* bytes) {
    const cf_codec* codec = NULL;
    cf_blob         raw;
    cf_blob         blob; /* raw, unpacked */
    cf_blob         text; /* the same bytes as UTF-8 */
    unsigned        enc;
    unsigned packing = cfi_unpack_flags(st->flags, st->codec, st->codecs, st->ncodecs,
                                        st->format, st->path);
    cf_bool  by_content;
    cf_bool  ok;

    if (!file_choose(st, writable, packing, &codec, bytes)) {
        return CF_FALSE;
    }
#if CF_WITH_STREAM
    /* One that has to be trusted is read whole: nothing of it is parsed before. */
    if (((st->flags & CF_STREAM) != 0u) && !writable && !st->document &&
        (st->above == NULL)) {
        const int r = file_stream(st, s, ks, codec, packing, bytes);

        if (r >= 0) {
            return (r == 1) ? CF_TRUE : CF_FALSE;
        }
    }
#endif
    if (!file_bytes(st, &raw, bytes)) {
        if (st->err.code != CF_OK) {
            return CF_FALSE;
        }
        return ((st->envvar == NULL) && !st->document) ? CFI_SOURCE_ABSENT : CF_TRUE;
    }
    if ((writable || (st->envvar != NULL)) && (packing != CFI_UNPACK_LEAVE)) {
        packing = CF_COMPRESSED_NONE; /* not written back, and never a variable's */
    }
    /* Unpacked, then as UTF-8, and the format when the name gave none
       (D-200, D-108). */
    if (!cfi_unpack(packing, &st->unpackers, &raw, &blob, &st->unpacked, bytes,
                    &st->err) ||
        (writable && !overrides_utf8(codec, &blob, &st->err)) ||
        !cfi_source_text(st->flags, st->codecs, st->ncodecs, &codec, &blob, &text, &enc,
                         &by_content, bytes, &st->err)) {
        return CF_FALSE;
    }
    if (by_content != CF_FALSE) {
        st->how = CF_DETECT_CONTENT;
    }
    st->used      = codec;
    st->encoding  = cf_encoding_name(enc);
    st->inc.flags = st->flags;
    if (st->above != NULL) { /* what it includes is held to the same */
        st->inc.flags |= (unsigned)CF_TRUSTED_DIR;
    }
    st->inc.folding    = ((st->flags & CF_FOLD_NAMES) != 0u) ? bytes : NULL;
    st->inc.own        = st->codecs;
    st->inc.nown       = st->ncodecs;
    st->inc.unpackers  = st->unpackers.list;
    st->inc.nunpackers = st->unpackers.n;
    st->inc.in_memory  = (st->document || (st->envvar != NULL)) ? CF_TRUE : CF_FALSE;
    ok = cfi_source_read(s, ks, codec, &text, st->path, &st->inc, &st->err);
    if (!ok && (st->how != CF_DETECT_CONTENT)) {
        file_hint(st, codec, &text, bytes);
    }
    return ok;
}

static cf_bool file_load_as(const cf_source* s, cf_keyspace* ks, cf_bool writable) {
    file_state* st = (file_state*)s->ext;
    cf_arena*   ar = cf_ks_arena(ks);
    cf_arena*   bytes;
    cf_bool     outcome;

    st->failed        = CF_TRUE; /* until it is read */
    st->stamp.present = CF_FALSE;
    st->inc.files     = NULL;
    st->inc.nfiles    = 0;
    st->used          = NULL;
    st->encoding      = NULL;
    st->unpacked      = NULL;
    st->how           = CF_DETECT_NONE;
    cf_error_clear(&st->err);
    if (st->path == NULL) { /* no file is chosen (D-302) */
        st->failed = CF_FALSE;
        return CF_TRUE;
    }

    bytes = cf_blob_arena(ar);
    if (bytes == NULL) {
        return cf_error_set(&st->err, CF_E_MEMORY, NULL, st->path,
                            "no room to read '%s'", st->path);
    }
    outcome    = file_load_in(st, s, ks, writable, bytes);
    st->failed = (outcome == CF_FALSE) ? CF_TRUE : CF_FALSE;
    cf_blob_arena_done(bytes, ar);
    return outcome;
}

static cf_bool file_load(const cf_source* s, cf_keyspace* ks) {
    return file_load_as(s, ks, CF_FALSE);
}

static cf_bool overrides_load(const cf_source* s, cf_keyspace* ks) {
    return file_load_as(s, ks, CF_TRUE);
}

static void file_destroy(cf_source* s) {
    (void)s;
}

static const char* file_path(const cf_source* s) {
    const file_state* st = (const file_state*)s->ext;
    return ((st != NULL) && !st->document) ? st->path : NULL;
}

/* The files an include or import of the last load read, the source's own
   path excluded: the ones to watch beside it (Y-42). */
static size_t file_extra_paths(const cf_source* s, const char* const** list) {
    const file_state* st = (const file_state*)s->ext;

    *list = st->inc.files;
    return (st->inc.files != NULL) ? st->inc.nfiles : 0;
}

static const cf_source_vtable cf_file_vt = {
    sizeof(cf_source_vtable), "file", file_load, file_destroy, file_path, NULL,
    file_extra_paths};

cf_bool cfi_source_file_stamp(const cf_source* s, cf_stamp* out) {
    const file_state* st = (s->vt == &cf_file_vt) ? (const file_state*)s->ext : NULL;

    if ((st == NULL) || !st->stamp.present) {
        return CF_FALSE;
    }
    *out = st->stamp;
    return CF_TRUE;
}

/* The same reading, from bytes held in memory: there is no file to stamp
   or to watch, so no path. */
static const cf_source_vtable cf_document_vt = {
    sizeof(cf_source_vtable), "document", file_load, file_destroy, file_path, NULL,
    file_extra_paths};

/* ------------------------------------------------------------------ *
 * The overrides file (F-2a, D-128, D-225)
 *
 * A file source that cf_write commits to: the file is read again, the
 * change applied to what it holds, and the whole document written back
 * in its own format. Its comments and layout are lost on the first write;
 * editing a person's file in place is wave 6's (F-3).
 * ------------------------------------------------------------------ */

#if CF_WITH_WRITEBACK
static cf_bool overrides_write(const cf_source* s, const cf_write_item* items,
                               size_t count, const char* meta, cf_error* err);
#endif

/* The same reader as a file's, with the override encoding requirement.
   The builder refuses writable sources without CF_WITH_WRITEBACK. */
static const cf_source_vtable cf_overrides_vt = {
    sizeof(cf_source_vtable), "file", overrides_load, file_destroy, file_path,
#if CF_WITH_WRITEBACK
    overrides_write,
#else
    NULL,
#endif
    file_extra_paths};

/* The state of a file or a document source, or NULL for any other. */
static file_state* file_state_of(const cf_source* s) {
    if ((s == NULL) || (s->ext == NULL) ||
        ((s->vt != &cf_file_vt) && (s->vt != &cf_document_vt) &&
         (s->vt != &cf_overrides_vt))) {
        return NULL;
    }
    return (file_state*)s->ext;
}

cf_bool cf_source_file_overrides(cf_source* s) {
    cf_bool ok = ((s != NULL) && (s->vt == &cf_file_vt)) ? CF_TRUE : CF_FALSE;

    if (ok != CF_FALSE) {
        s->vt = &cf_overrides_vt;
    }
    return ok;
}

void cfi_source_file_attempts(const cf_source* s, unsigned attempts) {
    file_state* st = file_state_of(s);

    if (st != NULL) {
        st->read_attempts = attempts;
    }
}

cf_bool cfi_source_overrides_format(const cf_source* s, const char** format) {
    const file_state* st = file_state_of(s);

    cf_bool ok = ((st != NULL) && (s->vt == &cf_overrides_vt)) ? CF_TRUE : CF_FALSE;

    if ((ok != CF_FALSE) && (format != NULL)) {
        *format = st->format;
    }
    return ok;
}

#if CF_WITH_WRITEBACK

/* The format an overrides file is written in: the one it was given, or its
   name's. A derived configuration's stand-in for it has no file state; it
   keeps a copy of the format in its ghost state (derive_ghost). */
static const cf_codec* overrides_codec(const cf_source* s, const char* path) {
    const char* format = NULL;

    if (!cfi_source_overrides_format(s, &format)) {
        format = ((const cfi_overrides_ghost*)s->ext)->format;
    }
    return (format != NULL) ? cf_codec_by_name(format) : cf_codec_by_path(path);
}

/* A value of the program's, as a document holds text: each "${" of it
   written "$${", so that it reads back as the text it is. */
static cf_bool overrides_literal(cf_arena* ar, const cf_value* in, cf_value* out) {
    size_t extra;
    char*  p;

    *out = *in;
    if (in->type != CF_TYPE_TEXT) {
        return CF_TRUE;
    }
    extra = cf_text_ref_count(in->u.t.p, in->u.t.n);
    if (extra == 0) {
        return CF_TRUE;
    }
    if (in->u.t.n > (size_t)-1 - extra - 1u) {
        return CF_FALSE;
    }
    p = (char*)cf_arena_alloc(ar, in->u.t.n + extra + 1u);
    if (p == NULL) {
        return CF_FALSE;
    }
    memcpy(p, in->u.t.p, in->u.t.n);
    cf_text_ref_widen(p, 0, in->u.t.n, in->u.t.n + extra);
    p[in->u.t.n + extra] = '\0';
    out->u.t.p           = p;
    out->u.t.n           = in->u.t.n + extra;
    return CF_TRUE;
}

/* A text-only codec cannot carry the base-unit integer's type. When the
   definition would not read the bare numeral back as the same value,
   use its formatter and check the result against the same unit parser. */
static cf_bool overrides_value(const cf_source* rd, const cf_codec* codec, cf_arena* ar,
                               const cf_write_item* item, cf_value* out,
                               cf_error* err) {
    const cf_value* in = &item->value;
    cf_value        formatted;
    char            spelling[CF_VALUE_TEXT_MAX];

    if (item->op != CF_WRITE_SET) {
        *out = *in; /* as it was written, or a length */
        return CF_TRUE;
    }
    /* YAML's ordinary reader is text-first, but its writeback encoder
       represents typed integers with an explicit tag. */
    if ((codec->caps & CF_CODEC_TYPED) == 0 && codec != cf_codec_by_name("yaml") &&
        rd->ref != NULL && in->type == CF_TYPE_INT) {
        const cf_def* d =
            cf_defset_find((const cf_defset*)rd->ref, item->key, strlen(item->key));
        if (d != NULL && d->unit != NULL) {
            cf_i64 parsed;
            size_t len = cf_value_to_text(in, spelling, sizeof spelling);

            if (len == 0 || len >= sizeof spelling ||
                !cf_unit_parse(d->unit, spelling, len, &parsed, NULL) ||
                parsed != in->u.i) {
                len = cf_unit_format(d->unit, in->u.i, spelling, sizeof spelling);
                if (len == 0 || len >= sizeof spelling ||
                    !cf_unit_parse(d->unit, spelling, len, &parsed, NULL) ||
                    parsed != in->u.i) {
                    cf_error_set(err, CF_E_CAPABILITY, item->key, rd->name,
                                 "the file format cannot preserve the unit "
                                 "value for '%s'",
                                 item->key);
                    return CF_FALSE;
                }
                cf_value_text(&formatted, spelling, len);
                in = &formatted;
            }
        }
    }
    if (!overrides_literal(ar, in, out)) {
        cf_error_set(err, CF_E_MEMORY, item->key, rd->name, "no room to encode '%s'",
                     item->key);
        return CF_FALSE;
    }
    if (in == &formatted && out->u.t.p == spelling) {
        out->u.t.p = cf_arena_dup(ar, spelling, out->u.t.n);
        if (out->u.t.p == NULL) {
            cf_error_set(err, CF_E_MEMORY, item->key, rd->name,
                         "no room to encode '%s'", item->key);
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* One attempt: the file read, the items applied, the document written if
   the file still holds what was read. 1 written, -1 the file changed, 0
   refused with `err` set. */
/* What the configuration was read with, so that a document it took is one
   the write reads too. */
static void overrides_policy(cf_keyspace* ks, const cf_keyspace* from) {
    cfi_ks_limits(ks, from->key_limit, from->text_limit);
    ks->document_depth       = from->document_depth;
    ks->document_write_depth = from->document_write_depth;
    ks->document_budget      = from->document_budget;
    ks->numbers              = from->numbers;
}

/* The output must satisfy the actual reader, not just the input value
   checks: a typed value may become text on the wire, with a different
   size, or the encoder may choose a form the reader refuses. */
static cf_bool overrides_readback(const cf_source* rd, const cf_codec* codec,
                                  const char* path, const cf_keyspace* written,
                                  const char* bytes, size_t n, cf_error* err) {
    cf_arena*    ar     = cf_ks_arena(written);
    cf_keyspace* reread = (cf_keyspace*)cf_arena_calloc(ar, sizeof *reread);
    cf_blob      blob;
    source_in    in;

    if (reread == NULL || !cf_ks_init(reread, ar, 1)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, path,
                            "no room to check the written document");
    }
    overrides_policy(reread, written);
    cf_blob_mem(&blob, bytes, n, path);
    in = source_whole(&blob, CF_TRUE);
    return source_read_with(rd, reread, codec, &in, path, NULL, err);
}

/* One item of a batch, to find what was last said of each key. */
typedef struct overrides_edit {
    const cf_write_item* item;
    size_t               at;
} overrides_edit;

/* By key, and by place in the batch within one key. */
static int overrides_edit_order(const void* a, const void* b) {
    const overrides_edit* x = (const overrides_edit*)a;
    const overrides_edit* y = (const overrides_edit*)b;
    int                   c = strcmp(x->item->key, y->item->key);

    if (c != 0) {
        return c;
    }
    return (x->at < y->at) ? -1 : ((x->at > y->at) ? 1 : 0);
}

static int overrides_key_order(const void* a, const void* b) {
    return strcmp(*(const char* const*)a, *(const char* const*)b);
}

/* The keys a batch leaves deleted - those whose last item is a DELETE, so
   that a later SET cancels every earlier one - into `drop`, in strcmp
   order, their number into *ndrop. CF_FALSE when `ar` has no room. */
static cf_bool overrides_dropped(cf_arena* ar, const cf_write_item* items, size_t count,
                                 const char** drop, size_t* ndrop) {
    overrides_edit* edits;
    size_t          i;

    *ndrop = 0;
    for (i = 0; i < count && items[i].op != CF_WRITE_DELETE; ++i) {
    }
    if (i == count) {
        return CF_TRUE;
    }
    edits = (overrides_edit*)cf_arena_alloc(ar, count * sizeof *edits);
    if (edits == NULL) {
        return CF_FALSE;
    }
    for (i = 0; i < count; ++i) {
        edits[i].item = &items[i];
        edits[i].at   = i;
    }
    qsort(edits, count, sizeof *edits, overrides_edit_order);
    for (i = 0; i < count; ++i) {
        const cf_write_item* item = edits[i].item;

        if (item->op == CF_WRITE_DELETE &&
            (i + 1u == count || strcmp(item->key, edits[i + 1u].item->key) != 0)) {
            drop[(*ndrop)++] = item->key;
        }
    }
    return CF_TRUE;
}

/* A rewrite keeps only the selected candidate. If only the file supplied
   a repeated key, collapsing it can discard a value picked by fallback.
   Explicit edits to that key, including deletion, may collapse the chain. */
static cf_bool overrides_keep_candidates(const cf_keyspace* ks, const char* const* drop,
                                         size_t ndrop, const char* path,
                                         cf_error* err) {
    size_t i;

    for (i = 0; i < ks->count; ++i) {
        const cf_entry* e = cf_ks_at(ks, i);

        if (e->selected == NULL || e->selected->origin == 0 ||
            e->selected->next == NULL) {
            continue;
        }
        if (bsearch((const void*)&e->key, (const void*)drop, ndrop, sizeof *drop,
                    overrides_key_order) == NULL) {
            return cf_error_set(err, CF_E_CAPABILITY, e->key, path,
                                "'%s': cannot write back untouched repeated key '%s'",
                                path, e->key);
        }
    }
    return CF_TRUE;
}

/* Whether what is written holds a sensitive key: then a file that was not there
   is its owner's alone, as a store is. */
static cf_bool overrides_secret(const cf_defset* ds, const cf_keyspace* ks) {
    size_t i;

    for (i = 0; i < ks->count; ++i) {
        if (cfi_entry_secret(ds, cf_ks_at(ks, i))) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* An element that a batch deletes behind the new length of its list goes for good:
   what is left is a whole array, and not one with a part cut out of it. So does a
   member of an element, which leaves the element where it is. */
static void overrides_shorten(cf_keyspace* ks, const cf_defset* ds,
                              const cf_write_item* item, const char* const* drop,
                              size_t ndrop) {
    const size_t root = (item->value.type == CF_TYPE_INT)
                            ? cfi_defset_length(ds, item->key, strlen(item->key))
                            : 0u;
    size_t       i;

    if (root == 0u) {
        return;
    }
    for (i = 0; i < ndrop; ++i) {
        const char* at = drop[i];
        cf_entry*   e;
        cf_u64      index = 0u;
        size_t      n     = 0u;

        if (strncmp(at, item->key, root + 1u) != 0) {
            continue;
        }
        if (item->value.u.i < 0 || !cf_is_digit((unsigned char)at[root + 1u])) {
            continue;
        }
        /* An index past 64 bits is past the length. */
        if (cf_text_to_u64(&at[root + 1u], strlen(&at[root + 1u]), &index, &n) &&
            index < (cf_u64)item->value.u.i && at[root + 1u + n] != '.') {
            continue;
        }
        e = cf_ks_at_mut(ks, cf_ks_lower_bound(ks, at, strlen(at)));
        if (e != NULL && strcmp(e->key, at) == 0) {
            e->selected = NULL;
        }
    }
}

/* A null that the document has where the key's table or list is to be gives way to it.
 */
static void overrides_unnull(cf_keyspace* ks, const char* key) {
    size_t i;

    for (i = 0; key[i] != '\0'; ++i) {
        cf_entry* e;

        if (key[i] != '.') {
            continue;
        }
        e = cf_ks_at_mut(ks, cf_ks_lower_bound(ks, key, i));
        if ((e != NULL) && (e->keylen == i) && (memcmp(e->key, key, i) == 0) &&
            (e->selected != NULL) && (e->selected->origin != 0u) &&
            (e->selected->value.type == CF_TYPE_NULL)) {
            e->selected = NULL;
        }
    }
}

static int overrides_once(const cf_source* rd, const cf_codec* codec, const char* path,
                          const cf_keyspace* policy, const cf_write_item* items,
                          size_t count, void (*between)(void* user), void* user,
                          cf_error* err) {
    const cf_allocator* alloc = cf_default_allocator();
    cf_arena*           ar    = cf_arena_new(alloc, 0);
    cf_keyspace*        ks;
    const char**        drop;
    size_t              ndrop = 0;
    size_t              i;
    cf_blob             blob = {NULL, 0, NULL};
    source_in           in   = source_whole(&blob, CF_TRUE);
    cf_stamp            st;
    const void*         expect   = NULL;
    size_t              expect_n = 0;
    int                 r        = 0;

    ks   = (ar != NULL) ? (cf_keyspace*)cf_arena_calloc(ar, sizeof *ks) : NULL;
    drop = (ar != NULL) ? (const char**)cf_arena_calloc(ar, (count + 1u) * sizeof *drop)
                        : NULL;
    if (ks == NULL || drop == NULL || !cf_ks_init(ks, ar, count + 1u) ||
        !overrides_dropped(ar, items, count, drop, &ndrop)) {
        cf_arena_free(ar);
        cf_error_set(err, CF_E_MEMORY, NULL, rd->name, "no room to write '%s'", path);
        return 0;
    }
    if (policy != NULL) {
        overrides_policy(ks, policy);
    }
    /* The file as it is now; a missing one is an empty document. One the
       reader refuses is never replaced: the library cannot tell what in it
       a person meant to keep. */
    if (cf_platform_stamp(path, &st)) {
        /* In this private key space 1 means the document, 0 a write item. */
        ks->loading = 1;
        if (!cf_blob_file(&blob, ar, path, err) || !overrides_utf8(codec, &blob, err) ||
            !source_read_with(rd, ks, codec, &in, path, NULL, err)) {
            cf_arena_free(ar);
            if (err != NULL && err->code == CF_OK) {
                cf_error_set(err, CF_E_SOURCE, NULL, rd->name, "cannot read '%s'",
                             path);
            }
            return 0;
        }
        ks->loading = 0;
        expect      = blob.p;
        expect_n    = blob.n;
    }
    for (i = 0; i < count; ++i) {
        cf_value v;

        if (items[i].op == CF_WRITE_DELETE) {
            continue;
        }
        /* Added after what the file holds, at its rank: the later wins. */
        if (!overrides_value(rd, codec, ar, &items[i], &v, err)) {
            cf_arena_free(ar);
            return 0;
        }
        /* Match the reader's budget, including the reference escapes
           that become part of the stored text. */
        if (!cfi_key_valid_n(items[i].key, strlen(items[i].key),
                             cfi_ks_key_limit(ks)) ||
            (v.type == CF_TYPE_TEXT && ks->text_limit != 0 &&
             v.u.t.n > ks->text_limit)) {
            cf_arena_free(ar);
            cf_error_set(err, CF_E_VALIDATE, items[i].key, rd->name,
                         "a key or value is longer than the sizing cap");
            return 0;
        }
        /* The length of a list makes it an array, in a format that has them. */
        if (!(((codec->caps & CF_CODEC_ARRAYS) != 0u && v.type == CF_TYPE_INT &&
               ((items[i].op == CFI_WRITE_LENGTH) ||
                (cfi_defset_length((const cf_defset*)rd->ref, items[i].key,
                                   strlen(items[i].key)) != 0u)))
                  ? cfi_ks_add_array_count(ks, items[i].key, strlen(items[i].key),
                                           rd->rank, &v)
                  : cf_ks_add(ks, items[i].key, strlen(items[i].key), rd->rank, &v,
                              rd->name))) {
            cf_arena_free(ar);
            cf_error_set(err, CF_E_MEMORY, items[i].key, rd->name,
                         "no room to write '%s'", path);
            return 0;
        }
    }
    if (!cf_ks_resolve(ks)) {
        cf_arena_free(ar);
        cf_error_set(err, CF_E_MEMORY, NULL, rd->name, "no room to write '%s'", path);
        return 0;
    }
    for (i = 0; i < count; ++i) {
        if (items[i].op != CF_WRITE_DELETE) {
            overrides_unnull(ks, items[i].key);
            overrides_shorten(ks, (const cf_defset*)rd->ref, &items[i], drop, ndrop);
        }
    }
    if (!overrides_keep_candidates(ks, drop, ndrop, path, err)) {
        cf_arena_free(ar);
        return 0;
    }
    /* A zero-length document is valid (for example, empty INI). Check
       the encoder's status even when the caller does not want diagnostics. */
    {
        cf_error* emit_err = err;
        size_t    n;

        if (emit_err == NULL) {
            emit_err = (cf_error*)cf_arena_calloc(ar, sizeof *emit_err);
            if (emit_err == NULL) {
                cf_arena_free(ar);
                return 0;
            }
            emit_err->size = sizeof *emit_err;
        }
        cf_error_clear(emit_err);
        n = cfi_emit_keyspace(ks, codec, drop, ndrop, NULL, 0, emit_err);
        if (emit_err->code == CF_OK) {
            char* buf = n != (size_t)-1 ? (char*)cf_arena_alloc(ar, n + 1u) : NULL;

            if (buf == NULL) {
                cf_error_set(emit_err, CF_E_MEMORY, NULL, rd->name,
                             "no room to write '%s'", path);
            } else if (cfi_emit_keyspace(ks, codec, drop, ndrop, buf, n + 1u,
                                         emit_err) == n &&
                       emit_err->code == CF_OK &&
                       overrides_readback(rd, codec, path, ks, buf, n, emit_err)) {
                r = cf_platform_write_file_if_hook(
                    path, buf, n, expect, expect_n, NULL,
                    (expect == NULL) ? overrides_secret(rd->ref, ks) : CF_FALSE,
                    between, user, err);
            }
        }
        if (err == NULL) {
            cf_error_clear(emit_err);
        }
    }
    cf_arena_free(ar);
    return r;
}

/* The whole write, applied again while another writer changes the file
   between the read and the replace (D-186): a change then wins key by key,
   not file by file. The lock, where the program chose one, is held from the
   first read to the last replace (D-188). */
static cf_bool overrides_apply(const cf_source* s, const cf_keyspace* policy,
                               const cf_write_item* items, size_t count,
                               void (*between)(void* user), void* user, cf_error* err) {
    const char*          path = cf_source_path(s);
    const cf_codec*      codec;
    const cfi_write_how* how = cfi_file_write_how(s);
    const cf_locker*     lock;
    cf_lock              held = {-1, NULL};
    cf_source            rd;
    unsigned             left;
    int                  r = -1;

    if (path == NULL || how == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, s->name,
                            "'%s' has no file to write", s->name);
    }
    codec = overrides_codec(s, path);
    if (codec == NULL || (codec->caps & CF_CODEC_WRITE) == 0 ||
        codec->encoder == NULL || (codec->caps & CF_CODEC_SCHEMA) != 0) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, s->name,
                            "'%s' cannot be an overrides file", path);
    }
    /* Read as the source reads, its definitions deciding lists for a format
       without types; a stand-in's `ref` is its path, not definitions. */
    rd = *s;
    if (!cfi_source_overrides_format(s, NULL)) {
        rd.ref = ((const cfi_overrides_ghost*)s->ext)->defs;
    }
    lock = how->lock;
    if (lock != NULL && !lock->take(lock, &held, path, how->wait_ms, err)) {
        return CF_FALSE;
    }
    for (left = (how->attempts == 0u) ? 3u : how->attempts; r < 0 && left > 0u;
         --left) {
        r = overrides_once(&rd, codec, path, policy, items, count, between, user, err);
    }
    if (lock != NULL) {
        lock->give(lock, &held);
    }
    if (r < 0) {
        return cf_error_set(err, CF_E_BUSY, NULL, s->name,
                            "'%s' changed while it was written; try again", path);
    }
    return (r == 1) ? CF_TRUE : CF_FALSE;
}

/* `meta` is not kept: a file has no place for who, when and why, and a
   store does (D-42). */
static cf_bool overrides_write(const cf_source* s, const cf_write_item* items,
                               size_t count, const char* meta, cf_error* err) {
    (void)meta;
    return overrides_apply(s, NULL, items, count, NULL, NULL, err);
}

cf_bool cfi_overrides_write(const cf_source* s, const cf_keyspace* policy,
                            const cf_write_item* items, size_t count, const char* meta,
                            void (*between)(void* user), void* user, cf_error* err) {
    (void)meta;
    if (s == NULL || s->vt == NULL || s->vt->write != overrides_write ||
        (items == NULL && count > 0)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "not an overrides file, or nothing to write");
    }
    return overrides_apply(s, policy, items, count, between, user, err);
}

cf_bool cfi_source_is_overrides_write(const cf_source* s) {
    return (s != NULL && s->vt != NULL && s->vt->write == overrides_write) ? CF_TRUE
                                                                           : CF_FALSE;
}

#else /* !CF_WITH_WRITEBACK */

cf_bool cfi_overrides_write(const cf_source* s, const cf_keyspace* policy,
                            const cf_write_item* items, size_t count, const char* meta,
                            void (*between)(void* user), void* user, cf_error* err) {
    (void)s;
    (void)policy;
    (void)items;
    (void)count;
    (void)meta;
    (void)sizeof between;
    (void)user;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
#if CF_WITH_EMIT
                        "an overrides file needs CF_WITH_WRITEBACK");
#else
                        "an overrides file needs CF_WITH_EMIT");
#endif
}

cf_bool cfi_source_is_overrides_write(const cf_source* s) {
    (void)s;
    return CF_FALSE;
}

#endif /* CF_WITH_WRITEBACK */

cfi_write_how* cfi_file_write_how(const cf_source* s) {
    file_state* st = file_state_of(s);

    if (!cfi_source_is_overrides_write(s)) {
        return NULL;
    }
    return (st != NULL) ? &st->writes : &((cfi_overrides_ghost*)s->ext)->how;
}

cf_bool cf_source_file(cf_source* s, const char* name, int rank, const char* path,
                       const char* format, unsigned flags, void* state,
                       size_t state_size) {
    file_state* st = (file_state*)state;

    if ((s == NULL) || (path == NULL) || (st == NULL) ||
        (state_size < sizeof(file_state)) ||
        ((flags & CF_ENCODING_MASK) > (unsigned)CF_ENCODING_LAST)) {
        return CF_FALSE;
    }
    (void)memset(st, 0, sizeof *st);
    st->read_attempts = 3;
    st->path          = path;
    st->format        = format;
    st->flags         = flags;
    st->err.size      = sizeof(cf_error);

    s->vt   = &cf_file_vt;
    s->name = (name != NULL) ? name : path;
    s->rank = rank;
    s->ext  = st;
    s->ref  = NULL;
    return CF_TRUE;
}

cf_bool cf_source_file_codec(cf_source* s, const char* name, int rank, const char* path,
                             const cf_codec* codec, unsigned flags, void* state,
                             size_t state_size) {
    if (!cf_codec_can_read(codec)) {
        return CF_FALSE;
    }
    if (!cf_source_file(s, name, rank, path, NULL, flags, state, state_size)) {
        return CF_FALSE;
    }
    ((file_state*)state)->codec = codec;
    return CF_TRUE;
}

cf_bool cf_source_document(cf_source* s, const char* name, int rank, const char* bytes,
                           size_t n, const char* format, unsigned flags, void* state,
                           size_t state_size) {
    file_state* st = (file_state*)state;

    if ((name == NULL) || ((bytes == NULL) && (n > 0u)) ||
        !cf_source_file(s, name, rank, name, format, flags, state, state_size)) {
        return CF_FALSE;
    }
    st->bytes    = bytes;
    st->nbytes   = n;
    st->document = CF_TRUE;
    s->vt        = &cf_document_vt;
    return CF_TRUE;
}

cf_bool cf_source_env_document(cf_source* s, const char* name, int rank,
                               const char* variable, const char* format, unsigned flags,
                               void* state, size_t state_size) {
    if ((variable == NULL) || (variable[0] == '\0') ||
        (strchr(variable, '=') != NULL) ||
        !cf_source_document(s, (name != NULL) ? name : variable, rank, "", 0, format,
                            flags, state, state_size)) {
        return CF_FALSE;
    }
    /* What explain() shows for the document is the variable: what a
       reader would have to change. */
    ((file_state*)state)->path   = variable;
    ((file_state*)state)->envvar = variable;
    return CF_TRUE;
}

/* public signature */
/* cppcheck-suppress constParameterPointer */
void cf_source_file_codecs(cf_source* s, const struct cf_codec* const* codecs,
                           size_t n) {
    file_state* st = file_state_of(s);

    if (st != NULL) {
        st->codecs  = codecs;
        st->ncodecs = (codecs != NULL) ? n : 0;
    }
}

const char* cf_source_file_format(const cf_source* s, cf_detect_how* how) {
    const file_state* st = file_state_of(s);

    if (how != NULL) {
        *how = (st != NULL) ? st->how : CF_DETECT_NONE;
    }
    return ((st != NULL) && (st->used != NULL)) ? st->used->name : NULL;
}

/* Borrowed, as cf_source_env_defs's is: the definitions outlive the
   source, both being the configuration's. A directory source keeps
   them in the same place, so one setter serves both. */
void cf_source_file_defs(cf_source* s, const cf_defset* ds) {
    if (s != NULL) {
        s->ref = ds;
    }
}

void cfi_source_file_include(const cf_source* s, unsigned extensions, size_t max_depth,
                             const char* root, const struct cf_include_loader* loader,
                             size_t expr_max_ops) {
    file_state* st = file_state_of(s);

    if (st != NULL) {
        st->inc.extensions   = extensions;
        st->inc.max_depth    = max_depth;
        st->inc.expr_max_ops = expr_max_ops;
        st->inc.root         = root;
        st->inc.loader       = loader;
    }
}

void cfi_source_file_part(const cf_source* s, const char* part, const char* under) {
    file_state* st = file_state_of(s);

    if (st != NULL) {
        st->inc.part  = part;
        st->inc.under = under;
    }
}

void cfi_source_file_path(const cf_source* s, const char* path) {
    file_state* st = file_state_of(s);

    if (st != NULL) {
        st->path = path;
    }
}

void cfi_source_file_trusted(const cf_source* s, const char* above) {
    file_state* st = file_state_of(s);

    if (st != NULL) {
        st->above = above;
    }
}

void cfi_source_file_profiles(const cf_source* s, const char* profiles,
                              const char* active) {
    file_state* st = file_state_of(s);

    if (st != NULL) {
        st->inc.profiles = profiles;
        st->inc.active   = active;
    } else {
        cfi_source_dir_profiles(s, profiles, active);
    }
}

const char* cf_source_file_compression(const cf_source* s) {
    const file_state* st = file_state_of(s);

    return (st != NULL) ? st->unpacked : NULL;
}

/* public signature */
/* cppcheck-suppress constParameterPointer */
void cf_source_file_unpackers(cf_source* s, const struct cf_unpacker* const* list,
                              size_t n) {
    file_state* st = file_state_of(s);

    if (st != NULL) {
        st->unpackers.list = list;
        st->unpackers.n    = (list != NULL) ? n : 0;
    }
}

size_t cf_source_file_state_size(void) {
    return sizeof(file_state);
}

const cf_error* cf_source_file_error(const cf_source* s) {
    const file_state* st = file_state_of(s);

    return ((st != NULL) && st->failed) ? &st->err : NULL;
}

const char* cf_source_file_encoding(const cf_source* s) {
    const file_state* st = file_state_of(s);

    return (st != NULL) ? st->encoding : NULL;
}
