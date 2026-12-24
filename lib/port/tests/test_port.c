/*
 * test_port.c - portability layer conformance tests.
 *
 * Compiled as C89. Run under several locales; output must be identical.
 */

#include "configforge/cf_port.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>

#include "cf_test.h"

/* ---------------------------------------------------------------- */

static void test_ascii_case(void) {
    /* The Turkish-I hazard. With <ctype.h> in a tr_TR locale,
       toupper('i') is U+0130 and tolower('I') is U+0131. These must
       not depend on the locale at all. */
    check(cf_to_upper('i') == 'I', "ascii upper i");
    check(cf_to_lower('I') == 'i', "ascii lower I");
    check(cf_to_upper('z') == 'Z', "ascii upper z");
    check(cf_to_lower(0xE7) == 0xE7, "non-ascii byte untouched");
    check(cf_is_digit('7'), "is_digit 7");
    check(!cf_is_digit(0xB2), "superscript two is not a digit");
}

static void test_compare(void) {
    check(cf_cmp_bytes("a", 1, "b", 1) < 0, "a < b");
    check(cf_cmp_bytes("ab", 2, "a", 1) > 0, "ab > a");
    check(cf_cmp_bytes("a", 1, "a", 1) == 0, "a == a");
    check(cf_cmp_ascii_ci("Server.Port", 11, "server.port", 11) == 0,
          "case-insensitive compare");
}

static void test_fmt(void) {
    static const char unknown[] = "%d %q %s %d";
    static const char wide[]    = "%lf %s";
    char              buf[64];
    size_t            n;

    n = cf_fmt(buf, sizeof buf, "port=%d host=%s", 8080, "localhost");
    check_text(buf, "port=8080 host=localhost", "fmt basic");
    check(n == 24, "fmt returns length");

    cf_fmt(buf, sizeof buf, "%I", CF_I64_MIN);
    check_text(buf, "-9223372036854775808", "fmt i64 min");

    cf_fmt(buf, sizeof buf, "%ld %li %lu.", LONG_MIN + 1, -2L, ULONG_MAX);
    check(strncmp(buf, "-", 1) == 0 && strstr(buf, " -2 ") != NULL &&
              strchr(buf, '%') == NULL && buf[strlen(buf) - 1] == '.',
          "a long is read as one");
    /* What follows a conversion it does not have is not read either. */
    cf_fmt(buf, sizeof buf, unknown, 7, 1, "x", 2);
    check(strcmp(buf, "7 %q %s %d") == 0, "an unknown conversion ends the reading");
    cf_fmt(buf, sizeof buf, wide, 1.0, "x");
    check(strcmp(buf, "%lf %s") == 0, "and one with a length");

    cf_fmt(buf, sizeof buf, "100%%");
    check_text(buf, "100%", "fmt percent");

    cf_fmt(buf, sizeof buf, "%s", (const char*)0);
    check_text(buf, "(null)", "fmt null string");

    /* Truncation must terminate and still report the full length. */
    n = cf_fmt(buf, 6, "abcdefghij");
    check(n == 10, "fmt reports untruncated length");
    check_text(buf, "abcde", "fmt truncates and terminates");

    n = cf_fmt_append(buf, sizeof buf, 0, "a=%d", 1);
    n = cf_fmt_append(buf, sizeof buf, n, " b=%d", 2);
    check_text(buf, "a=1 b=2", "fmt append");
}

static void test_hex(void) {
    char   buf[(sizeof(unsigned int) * CHAR_BIT + 3) / 4 + 2];
    char*  end;
    size_t n;

    n = cf_fmt(buf, sizeof buf, "%x", 0u);
    check(n == 1, "hex zero length");
    check_text(buf, "0", "hex zero digit");
    n = cf_fmt(buf, sizeof buf, "%x", 0x10afu);
    check(n == 4, "hex mixed length");
    check_text(buf, "10af", "hex lowercase and interior zero");
    n = cf_fmt(buf, sizeof buf, "%x", UINT_MAX);
    check(n == strlen(buf) && n < sizeof buf - 1, "hex maximum fits");
    check(strtoul(buf, &end, 16) == (unsigned long)UINT_MAX && end == buf + n,
          "hex maximum round trips");
    buf[2] = '!';
    n      = cf_fmt(buf, 2, "%x", UINT_MAX);
    check(n > 1, "hex truncate reports full length");
    check(buf[0] != '\0' && buf[1] == '\0' && buf[2] == '!',
          "hex truncate terminates and preserves the next byte");
}

/* ---------------------------------------------------------------- */

int main(int argc, char** argv) {
    const char* want = (argc > 1) ? argv[1] : "C";
    const char* got;

    got = setlocale(LC_ALL, want);
    printf("locale requested=%s active=%s\n", want, got ? got : "(unavailable)");
    printf("build: %s\n", cf_port_description());

    test_ascii_case();
    test_compare();
    test_fmt();
    test_hex();

    return cf_test_done();
}
