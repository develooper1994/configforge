/*
 * datetime.c - a date, a time of the day, or both, as text and as seconds (D-326).
 *
 * One grammar for every reader: RFC 3339's, and what TOML takes beside it. Whole
 * numbers alone, no locale, no time zone table and no call of the platform: strptime
 * takes the thirtieth of February, has no fraction of a second, and is not everywhere.
 * The calendar is the Gregorian one for every year, as RFC 3339 has it.
 */

#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"

#include <string.h>

#define DAY 86400

/* The number that the `n` digits at `p` are, or -1. */
static int digits_at(const char* p, size_t left, size_t n) {
    int    v = 0;
    size_t i;

    if (left < n) {
        return -1;
    }
    for (i = 0; i < n; ++i) {
        if (!cf_is_digit((unsigned char)p[i])) {
            return -1;
        }
        v = (v * 10) + (p[i] - '0');
    }
    return v;
}

static cf_bool leap(int year) {
    return ((((year % 4) == 0) && ((year % 100) != 0)) || ((year % 400) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool date_holds(int year, int month, int day) {
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int              last;

    if ((year < 0) || (year > 9999) || (month < 1) || (month > 12)) {
        return CF_FALSE;
    }
    last = days[month - 1];
    if ((month == 2) && leap(year)) {
        ++last;
    }
    return ((day >= 1) && (day <= last)) ? CF_TRUE : CF_FALSE;
}

/* HH:MM, HH:MM:SS or HH:MM:SS.f at `p`: its bytes, or 0. */
static size_t time_at(const char* p, size_t left, cf_datetime* d) {
    size_t at = 5;
    cf_u32 part;

    d->hour   = digits_at(p, left, 2);
    d->minute = ((left >= 5u) && (p[2] == ':')) ? digits_at(&p[3], left - 3u, 2) : -1;
    if ((d->hour < 0) || (d->hour > 23) || (d->minute < 0) || (d->minute > 59)) {
        return 0;
    }
    if ((left <= at) || (p[at] != ':')) {
        return at;
    }
    d->second = digits_at(&p[6], left - 6u, 2);
    if ((d->second < 0) || (d->second > 60)) {
        return 0;
    }
    at = 8;
    if ((left > at) && (p[at] == '.')) {
        ++at;
        if ((left <= at) || !cf_is_digit((unsigned char)p[at])) {
            return 0;
        }
        /* What is finer than a nanosecond is cut, as TOML asks. */
        part = 100000000u;
        while ((left > at) && cf_is_digit((unsigned char)p[at])) {
            d->nanosecond += part * (cf_u32)(p[at] - '0');
            part /= 10u;
            ++at;
        }
    }
    return at;
}

/* Z, +HH:MM or -HH:MM at `p`: its bytes, 0 for none there, and the reason for one that
   is wrong. */
static size_t offset_at(const char* p, size_t left, cf_datetime* d, const char** why) {
    int hours;
    int minutes;

    if ((left != 0u) && ((p[0] == 'Z') || (p[0] == 'z'))) {
        d->has |= CF_DATETIME_OFFSET;
        return 1;
    }
    if ((left == 0u) || ((p[0] != '+') && (p[0] != '-'))) {
        return 0;
    }
    hours = digits_at(&p[1], left - 1u, 2);
    if ((hours < 0) || (left < 6u) || (p[3] != ':')) {
        *why = "not a date-time: the offset is malformed";
        return 0;
    }
    minutes = digits_at(&p[4], left - 4u, 2);
    if ((hours > 23) || (minutes < 0) || (minutes > 59)) {
        *why = "not a date-time: the offset is out of range";
        return 0;
    }
    d->has |= CF_DATETIME_OFFSET;
    d->offset = (hours * 60) + minutes;
    if (p[0] == '-') {
        if (d->offset == 0) {
            d->has |= CF_DATETIME_NO_ZONE;
        }
        d->offset = -d->offset;
    }
    return 6;
}

size_t cfi_datetime_read(const char* p, size_t n, cf_datetime* out, const char** why) {
    size_t at = 0;
    size_t len;

    (void)memset(out, 0, sizeof *out);
    *why = NULL;
    if ((n >= 10u) && (digits_at(p, n, 4) >= 0) && (p[4] == '-') && (p[7] == '-')) {
        out->has   = CF_DATETIME_DATE;
        out->year  = digits_at(p, n, 4);
        out->month = digits_at(&p[5], 2u, 2);
        out->day   = digits_at(&p[8], 2u, 2);
        if (!date_holds(out->year, out->month, out->day)) {
            *why = "not a date: the month or the day is out of range";
            return 0;
        }
        at = 10;
        /* A space is the delimiter only when a time follows it. */
        if ((n <= at) || ((p[at] != 'T') && (p[at] != 't') &&
                          ((p[at] != ' ') || (n < 14u) || (p[13] != ':') ||
                           (digits_at(&p[11], n - 11u, 2) < 0)))) {
            return at;
        }
        ++at;
    }
    len = time_at(&p[at], n - at, out);
    if (len == 0u) {
        *why = (at != 0u) ? "not a date-time: the time is malformed"
                          : "not a time: HH:MM or HH:MM:SS";
        return 0;
    }
    out->has |= CF_DATETIME_TIME;
    if (at != 0u) {
        len += offset_at(&p[at + len], n - at - len, out, why);
    }
    return (*why == NULL) ? (at + len) : 0u;
}

cf_bool cf_datetime_parse(const char* s, size_t n, cf_datetime* out,
                          const char** reason) {
    cf_datetime d;
    const char* why  = NULL;
    size_t      used = 0;

    if ((s != NULL) && (out != NULL)) {
        used = cfi_datetime_read(s, n, &d, &why);
        if ((used != 0u) && (used != n)) {
            used = 0;
            why  = "malformed date or time";
        }
        if (used != 0u) {
            *out = d;
        }
    }
    if (reason != NULL) {
        *reason = why;
    }
    return (used != 0u) ? CF_TRUE : CF_FALSE;
}

/* Whether each part that is there is one that a text could have said. */
static cf_bool datetime_holds(const cf_datetime* d) {
    const cf_bool date = ((d->has & CF_DATETIME_DATE) != 0u) ? CF_TRUE : CF_FALSE;
    const cf_bool time = ((d->has & CF_DATETIME_TIME) != 0u) ? CF_TRUE : CF_FALSE;

    if (!date && !time) {
        return CF_FALSE;
    }
    if (date && !date_holds(d->year, d->month, d->day)) {
        return CF_FALSE;
    }
    if (time &&
        ((d->hour < 0) || (d->hour > 23) || (d->minute < 0) || (d->minute > 59) ||
         (d->second < 0) || (d->second > 60) || (d->nanosecond > 999999999u))) {
        return CF_FALSE;
    }
    if ((d->has & CF_DATETIME_OFFSET) == 0u) {
        return CF_TRUE;
    }
    return (date && time && (d->offset > -1440) && (d->offset < 1440)) ? CF_TRUE
                                                                       : CF_FALSE;
}

/* `n` digits of `v`, zeros before it, and a mark in front where there is one. */
static size_t put(char* t, size_t at, char mark, cf_u32 v, size_t n) {
    cf_u32 left = v;
    size_t i    = n;

    if (mark != '\0') {
        t[at] = mark;
        ++at;
    }
    while (i != 0u) {
        --i;
        t[at + i] = (char)('0' + (int)(left % 10u));
        left /= 10u;
    }
    return at + n;
}

size_t cf_datetime_format(const cf_datetime* d, char* buf, size_t cap) {
    char   t[CF_DATETIME_TEXT_MAX];
    size_t n = 0;

    if ((buf != NULL) && (cap != 0u)) {
        buf[0] = '\0';
    }
    if ((d == NULL) || !datetime_holds(d)) {
        return 0;
    }
    if ((d->has & CF_DATETIME_DATE) != 0u) {
        n = put(t, n, '\0', (cf_u32)d->year, 4);
        n = put(t, n, '-', (cf_u32)d->month, 2);
        n = put(t, n, '-', (cf_u32)d->day, 2);
    }
    if ((d->has & CF_DATETIME_TIME) != 0u) {
        n = put(t, n, (n != 0u) ? 'T' : '\0', (cf_u32)d->hour, 2);
        n = put(t, n, ':', (cf_u32)d->minute, 2);
        n = put(t, n, ':', (cf_u32)d->second, 2);
        if (d->nanosecond != 0u) {
            n = put(t, n, '.', d->nanosecond, 9);
            while (t[n - 1u] == '0') {
                --n;
            }
        }
    }
    if ((d->has & CF_DATETIME_OFFSET) != 0u) {
        const cf_bool west = ((d->offset < 0) || ((d->has & CF_DATETIME_NO_ZONE) != 0u))
                                 ? CF_TRUE
                                 : CF_FALSE;
        const cf_u32  away = (cf_u32)((d->offset < 0) ? -d->offset : d->offset);

        if ((away == 0u) && !west) {
            t[n] = 'Z';
            ++n;
        } else {
            n = put(t, n, west ? '-' : '+', away / 60u, 2);
            n = put(t, n, ':', away % 60u, 2);
        }
    }
    if ((buf == NULL) || (cap <= n)) {
        return 0;
    }
    (void)memcpy(buf, t, n);
    buf[n] = '\0';
    return n;
}

/* The days from 1970-01-01 to a day of the years 0 to 9999. A year begins in March
   here, so that the day a leap year has more is its last. */
static cf_i64 days_to(int year, int month, int day) {
    const cf_i64 y     = (cf_i64)year + 400 - ((month <= 2) ? 1 : 0);
    const int    m     = (month + 9) % 12;
    const cf_i64 whole = (y * 365) + (y / 4) - (y / 100) + (y / 400);

    return whole + (((153 * m) + 2) / 5) + (day - 1) - (719468 + 146097);
}

cf_bool cf_datetime_to_unix(const cf_datetime* d, cf_i64* seconds) {
    const unsigned need = CF_DATETIME_DATE | CF_DATETIME_TIME | CF_DATETIME_OFFSET;

    if ((d == NULL) || (seconds == NULL) || ((d->has & need) != need) ||
        !datetime_holds(d)) {
        return CF_FALSE;
    }
    *seconds = (days_to(d->year, d->month, d->day) * DAY) + ((cf_i64)d->hour * 3600) +
               ((cf_i64)(d->minute - d->offset) * 60) + d->second;
    return CF_TRUE;
}

cf_bool cf_datetime_from_unix(cf_i64 seconds, cf_u32 nanosecond, cf_datetime* out) {
    const cf_i64 first = days_to(0, 1, 1) * DAY;
    const cf_i64 end   = (days_to(9999, 12, 31) + 1) * DAY;
    cf_i64       days;
    cf_i64       left;
    cf_i64       year;
    int          of; /* the day of the year that begins in March, from 0 */
    int          m;

    if ((out == NULL) || (seconds < first) || (seconds >= end) ||
        (nanosecond > 999999999u)) {
        return CF_FALSE;
    }
    left = (seconds - first) % DAY;
    /* From the first of March of the year -400: 146097 days are 400 years. */
    days = ((seconds - first) / DAY) + (days_to(0, 1, 1) - days_to(0, 3, 1)) + 146097;
    year = ((days % 146097) - ((days % 146097) / 1460) + ((days % 146097) / 36524) -
            ((days % 146097) / 146096)) /
           365;
    of   = (int)((days % 146097) - ((year * 365) + (year / 4) - (year / 100)));
    m    = ((5 * of) + 2) / 153;
    (void)memset(out, 0, sizeof *out);
    out->has   = CF_DATETIME_DATE | CF_DATETIME_TIME | CF_DATETIME_OFFSET;
    out->day   = (of - (((153 * m) + 2) / 5)) + 1;
    out->month = (m < 10) ? (m + 3) : (m - 9);
    out->year =
        (int)((year + ((days / 146097) * 400)) - 400) + ((out->month <= 2) ? 1 : 0);
    out->hour       = (int)(left / 3600);
    out->minute     = (int)((left / 60) % 60);
    out->second     = (int)(left % 60);
    out->nanosecond = nanosecond;
    return CF_TRUE;
}
