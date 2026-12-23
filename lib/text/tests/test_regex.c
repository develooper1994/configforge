/*
 * test_regex.c - the schema's pattern (Y-39-m, D-218): every construct, what
 * is refused and at which column, and the budget. C89.
 */

#include <configforge/cf_alloc.h>
#include <configforge/cf_build_options.h>
#include <configforge/cf_error.h>
#include <configforge/cf_text.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_PATTERN

/* `want`: 1 a match, 0 none, and below 0 refused at the column -want. */
static const struct {
    const char* pattern;
    const char* text;
    int         want;
} rows[] = {{"", "", 1},
            {"", "x", 1},
            {"abc", "xabcx", 1},
            {"abc", "ab", 0},
            {"^abc", "xabc", 0},
            {"^abc", "abcx", 1},
            {"abc$", "xabc", 1},
            {"abc$", "abcx", 0},
            {"^abc$", "abc", 1},
            {"^$", "", 1},
            {"^$", "a", 0},
            {"$a", "a", 0},
            {"a^b", "ab", 0},
            {"a.c", "abc", 1},
            {"a.c", "a\nc", 0},
            {"^.$", "\xc3\xa7", 1},
            {"^..$", "\xc3\xa7", 0},
            {"^.$", "\xff", 1},
            {"^\\xff$", "\xff", 0},
            {"^a*$", "", 1},
            {"^a*$", "aaaa", 1},
            {"^a*$", "aab", 0},
            {"^a+$", "", 0},
            {"^a+$", "aaa", 1},
            {"^a?b$", "b", 1},
            {"^a?b$", "ab", 1},
            {"^a?b$", "aab", 0},
            {"^a+?$", "aa", 1},
            {"^a{3}$", "aaa", 1},
            {"^a{3}$", "aa", 0},
            {"^a{3}$", "aaaa", 0},
            {"^a{2,}$", "a", 0},
            {"^a{2,}$", "aaaaa", 1},
            {"^a{1,3}$", "aaa", 1},
            {"^a{1,3}$", "aaaa", 0},
            {"^a{0,2}b$", "b", 1},
            {"^a{0}b$", "b", 1},
            {"^a{0}b$", "ab", 0},
            {"^(ab){2}$", "abab", 1},
            {"^(ab){2}$", "aba", 0},
            {"^(a|bc)+$", "abca", 1},
            {"^(a|bc)+$", "ab", 0},
            {"^(a|b|c)$", "c", 1},
            {"^(a|b|c)$", "d", 0},
            {"^a|b$", "ax", 1},
            {"^a|b$", "xb", 1},
            {"^a|b$", "xbx", 0},
            {"^(|a)$", "", 1},
            {"^(a|)$", "a", 1},
            {"^(|a)+$", "aaa", 1},
            {"^(a*)*$", "aaa", 1},
            {"^((a|b){2}c)+$", "abcbac", 1},
            {"^((a|b){2}c)+$", "abcbc", 0},
            {"^(?:ab)+$", "abab", 1},
            {"^[a-z]+$", "abc", 1},
            {"^[a-z]+$", "aB1", 0},
            {"^[^a-z]$", "B", 1},
            {"^[^a-z]$", "b", 0},
            {"^[]$", "a", 0},
            {"^[^]$", "a", 1},
            {"^[a-]+$", "a-", 1},
            {"^[.*+]+$", "*.+", 1},
            {"^[\\d-a]+$", "4-a", 1},
            {"^[a-\\d]+$", "4-a", 1},
            {"^[\\]\\\\]+$", "]\\", 1},
            {"^[\\D]$", "a", 1},
            {"^[\\D]$", "1", 0},
            {"^[\\W\\d]+$", "-1", 1},
            {"^[\\W\\d]+$", "a", 0},
            {"^[\xc3\xa0-\xc3\xbf]$", "\xc3\xa7", 1},
            {"^\\d+$", "0129", 1},
            {"^\\d+$", "\xd9\xa1", 0},
            {"^\\D$", "x", 1},
            {"^\\w+$", "a_Z9", 1},
            {"^\\w+$", "a-b", 0},
            {"^\\W$", "-", 1},
            {"^\\s$", "\xc2\xa0", 1},
            {"^\\s$", "\t", 1},
            {"^\\S$", " ", 0},
            {"^\\t\\n\\v\\f\\r$", "\t\n\v\f\r", 1},
            {"^\\.\\/\\-$", "./-", 1},
            {"^\\x41\\u0042\\u{43}$", "ABC", 1},
            {"^\\ud83d\\ude00$", "\xf0\x9f\x98\x80", 1},
            {"^\\u{1F600}$", "\xf0\x9f\x98\x80", 1},
            {"^([0-9]{1,3}\\.){3}[0-9]{1,3}$", "10.0.0.1", 1},
            {"^([0-9]{1,3}\\.){3}[0-9]{1,3}$", "10.0.0", 0},
            {"\\1", "", -1},
            {"(a)\\1", "", -4},
            {"\\k", "", -1},
            {"a\\b", "", -2},
            {"\\pL", "", -1},
            {"\\q", "", -1},
            {"\\0", "", -1},
            {"a\\", "", -2},
            {"\\xg0", "", -1},
            {"\\u12", "", -1},
            {"\\ud83d", "", -1},
            {"\\u{110000}", "", -1},
            {"\\u{}", "", -1},
            {"(?=a)", "", -1},
            {"a(?!b)", "", -2},
            {"(?<=a)", "", -1},
            {"(?<n>a)", "", -1},
            {"(a", "", -1},
            {"\xc3\xa7(a", "", -2},
            {"a)", "", -2},
            {"[a", "", -1},
            {"[b-a]", "", -2},
            {"a]", "", -2},
            {"a}", "", -2},
            {"*a", "", -1},
            {"a|*", "", -3},
            {"(*a)", "", -2},
            {"^*", "", -2},
            {"a**", "", -3},
            {"a{", "", -2},
            {"a{x}", "", -2},
            {"a{,3}", "", -2},
            {"a{3,1}", "", -2},
            {"a{1001}", "", -3},
            {"((a{1000}){1000}){1000}", "", -11}};

static void test_rows(void) {
    size_t i;

    for (i = 0; i < sizeof rows / sizeof rows[0]; ++i) {
        cf_error        err = CF_ERROR_INIT;
        cf_arena*       ar  = cf_arena_new(NULL, 0);
        const cf_regex* r   = cf_regex_compile(ar, rows[i].pattern, &err);
        cf_bool         ok;

        if (rows[i].want < 0) {
            char at[32];

            (void)cf_fmt(at, sizeof at, " at column %d", -rows[i].want);
            ok = (r == NULL && err.code == CF_E_DEFINITION &&
                  strlen(err.message) > strlen(at) &&
                  strcmp(err.message + strlen(err.message) - strlen(at), at) == 0)
                     ? CF_TRUE
                     : CF_FALSE;
        } else {
            ok = (r != NULL && cf_regex_match(r, rows[i].text, strlen(rows[i].text), 0,
                                              ar) == rows[i].want)
                     ? CF_TRUE
                     : CF_FALSE;
        }
        check(ok, rows[i].pattern);
        if (!ok) {
            printf("  '%s' over '%s': %s\n", rows[i].pattern, rows[i].text,
                   err.message);
        }
        cf_arena_free(ar);
    }
}

/* Patterns a backtracking engine takes for ever over: in the budget here. */
static void test_budget(void) {
    static const char* const hard[] = {"(a*)*b", "(a+)+$b", "(a|a)*b", "(a|aa)+c"};
    static char              text[10000];
    cf_arena*                ar = cf_arena_new(NULL, 0);
    size_t                   i;

    (void)memset(text, 'a', sizeof text);
    for (i = 0; i < sizeof hard / sizeof hard[0]; ++i) {
        const cf_regex* r = cf_regex_compile(ar, hard[i], NULL);

        check(r != NULL &&
                  cf_regex_match(r, text, sizeof text, 1000000ul, ar) == CF_REGEX_NONE,
              hard[i]);
        check(r != NULL &&
                  cf_regex_match(r, text, sizeof text, 100ul, ar) == CF_REGEX_STEPS,
              "a budget of 100 is passed");
    }
    cf_arena_free(ar);
}

/* A NUL is a character of the text; groups deeper than the engine keeps are
   refused, and so is a match and a pattern with no room. */
static void test_edges(void) {
    char            deep[65];
    char            room[600];
    cf_error        err = CF_ERROR_INIT;
    cf_arena*       ar  = cf_arena_new(NULL, 0);
    const cf_regex* r   = cf_regex_compile(ar, "^a\\x00b$", &err);

    check(r != NULL && cf_regex_match(r, "a\0b", 3, 0, ar) == CF_REGEX_MATCH,
          "a NUL in the text");
    (void)memset(deep, '(', 32);
    (void)memset(deep + 32, ')', 32);
    deep[64] = '\0';
    check(cf_regex_compile(ar, deep, &err) == NULL && err.code == CF_E_DEFINITION,
          "groups 32 deep");
    r = cf_regex_compile(ar, "(a|b){500}", &err);
    cf_error_clear(&err);
    check(r != NULL &&
              cf_regex_match(r, "a", 1, 0, cf_arena_fixed(room, sizeof room)) ==
                  CF_REGEX_MEMORY,
          "a match with no room");
    check(cf_regex_compile(cf_arena_fixed(room, sizeof room), "(a|b){500}", &err) ==
                  NULL &&
              err.code == CF_E_MEMORY,
          "a pattern with no room");
    cf_arena_free(ar);
}

int main(void) {
    test_rows();
    test_budget();
    test_edges();
    return cf_test_done();
}

#else

int main(void) {
    cf_error  err = CF_ERROR_INIT;
    cf_arena* ar  = cf_arena_new(NULL, 0);

    check(cf_regex_compile(ar, "a", &err) == NULL && err.code == CF_E_CAPABILITY,
          "no pattern in this build");
    cf_arena_free(ar);
    printf("skipped: no pattern\n");
    return cf_test_done();
}

#endif
