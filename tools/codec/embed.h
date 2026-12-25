/*
 * embed.h - texts of a document that are documents themselves, opened where the
 * command line says one is and nowhere else (C-48, D-268): what `--decode`,
 * `--promote` and `--embedded-depth` mean to combine, split, patch, select, redact
 * and convert. C89.
 *
 * Without these options nothing is opened, and no text is looked at.
 */

#ifndef CONFIGFORGE_CODEC_EMBED_H
#define CONFIGFORGE_CODEC_EMBED_H

#include "convert_tree.h"

/* What one command opens at most, in all its documents together. The depth is how
   many documents are one in another. */
#define EM_DEPTH_MAX 16u
#define EM_DOCS_MAX 1024ul
#define EM_BYTES_MAX ((size_t)64u << 20)

/* `--decode /path=format` or `--promote /path=format`. */
typedef struct em_rule {
    struct em_rule* next; /* the outer document's is before the inner's */
    const char*     path;
    const char*     format;
    const cf_codec* codec;
    unsigned        depth;
    cf_bool         promote; /* it stays a table */
    cf_bool         opened;
    cf_bool         line;  /* the last one opened was one line, and is written as one */
    cf_bool         end;   /* and it had a line feed at its end */
    cf_bool         table; /* a document had one there, and no text */
} em_rule;

/* A document that was opened, and is to be a text again unless its rule promotes it. */
typedef struct em_open {
    struct em_open* next;
    cv_node*        node;
    const em_rule*  rule;
    cf_value        was;  /* what it was opened from, when `whole` */
    unsigned long   deep; /* of `node` in its tree, when it is written */
    cf_bool         whole;
    cf_bool         textual;
    cf_bool         closed;
} em_open;

typedef struct em_set {
    const char*   cmd;
    em_rule*      rules;
    em_open*      open;
    const char*   depth; /* --embedded-depth */
    size_t        bytes;
    unsigned long docs;
    unsigned      reached;
    cf_bool       anew;  /* each is written again, unchanged or not (redact, select) */
    cf_bool       quiet; /* what a reader says of a document is not shown: it may quote
                            the document */
    cf_bool nomem;
} em_set;

/* What the usage of a command that takes the options ends with. */
#define EM_USAGE                                                                       \
    "[--decode </path>=<format>]... [--promote </path>=<format>]... "                  \
    "[--embedded-depth <n>|auto]"

void em_init(em_set* s, const char* cmd);
/* Whether `arg` is one of the options: 0 it is not, 1 it is and `value` was taken,
   -1 it is and `value` (NULL: there is none) is nothing for it. `value` is written
   to. */
int em_option(em_set* s, cf_arena* ar, const char* arg, char* value);
/* The options taken together, and the line that says how deep the command looks. 0,
   or 2 with the reason on stderr. Called once, before a document is read. */
int em_ready(em_set* s);
/* The texts of `t` the options name, opened. `some`: `t` is one of several, and need
   not have them. 0, or the exit code with the reason on stderr. */
int em_into(em_set* s, cv_tree* t, cf_bool some);
/* After the last of several: each was in one of them, and as one kind. 0 or 2. */
int em_all(const em_set* s);
/* `part` got the value at `path`: the opened documents on the way to it are documents
   in `part` too. False when there is no memory. */
cf_bool em_follow(em_set* s, const cv_tree* part, const char* path);
/* The codec of the innermost opened document that `n` is, or is in; else `outer`. */
const cf_codec* em_codec(const em_set* s, const cv_node* n, const cf_codec* outer);
/* The notes about the formats (codec_notes) for each document that became a part of one
   written to `to`. */
void em_promoted(const em_set* s, const cf_codec* to);
/* What the reader of `codec` says is wrong with a document called `name`, as a line on
   stderr. */
void em_refused(const em_set* s, const cf_error* err, const char* name,
                const cf_codec* codec);
/* The opened documents under `root` as texts again: one in which nothing was changed
   as the text it was. `t` is the tree whose member table is the newest. 0, or the exit
   code with the reason on stderr. */
int em_close(em_set* s, cv_tree* t, const cv_node* root);
/* How deep it went, on stderr, when the options were given. */
void em_say(const em_set* s);

#endif /* CONFIGFORGE_CODEC_EMBED_H */
