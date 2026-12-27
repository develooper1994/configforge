/*
 * make_db.c - the query tests' inputs that CMake's script mode cannot make
 * (Y-43): a SQLite database from a file of SQL, and a document of many
 * members for the limit of a source.
 *
 *     make_db <sql-file> <db>          the database, replaced
 *     make_db --hold <db>             another program's lock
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

/* The script on a database that is there, as the program sqlite3 runs one: a statement
   that fails is said, and the next one is run. */
static int script_on(const char* sql_file, const char* db_file) {
    static char sql[1 << 16];
    FILE*       f  = fopen(sql_file, "rb");
    sqlite3*    db = NULL;
    char*       at = sql;
    size_t      n  = (f != NULL) ? fread(sql, 1, sizeof sql - 1u, f) : 0u;
    int         rc = 0;

    if (f != NULL) {
        (void)fclose(f);
    }
    if (n == 0u || n == sizeof sql - 1u ||
        sqlite3_open_v2(db_file, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        fprintf(stderr, "make_db: cannot run %s on %s\n", sql_file, db_file);
        (void)sqlite3_close(db);
        return 2;
    }
    while (*at != '\0') {
        char* end = strchr(at, ';');
        char  was = '\0';

        /* up to the ';' that ends it, which is not one in a text */
        for (; end != NULL; end = strchr(end + 1, ';')) {
            was    = end[1];
            end[1] = '\0';
            if (sqlite3_complete(at)) {
                break;
            }
            end[1] = was;
        }
        if (sqlite3_exec(db, at, NULL, NULL, NULL) != SQLITE_OK) {
            fprintf(stderr, "make_db: %s\n", sqlite3_errmsg(db));
            rc = 1;
        }
        if (end == NULL) {
            break;
        }
        end[1] = was;
        at     = end + 1;
    }
    (void)sqlite3_close(db);
    return rc;
}

/* The database locked until the file <db>.done is there, <db>.held saying so. */
static int hold(const char* db_file) {
    sqlite3* db   = NULL;
    char*    held = sqlite3_mprintf("%s.held", db_file);
    char*    done = sqlite3_mprintf("%s.done", db_file);
    FILE*    f    = NULL;
    int      i;
    int      rc = 1;

    if (held != NULL && done != NULL && sqlite3_open(db_file, &db) == SQLITE_OK &&
        sqlite3_exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL) == SQLITE_OK &&
        (f = fopen(held, "wb")) != NULL && fclose(f) == 0) {
        for (i = 0; i < 600 && rc != 0; ++i) {
            f = fopen(done, "rb");
            if (f != NULL) {
                (void)fclose(f);
                rc = 0;
            } else {
                (void)sqlite3_sleep(50);
            }
        }
    }
    (void)sqlite3_close(db);
    sqlite3_free(held);
    sqlite3_free(done);
    return rc;
}

int main(int argc, char** argv) {
    if (argc == 2 && strcmp(argv[1], "--sqlite-version") == 0) {
        puts(sqlite3_libversion());
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "--members") == 0) {
        return members(argv[2], argv[3]);
    }
    if (argc == 4 && strcmp(argv[1], "--on") == 0) {
        return script_on(argv[2], argv[3]);
    }
    if (argc == 3 && strcmp(argv[1], "--hold") == 0) {
        return hold(argv[2]);
    }
    if (argc == 3) {
        return database(argv[1], argv[2]);
    }
    fprintf(stderr, "make_db: [--on] <sql-file> <db> | --members <n> <yaml> | "
                    "--hold <db>\n");
    return 2;
}
