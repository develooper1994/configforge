/*
 * source.h - the --source entries of configforge-query and the staging of
 * each into the coordinator (Y-43, D-246).
 */

#ifndef CONFIGFORGE_QUERY_SOURCE_H
#define CONFIGFORGE_QUERY_SOURCE_H

#include "query.h"

#include <sqlite3.h>

#define Q_MAX_SOURCES 32
#define Q_MAX_FILES ((size_t)4096) /* the files of a pattern's directory */

typedef enum q_ekind { Q_E_DOCUMENT, Q_E_SQLITE, Q_E_POSTGRES } q_ekind;

/* One entry: [name=|schema.name=]<locator>[#<selector>], a SQLite table,
   sqlite:<path>/<table>, or a PostgreSQL one,
   postgres:<profile>/<schema>.<table>. */
typedef struct q_entry {
    char* schema;     /* NULL: main */
    char* name;       /* the table's name: the alias, the file's stem or the table */
    char* locator;    /* a document's path, a database's, or the whole of
                         postgres:... */
    char*   selector; /* a document's records, by path; NULL: its node view */
    char*   table;    /* a database's table */
    char*   profile;  /* a PostgreSQL source's connection profile */
    char*   space;    /* and its table's schema */
    q_ekind kind;
    int     aliased; /* the entry gave the name itself */
    char**  file;    /* a pattern's files, by the bytes of their names; NULL for a
                        locator that is a file's */
    size_t files;
} q_entry;

typedef struct q_entries {
    q_entry e[Q_MAX_SOURCES];
    size_t  count;
} q_entries;

/* What the run is to its one table of a database (Q-13). */
typedef enum q_use {
    Q_READS,  /* a SELECT */
    Q_LOOKS,  /* an UPDATE that is shown: the rows have to be found again */
    Q_CHANGES /* one that is written: a transaction from the first read on */
} q_use;

/* What the run has staged, against its budget. */
typedef struct q_budget {
    q_use           use;
    size_t          staged;
    size_t          rows; /* put in the coordinator, of every source */
    const q_limits* lim;
    int             late; /* the deadline passed while a source was staged */
} q_budget;

/* One entry, `n` bytes at `p` with "\," already a comma: 0, or 2. Its
   texts are freed by q_entry_free, on an error too. */
int  q_entry_parse(const char* p, size_t n, q_entry* e, char* err, size_t cap);
void q_entry_free(q_entry* e);
/* A document whose locator is a pattern, a path with '*' or '?' in its last part and no
   file of that very name, given the files it matches (Q-9): 0, or 2. */
int q_entry_expand(q_entry* e, char* err, size_t cap);

/* One --source argument's entries appended: 0, or 2 with the reason. */
int q_entries_add(q_entries* list, const char* arg, char* err, size_t cap);
/* Two entries with one name: 2, naming both. */
int  q_entries_check(const q_entries* list, char* err, size_t cap);
void q_entries_free(q_entries* list);

/* The entry's schema attached, as an in-memory database, unless it is
   main or already there. */
int q_schema(sqlite3* db, const q_entry* e, char* err, size_t cap);
/* The entry staged whole as a table of the coordinator: 0, or 2. */
int q_stage(sqlite3* db, const q_entry* e, q_budget* b, char* err, size_t cap);

/* ------------------------------------------------------------------ *
 * source(), source_fn.c (Y-44)
 * ------------------------------------------------------------------ */

/* The coordinator's name of the table function that source() is. */
#define Q_SOURCE_FUNCTION "cf_source_nodes"

/* The policy of source()'s argument, by its text alone: a document's path,
   with a '#' selector or not, inside the directory the tool runs in. `e`
   holds the parts, freed by q_entry_free in either case. 0, or 2. */
int q_source_locator(const char* locator, q_entry* e, char* err, size_t cap);

typedef struct q_sources q_sources;

/* The table function registered with `db`; the views it opens are charged
   to `b`. NULL with the reason. */
q_sources* q_sources_new(sqlite3* db, q_budget* b, char* err, size_t cap);
/* `locator` opened, once: the policy checked, the file's own path resolved
   and held to it, then read. The table function calls this too, so nothing
   reaches a file another way. 0, or 2. */
int  q_source_open(q_sources* s, const char* locator, char* err, size_t cap);
void q_sources_free(q_sources* s);

#endif /* CONFIGFORGE_QUERY_SOURCE_H */
