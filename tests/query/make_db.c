/*
 * make_db.c - the query tests' inputs that CMake's script mode cannot make
 * (Y-43): a SQLite database from a file of SQL, and a document of many
 * members for the limit of a source.
 *
 *     make_db <sql-file> <db>          the database, replaced
 *     make_db --members <n> <yaml>     services: n members of {name, port}
 */

#include <sqlite3.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int database(const char* sql_file, const char* db_file) {
    FILE*    f  = fopen(sql_file, "rb");
    sqlite3* db = NULL;
    char*    sql;
    char*    msg = NULL;
    long     size;
    int      rc = 0;

    if (f == NULL || fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 ||
        fseek(f, 0, SEEK_SET) != 0) {
        fprintf(stderr, "make_db: cannot read %s\n", sql_file);
        if (f != NULL) {
            (void)fclose(f);
        }
        return 1;
    }
    sql = (char*)malloc((size_t)size + 1u);
    if (sql == NULL || fread(sql, 1, (size_t)size, f) != (size_t)size) {
        fprintf(stderr, "make_db: cannot read %s\n", sql_file);
        free(sql);
        (void)fclose(f);
        return 1;
    }
    (void)fclose(f);
    sql[size] = '\0';
    (void)remove(db_file);
    if (sqlite3_open(db_file, &db) != SQLITE_OK ||
        sqlite3_exec(db, sql, NULL, NULL, &msg) != SQLITE_OK) {
        fprintf(stderr, "make_db: %s\n", (msg != NULL) ? msg : sqlite3_errmsg(db));
        rc = 1;
    }
    sqlite3_free(msg);
    (void)sqlite3_close(db);
    free(sql);
    return rc;
}

static int members(const char* count, const char* yaml) {
    FILE* f = fopen(yaml, "wb");
    long  n = strtol(count, NULL, 10);
    long  i;

    if (f == NULL || n < 0) {
        fprintf(stderr, "make_db: cannot write %s\n", yaml);
        if (f != NULL) {
            (void)fclose(f);
        }
        return 1;
    }
    fputs("services:\n", f);
    for (i = 0; i < n; ++i) {
        fprintf(f, "  - {name: s%ld, port: 443}\n", i);
    }
    return (fclose(f) == 0) ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc == 2 && strcmp(argv[1], "--sqlite-version") == 0) {
        puts(sqlite3_libversion());
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "--members") == 0) {
        return members(argv[2], argv[3]);
    }
    if (argc == 3) {
        return database(argv[1], argv[2]);
    }
    fprintf(stderr, "make_db: <sql-file> <db> | --members <n> <yaml>\n");
    return 2;
}
