/*
 * cf_serialize.h - the serialization layer.
 *
 * Reading a configuration file and writing a provenance report are the
 * same problem seen from two sides: bytes to a key space, and a key
 * space to bytes. They are solved once, here, in a layer that knows
 * nothing about configuration semantics.
 *
 *     bytes  <->  blob / sink          byte source and sink
 *                 codec                format grammar, both directions
 *                 document events      begin_table, begin_array, scalar
 *                 flattener            events <-> flat key space
 *
 * The flattener is deliberately not in this file. This layer may use
 * the leaf types - values, errors, arenas - and may not touch the key
 * space, the definitions or the sources. That boundary is checked in
 * CI so that extracting this layer later stays a directory move.
 */

#ifndef CONFIGFORGE_CF_SERIALIZE_H
#define CONFIGFORGE_CF_SERIALIZE_H

#include "configforge/cf_value.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"
#include "configforge/cf_serialize_version.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ *
 * Bytes in
 *
 * A whole document in memory, the blob, is how every reader reads, and
 * the one way most callers need: configuration files are kilobytes, and
 * a whole input gives zero-copy string slices and exact locations.
 *
 * A feed is the other way (2.4, D-173): the library pulls the bytes in
 * pieces, for a device without room for the whole file at once, where
 * the peak and not the steady footprint is what counts (D-61). A codec
 * with a reader of its own for a feed reads through a window of
 * CF_STREAM_WINDOW bytes; one without is given the whole input, gathered
 * first, so cf_codec_decode_stream works with every codec.
 * ------------------------------------------------------------------ */

typedef struct cf_blob {
    const char* p;
    size_t      n;
    const char* name; /* shown in locations: "app.toml" */
} cf_blob;

/* Guarantee: nothrow. */
CF_API void cf_blob_mem(cf_blob* b, const char* p, size_t n, const char* name);

/* Bytes in pieces, pulled by the library (2.4, D-173). `size` is
   sizeof(cf_feed) where the feed was filled (D-51). `read` puts up to
   `cap` bytes in `buf` and returns how many: 0 at the end of the input,
   (size_t)-1 with `err` set when it fails, never more than `cap`. `name`
   is shown in locations, as a blob's is. */
typedef struct cf_feed {
    size_t size;
    size_t (*read)(void* ctx, char* buf, size_t cap, cf_error* err);
    void*       ctx;
    const char* name;
} cf_feed;

/* A feed over memory, with where it has got to: the caller's, so a feed
   needs no allocation. */
typedef struct cf_feed_memory {
    cf_feed     feed;
    const char* p; /* the bytes not yet read */
    size_t      n;
} cf_feed_memory;

/* A feed over `n` bytes in memory, which must outlive it, for tests and
   for input already in memory that a streaming reader is to read as it
   would a file. It reads its bytes once. Returns &m->feed, or NULL for a
   NULL `m`.
   Guarantee: nothrow. */
CF_API cf_feed* cf_feed_mem(cf_feed_memory* m, const char* p, size_t n,
                            const char* name);

/* A feed over an open file: `file` is a FILE* opened for reading, passed
   as void* so that this header needs no <stdio.h> (as cf_platform_fopen
   returns one). The caller opens and closes it; the feed reads it from
   where it stands. In a build with no stdio the first read fails with
   CF_E_CAPABILITY.
   Guarantee: nothrow. */
CF_API void cf_feed_file(cf_feed* f, void* file, const char* name);

/* How many bytes a reader skips at the start of a document: 3 when it
   begins with a UTF-8 byte order mark (EF BB BF), else 0. A mark is not
   part of the text, and only the first bytes are one.
   Guarantee: nothrow. */
CF_API size_t cf_blob_skip_bom(const cf_blob* b);

/* Whether n bytes are UTF-8 as RFC 3629 has it: no overlong form, no
   surrogate (U+D800 to U+DFFF), nothing past U+10FFFF, no sequence cut
   short. A NUL is a character like any other. (1.5)
   Guarantee: strong. A pure check; it changes nothing. */
CF_NODISCARD CF_API cf_bool cf_text_is_utf8(const char* p, size_t n);

/* Reads a whole file into the arena. CF_E_SOURCE when it cannot be
   opened or read; the caller decides whether that is fatal.
   Guarantee: basic. `b` is untouched; the arena keeps the bytes it took and stays
   valid; nothing leaks. */
CF_NODISCARD CF_API cf_bool cf_blob_file(cf_blob* b, cf_arena* ar, const char* path,
                                         cf_error* err);

/* Where a file's bytes go for one reading (D-61): an arena of their own,
   from `ar`'s allocator, so that they are gone once the reader is done -
   the key space keeps copies of the values - or `ar` itself when it is
   fixed and has none to lend. NULL when there is no room for one.
   cf_blob_arena_done frees it, zeroed, when it was its own.
   Guarantee: strong. NULL when there is no room; `ar` is as it was. */
CF_API cf_arena* cf_blob_arena(cf_arena* ar);
/* Guarantee: nothrow. */
CF_API void cf_blob_arena_done(cf_arena* bytes, cf_arena* ar);

/* ------------------------------------------------------------------ *
 * Bytes out
 *
 * Measure-or-write, exactly like cf_fmt: with a NULL buffer nothing is
 * stored and the length still accumulates, so a caller sizes a buffer
 * by rendering once into nothing.
 * ------------------------------------------------------------------ */

typedef struct cf_sink {
    char*  buf;
    size_t cap;
    size_t len; /* what would have been written */
} cf_sink;

/* Guarantee: nothrow. */
CF_API void cf_sink_init(cf_sink* s, char* buf, size_t cap);
/* Guarantee: basic. The sink stays valid; past its room the text is cut and the length
 * still counts. `p` may lie in the sink's own buffer: it is read before it is written.
 */
CF_API void cf_sink_write(cf_sink* s, const char* p, size_t n);
/* Guarantee: basic. As cf_sink_write. */
CF_API void cf_sink_putc(cf_sink* s, char c);
/* Guarantee: basic. As cf_sink_write; a NULL `z` writes nothing. */
CF_API void cf_sink_puts(cf_sink* s, const char* z);
/* Guarantee: basic. As cf_sink_write. */
CF_API void cf_sink_fmt(cf_sink* s, const char* fmt, ...);
/* Guarantee: basic. As cf_sink_write; the text is cut at the room and ends with a NUL.
 */
CF_API void cf_sink_terminate(cf_sink* s);
/* Guarantee: strong. A query; it changes nothing. */
CF_NODISCARD CF_API cf_bool cf_sink_overflowed(const cf_sink* s);

/* JSON, written by hand where a document is not the key space's (a
   report, a diff): text as a JSON string, escaped; a value as JSON.
   Guarantee: basic. As cf_sink_write. */
CF_API void cf_sink_json_string(cf_sink* out, const char* p, size_t n);
/* Guarantee: basic. As cf_sink_write. */
CF_API void cf_sink_json_value(cf_sink* out, const cf_value* v);

/* ------------------------------------------------------------------ *
 * Locations
 * ------------------------------------------------------------------ */

/* "app.toml:14:3"; "app.toml:14" when the column is 0, not counted, and
   just the file when there is no position.
   Guarantee: nothrow. Cut to `cap`; the return is the full length. */
CF_API size_t cf_loc_text(const cf_loc* at, char* buf, size_t cap);

/* ------------------------------------------------------------------ *
 * Document events
 *
 * A parser is an event producer, never a source. It emits these and
 * knows nothing about keys; one shared flattener owns key
 * construction, array counting and location formatting.
 *
 * Without that split the key rules would live in every parser and
 * would drift apart, which is the repetition this project exists to
 * remove - applied to its own internals.
 *
 * `name` is the member name inside a table and NULL inside an array,
 * where position is the name.
 * ------------------------------------------------------------------ */

/* A bit of cf_doc_sink.numbers: the sink goes by the length of a text and
   of a name and needs no NUL after either, so that a reader may hand it
   the document's own bytes of a string that holds no escape. Without it
   the JSON, JSON5 and TOML readers copy each string and end it with a
   NUL; the other readers never promised one. cf_compose takes the bit away
   above a filter, whose callbacks may not know it. (2.5, D-149) */
#define CF_SINK_TEXT_LENT 0x100u
/* A bit of cf_doc_sink.numbers: the sink reads no place. The reader may then leave
   out where a value is, and `at` has the document's name and no line. An error has
   its place all the same. A binary reader, whose place is a text, is then faster by a
   tenth on records and up to twice on numbers. (2.16, D-338) */
#define CF_SINK_NO_PLACES 0x200u

/* The most levels of tables and arrays a program can ask for while it runs
   (cf_doc_sink.max_depth and what passes a number to it): the largest a build
   may have. A build with CF_FIXED_LIMITS does not raise its depth. (2.15) */
#if CF_FIXED_LIMITS
#define CF_DEPTH_CEILING CF_MAX_DEPTH
#else
#define CF_DEPTH_CEILING 1024
#endif

/* Zero-initialize a reader's sink before filling its callbacks and
   `size`. A later member is called only when `size` reaches past it.
   Encoders fill only the 1.0 prefix: an older caller may have supplied
   that smaller object as their output. */
typedef struct cf_doc_sink {
    size_t size;
    cf_bool (*begin_table)(void* ctx, const char* name, size_t n);
    cf_bool (*begin_array)(void* ctx, const char* name, size_t n);
    cf_bool (*scalar)(void* ctx, const char* name, size_t n, const cf_value* v,
                      cf_bool textual, const cf_loc* at);
    cf_bool (*end)(void* ctx);
    void* ctx;

    /* Optional reader workspace, including room for a trailing NUL.
       The buffer must survive until scalar returns; the next call may
       reuse it. NULL reports exhaustion. Without this callback, the
       built-in JSON/TOML readers refuse strings over 255 bytes, except
       those a sink with CF_SINK_TEXT_LENT takes where they lie. The
       configuration loader supplies it from the caller's arena. */
    char* (*reserve_text)(void* ctx, size_t n);

    /* Optional reader bookkeeping: n bytes, aligned for any scalar, that
       stay valid until decode returns. Each call is new memory; a reader
       that outgrows a block asks for a larger one and copies. NULL
       reports exhaustion. The TOML reader keeps what the document has
       defined in it, to refuse what TOML forbids defining twice; without
       this callback it does not check, and a later key wins as in 1.1.
       The XML reader keeps the names of the open elements in it, and refuses
       a document with more than 32 of them, or in an encoding other than
       UTF-8, when there is none.
       The configuration loader supplies it from the caller's arena. (1.2) */
    void* (*reserve_work)(void* ctx, size_t n);

    /* The longest key, in bytes, a reader may build in workspace from
       reserve_work: the sink's, set by the configuration loader from the
       sizing mode (cf_builder_sizing). 0, the zeroed default, is the
       build's own limit (CF_KEY_MAX - 1) and the readers' fixed buffers,
       as before; a reader that finds more than that, and a sink that lends
       workspace, grows its key buffer, each growth one reserve_work call,
       and refuses a key past this with CF_REASON_BUDGET. (2.0) */
    size_t key_limit;

    /* Optional: a number with its literal, the `len` bytes the document
       spelt it with (sign, digits, point, exponent, underscores; no NUL,
       valid until the call returns). A reader that holds the literal of
       an int or a real calls this in place of scalar when the sink sets
       it; a sink without it gets scalar, as before. (2.1, D-241) */
    cf_bool (*number)(void* ctx, const char* name, size_t n, const cf_value* v,
                      const char* text, size_t len, const cf_loc* at);

    /* What the program asked of the numbers, CF_NUMBERS_* bits: 0, the
       zeroed default, is a real too small for a double read as zero, and
       TOML's and YAML's infinities and NaN and a number past the range
       not taken as numbers. With CF_NUMBERS_TEXT a reader hands such a
       number to `number` as a text value, its literal. (2.2, D-241)
       CF_SINK_TEXT_LENT is a bit of this word too, (2.5) and so is
       CF_SINK_NO_PLACES. (2.16) */
    unsigned numbers;

    /* The most levels of tables and arrays the document may have, itself the
       first, as cf_builder_document_limits counts them. 0, the zeroed default,
       is the build's CF_MAX_DEPTH. Fewer are held whatever the format. More,
       up to CF_DEPTH_CEILING, raises the depth for the readers that
       docs/Limits.md names; the sink then lends reserve_work, where a reader
       keeps what it keeps by level, and it takes stack as deep as the
       document goes. cf_codec_decode, _insitu and _stream refuse a deeper
       document with CF_REASON_DEPTH; the sink sees no event of the level that
       is too many. They refuse with the same reason, before reading, a number
       past CF_DEPTH_CEILING and one past CF_MAX_DEPTH from a sink with no
       reserve_work. (2.15, D-331) */
    size_t max_depth;
} cf_doc_sink;

#if CF_INTERNAL_API
/* Internal positions, valid only during the sink callback. If set, count
   points to a separate offset for the closing array's generated count.
   The completion call carries the success of the sink event and may
   refuse it if recording the event ran out of space. */
typedef struct cfi_toml_observer cfi_toml_observer;
typedef cf_bool (*cfi_toml_position_fn)(cfi_toml_observer* ctx, size_t offset,
                                        cf_bool located, const size_t* count,
                                        cf_bool ok);
#if CF_WITH_TOML
/* True when a line of the input begins with two opening brackets. */
cf_bool cfi_toml_has_tables(const char* p, size_t n);
cf_bool cfi_toml_decode_ordered(const cf_blob* in, const cf_doc_sink* out,
                                cf_error* err, cfi_toml_position_fn position,
                                cfi_toml_observer* position_ctx);
cf_bool cfi_toml_decode_include(const cf_blob* in, const cf_doc_sink* out,
                                cf_error* err, cfi_toml_position_fn position,
                                cfi_toml_observer* position_ctx, cf_arena* scratch);
#endif

#if CF_WITH_CBOR && CF_WITH_EMIT
/* Decode an existing override file, refusing tags its writer cannot retain. */
cf_bool cfi_cbor_decode_writeback(const cf_blob* in, const cf_doc_sink* out,
                                  cf_error* err);
#endif

#if CF_WITH_MSGPACK && CF_WITH_EMIT
/* Decode an existing override file, refusing a number that is not finite,
   which the reader gives as text and the writer would keep as text. */
cf_bool cfi_msgpack_decode_writeback(const cf_blob* in, const cf_doc_sink* out,
                                     cf_error* err);
#endif

#if CF_WITH_BSON && CF_WITH_EMIT
/* The same for BSON. */
cf_bool cfi_bson_decode_writeback(const cf_blob* in, const cf_doc_sink* out,
                                  cf_error* err);
#endif

#if CF_WITH_UBJSON && CF_WITH_EMIT
/* The same for UBJSON. */
cf_bool cfi_ubjson_decode_writeback(const cf_blob* in, const cf_doc_sink* out,
                                    cf_error* err);
#endif

#if CF_WITH_SMILE && CF_WITH_EMIT
/* The same for SMILE. */
cf_bool cfi_smile_decode_writeback(const cf_blob* in, const cf_doc_sink* out,
                                   cf_error* err);
#endif

/* What a reader may build a key of: the sink's key_limit when it reaches
   that member and lends workspace, otherwise CF_KEY_MAX - 1. */
CF_API size_t cf_sink_key_limit(const cf_doc_sink* out);

/* The sink's `numbers` when it reaches that member, otherwise 0. */
unsigned cfi_sink_numbers(const cf_doc_sink* out);

/* Room for `need` bytes in *buf, which holds `cap` and whose first `keep`
   bytes stay: when it is short, a block of twice the size (or `need`, if
   more) from reserve_work, the kept bytes copied. CF_FALSE, with *buf and
   *cap as they were, when the sink lends no workspace or is out of it. */
CF_NODISCARD CF_API cf_bool cf_sink_grow(const cf_doc_sink* out, char** buf,
                                         size_t* cap, size_t keep, size_t need);

/* A typed number to the sink, with its literal: the sink's number when it
   reaches that member and sets it, otherwise scalar (not textual). */
CF_NODISCARD CF_API cf_bool cf_sink_number(const cf_doc_sink* out, const char* name,
                                           size_t n, const cf_value* v,
                                           const char* text, size_t len,
                                           const cf_loc* at);
#endif /* CF_INTERNAL_API */

/* ------------------------------------------------------------------ *
 * Codecs
 * ------------------------------------------------------------------ */

enum {
    CF_CODEC_READ   = 1u << 0,
    CF_CODEC_WRITE  = 1u << 1,
    CF_CODEC_TYPED  = 1u << 2, /* carries types; otherwise all text  */
    CF_CODEC_ARRAYS = 1u << 3,
    /* Arrays of values only - not of tables, not of arrays, not empty:
       INI's name[] lines (D-60). Implied by CF_CODEC_ARRAYS. (1.2) */
    CF_CODEC_SCALAR_ARRAYS = 1u << 4,
    /* Writes bytes, each text with its length before it: cf_emit cannot
       double a ${ in what it has written, and asks the encoder to
       (cf_encoder_head). Also what a reader of such bytes says it is: the
       absence of this flag is "text". (1.5) */
    CF_CODEC_BINARY = 1u << 5,
    /* Chosen by its name or its extensions, never from content: a layout
       reads bytes no other format would refuse, so a guess at them would
       be taken (D-73, D-92). (1.5) */
    CF_CODEC_NAMED_ONLY = 1u << 6,
    /* Cannot be read without a schema or layout the program gives: the
       bytes do not say what they are (a TLV layout, D-93). A format that
       describes itself lacks it; one that is text lacks CF_CODEC_BINARY.
       (1.5) */
    CF_CODEC_SCHEMA = 1u << 7,
    /* Reads by an encoding the document itself declares, as XML does: a
       source recodes nothing for it and looks at no byte-order mark, and
       a program that names an encoding for it is refused. (1.8, D-108)
       Also a composed codec with a repair, which checks the repaired
       bytes itself (cf_codec_compose). */
    CF_CODEC_SELF_ENCODED = 0x0100u,
    /* Honours CF_ENCODE_COMPACT: the encoder's state begins with
       cf_encoder_head, and with the flag set it writes no newline and no
       indentation (D-242). (2.1) */
    CF_CODEC_COMPACT = 0x0200u
};

/* The ways a format's reader is used, the words `reads` of cf_format_reads
   is made of. A build may leave a way out by its option (CF_WITH_DOM,
   CF_WITH_STREAM, CF_WITH_LAZY, CF_WITH_INSITU): its call then says so. */
enum {
    CF_READS_EVENTS = 1u << 0, /* cf_codec_decode into a cf_doc_sink */
    /* cf_codec_decode_stream holds a window of the document and not all of
       it: a format without this bit is read whole by that call */
    CF_READS_STREAM  = 1u << 1,
    CF_READS_DOM     = 1u << 2, /* cf_dom_read */
    CF_READS_LAZY    = 1u << 3, /* cf_lazy_open */
    CF_READS_IN_SITU = 1u << 4  /* cf_codec_decode_insitu */
};

/* What a format's syntax can carry, the words `holds` of
   cf_format_holds is made of. A format that lacks a bit does not
   fail to write: a type it lacks is written as the value's text
   (the reader gives text back), and anything else it lacks is left
   out by the converter, which names it (D-109). */
enum {
    /* integers as integers */
    CF_HOLDS_INT  = 1u << 0,
    CF_HOLDS_REAL = 1u << 1,
    CF_HOLDS_BOOL = 1u << 2,
    CF_HOLDS_NULL = 1u << 3,
    /* arrays of values */
    CF_HOLDS_ARRAYS      = 1u << 4,
    CF_HOLDS_EMPTY_ARRAY = 1u << 5,
    /* a table inside an array */
    CF_HOLDS_TABLE_ARRAYS = 1u << 6,
    /* an array inside an array */
    CF_HOLDS_NESTED_ARRAYS = 1u << 7,
    /* a table with nothing in it, as a member of a table */
    CF_HOLDS_EMPTY_TABLE = 0x0100u,
    /* a name that is not only A-Z a-z 0-9 _ and - */
    CF_HOLDS_ANY_NAME   = 0x0200u,
    CF_HOLDS_EMPTY_NAME = 0x0400u,
    /* a line feed in a text */
    CF_HOLDS_LINE_BREAK = 0x0800u,
    /* a NUL byte in a text */
    CF_HOLDS_NUL = 0x1000u,
    CF_HOLDS_ALL = 0x1fffu,
    /* Set when a format that lacks CF_HOLDS_NULL refuses a null
       outright (TOML); without it a null is written as the text
       `null` (INI). */
    CF_REFUSES_NULL = 0x10000u
};

struct cf_dom; /* a document as a tree, cf_dom.h's */

/* `size` is sizeof(cf_codec) where the codec was compiled (D-51). */
typedef struct cf_codec {
    size_t      size;
    const char* name;
    const char* extensions; /* ".json;.jsn", lowercase, with dots */
    unsigned    caps;
    cf_bool (*decode)(const cf_blob* in, const cf_doc_sink* out, cf_error* err);

    /* Encoding is the same event interface in reverse: the caller
       walks a document and the codec receives the events as a sink.
       Both the state and the sink are supplied by the caller, so a
       codec holds no state of its own and two encodings can run at
       once. Returning a pointer to a static sink would have been
       shorter and would have been global mutable state.
       An encoder writes the names it is given and remembers none: each
       name comes once in its table, and for TOML and INI a table's
       values before its tables, and for XML "#text", then its "xmlns" and
       "xmlns:p", before the rest of its table. For CSV and TSV the list "rows"
       begins with a list of the columns' names, and each record then has every
       column in that order, null for a field of nothing. cf_dom_write sees to
       them. JSON Lines has the one list "rows" too, of tables. */
    cf_bool (*encoder)(cf_sink* out, void* state, cf_doc_sink* sink);
    size_t encoder_state_size;

    /* (1.5, D-92) Reading for a codec made at run time from a
       description - a TLV layout (cf_tlv_codec) - which reaches it
       through `self`: taken in place of `decode` when `size` reaches it
       and it is not NULL. `data` is the description; the library never
       reads it, frees it or copies it. */
    cf_bool (*decode_self)(const struct cf_codec* self, const cf_blob* in,
                           const cf_doc_sink* out, cf_error* err);
    const void* data;

    /* (2.4, D-173) Reading a feed in pieces, through a window of
       CF_STREAM_WINDOW bytes: taken by cf_codec_decode_stream when `size`
       reaches it and it is not NULL. A codec without it is given the
       whole input, gathered first. Every construction site sets it, NULL
       when the codec has none. */
    cf_bool (*decode_stream)(const struct cf_codec* self, cf_feed* in,
                             const cf_doc_sink* out, cf_error* err);

    /* (2.17, D-339) Writing a whole document, which a format needs that has a
       length before what it measures, or a name that a schema has to have: taken
       by cf_dom_write when `size` reaches it and it is not NULL. A codec with
       CF_CODEC_WRITE and no `encoder` has this, and cf_emit, which has the values
       one after another, does not write by it. `max_depth` is cf_dom_write_within's,
       which has held the tree to it. */
    cf_bool (*encode_tree)(const struct cf_codec* self, const struct cf_dom* tree,
                           size_t max_depth, cf_sink* out, cf_error* err);
} cf_codec;

#if CF_INTERNAL_API
/* Whether the codec has encode_tree: compiled with it, and set. */
CF_NODISCARD CF_API cf_bool cfi_codec_has_tree(const cf_codec* c);
#endif

/* The most encoder state cf_emit can hold, on its own frame. It follows
   the limits, as an encoder's state does - a key-sized path and a few
   bytes for each level of nesting - and every built-in encoder asserts
   at compile time that it fits, so the bound cannot drift from them. */
#define CF_ENCODER_STATE_MAX (CF_KEY_MAX + (CF_MAX_DEPTH + 2) * 8 + 64)

/* The first member of a binary encoder's state (CF_CODEC_BINARY), of HCL's,
   and of any encoder whose codec has CF_CODEC_COMPACT: the encoder function
   zeroes it, and the caller may then set CF_ENCODE_ESCAPE_REFS, which has
   every ${ in a text value written as $${, as cf_emit does for the text
   formats after writing (1.5, D-91), or CF_ENCODE_COMPACT, which asks a
   codec with CF_CODEC_COMPACT for text with no layout (2.1, D-242).
   CF_ENCODE_BARE_TEXT has the encoders of JSON5, TOML and YAML write a text given
   with `textual` set without quotes, as its document had it: a date of TOML's, an
   infinity. It may be set and cleared between two values, and the caller answers
   for the text, which no encoder reads again (2.18). */
typedef struct cf_encoder_head {
    unsigned flags;
} cf_encoder_head;
enum {
    CF_ENCODE_ESCAPE_REFS = 1u << 0,
    CF_ENCODE_COMPACT     = 1u << 1,
    CF_ENCODE_BARE_TEXT   = 1u << 2
};
/* What an encoder's scalar gets as `textual` for a text that is a number's
   literal, one past the range kept as text (D-241): written bare. Any other
   encoder sees text a textual source wrote. (2.18) */
#define CF_TEXTUAL_NUMBER ((cf_bool)2)

#if CF_INTERNAL_API
/* The configuration written was read with a raised key limit, so a TOML key
   longer than a default reader takes is written. */
#define CFI_ENCODE_LONG_KEYS (1u << 3)

/* The literal of a number, as a reader of any format took it, written as
   the one spelling JSON, TOML and YAML share: no sign '+', no underscore,
   no leading zero, a digit on each side of a point. A hexadecimal, octal or
   binary integer has none: CF_FALSE, and nothing is written, as for a text
   that is no number. */
cf_bool cfi_sink_literal(cf_sink* out, const char* p, size_t n);

/* A value that is no text, as cf_value_to_text writes it. */
void cfi_sink_value(cf_sink* out, const cf_value* v);

/* Two blanks for each level. */
void cfi_sink_indent(cf_sink* out, size_t levels);
/* The bytes of a text, each ${ in it as $${ when `extra` is not 0: cf_text_ref_count
   of them, which a format whose length comes first has counted already. */
void cfi_sink_text_refs(cf_sink* out, const char* p, size_t n, size_t extra);
#endif

/* An encoder that `c->encoder` made writes CF_MAX_DEPTH levels. For more, up to
   CF_DEPTH_CEILING (D-331), a program that calls it itself gives it room:
   cf_encoder_room says in *n how many bytes a document of `depth` levels needs,
   and cf_encoder_deepen gives them to the state the encoder has just made, before
   the first event. `room` is aligned for any object and lasts as long as the
   state. cf_dom_write_within does this for a tree. CF_FALSE for a codec of the
   program's own, and for a writer that keeps its own limits (INI, CSV). (2.18)
   Guarantee: strong. The state stays as it was on CF_FALSE. */
CF_NODISCARD CF_API cf_bool cf_encoder_room(const cf_codec* c, size_t depth, size_t* n);
CF_NODISCARD CF_API cf_bool cf_encoder_deepen(const cf_codec* c, void* state,
                                              void* room, size_t n, size_t depth);

/* Compiled-in codecs only. NULL when the format exists but this build
   left it out, which the caller must report rather than ignore: a
   configuration system whose purpose is explaining where values come
   from must not have a build option that makes a file invisible.
   Guarantee: nothrow. NULL for a name with no compiled-in codec. */
CF_API const cf_codec* cf_codec_by_name(const char* name);
/* Guarantee: nothrow. NULL for a path no compiled-in codec claims. */
CF_API const cf_codec* cf_codec_by_path(const char* path);

/* Among a caller's codecs (cf_builder_codec): the one called `name`
   when it is not NULL, else the one whose extensions match `path`;
   NULL for none. The built-in codecs are not looked at.
   Guarantee: nothrow. NULL for none. */
CF_API const cf_codec* cf_codec_among(const cf_codec* const* list, size_t n,
                                      const char* name, const char* path);

/* Reads `in` through `c`: its decode_self when its size reaches that
   member and it is set, else its decode. False with `err` set when it
   refuses the bytes, or has neither. A text codec that does not declare
   its own encoding (CF_CODEC_SELF_ENCODED) reads only bytes that are
   UTF-8: cf_encoding_check looks first, and refuses the rest with their
   place. (1.5; the check 1.8, D-108)
   Guarantee: basic. `in` is not changed; `out` may have been given the events before
   the refusal. */
CF_NODISCARD CF_API cf_bool cf_codec_decode(const cf_codec* c, const cf_blob* in,
                                            const cf_doc_sink* out, cf_error* err);

/* A JSON or CBOR document read in a buffer the caller gives up (M-16,
   D-181): no copy and no sink storage for its strings. JSON strings are
   unescaped over their own bytes (an escape only shrinks), each ended by a
   NUL written where its closing quote was, and the sink's scalar is handed
   a pointer into `buf`, valid while the caller keeps the buffer as it is;
   reserve_text is never called. CBOR's text strings are pointers into
   `buf` too, length-delimited and not ended by a NUL; a string of chunks
   (indefinite length) is gathered over its own bytes. A member name is
   read as cf_codec_decode reads it. Any other codec, JSON5 included, is
   refused with CF_E_CAPABILITY, "in-situ reading is for JSON and CBOR";
   so is every call in a build without CF_WITH_INSITU, naming the option.
   After the call, read or refused, the bytes of `buf` are no longer the
   document: copy it first to keep it.
   Guarantee: basic. `buf` is changed; `out` may have been given the
   events before the refusal. */
CF_NODISCARD CF_API cf_bool cf_codec_decode_insitu(const cf_codec* c, char* buf,
                                                   size_t n, const char* name,
                                                   const cf_doc_sink* out,
                                                   cf_error*          err);
/* Reads `in` through `c` in pieces (2.4, D-173): the codec's
   decode_stream when its size reaches that member and it is set; else
   the whole input is gathered in the sink's workspace (reserve_work) and
   read by cf_codec_decode, with its refusals and its check for UTF-8. A
   sink with no reserve_work is refused with CF_E_CAPABILITY, as is a feed
   without its size or its read. A failing read's `err` is returned as it
   set it.
   Guarantee: basic. `out` may have been given the events before the
   refusal; the feed has been read up to the failure. A feed is read once:
   a TOML array of tables reopened after another table, which a whole read
   takes, is refused. */
CF_NODISCARD CF_API cf_bool cf_codec_decode_stream(const cf_codec* c, cf_feed* in,
                                                   const cf_doc_sink* out,
                                                   cf_error*          err);

#if CF_INTERNAL_API
/* The file at `path` opened as a feed, and closed again (D-174). */
CF_NODISCARD CF_API cf_bool cfi_feed_open(cf_feed* f, const char* path, cf_error* err);
CF_API void                 cfi_feed_close(cf_feed* f);
/* What is left of an open FILE*, which it closes, as cf_blob_file reads `path`. */
CF_NODISCARD CF_API cf_bool cfi_blob_rest(cf_blob* b, cf_arena* ar, const char* path,
                                          void* stream, cf_error* err);

/* The read window (2.4, D-173): a streaming reader's bounded view of a
   feed, over a buffer of `cap` bytes the reader supplies (CF_STREAM_WINDOW
   is the size a reader asks for). peek fills it from the feed; take moves
   past bytes; a mark is a place to come back to while its bytes are still
   held, which they are while what was taken since and what was looked at
   ahead fit in the buffer together. Lines end at LF and columns count
   bytes, as cf_text_place has them, so a place is the one the same input
   read whole has. The members are the window's own. */
typedef struct cfi_window {
    cf_feed*  feed;
    cf_error* err;
    char*     buf;
    size_t    cap;
    size_t    pos;        /* the first byte not taken, in buf */
    size_t    end;        /* the bytes in buf */
    size_t    checked;    /* of those, the ones known to be UTF-8 */
    size_t    base;       /* the feed's offset of buf[0] */
    cf_u32    line;       /* the line of buf[pos] */
    size_t    line_start; /* the feed's offset where it starts */
    cf_u32    base_line;  /* the same two for buf[0] */
    size_t    base_line_start;
    cf_bool   utf8; /* checking every byte (cfi_window_utf8) */
    cf_bool   eof;
    cf_bool   failed;
} cfi_window;

CF_API void cfi_window_open(cfi_window* w, cf_feed* feed, char* buf, size_t cap,
                            cf_error* err);
/* From here on, a byte the feed gives that is not UTF-8 fails the window
   with cf_encoding_check's message and place; a sequence cut between two
   reads is held until the next completes it. Called before the first
   peek. */
CF_API void cfi_window_utf8(cfi_window* w);
/* At least `want` bytes at *p when the feed has them and the buffer holds
   them, else as many as it has: fewer means the end of the input, a
   failure (cfi_window_failed), or more than the window holds. */
CF_API size_t cfi_window_peek(cfi_window* w, const char** p, size_t want);
/* Past n bytes of the last peek's. */
CF_API void   cfi_window_take(cfi_window* w, size_t n);
CF_API size_t cfi_window_mark(const cfi_window* w);
/* Back to a mark; CF_FALSE, and nothing moved, when its bytes are gone. */
CF_NODISCARD CF_API cf_bool cfi_window_rewind(cfi_window* w, size_t mark);
/* Whether a read failed or a byte was refused; `err` says which. */
CF_NODISCARD CF_API cf_bool cfi_window_failed(const cfi_window* w);
/* The line and column, from 1, of the next byte. */
CF_API void cfi_window_place(const cfi_window* w, cf_u32* line, cf_u32* col);
/* The refusal of a value or a look-back longer than the window, at the
   next byte (its first), with CF_REASON_BUDGET. Returns CF_FALSE. */
CF_NODISCARD CF_API cf_bool cfi_window_too_long(cfi_window* w);
#if CF_WITH_XML && CF_WITH_EMIT
/* Whether a value of this name is a declaration of XML, "xmlns" or "xmlns:p", which its
   writer takes before the other members of the table but "#text" (D-311). */
cf_bool cfi_xml_declares(const char* name, size_t n);
#endif
#endif /* CF_INTERNAL_API */

/* Whether `c` reads: CF_CODEC_READ and a decoder of either kind. (1.5)
   Guarantee: strong. A pure check; it changes nothing. */
CF_NODISCARD CF_API cf_bool cf_codec_can_read(const cf_codec* c);

/* Internal, as cfi_defset_nearest_secret is: cf_codec_decode without the
   check for UTF-8, for a caller that has made it or tries one candidate
   after another over the same bytes (detect.c). Called inside the
   library only. */
cf_bool cfi_codec_decode_raw(const cf_codec* c, const cf_blob* in,
                             const cf_doc_sink* out, cf_error* err);

/* Internal, for cf_codec_decode_insitu (M-16): the JSON and the CBOR
   reader over a buffer they may write. */
cf_bool cfi_json_decode_insitu(char* buf, size_t n, const char* name,
                               const cf_doc_sink* out, cf_error* err);
cf_bool cfi_cbor_decode_insitu(char* buf, size_t n, const char* name,
                               const cf_doc_sink* out, cf_error* err);

#if CF_INTERNAL_API && CF_WITH_COMPOSE
/* Internal leaf dispatch after the composition's own repairs and filters. */
typedef cf_bool (*cfi_compose_leaf_fn)(void* ctx, const cf_codec* codec,
                                       const cf_blob* blob, const cf_doc_sink* sink,
                                       cf_error* err);
const cf_codec* cfi_compose_leaf_codec(const cf_codec* codec);
cf_bool         cfi_compose_decode_leaf(const cf_codec* self, const cf_blob* in,
                                        const cf_doc_sink* down, cf_error* err,
                                        cfi_compose_leaf_fn leaf, void* ctx);
#endif

/* Names a format this library knows about whether or not it was
   compiled in, so the error can say which option to turn on.
   Guarantee: nothrow. */
CF_API const char* cf_format_of_path(const char* path);
/* Guarantee: nothrow. */
CF_API const char* cf_format_option(const char* format);

/* The name of the i-th format of the table, in table order, or NULL past
   the end: every format this library knows about, whether or not this
   build compiled its codec (cf_codec_at lists the built ones). The one
   list the tools that print or test every format run through. (2.1)
   Guarantee: nothrow. */
CF_API const char* cf_format_at(size_t i);

/* CF_TRUE and *holds the bits of the format called `format`, whether
   or not this build has its codec; CF_FALSE, *holds untouched, for a
   format this library has no writer for (properties, ion) and for a
   name it does not know. (1.8)
   Guarantee: strong. `holds` is written only on success. */
CF_NODISCARD CF_API cf_bool cf_format_holds(const char* format, unsigned* holds);

/* CF_TRUE and *reads the CF_READS_* bits of the format called `format`,
   whether or not this build has its codec; CF_FALSE, *reads untouched, for
   a name this library does not know. YAML's stream is the built-in parser's:
   a build that reads YAML with libyaml or libfyaml reads it whole. (2.4)
   Guarantee: strong. `reads` is written only on success. */
CF_NODISCARD CF_API cf_bool cf_format_reads(const char* format, unsigned* reads);

/* CF_TRUE and the limits of the reader of the format called `format`:
   *max_path the longest joined path of names (dots counted) to a table,
   array or value that the format both writes and reads back, a length
   the reader and the writer both take and not the first one refused
   (TOML's reader judges a header and a dotted key of a line as the one
   joined path); (size_t)-1 when there is none; and
   *max_depth the most tables and arrays one inside another below the
   document it accepts ((size_t)-1 for none; 0 for a format with no
   nesting). A format never writes what its own reader refuses, so the
   converter leaves out a table past these. CF_FALSE, both untouched, for
   a name this library does not know. (1.8)
   Guarantee: strong. Both outputs are written only on success. */
CF_NODISCARD CF_API cf_bool cf_format_limits(const char* format, size_t* max_path,
                                             size_t* max_depth);

/* Guarantee: nothrow. */
CF_API size_t cf_codec_count(void);
/* Guarantee: nothrow. NULL past the last codec. */
CF_API const cf_codec* cf_codec_at(size_t i);

/* The built-in codecs whose caps hold every bit of `all_of` and none of
   `none_of`, in registry order: at most `cap` of them are written to
   `out` (NULL when `cap` is 0), and the number that match in all is
   returned, as the size cf_report needs is. (1.5)
   Guarantee: nothrow. At most `cap` are written; the return is the number that match.
 */
CF_API size_t cf_codec_select(unsigned all_of, unsigned none_of, const cf_codec** out,
                              size_t cap);

/* What kind of format `c` is, as text for a person, comma-separated in
   this order: "text" or "binary"; "self-describing" or "schema-bound";
   "typed" or "untyped"; "arrays", "arrays of values" or "no arrays";
   "read and written", "read" or "written" ("neither read nor written"
   for a codec that does neither). Returns the length needed, as
   snprintf does; a NULL codec gives 0 and an empty string. (1.5)
   Guarantee: nothrow. Cut to `cap`; the return is the length needed. */
CF_API size_t cf_codec_kind(const cf_codec* c, char* buf, size_t cap);

/* ------------------------------------------------------------------ *
 * Tag, length, value, by a layout the program gives (D-93)
 *
 * TLV has no one standard, so it is a codec the program makes: the
 * layout says how wide a tag and a length are and in which byte
 * order, how the document ends, and what each tag is - its key, its
 * type, and for a nested one the tags inside it. Each value is placed
 * in explain() as "<file>, byte <n>", n the offset of its tag. A tag
 * the layout does not name is refused unless the layout says to skip
 * or keep it. Read only: writing back keeps what a layout skips, and
 * is wave 6's.
 * ------------------------------------------------------------------ */

/* The layout's kind: fixed widths, BER-TLV (X.690 8.1, ISO/IEC 7816-4,
   EMV), SIMPLE-TLV (ISO/IEC 7816-4 5.4.2: a tag of one byte, 01 to FE,
   and a length of one byte, or FF and two more, big-endian), or KLV (SMPTE
   ST 336: a key of 16 bytes and a BER length; the key of a set says how the
   elements inside it are written, 2.6). (D-93, D-147) */
enum { CF_TLV_FIXED = 0, CF_TLV_BER = 1, CF_TLV_SIMPLE = 2, CF_TLV_KLV = 3 };
enum {
    CF_TLV_BIG    = 1,
    CF_TLV_LITTLE = 2
}; /* byte order; 0 in a
      tag is the layout's */
enum {
    CF_TLV_TEXT   = 1, /* UTF-8; trailing NUL bytes dropped              */
    CF_TLV_INT    = 2, /* signed, two's complement, `width` bytes        */
    CF_TLV_UINT   = 3, /* unsigned, `width` bytes                        */
    CF_TLV_BOOL   = 4, /* one byte, 0 or 1                               */
    CF_TLV_REAL   = 5, /* IEEE 754, 4 or 8 bytes                         */
    CF_TLV_BCD    = 6, /* packed decimal digits, high nibble first      */
    CF_TLV_HEX    = 7, /* any bytes, as lowercase hexadecimal text       */
    CF_TLV_RECORD = 8, /* a fixed record: skipped or refused             */
    CF_TLV_NEST   = 9  /* more TLV inside: a table                       */
};
enum { CF_TLV_SKIP = 1u << 0, CF_TLV_LIST = 1u << 1 }; /* a tag's flags */
enum {
    CF_TLV_END        = 1u << 0,
    CF_TLV_END_LENGTH = 1u << 1,
    CF_TLV_PADDING    = 1u << 2,     /* 00 and FF between elements: BER, SIMPLE */
    CF_TLV_DER        = 1u << 3,     /* BER's shortest forms only, and a bool of
                                        00 or FF (X.690 section 10) */
    CF_TLV_IMPLIED_LENGTH = 1u << 4, /* a tag whose entry has a width is
                                        written without a length. (2.5) */
    CF_TLV_TAG_LOW = 1u << 5         /* a packed head's tag is in the low
                                        bits, not in the high. (2.5) */
}; /* a layout's */
/* The order of an element's three fields: the length counts the value alone
   in each. (2.5) */
enum { CF_TLV_ORDER_TLV = 0, CF_TLV_ORDER_LTV = 1, CF_TLV_ORDER_TVL = 2 };
enum { CF_TLV_UNKNOWN_REFUSE = 0, CF_TLV_UNKNOWN_SKIP = 1, CF_TLV_UNKNOWN_KEEP = 2 };

/* The key of a tag of CF_TLV_KLV, which no number holds: a cf_tlv_tag's
   `more` points at one. (2.6)
       static const unsigned char    k[16] = {0x06, 0x0E, 0x2B, 0x34, ...};
       static const cf_tlv_tag_more  key   = CF_TLV_TAG_MORE_INIT(k);      */
typedef struct cf_tlv_tag_more {
    size_t               size; /* sizeof(cf_tlv_tag_more) */
    const unsigned char* key;
    size_t               key_len; /* 16 */
} cf_tlv_tag_more;

/* `key_` is an array. */
#define CF_TLV_TAG_MORE_INIT(key_) {sizeof(cf_tlv_tag_more), (key_), sizeof(key_)}

/* One tag of a layout. Fixed for 1.x, as cf_pair is: it is an array's
   element, and an array cannot grow. `more` is NULL but for a key of
   CF_TLV_KLV, and an earlier library refuses a tag whose `more` is set
   rather than ignore it (D-51). */
typedef struct cf_tlv_tag {
    cf_u32 tag;                     /* CF_TLV_FIXED: its value read in the
                                       layout's order; CF_TLV_BER: its
                                       identifier bytes as one big-endian
                                       number, as EMV writes it: 0x9F02;
                                       CF_TLV_SIMPLE: the byte, 01 to FE;
                                       CF_TLV_KLV: 0 beside a key, and in a
                                       local set the tag's number */
    const char* key;                /* "port", or dotted, "net.port";
                                       NULL for a skipped or refused one */
    int      type;                  /* CF_TLV_TEXT ...                   */
    unsigned width;                 /* bytes: 0 any (TEXT, HEX, BCD, RECORD;
                                       INT and UINT: 1 to 8, the value's
                                       own); else exactly this many      */
    int                      order; /* INT, UINT, REAL: 0 the layout's   */
    unsigned                 flags; /* CF_TLV_SKIP, CF_TLV_LIST          */
    const struct cf_tlv_tag* inner; /* CF_TLV_NEST: the tags inside      */
    size_t                   ninner;
    const void*              more; /* CF_TLV_KLV: a key's cf_tlv_tag_more */
} cf_tlv_tag;

/* A layout; start from CF_TLV_LAYOUT_INIT. Each table of tags is in
   ascending order of `tag`, or of the keys' bytes, which is how it is
   searched and how a tag listed twice is found. */
typedef struct cf_tlv_layout {
    size_t      size;          /* sizeof(cf_tlv_layout)          */
    const char* name;          /* the format's name: "devcfg"    */
    const char* extensions;    /* ".dcfg", or NULL: by name only */
    int         kind;          /* CF_TLV_FIXED, _BER, _SIMPLE, _KLV */
    unsigned    tag_width;     /* CF_TLV_FIXED: 1 to 4           */
    unsigned    length_width;  /* CF_TLV_FIXED: 1 to 4           */
    int         order;         /* CF_TLV_FIXED: BIG or LITTLE    */
    unsigned    flags;         /* CF_TLV_END, _END_LENGTH, _PADDING,
                                  _DER, _IMPLIED_LENGTH, _TAG_LOW */
    cf_u32            end_tag; /* with CF_TLV_END                */
    int               unknown; /* CF_TLV_UNKNOWN_REFUSE ...      */
    const cf_tlv_tag* tags;    /* the top level's                */
    size_t            ntags;
    /* The freedoms of CF_TLV_FIXED, 0 in every other (2.5, D-147). */
    unsigned field_order; /* CF_TLV_ORDER_TLV, _LTV or _TVL; TVL needs
                             the width of each tag                */
    unsigned tag_bits;    /* a head packed into one byte: its bits of */
    unsigned length_bits; /* tag and of length, 8 together; the two
                             widths and the order are then 0          */
} cf_tlv_layout;

#define CF_TLV_LAYOUT_INIT                                                             \
    {sizeof(cf_tlv_layout), NULL, NULL, CF_TLV_FIXED,     0, 0, 0, 0, 0,               \
     CF_TLV_UNKNOWN_REFUSE, NULL, 0,    CF_TLV_ORDER_TLV, 0, 0}

/* A codec that reads `layout`, made in `out`: the program owns `out`,
   the layout, and every table and key it points to, and each must
   outlive every configuration that reads with the codec - as any codec
   given to cf_builder_codec must; a `static` one is the usual way.
   The layout is checked whole here, and false with `err` set
   (CF_E_DEFINITION, the layout's name as source) names the first
   mistake; `out` then reads nothing. The codec is named the layout's
   name, takes its extensions, reads only, and is never chosen from
   content (CF_CODEC_NAMED_ONLY). Off in a build without CF_WITH_TLV,
   and says so. (1.5)
   Guarantee: strong. `out` is the caller's output and reads nothing after a refusal;
   nothing else is touched. */
CF_NODISCARD CF_API cf_bool cf_tlv_codec_sized(cf_codec* out, size_t out_size,
                                               const cf_tlv_layout* layout,
                                               cf_error*            err);
#define cf_tlv_codec(out, layout, err)                                                 \
    cf_tlv_codec_sized((out), sizeof(cf_codec), (layout), (err))

/* ------------------------------------------------------------------ *
 * A codec made of a schema (2.5, D-262)
 *
 * For a format whose bytes do not say what they are, and whose schema the
 * program holds as its own tools wrote it.
 * ------------------------------------------------------------------ */

/* The kind of schema. */
enum {
    CF_SCHEMA_PROTOBUF = 1,       /* Protocol Buffers: a FileDescriptorSet, as
                                     `protoc --include_imports
                                     --descriptor_set_out` writes it
                                     (CF_WITH_PROTOBUF) */
    CF_SCHEMA_THRIFT_BINARY = 2,  /* Apache Thrift's binary protocol: the JSON
                                     of `thrift --gen json:merge`
                                     (CF_WITH_THRIFT; 2.6, D-264) */
    CF_SCHEMA_THRIFT_COMPACT = 3, /* and its compact protocol, by the same */
    CF_SCHEMA_FLATBUFFERS    = 4, /* FlatBuffers: the .bfbs that
                                    `flatc --binary --schema` writes
                                    (CF_WITH_FLATBUFFERS; 2.6, D-265) */
    CF_SCHEMA_CAPNP = 5,          /* Cap'n Proto: what `capnp compile -o-`
                                    writes (CF_WITH_CAPNP; 2.6, D-266) */
    CF_SCHEMA_CAPNP_PACKED = 6    /* and its packed messages, by the same */
};

/* A field that the document has and the schema does not. */
enum {
    CF_SCHEMA_UNKNOWN_REFUSE = 0, /* refuses the document, by its number */
    CF_SCHEMA_UNKNOWN_SKIP   = 1  /* is passed over: a later schema's    */
};

/* The extensions that a Protocol Buffers schema declares (2.8, D-282). */
enum {
    CF_SCHEMA_EXTEND_REFUSE = 0, /* are fields that the schema does not have */
    CF_SCHEMA_EXTEND_READ   = 1  /* are read, each by the name `[pkg.name]`  */
};

/* The schema and what the codec takes from it; start from
   CF_CODEC_SCHEMA_INIT. */
typedef struct cf_codec_schema {
    size_t      size;       /* sizeof(cf_codec_schema)                   */
    int         kind;       /* CF_SCHEMA_PROTOBUF ...                    */
    const char* name;       /* the codec's                               */
    const char* extensions; /* ".pb", as a cf_codec's; NULL for none     */
    const void* bytes;      /* the schema, `n` bytes                     */
    size_t      n;
    const char* message; /* the full name of the one that a document
                            is: "pkg.Settings"                        */
    int    unknown;      /* CF_SCHEMA_UNKNOWN_REFUSE or _SKIP         */
    size_t extend;       /* CF_SCHEMA_EXTEND_REFUSE or _READ (2.8)    */
} cf_codec_schema;

#define CF_CODEC_SCHEMA_INIT                                                           \
    {sizeof(cf_codec_schema), 0, NULL, NULL, NULL, 0, NULL, CF_SCHEMA_UNKNOWN_REFUSE,  \
     CF_SCHEMA_EXTEND_REFUSE}

/* A codec that reads by `schema`, made in `out`: the program owns `out`, the
   schema and all it points to, and each must outlive every configuration
   that reads with the codec, as a layout's do (cf_tlv_codec). False with
   `err` set (CF_E_DEFINITION) when the schema is not one, or does not
   define the message; what a type refers to is looked for when a document
   is read. The codec reads only, wants a sink that lends work storage, and
   is never chosen from content (CF_CODEC_NAMED_ONLY). A build without the
   kind's option says so (CF_E_CAPABILITY).
   Guarantee: strong. `out` is the caller's output and reads nothing after a refusal;
   nothing else is touched. */
CF_NODISCARD CF_API cf_bool cf_schema_codec_sized(cf_codec* out, size_t out_size,
                                                  const cf_codec_schema* schema,
                                                  cf_error*              err);
#define cf_schema_codec(out, schema, err)                                              \
    cf_schema_codec_sized((out), sizeof(cf_codec), (schema), (err))

/* A codec made of another (D-103); start from CF_COMPOSE_INIT. */
typedef struct cf_compose {
    size_t          size; /* sizeof(cf_compose) */
    const char*     name; /* "json5+braces" */
    const cf_codec* base; /* reads what the repair leaves */
    cf_bool (*repair)(void* ctx, const cf_blob* in, cf_blob* out, cf_error* err);
    void* repair_ctx;
    cf_bool (*filter)(void* ctx, const cf_doc_sink* down, cf_doc_sink* up,
                      cf_error* err);
    void* filter_ctx;
} cf_compose;

#define CF_COMPOSE_INIT {sizeof(cf_compose), NULL, NULL, NULL, NULL, NULL, NULL}

/* Make a named, read-only codec in the program's storage. Keep out, spec,
   the base, the name and both contexts alive while any configuration uses
   the codec. A repair lends its bytes until decoding returns. A filter
   fills the four document callbacks of up and forwards events to down.
   A build without CF_WITH_COMPOSE refuses with CF_E_CAPABILITY.
   Guarantee: strong. `out` is the caller's output and reads nothing after a refusal;
   nothing else is touched. */
CF_NODISCARD CF_API cf_bool cf_codec_compose_sized(cf_codec* out, size_t out_size,
                                                   const cf_compose* spec,
                                                   cf_error*         err);
#define cf_codec_compose(out, spec, err)                                               \
    cf_codec_compose_sized((out), sizeof(cf_codec), (spec), (err))

/* ------------------------------------------------------------------ *
 * The format from the name, then the content (D-73)
 *
 * Several simple strategies in turn, the first that answers deciding, and
 * each says why it did: the format a program names; the name's extension;
 * and, when the name gives none, the content. The content is never taken
 * on a guess at a few bytes: a look at the first bytes only orders the
 * candidates, and the decision is by reading - each codec reads the bytes
 * into a sink that keeps a hash of the events, and one that accepts them
 * and yields at least one keyed value is a candidate. A strict format
 * (the builder's own, CBOR, JSON, JSON5, TOML, XML) is taken at once; a loose
 * one (YAML, INI) only when no other loose format reads the bytes into
 * different events, else the bytes are refused as ambiguous. Properties,
 * whose grammar accepts nearly any text, is never chosen from content.
 * ------------------------------------------------------------------ */

typedef enum cf_detect_how {
    CF_DETECT_NONE  = 0,     /* no format: empty, unreadable or ambiguous */
    CF_DETECT_NAMED = 1,     /* the program named it (set by the callers  */
                             /* that take a name; cf_codec_detect has none) */
    CF_DETECT_EXTENSION = 2, /* the name's extension gave it              */
    CF_DETECT_CONTENT   = 3  /* the content did                           */
} cf_detect_how;

/* What cf_codec_detect says besides the codec. When the bytes are refused
   as ambiguous, `how` is CF_DETECT_NONE and `first` and `second` are the
   two loose formats that read them differently; else both are NULL. */
typedef struct cf_detect {
    cf_detect_how   how;
    const cf_codec* first;
    const cf_codec* second;
} cf_detect;

/* The codec for `in`, or NULL. `own` (n of them) are a builder's own
   codecs, looked at first, as for extensions; `name`, when not NULL, is a
   file name to take the extension's format from - that format is returned
   as it stands, without reading, so no document read before is read
   differently; with no name, or none whose extension a codec claims, the
   content decides. `ar` is the trial readers' work space, and is not
   reset: pass one that can be thrown away (cf_blob_arena), or NULL for one
   made and released inside the call. `out`, when not NULL, says how the
   answer was reached.
   Guarantee: basic. `ar`, when lent, keeps what the trial readers took and stays valid;
   nothing leaks. */
CF_API const cf_codec* cf_codec_detect(const cf_codec* const* own, size_t n,
                                       const cf_blob* in, const char* name,
                                       cf_arena* ar, cf_detect* out);

/* Validate a document using an already-selected reader. No tree is built;
   the caller owns the scratch arena and its lifetime. Errors retain the
   reader's reason and position.
   Guarantee: basic. The scratch arena and error may be updated on failure. */
CF_NODISCARD CF_API cf_bool cf_codec_check(const cf_codec* codec, const cf_blob* in,
                                           cf_arena* scratch, cf_error* err);

/* clang-format off */
/* Inspect a file, using explicit format, extension, then content. An explicit
   format or extension is not a syntax check. The returned codec is borrowed;
   how may be NULL. No tree is built and no file is written.
   Guarantee: basic. The selection and error outputs remain valid. */
CF_API const cf_codec* cf_inspect_file(
    const char* path, const char* format, cf_detect* how, cf_error* err);
/* clang-format on */

/* Inspect and validate the same captured file contents, without a tree.
   How still describes format selection if validation then fails.
   Guarantee: basic. Selection and error outputs may change on failure. */
CF_NODISCARD CF_API cf_bool cf_check_file(const char* path, const char* format,
                                          cf_detect* how, cf_error* err);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_SERIALIZE_H */
