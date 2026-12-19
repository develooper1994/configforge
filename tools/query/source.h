/*
 * source.h - the --source entries of configforge-query and the staging of
 * each into the coordinator (Y-43, D-246).
 */

#ifndef CONFIGFORGE_QUERY_SOURCE_H
#define CONFIGFORGE_QUERY_SOURCE_H

#include "query.h"

#include <sqlite3.h>

#define Q_MAX_SOURCES 32

/* One entry: [name=|schema.name=]<locator>[#<selector>], or a SQLite
   table, sqlite:<path>/<table>. */
typedef struct q_entry {
    char* schema;   /* NULL: main */
    char* name;     /* the table's name: the alias, the file's stem or the table */
    char* locator;  /* a document's path, or a database's */
    char* selector; /* a document's records, by path; NULL: its node view */
    char* table;    /* a SQLite source's table */
    int   is_sqlite;
} q_entry;

typedef struct q_entries {
    q_entry e[Q_MAX_SOURCES];
    size_t  count;
} q_entries;

/* What the run has staged, against its budget. */
typedef struct q_budget {
    size_t staged;
    time_t start; /* the run's start, for its deadline */
    int    late;  /* the deadline passed while a source was staged */
} q_budget;

/* One --source argument's entries appended: 0, or 2 with the reason. */
int q_entries_add(q_entries* list, const char* arg, char* err, size_t cap);
/* Two entries with one name: 2, naming both. */
int  q_entries_check(const q_entries* list, char* err, size_t cap);
void q_entries_free(q_entries* list);

/* The entry's schema attached, as an in-memory database, unless it is
   main or already there. */
int q_schema(sqlite3* db, const q_entry* e, char* err, size_t cap);
/* The entry staged as a table of the coordinator: 0, or 2. */
int q_stage(sqlite3* db, const q_entry* e, q_budget* b, char* err, size_t cap);

#endif /* CONFIGFORGE_QUERY_SOURCE_H */
