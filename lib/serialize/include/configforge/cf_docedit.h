/*
 * cf_docedit.h - a value of a document set or removed in the document's own
 * bytes (D-129, D-130, D-226): every comment, blank line, quote and line
 * ending around it stays as it was.
 *
 *     cf_docedit* e = cf_docedit_open("app.toml", NULL, NULL, &err);
 *
 *     cf_docedit_set_int(e, "server.port", 9090);
 *     cf_docedit_set_text(e, "server.host", "web");
 *     cf_docedit_unset(e, "server.debug");
 *     if (!cf_docedit_commit(e, &err)) { ... }
 *
 * This is a file and not a configuration: no contract, no policy and no
 * layers. A change that is held to a contract is cf_edit's (cf_edit.h).
 *
 * JSON, JSON5, TOML, YAML, INI, .properties, CBOR and MessagePack are edited,
 * and TLV through its layout's codec. A key is the names joined by '.', and an
 * array's element is its index from 0 (`ports.0`). YAML's editor is the
 * built-in parser's: a build with libyaml or libfyaml has none for it.
 *
 * Refused, and nothing changed: a key that is a table or an array, one inside a
 * value, one the document has twice (CF_E_KEY); an array made longer or
 * shorter, a value the format cannot hold, a format with no editor
 * (CF_E_CAPABILITY); a document that does not read, and a result that does not
 * read back as the document with those changes and no other (CF_E_SOURCE).
 */

#ifndef CONFIGFORGE_CF_DOCEDIT_H
#define CONFIGFORGE_CF_DOCEDIT_H

#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum cf_doc_op { CF_DOC_SET = 0, CF_DOC_UNSET = 1 } cf_doc_op;

/* One change. A key that is not there is added at the end of its table, and the
   tables it needs are made; removing one that is not there changes nothing. */
typedef struct cf_doc_change {
    const char* key;
    cf_value    value; /* for CF_DOC_SET */
    cf_doc_op   op;
} cf_doc_change;

/* What becomes of the document's comments. */
typedef enum cf_comments {
    CF_COMMENTS_KEEP = 0, /* they stay where they are */
    CF_COMMENTS_DROP      /* every one is cut out, for a reader that refuses them; a
                             line that held nothing else goes with it */
} cf_comments;

typedef struct cf_docedit_options {
    size_t      size;     /* sizeof(cf_docedit_options): cf_docedit_options_init */
    cf_comments comments; /* CF_COMMENTS_KEEP */
    /* The codec that reads the document, for one that has no name of its own: a
       TLV layout's (cf_tlv_codec). NULL: `format` says. */
    const cf_codec* codec;
    /* Where the memory comes from. NULL: cf_default_allocator(). */
    const cf_allocator* allocator;
} cf_docedit_options;

/* Every member's default, and `size`. NULL options in the calls below are these.
   Guarantee: nothrow. A NULL `o` does nothing. */
CF_API void cf_docedit_options_init(cf_docedit_options* o);

/* `count` changes made one after another in the `n` bytes at `in`, a document in
   the format called `format` ("toml"); the new bytes in *out, a NUL after them,
   and their number in *outn. Free them with cf_docedit_free, or with the options'
   own allocator where one was given. No file is touched,
   and `in` is not. With no change and CF_COMMENTS_DROP only the comments go.
   Guarantee: strong. *out is NULL and nothing is allocated on failure. */
CF_NODISCARD CF_API cf_bool cf_docedit_bytes(const char* format, const char* in,
                                             size_t n, const cf_doc_change* ch,
                                             size_t count, char** out, size_t* outn,
                                             const cf_docedit_options* o,
                                             cf_error*                 err);

/* What cf_docedit_bytes gave, released.
   Guarantee: nothrow. NULL does nothing. */
CF_API void cf_docedit_free(char* out);

/* Changes to the file `path`, gathered and written by cf_docedit_commit. */
typedef struct cf_docedit cf_docedit;

/* `path` read, and read through its codec, so that a file that is no document is
   refused here. `format` NULL: told by the name and then by the content.
   Guarantee: strong. NULL with `err` set, and nothing is left. */
CF_NODISCARD CF_API cf_docedit* cf_docedit_open(const char* path, const char* format,
                                                const cf_docedit_options* o,
                                                cf_error*                 err);

/* A value of that type set, whatever type was there. Strings are copied. CF_FALSE
   for a NULL argument or no memory, which commit reports.
   Guarantee: basic. The changes before it stay. */
CF_NODISCARD CF_API cf_bool cf_docedit_set_text(cf_docedit* e, const char* key,
                                                const char* value);
CF_NODISCARD CF_API cf_bool cf_docedit_set_int(cf_docedit* e, const char* key,
                                               cf_i64 value);
CF_NODISCARD CF_API cf_bool cf_docedit_set_bool(cf_docedit* e, const char* key,
                                                cf_bool value);
#if CF_WITH_REAL
CF_NODISCARD CF_API cf_bool cf_docedit_set_real(cf_docedit* e, const char* key,
                                                double value);
#endif

/* The key removed.
   Guarantee: basic. As cf_docedit_set_text. */
CF_NODISCARD CF_API cf_bool cf_docedit_unset(cf_docedit* e, const char* key);

/* How many changes are gathered.
   Guarantee: nothrow. 0 for NULL. */
CF_API size_t cf_docedit_count(const cf_docedit* e);

/* Every change made and the file replaced whole (as cf_file_replace does, with
   what it refuses: a symbolic link is one). A document that comes out as it was is
   not written. A file another program wrote since cf_docedit_open is left as that
   program left it, CF_E_SOURCE: open it again. `e` is freed either way.
   Guarantee: strong. The file is as it was on failure. */
CF_NODISCARD CF_API cf_bool cf_docedit_commit(cf_docedit* e, cf_error* err);

/* The changes dropped and `e` freed; nothing is written.
   Guarantee: nothrow. NULL does nothing. */
CF_API void cf_docedit_abort(cf_docedit* e);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_DOCEDIT_H */
