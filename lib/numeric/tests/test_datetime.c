/*
 * test_datetime.c - dates and times as text and as seconds (D-326).
 */

#include "configforge/cf_numeric.h"

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

/* `in` is read, and written as `want`; its parts are `has`. */
static void reads(const char* in, const char* want, unsigned has) {
    char        buf[CF_DATETIME_TEXT_MAX];
    const char* why = "unset";
    cf_datetime d;

    check(cf_datetime_parse(in, strlen(in), &d, &why), in);
    check(why == NULL, "no reason for a text that is read");
    check(d.has == has, in);
    check(cf_datetime_format(&d, buf, sizeof buf) == strlen(want), in);
    check_text(buf, want, in);
}

static void refuses(const char* in, const char* words) {
    const char* why = NULL;
    cf_datetime d;

    memset(&d, 7, sizeof d);
    check(!cf_datetime_parse(in, strlen(in), &d, &why), in);
    check(why != NULL && strstr(why, words) != NULL, in);
    check(d.year == 0x07070707, "a refusal leaves the place as it was");
}

#define DATE CF_DATETIME_DATE
#define TIME CF_DATETIME_TIME
#define OFFSET CF_DATETIME_OFFSET

static void test_texts(void) {
    reads("2026-12-27T10:20:30Z", "2026-12-27T10:20:30Z", DATE | TIME | OFFSET);
    reads("2026-12-27t10:20:30z", "2026-12-27T10:20:30Z", DATE | TIME | OFFSET);
    reads("2026-12-27 10:20", "2026-12-27T10:20:00", DATE | TIME);
    reads("2026-12-27T10:20:30.5+03:00", "2026-12-27T10:20:30.5+03:00",
          DATE | TIME | OFFSET);
    reads("2026-12-27T10:20:30.120-03:30", "2026-12-27T10:20:30.12-03:30",
          DATE | TIME | OFFSET);
    reads("2026-12-27T10:20:30-00:00", "2026-12-27T10:20:30-00:00",
          DATE | TIME | OFFSET | CF_DATETIME_NO_ZONE);
    reads("2026-12-27T10:20:30+00:00", "2026-12-27T10:20:30Z", DATE | TIME | OFFSET);
    reads("2026-12-27", "2026-12-27", DATE);
    reads("07:32", "07:32:00", TIME);
    reads("23:59:60.000000001", "23:59:60.000000001", TIME);
    reads("00:00:00.9999999999", "00:00:00.999999999", TIME);
    reads("0000-02-29", "0000-02-29", DATE);
    reads("2000-02-29", "2000-02-29", DATE);
    refuses("1900-02-29", "out of range");
    refuses("2026-02-30", "out of range");
    refuses("2026-13-01", "out of range");
    refuses("2026-00-01", "out of range");
    refuses("2026-01-00", "out of range");
    refuses("2026-1-01", "not a time");
    refuses("", "not a time");
    refuses("24:00", "not a time");
    refuses("2026-12-27T", "the time is malformed");
    refuses("2026-12-27T10", "the time is malformed");
    refuses("2026-12-27T10:60", "the time is malformed");
    refuses("2026-12-27T10:20:61", "the time is malformed");
    refuses("2026-12-27T10:20:30.", "the time is malformed");
    refuses("2026-12-27T10:20:30+3", "the offset is malformed");
    refuses("2026-12-27T10:20:30+0300", "the offset is malformed");
    refuses("2026-12-27T10:20:30+24:00", "the offset is out of range");
    refuses("2026-12-27T10:20:30+03:60", "the offset is out of range");
    refuses("2026-12-27T10:20:30ZZ", "malformed date or time");
    refuses("2026-12-27 ", "malformed date or time");
    refuses(" 2026-12-27", "not a time");
    refuses("10:20:30Z", "malformed date or time");
}

/* Every length of a text, with nothing behind it that may be read. */
static void test_cut(void) {
    static const char text[] = "2026-12-27T10:20:30.5+03:00";
    char              room[sizeof text];
    size_t            n;
    unsigned          good = 0;

    for (n = 0; n < sizeof text; ++n) {
        cf_datetime d;

        memset(room, '9', sizeof room);
        memcpy(room, text, n);
        good += cf_datetime_parse(room, n, &d, NULL) ? 1u : 0u;
    }
    /* The date, HH:MM, :SS, the fraction and the offset. */
    check(good == 5u, "five of them are whole");
}

static void seconds(const char* in, cf_i64 want) {
    cf_datetime d;
    cf_i64      got = 0;

    check(cf_datetime_parse(in, strlen(in), &d, NULL) && cf_datetime_to_unix(&d, &got),
          in);
    check(got == want, in);
}

static void test_seconds(void) {
    char        buf[CF_DATETIME_TEXT_MAX];
    cf_datetime d;
    cf_i64      at = 5;
    cf_i64      day;
    unsigned    bad = 0;

    seconds("1970-01-01T00:00:00Z", 0);
    seconds("1969-12-31T23:59:59Z", -1);
    seconds("2001-01-01T00:00:00Z", 978307200);
    seconds("2026-12-27T10:20:30+03:00", 1798356030);
    seconds("2016-12-31T23:59:60Z", 1483228800);
    check(cf_datetime_parse("2026-12-27T10:20", 16u, &d, NULL) &&
              !cf_datetime_to_unix(&d, &at) && at == 5,
          "without an offset it is no instant");
    check(cf_datetime_parse("2026-12-27", 10u, &d, NULL) &&
              !cf_datetime_to_unix(&d, &at),
          "nor is a date");
    /* Every day there is, there and back, one after the other. */
    for (day = -719528; day <= 2932896; ++day) {
        const int year = d.year, month = d.month, dom = d.day;

        if (!cf_datetime_from_unix((day * 86400) + 86399, 5u, &d) ||
            !cf_datetime_to_unix(&d, &at) || at != (day * 86400) + 86399 ||
            d.hour != 23 || d.second != 59 || d.nanosecond != 5u) {
            ++bad;
        }
        if (day != -719528 &&
            !(d.day == dom + 1 || (d.day == 1 && d.month == month + 1) ||
              (d.day == 1 && d.month == 1 && month == 12 && d.year == year + 1))) {
            ++bad;
        }
    }
    check(bad == 0u, "every day of ten thousand years");
    check(d.year == 9999 && d.month == 12 && d.day == 31, "and the last");
    check(!cf_datetime_from_unix((cf_i64)2932897 * 86400, 0u, &d), "past the last");
    check(!cf_datetime_from_unix(((cf_i64)-719528 * 86400) - 1, 0u, &d),
          "before the first");
    check(!cf_datetime_from_unix(CF_I64_MIN, 0u, &d) &&
              !cf_datetime_from_unix(CF_I64_MAX, 0u, &d),
          "far away");
    check(!cf_datetime_from_unix(0, 1000000000u, &d), "a second of nanoseconds");
    check(cf_datetime_from_unix(-(cf_i64)719528 * 86400, 0u, &d) &&
              cf_datetime_format(&d, buf, sizeof buf) == 20u,
          "the first");
    check_text(buf, "0000-01-01T00:00:00Z", "the first");
}

static void test_edges(void) {
    char        buf[CF_DATETIME_TEXT_MAX];
    cf_datetime d;
    cf_i64      at;

    check(!cf_datetime_parse(NULL, 0u, &d, NULL) &&
              !cf_datetime_parse("07:32", 5u, NULL, NULL) &&
              !cf_datetime_to_unix(NULL, &at) && !cf_datetime_from_unix(0, 0u, NULL) &&
              cf_datetime_format(NULL, buf, sizeof buf) == 0u,
          "nothing to read or to write to");
    check(cf_datetime_from_unix(0, 0u, &d), "an instant");
    check(!cf_datetime_to_unix(&d, NULL), "and no place for it");
    check(cf_datetime_format(&d, buf, 20u) == 0u && buf[0] == '\0', "a byte short");
    check(cf_datetime_format(&d, buf, 21u) == 20u, "and just enough");
    check(cf_datetime_format(&d, NULL, 0u) == 0u, "no room at all");
    d.month = 13;
    check(cf_datetime_format(&d, buf, sizeof buf) == 0u &&
              !cf_datetime_to_unix(&d, &at),
          "a month of a program's own that is none");
    d.month  = 1;
    d.offset = 1440;
    check(cf_datetime_format(&d, buf, sizeof buf) == 0u, "an offset of a day");
    d.offset = 0;
    d.has    = CF_DATETIME_TIME | CF_DATETIME_OFFSET;
    check(cf_datetime_format(&d, buf, sizeof buf) == 0u, "an offset without a date");
    d.has = 0;
    check(cf_datetime_format(&d, buf, sizeof buf) == 0u, "nothing");
}

int main(void) {
    test_texts();
    test_cut();
    test_seconds();
    test_edges();
    return cf_test_done();
}
