/*
 * convert_core.h - a document read through one codec and written through
 * another, without a process and without a message to parse (D-94,
 * D-109). `configforge codec convert` prints from the result; the pairs
 * test and the chain fuzzer read it. C89.
 */

#ifndef CONFIGFORGE_CODEC_CONVERT_CORE_H
#define CONFIGFORGE_CODEC_CONVERT_CORE_H

#include "configforge/cf_serialize.h"

typedef enum cv_kind {
    CV_NONE = 0, /* no finding */
    CV_NAME,
    CV_EMPTY_NAME,
    CV_ARRAY,
    CV_EMPTY_ARRAY,
    CV_TABLE_ARRAY,
    CV_NESTED_ARRAY,
    CV_EMPTY_TABLE,
    CV_LONG_PATH,
    CV_LONG_NAME,
    CV_NULL,
    CV_LINE_BREAK,
    CV_NUL,
    CV_DEEP, /* nested deeper than the target's reader accepts */
    CV_OTHER /* a refusal the table did not predict */
} cv_kind;

typedef struct cv_finding {
    cv_kind     kind;
    const char* path; /* as the message prints it, in the arena */
    const char* name; /* the node's own name, escaped, for CV_NAME; else NULL */
} cv_finding;

typedef struct cv_result {
    const cv_finding* findings;
    size_t            nfindings;
    size_t            as_text; /* values written as their text */
    size_t            rounded; /* numbers with more digits than were written */
    cf_blob           out;     /* the target's bytes, in the arena */
} cv_result;

/* What a finding says of the node: the words after its path. */
const char* cv_words(cv_kind kind);

/* `in` read through `from`, written through `to`: the tree, the passes,
   the replay. 0 when written, with *res set; else the exit code convert
   would give (1 a document `from` refuses, 2 a bound or no memory, 3 a
   refusal the passes let through) with `err` set; for 3, *res holds the
   findings made before it. `to` must write and its state must fit.
   `encode_flags` are or-ed into the encoder's head (CF_ENCODE_COMPACT,
   D-243); 0 touches nothing. Nothing is printed. */
int cv_convert(cf_arena* ar, const cf_blob* in, const cf_codec* from,
               const cf_codec* to, cv_result* res, unsigned encode_flags,
               cf_error* err);

/* The notes about the formats, the same for every file, and so no findings: a
   comment is not kept, and what has no types comes as text (convert.c). */
void codec_notes(const char* cmd, const cf_codec* target, const cf_codec* from,
                 const char* in);
/* What `res` says `target` could not hold, on stderr, a line each: how many
   (convert.c). */
size_t codec_losses(const char* cmd, const cf_codec* target, const cv_result* res);

#endif /* CONFIGFORGE_CODEC_CONVERT_CORE_H */
