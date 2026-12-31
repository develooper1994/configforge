/*
 * emit_c.c - `--emit-c <name>`: a bound plan as one C function that reads the
 * document's events and gives its rows, with no SQL and no SQLite where it runs
 * (Q-14-m, D-334).
 *
 * It writes what can be done one record at a time: columns of one source, and a
 * condition. A join, a group and an order want tables in memory and are refused by
 * name. SQLite's conversions between text and numbers are left out too: a comparison is
 * of one kind, so that the rows are `query`'s without its rules of affinity.
 */

#include "source.h"

#include <configforge/cf_text.h>

#include <stdlib.h>
#include <string.h>

#define EC_STEPS 16u   /* names on the way to the records */
#define EC_COLUMNS 64u /* that a statement uses */

/* A function that the condition calls: written only when it does. */
#define EC_NOT 1u
#define EC_AND 2u
#define EC_OR 4u
#define EC_TEXT 8u
#define EC_REAL 16u

typedef struct ec_out {
    const q_plan* p;
    const char*   name;
    const char*   format;
    char          upper[64];
    q_seg         step[EC_STEPS];
    size_t        steps;
    int           col[EC_COLUMNS]; /* the table's, in the order that they are kept */
    size_t        cols;
    size_t        items; /* the first of them are the row's */
    unsigned      uses;  /* EC_* */
    char*         err;
    size_t        cap;
    cf_bool       failed;
} ec_out;

static void ec_fail(ec_out* o, const char* what) {
    if (!o->failed) {
        (void)cf_fmt(o->err, o->cap, "--emit-c: %s", what);
        o->failed = CF_TRUE;
    }
}

static const q_table* ec_table(const ec_out* o) {
    return o->p->rel[0].table;
}

/* Where the generated code keeps the column of `e`. */
static size_t ec_slot(const ec_out* o, const q_expr* e) {
    size_t i = 0u;

    while (i < o->cols && o->col[i] != e->col) {
        ++i;
    }
    return i;
}

/* ------------------------------------------------------------------ *
 * Texts and numbers of C
 * ------------------------------------------------------------------ */

/* `n` bytes as a literal. What is not plain is in octal, three digits, so that no digit
   after it is taken with it; '?' too, for the trigraphs. */
static void ec_literal(cf_sink* out, const char* s, size_t n) {
    size_t i;

    cf_sink_putc(out, '"');
    for (i = 0; i < n; ++i) {
        const unsigned char c = (unsigned char)s[i];

        if (i != 0u && i % 400u == 0u) {
            cf_sink_puts(out, "\"\n        \"");
        }
        if (c < 0x20u || c >= 0x7Fu || c == '"' || c == '\\' || c == '?') {
            cf_sink_putc(out, '\\');
            cf_sink_putc(out, (char)('0' + (c >> 6)));
            cf_sink_putc(out, (char)('0' + ((c >> 3) & 7u)));
            cf_sink_putc(out, (char)('0' + (c & 7u)));
        } else {
            cf_sink_putc(out, (char)c);
        }
    }
    cf_sink_putc(out, '"');
}

/* An integer of at most 19 digits. C89 has no constant past a long, which is 32 bits on
   some: a long one is put together from three. */
static void ec_integer(cf_sink* out, const char* digits, int negative) {
    const char sign = negative ? '-' : '+';
    char       part[3][12];
    size_t     n;
    size_t     i;

    while (digits[0] == '0' && digits[1] != '\0') {
        ++digits;
    }
    n = strlen(digits);
    if (n <= 9u) {
        cf_sink_fmt(out, "(cf_i64)%s%s", negative ? "-" : "", digits);
        return;
    }
    for (i = 0; i < 3u; ++i) {
        const size_t from = (n > 9u * (3u - i)) ? n - 9u * (3u - i) : 0u;
        const size_t to   = (n > 9u * (2u - i)) ? n - 9u * (2u - i) : 0u;
        size_t       k    = from;

        while (k + 1u < to && digits[k] == '0') {
            ++k; /* a leading zero would be octal */
        }
        memcpy(part[i], digits + k, to - k);
        part[i][to - k] = '\0';
        if (to == k) {
            strcpy(part[i], "0");
        }
    }
    cf_sink_fmt(out, "(((cf_i64)0 %c %s) * 1000000000 ", sign, part[0]);
    cf_sink_fmt(out, "%c %s) * 1000000000 %c ", sign, part[1], sign);
    cf_sink_puts(out, part[2]);
}

/* A comment cannot hold its own end. */
static void ec_comment(cf_sink* out, const char* s) {
    for (; *s != '\0'; ++s) {
        if (*s == '\n') {
            cf_sink_puts(out, "\n *   ");
        } else if ((unsigned char)*s >= 0x20u) {
            cf_sink_putc(out, *s);
            if ((s[0] == '*' && s[1] == '/') || (s[0] == '/' && s[1] == '*') ||
                (s[0] == '?' && s[1] == '?')) {
                cf_sink_putc(out, ' ');
            }
        } else {
            /* a "\r", a tab */
            cf_sink_putc(out, ' ');
        }
    }
}

/* ------------------------------------------------------------------ *
 * The condition: 1, 0, or -1 where a NULL leaves it open
 * ------------------------------------------------------------------ */

static const char* ec_type(const ec_out* o, const q_expr* e) {
    return ec_table(o)->type[e->col];
}

static cf_bool ec_is_text(const ec_out* o, const q_expr* e) {
    return (e->kind == QX_STRING ||
            (e->kind == QX_COLUMN && strcmp(ec_type(o, e), "TEXT") == 0))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool ec_is_real(const ec_out* o, const q_expr* e) {
    return ((e->kind == QX_NUMBER && strpbrk(e->text, ".eE") != NULL) ||
            (e->kind == QX_COLUMN && strcmp(ec_type(o, e), "REAL") == 0))
               ? CF_TRUE
               : CF_FALSE;
}

static void ec_number(ec_out* o, cf_sink* out, const q_expr* e) {
    if (e->kind == QX_COLUMN) {
        cf_sink_fmt(out, "c[%zu].u.%s", ec_slot(o, e), ec_is_real(o, e) ? "r" : "i");
    } else if (ec_is_real(o, e)) {
        cf_value v;

        /* What C has no constant for is not one that a document can hold. */
        if (!cf_value_from_text(CF_TYPE_REAL, e->text, strlen(e->text), &v)) {
            ec_fail(o, "a number is past a double");
            return;
        }
        cf_sink_fmt(out, "%s%s", e->negated ? "-" : "", e->text);
    } else {
        ec_integer(out, e->text, e->negated);
    }
}

/* Text beside a number: SQLite converts one of them, and which one depends on the
   declared types. */
static cf_bool ec_one_kind(ec_out* o, const q_expr* a, const q_expr* b) {
    if ((a->kind != QX_COLUMN && b->kind != QX_COLUMN) ||
        (a->kind != QX_COLUMN && a->kind != QX_NUMBER && a->kind != QX_STRING) ||
        (b->kind != QX_COLUMN && b->kind != QX_NUMBER && b->kind != QX_STRING)) {
        ec_fail(o, "a comparison is of a column with a column, a number or a text");
        return CF_FALSE;
    }
    if (ec_is_text(o, a) != ec_is_text(o, b)) {
        ec_fail(o, "a text is compared with a number");
        return CF_FALSE;
    }
    return CF_TRUE;
}

static const char* ec_turned(const char* op) {
    return (strcmp(op, "<") == 0)    ? ">"
           : (strcmp(op, "<=") == 0) ? ">="
           : (strcmp(op, ">") == 0)  ? "<"
           : (strcmp(op, ">=") == 0) ? "<="
                                     : op;
}

static void ec_compare(ec_out* o, cf_sink* out, const q_expr* a, const char* op,
                       const q_expr* b) {
    const char* in_c;

    if (!ec_one_kind(o, a, b)) {
        return;
    }
    if (a->kind != QX_COLUMN || (ec_is_real(o, a) && !ec_is_real(o, b))) {
        const q_expr* t = a; /* a column first, and an integer before a real */

        a  = b;
        b  = t;
        op = ec_turned(op);
    }
    in_c = (strcmp(op, "=") == 0) ? "==" : (strcmp(op, "<>") == 0) ? "!=" : op;
    cf_sink_puts(out, "(");
    if (a->kind == QX_COLUMN) {
        cf_sink_fmt(out, "c[%zu].type == CF_TYPE_NULL", ec_slot(o, a));
    }
    if (b->kind == QX_COLUMN) {
        cf_sink_puts(out, (a->kind == QX_COLUMN) ? " || " : "");
        cf_sink_fmt(out, "c[%zu].type == CF_TYPE_NULL", ec_slot(o, b));
    }
    cf_sink_puts(out, " ? -1 : ");
    if (ec_is_text(o, a)) {
        o->uses |= EC_TEXT;
        cf_sink_fmt(out, "%s_text(&c[%zu].u.t, ", o->name, ec_slot(o, a));
        if (b->kind == QX_COLUMN) {
            cf_sink_fmt(out, "c[%zu].u.t.p, c[%zu].u.t.n)", ec_slot(o, b),
                        ec_slot(o, b));
        } else {
            ec_literal(out, b->text, strlen(b->text));
            cf_sink_fmt(out, ", %zu)", strlen(b->text));
        }
        cf_sink_fmt(out, " %s 0", in_c);
    } else if (ec_is_real(o, a) == ec_is_real(o, b)) {
        ec_number(o, out, a);
        cf_sink_fmt(out, " %s ", in_c);
        ec_number(o, out, b);
    } else {
        const cf_bool first = ec_is_real(o, a) ? CF_FALSE : CF_TRUE;

        o->uses |= EC_REAL;
        cf_sink_fmt(out, "%s_real(", o->name);
        ec_number(o, out, first ? a : b);
        cf_sink_puts(out, ", ");
        ec_number(o, out, first ? b : a);
        cf_sink_fmt(out, ") %s 0", first ? in_c : ec_turned(in_c));
    }
    cf_sink_puts(out, ")");
}

static void ec_condition(ec_out* o, cf_sink* out, const q_expr* e);

/* The parts of `e` joined by a function of two. */
static void ec_joined(ec_out* o, cf_sink* out, const q_expr* e) {
    const cf_bool both = (e->kind == QX_AND) ? CF_TRUE : CF_FALSE;
    const q_expr* a;

    o->uses |= both ? EC_AND : EC_OR;
    for (a = e->args; a->next != NULL; a = a->next) {
        cf_sink_fmt(out, "%s_%s(", o->name, both ? "and" : "or");
        ec_condition(o, out, a);
        cf_sink_puts(out, ",\n        ");
    }
    ec_condition(o, out, a);
    for (a = e->args; a->next != NULL; a = a->next) {
        cf_sink_puts(out, ")");
    }
}

static void ec_not(ec_out* o, cf_sink* out, int negated) {
    if (negated) {
        o->uses |= EC_NOT;
        cf_sink_fmt(out, "%s_not(", o->name);
    }
}

static void ec_condition(ec_out* o, cf_sink* out, const q_expr* e) {
    const q_expr* a = e->args;
    const q_expr* b;

    if (o->failed) {
        return;
    }
    switch (e->kind) {
    case QX_COMPARE:
        ec_compare(o, out, a, e->text, a->next);
        break;
    case QX_ISNULL:
        if (a->kind != QX_COLUMN) {
            ec_fail(o, "IS NULL is of a column");
            return;
        }
        cf_sink_fmt(out, "(c[%zu].type %s CF_TYPE_NULL)", ec_slot(o, a),
                    e->negated ? "!=" : "==");
        break;
    case QX_IN:
        ec_not(o, out, e->negated);
        for (b = a->next; b->next != NULL; b = b->next) {
            o->uses |= EC_OR;
            cf_sink_fmt(out, "%s_or(", o->name);
            ec_compare(o, out, a, "=", b);
            cf_sink_puts(out, ",\n        ");
        }
        ec_compare(o, out, a, "=", b);
        for (b = a->next; b->next != NULL; b = b->next) {
            cf_sink_puts(out, ")");
        }
        cf_sink_puts(out, e->negated ? ")" : "");
        break;
    case QX_BETWEEN:
        o->uses |= EC_AND;
        ec_not(o, out, e->negated);
        cf_sink_fmt(out, "%s_and(", o->name);
        ec_compare(o, out, a, ">=", a->next);
        cf_sink_puts(out, ", ");
        ec_compare(o, out, a, "<=", a->next->next);
        cf_sink_puts(out, e->negated ? "))" : ")");
        break;
    case QX_NOT:
        ec_not(o, out, 1);
        ec_condition(o, out, a);
        cf_sink_puts(out, ")");
        break;
    case QX_AND:
    case QX_OR:
        ec_joined(o, out, e);
        break;
    case QX_LIKE:
        ec_fail(o, "LIKE is not written");
        break;
    case QX_COLUMN:
    case QX_STAR:
    case QX_NUMBER:
    case QX_STRING:
    case QX_BLOB:
    case QX_CALL:
    case QX_TEXT:
    case QX_JOIN:
        ec_fail(o, "this is no condition");
        break;
    }
}

/* ------------------------------------------------------------------ *
 * What the statement asks
 * ------------------------------------------------------------------ */

/* The columns of `e` kept, each once. */
static void ec_columns(ec_out* o, const q_expr* e) {
    const q_expr* a;

    if (e->kind == QX_COLUMN) {
        const char* type = ec_type(o, e);

        if (ec_slot(o, e) < o->cols) {
            return;
        }
        if (o->cols == EC_COLUMNS) {
            ec_fail(o, "more than 64 columns");
            return;
        }
        if (strcmp(type, "INTEGER") != 0 && strcmp(type, "TEXT") != 0 &&
            strcmp(type, "REAL") != 0) {
            ec_fail(o,
                    "a column is empty in every record of this document, so its type "
                    "is not known");
            return;
        }
        o->col[o->cols++] = e->col;
        return;
    }
    for (a = e->args; a != NULL && !o->failed; a = a->next) {
        ec_columns(o, a);
    }
}

static cf_bool ec_is_name(const char* s) {
    size_t n = 0u;

    for (; s[n] != '\0'; ++n) {
        const char c = s[n];

        if (!((c >= 'a' && c <= 'z') ||
              (n != 0u && ((c >= '0' && c <= '9') || c == '_')))) {
            return CF_FALSE;
        }
    }
    return (n != 0u && n <= 40u) ? CF_TRUE : CF_FALSE;
}

/* Whether `format` gives each table once and whole, so that a record is over at its
   end: TOML and INI may open one again. */
static cf_bool ec_in_order(const char* format) {
    static const char* const those[] = {"json", "json5", "jsonl",
                                        "yaml", "cbor",  "msgpack"};
    size_t                   i;

    for (i = 0; i < sizeof those / sizeof those[0]; ++i) {
        if (strcmp(format, those[i]) == 0) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

static void ec_ask(ec_out* o, char* format, size_t fcap, char* keys, size_t kcap) {
    const q_plan* p = o->p;
    const q_item* it;
    const char*   dash;
    size_t        i;

    if (!ec_is_name(o->name)) {
        ec_fail(o, "the name is a function of C: small letters, digits and '_'");
        return;
    }
    if (p->set != NULL || p->nrel != 1u || ec_table(o)->files != 0u) {
        ec_fail(o, "one source is read: no UPDATE, no join, and no pattern of files");
        return;
    }
    if (p->group != NULL || p->having != NULL || p->order != NULL || p->limit != NULL) {
        ec_fail(o,
                "GROUP BY, HAVING, ORDER BY and a row limit want the rows in memory: "
                "the program that gets them does that");
        return;
    }
    dash = strstr(ec_table(o)->adapter, "-records");
    if (dash == NULL || ec_table(o)->selector == NULL ||
        (size_t)(dash - ec_table(o)->adapter) >= fcap) {
        ec_fail(o, "the source is a document's records: --source name=file#records");
        return;
    }
    memcpy(format, ec_table(o)->adapter, (size_t)(dash - ec_table(o)->adapter));
    format[dash - ec_table(o)->adapter] = '\0';
    o->format                           = format;
    if (!ec_in_order(format)) {
        ec_fail(o,
                "the document is JSON, JSON5, JSON Lines, YAML, CBOR or MessagePack: "
                "another format may open a table twice");
        return;
    }
    if (q_path_parse(ec_table(o)->selector, o->step, EC_STEPS, &o->steps, keys, kcap) !=
            0 ||
        o->steps == 0u) {
        ec_fail(o, "the path to the records has more than 16 names");
        return;
    }
    for (i = 0; i < o->steps; ++i) {
        if (o->step[i].is_index) {
            ec_fail(o, "the path to the records has a position in it");
            return;
        }
    }
    for (it = p->items; it != NULL && !o->failed; it = it->next) {
        if (it->e == NULL || it->e->kind != QX_COLUMN) {
            ec_fail(o, "a result is a column: no function, no text and no count");
        } else if (ec_slot(o, it->e) < o->cols) {
            ec_fail(o, "a column is asked for twice");
        } else {
            ec_columns(o, it->e);
        }
    }
    o->items = o->cols;
    if (p->where != NULL && !o->failed) {
        ec_columns(o, p->where);
    }
    for (i = 0; o->name[i] != '\0'; ++i) {
        o->upper[i] = (char)cf_to_upper(o->name[i]);
    }
}

/* ------------------------------------------------------------------ *
 * The file
 * ------------------------------------------------------------------ */

/* Lines with '@' where the name goes, and '$' where it goes in capitals. */
static void ec_lines(const ec_out* o, cf_sink* out, const char* s) {
    for (; *s != '\0'; ++s) {
        if (*s == '@') {
            cf_sink_puts(out, o->name);
        } else if (*s == '$') {
            cf_sink_puts(out, o->upper);
        } else {
            cf_sink_putc(out, *s);
        }
    }
}

/* The name of the row's column `i`, as an enumerator ends. */
static void ec_enum(const ec_out* o, cf_sink* out, size_t i) {
    const q_item* it = o->p->items;
    const char*   s;
    size_t        k;

    for (k = 0; k < i; ++k) {
        it = it->next;
    }
    cf_sink_fmt(out, "%s_%zu_", o->upper, i);
    for (s = it->name; *s != '\0'; ++s) {
        const char c = (char)cf_to_upper(*s);

        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            cf_sink_putc(out, c);
        } else {
            cf_sink_putc(out, '_');
        }
    }
}

static void ec_header(const ec_out* o, cf_sink* out) {
    size_t i;

    ec_lines(o, out,
             "/*\n * @.h - made by `configforge query --emit-c @` (ConfigForge ");
    cf_sink_puts(out, cf_version());
    cf_sink_puts(out, "). Not to be edited.\n *\n *   ");
    ec_comment(out, o->p->sql);
    cf_sink_puts(out, "\n *\n * Records under \"");
    ec_comment(out, ec_table(o)->selector);
    cf_sink_fmt(out, "\" of a document of %s. One file of the program defines\n",
                o->format);
    ec_lines(
        o, out,
        " * $_IMPLEMENTATION before it includes this. C89, and no SQL in it.\n */\n\n"
        "#ifndef $_H\n#define $_H\n\n"
        "#include <configforge/cf_serialize.h>\n\n"
        "#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n"
        "/* The columns of a row. */\nenum {\n");
    for (i = 0; i < o->items; ++i) {
        const char* type = ec_table(o)->type[o->col[i]];

        cf_sink_puts(out, "    ");
        ec_enum(o, out, i);
        cf_sink_fmt(out, " = %zu, /* %s, or CF_TYPE_NULL */\n", i,
                    (strcmp(type, "TEXT") == 0)   ? "CF_TYPE_TEXT: u.t"
                    : (strcmp(type, "REAL") == 0) ? "CF_TYPE_REAL: u.r"
                                                  : "CF_TYPE_INT: u.i");
    }
    cf_sink_fmt(out, "    %s_COLUMNS = %zu\n};\n\n", o->upper, o->items);
    ec_lines(
        o, out,
        "/* One row, in the document's order. A text is there until this returns.\n"
        "   CF_FALSE stops the reading, which is no error. */\n"
        "typedef cf_bool (*@_row)(void* ctx, const cf_value* row);\n\n"
        "/* The rows of `doc`. CF_FALSE with `err` set for a document that does not\n"
        "   read, that has not the records, or where a column is of another type; the\n"
        "   rows given before that are then not to be used. */\n");
    ec_lines(o, out,
             "cf_bool @(const cf_blob* doc, @_row row, void* ctx, cf_error* err);\n\n"
             "#ifdef __cplusplus\n}\n#endif\n\n#endif /* $_H */\n\n"
             "#ifdef $_IMPLEMENTATION\n\n#include <string.h>\n\n");
}

/* The functions that the condition calls. */
static void ec_helpers(const ec_out* o, cf_sink* out) {
    if ((o->uses & EC_NOT) != 0u) {
        ec_lines(o, out,
                 "static int @_not(int a) {\n    return (a < 0) ? a : !a;\n}\n\n");
    }
    if ((o->uses & EC_AND) != 0u) {
        ec_lines(
            o, out,
            "static int @_and(int a, int b) {\n"
            "    return (a == 0 || b == 0) ? 0 : (a < 0 || b < 0) ? -1 : 1;\n}\n\n");
    }
    if ((o->uses & EC_OR) != 0u) {
        ec_lines(o, out,
                 "static int @_or(int a, int b) {\n"
                 "    return (a > 0 || b > 0) ? 1 : (a < 0 || b < 0) ? -1 : 0;\n}\n\n");
    }
    if ((o->uses & EC_TEXT) != 0u) {
        ec_lines(o, out,
                 "/* By the bytes, the shorter first. */\n"
                 "static int @_text(const cf_text* a, const char* p, size_t n) {\n"
                 "    const size_t less = (a->n < n) ? a->n : n;\n"
                 "    const int    c    = (less != 0) ? memcmp(a->p, p, less) : 0;\n\n"
                 "    return (c != 0) ? c : (a->n > n) - (a->n < n);\n}\n\n");
    }
    if ((o->uses & EC_REAL) != 0u) {
        ec_lines(
            o, out,
            "/* An integer beside a real, exactly: a double does not hold every one. "
            "*/\n"
            "static int @_real(cf_i64 i, double r) {\n"
            "    cf_i64 whole;\n\n"
            "    if (r < -9223372036854775808.0) {\n        return 1;\n    }\n"
            "    if (r >= 9223372036854775808.0) {\n        return -1;\n    }\n"
            "    whole = (cf_i64)r;\n"
            "    if (i != whole) {\n        return (i > whole) - (i < whole);\n    }\n"
            "    return ((double)i > r) - ((double)i < r);\n}\n\n");
    }
}

static void ec_state(const ec_out* o, cf_sink* out) {
    cf_sink_fmt(out,
                "#define %s_KEPT %zu /* columns: the row's, then the condition's */\n",
                o->upper, o->cols);
    cf_sink_fmt(out, "#define %s_STEPS %zu /* names to the records */\n\n", o->upper,
                o->steps);
    ec_lines(o, out,
             "typedef struct @_state {\n"
             "    cf_value    c[$_KEPT];\n"
             "    char*       text[$_KEPT];\n"
             "    size_t      room[$_KEPT];\n"
             "    size_t      depth; /* containers that are open */\n"
             "    size_t      on;    /* and how many of them lead to the records */\n"
             "    cf_bool     found;\n"
             "    cf_bool     stopped;\n"
             "    const char* fault;\n"
             "    @_row row;\n"
             "    void*       ctx;\n"
             "    cf_arena*   ar;\n"
             "} @_state;\n\n");
}

static void ec_steps(const ec_out* o, cf_sink* out) {
    size_t i;

    ec_lines(o, out,
             "/* Whether `name` is the next one on the way. */\n"
             "static cf_bool @_step(size_t at, const char* name, size_t n) {\n"
             "    switch (at) {\n");
    for (i = 0; i < o->steps; ++i) {
        cf_sink_fmt(out, "    case %zu:\n        return n == %zu && memcmp(name, ", i,
                    o->step[i].keylen);
        ec_literal(out, o->step[i].key, o->step[i].keylen);
        cf_sink_fmt(out, ", %zu) == 0;\n", o->step[i].keylen);
    }
    cf_sink_puts(out, "    default:\n        return CF_FALSE;\n    }\n}\n\n");
    ec_lines(o, out,
             "/* The column called `name`, or $_KEPT. */\n"
             "static size_t @_column(const char* name, size_t n) {\n");
    for (i = 0; i < o->cols; ++i) {
        const char*  key = ec_table(o)->column[o->col[i]];
        const size_t len = strlen(key);

        cf_sink_fmt(out, "    if (n == %zu && memcmp(name, ", len);
        ec_literal(out, key, len);
        cf_sink_fmt(out, ", %zu) == 0) {\n        return %zu;\n    }\n", len, i);
    }
    ec_lines(o, out, "    return $_KEPT;\n}\n\n");
}

static void ec_values(const ec_out* o, cf_sink* out) {
    size_t  i;
    cf_bool real = CF_FALSE;

    ec_lines(o, out,
             "/* What each column has to be. */\nstatic const cf_type @_types[] = {");
    for (i = 0; i < o->cols; ++i) {
        const char* type = ec_table(o)->type[o->col[i]];

        real = (strcmp(type, "REAL") == 0) ? CF_TRUE : real;
        cf_sink_puts(out, (i != 0u) ? ", " : "");
        cf_sink_puts(out, (strcmp(type, "TEXT") == 0)   ? "CF_TYPE_TEXT"
                          : (strcmp(type, "REAL") == 0) ? "CF_TYPE_REAL"
                                                        : "CF_TYPE_INT");
    }
    cf_sink_puts(out, "};\n\n");
    ec_lines(o, out,
             "static cf_bool @_fault(@_state* s, const char* what) {\n"
             "    s->fault = what;\n    return CF_FALSE;\n}\n\n"
             "static cf_bool @_keep(@_state* s, size_t i, const cf_value* v,\n"
             "                      cf_bool textual) {\n"
             "    cf_value now = *v;\n\n"
             "    if (textual && v->type == CF_TYPE_TEXT &&\n"
             "        !cf_value_infer(v->u.t.p, v->u.t.n, &now)) {\n"
             "        now = *v;\n    }\n"
             "    if (now.type == CF_TYPE_BOOL) {\n");
    ec_lines(o, out, "        cf_value_int(&now, now.u.b ? 1 : 0);\n    }\n");
    if (real) {
        /* SQLite has no NaN: one that is given to it is a NULL. */
        ec_lines(o, out,
                 "    if (now.type == CF_TYPE_REAL && now.u.r != now.u.r) {\n"
                 "        cf_value_null(&now);\n    }\n");
    }
    ec_lines(o, out,
             "    if (now.type != CF_TYPE_NULL && now.type != @_types[i]) {\n"
             "        return @_fault(s, \"a column is of another type\");\n    }\n"
             "    if (now.type == CF_TYPE_TEXT) {\n"
             "        if (now.u.t.n >= s->room[i]) {\n"
             "            const size_t room = 2 * now.u.t.n + 32;\n\n"
             "            s->text[i] = (char*)cf_arena_alloc(s->ar, room);\n");
    ec_lines(o, out,
             "            s->room[i] = (s->text[i] != NULL) ? room : 0;\n"
             "            if (s->text[i] == NULL) {\n"
             "                return @_fault(s, \"out of memory\");\n"
             "            }\n        }\n"
             "        if (now.u.t.n != 0) {\n"
             "            memcpy(s->text[i], now.u.t.p, now.u.t.n);\n        }\n"
             "        s->text[i][now.u.t.n] = '\\0';\n"
             "        now.u.t.p             = s->text[i];\n    }\n"
             "    s->c[i] = now;\n    return CF_TRUE;\n}\n\n");
}

static void ec_events(const ec_out* o, cf_sink* out) {
    ec_lines(
        o, out,
        "/* The document is the first container that opens; `on` counts it too. */\n"
        "static cf_bool @_open(@_state* s, const char* name, size_t n,\n"
        "                      cf_bool table) {\n"
        "    const cf_bool in = s->on == $_STEPS + 1 && !s->found;\n"
        "    size_t        i;\n\n"
        "    if (s->depth == 0) {\n"
        "        s->on = 1;\n"
        "    } else if (in && s->depth == $_STEPS + 1) {\n"
        "        if (!table) {\n");
    ec_lines(
        o, out,
        "            return @_fault(s, \"a record is no table\");\n        }\n"
        "        for (i = 0; i < $_KEPT; ++i) {\n"
        "            cf_value_null(&s->c[i]);\n        }\n"
        "    } else if (in && s->depth == $_STEPS + 2) {\n"
        "        if (name != NULL && @_column(name, n) != $_KEPT) {\n"
        "            return @_fault(s, \"a column is a table or an array\");\n"
        "        }\n"
        "    } else if (!in && !s->found && s->on == s->depth && name != NULL &&\n");
    ec_lines(o, out,
             "               @_step(s->on - 1, name, n)) {\n"
             "        ++s->on;\n    }\n"
             "    ++s->depth;\n    return CF_TRUE;\n}\n\n");
    ec_lines(
        o, out,
        "static cf_bool @_table(void* ctx, const char* name, size_t n) {\n"
        "    return @_open((@_state*)ctx, name, n, CF_TRUE);\n}\n\n"
        "static cf_bool @_array(void* ctx, const char* name, size_t n) {\n"
        "    return @_open((@_state*)ctx, name, n, CF_FALSE);\n}\n\n"
        "static cf_bool @_scalar(void* ctx, const char* name, size_t n,\n"
        "                        const cf_value* v, cf_bool textual, const cf_loc* at) "
        "{\n"
        "    @_state* s = (@_state*)ctx;\n");
    ec_lines(
        o, out,
        "    size_t i;\n\n"
        "    (void)at;\n"
        "    if (s->found || s->on != $_STEPS + 1) {\n        return CF_TRUE;\n    }\n"
        "    if (s->depth == $_STEPS + 1) {\n"
        "        return @_fault(s, \"a record is no table\");\n    }\n"
        "    if (s->depth != $_STEPS + 2 || name == NULL) {\n"
        "        return CF_TRUE;\n    }\n"
        "    i = @_column(name, n);\n"
        "    return i == $_KEPT || @_keep(s, i, v, textual);\n}\n\n");
}

static void ec_ends(const ec_out* o, cf_sink* out) {
    ec_lines(o, out,
             "static cf_bool @_end(void* ctx) {\n"
             "    @_state* s = (@_state*)ctx;\n\n"
             "    --s->depth;\n"
             "    if (s->found) {\n        return CF_TRUE;\n    }\n"
             "    if (s->on == $_STEPS + 1 && s->depth == $_STEPS + 1) {\n");
    ec_lines(o, out,
             (o->p->where != NULL)
                 ? "        if (@_where(s->c) == 1 && !s->row(s->ctx, s->c)) {\n"
                 : "        if (!s->row(s->ctx, s->c)) {\n");
    ec_lines(
        o, out,
        "            s->stopped = CF_TRUE;\n            return CF_FALSE;\n        }\n"
        "    } else if (s->depth < s->on) {\n"
        "        s->found = s->on == $_STEPS + 1;\n"
        "        s->on    = s->depth;\n"
        "    } else {\n        /* beside the way */\n    }\n"
        "    return CF_TRUE;\n}\n\n"
        "static char* @_room(void* ctx, size_t n) {\n"
        "    return (char*)cf_arena_alloc(((@_state*)ctx)->ar, n);\n}\n\n"
        "static void* @_work(void* ctx, size_t n) {\n");
    ec_lines(o, out, "    return cf_arena_alloc(((@_state*)ctx)->ar, n);\n}\n\n");
}

static void ec_function(const ec_out* o, cf_sink* out) {
    ec_lines(o, out,
             "cf_bool @(const cf_blob* doc, @_row row, void* ctx, cf_error* err) {\n"
             "    const cf_codec* codec = cf_codec_by_name(");
    ec_literal(out, o->format, strlen(o->format));
    ec_lines(
        o, out,
        ");\n    @_state s;\n    cf_doc_sink sink;\n    cf_bool ok;\n\n"
        "    if (codec == NULL || doc == NULL || row == NULL) {\n"
        "        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,\n"
        "                            \"@: no reader in this build, or no document\");\n"
        "    }\n"
        "    memset(&s, 0, sizeof s);\n    memset(&sink, 0, sizeof sink);\n"
        "    s.row = row;\n    s.ctx = ctx;\n    s.ar  = cf_arena_new(NULL, 0);\n"
        "    if (s.ar == NULL) {\n");
    ec_lines(o, out,
             "        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, \"out of "
             "memory\");\n"
             "    }\n"
             "    sink.size         = sizeof sink;\n"
             "    sink.begin_table  = @_table;\n    sink.begin_array  = @_array;\n"
             "    sink.scalar       = @_scalar;\n    sink.end          = @_end;\n"
             "    sink.ctx          = &s;\n"
             "    sink.reserve_text = @_room;\n    sink.reserve_work = @_work;\n");
    ec_lines(o, out,
             "    ok = cf_codec_decode(codec, doc, &sink, err);\n"
             "    if (s.stopped) {\n"
             "        cf_error_clear(err);\n        ok = CF_TRUE;\n"
             "    } else if (s.fault != NULL) {\n"
             "        ok = cf_error_set(err, CF_E_SOURCE, NULL, doc->name, \"@: %s\", "
             "s.fault);\n"
             "    } else if (ok && !s.found) {\n"
             "        ok = cf_error_set(err, CF_E_SOURCE, NULL, doc->name,\n"
             "                          \"@: the records are not there\");\n");
    ec_lines(o, out,
             "    } else {\n        /* the reader's own */\n    }\n"
             "    cf_arena_free(s.ar);\n    return ok;\n}\n\n"
             "#endif /* $_IMPLEMENTATION */\n");
}

static void ec_file(ec_out* o, cf_sink* out) {
    cf_sink none;

    ec_header(o, out);
    if (o->p->where != NULL) {
        /* Written once for what it calls, which stands before it. */
        cf_sink_init(&none, NULL, 0);
        ec_condition(o, &none, o->p->where);
        ec_helpers(o, out);
        ec_lines(o, out,
                 "/* 1, 0, or -1 where a NULL leaves it open. */\n"
                 "static int @_where(const cf_value* c) {\n    return ");
        ec_condition(o, out, o->p->where);
        cf_sink_puts(out, ";\n}\n\n");
    }
    ec_state(o, out);
    ec_steps(o, out);
    ec_values(o, out);
    ec_events(o, out);
    ec_ends(o, out);
    ec_function(o, out);
}

char* q_emit_c(const q_plan* p, const char* name, char* err, size_t cap) {
    static ec_out o;
    static char   keys[1024];
    char          format[24];
    cf_sink       s;
    char*         text;

    memset(&o, 0, sizeof o);
    o.p    = p;
    o.name = name;
    o.err  = err;
    o.cap  = cap;
    ec_ask(&o, format, sizeof format, keys, sizeof keys);
    if (o.failed) {
        return NULL;
    }
    cf_sink_init(&s, NULL, 0);
    ec_file(&o, &s);
    if (o.failed) {
        return NULL;
    }
    text = (char*)malloc(s.len + 1u);
    if (text == NULL) {
        (void)cf_fmt(err, cap, "no room for the C file");
        return NULL;
    }
    cf_sink_init(&s, text, s.len + 1u);
    ec_file(&o, &s);
    cf_sink_terminate(&s);
    return text;
}
