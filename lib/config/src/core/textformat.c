/*
 * textformat.c - what a text denotes: an address, a host, a URI, a UUID, a date.
 * C89.
 *
 * The names and the rules are JSON Schema's (D-288), each from the RFC that it
 * points to. They are checks and no conversions, so nothing here keeps a value.
 * The platform's inet_pton is not asked: a device has none, and those that there are
 * differ in what they take ("127.1", "010.0.0.1").
 */

#include "configforge/cf_define.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"

#include <string.h>

/* The most bytes of a host name (RFC 1123, 2.1, with RFC 1035's 255 octets on the
   wire) and of one of its labels. */
#define FORMAT_HOST_MAX 253u
#define FORMAT_LABEL_MAX 63u

/* In the order of cf_text_format. */
static const char* const format_names[] = {"",    "ipv4", "ipv6", "hostname",
                                           "uri", "uuid", "date", "date-time"};

#define FORMAT_COUNT (sizeof(format_names) / sizeof(format_names[0]))

const char* cfi_text_format_name(cf_text_format f) {
    const size_t i = (size_t)f;

    return ((i != 0u) && (i < FORMAT_COUNT)) ? format_names[i] : NULL;
}

cf_text_format cfi_text_format_named(const char* p, size_t n) {
    static const cf_text_format all[] = {
        CF_FORMAT_NONE, CF_FORMAT_IPV4, CF_FORMAT_IPV6, CF_FORMAT_HOSTNAME,
        CF_FORMAT_URI,  CF_FORMAT_UUID, CF_FORMAT_DATE, CF_FORMAT_DATE_TIME};
    size_t i = FORMAT_COUNT - 1u;

    while ((i > 0u) &&
           ((strlen(format_names[i]) != n) || (memcmp(format_names[i], p, n) != 0))) {
        --i;
    }
    return all[i];
}

static cf_bool format_digit(char c) {
    return ((c >= '0') && (c <= '9')) ? CF_TRUE : CF_FALSE;
}

static cf_bool format_letter(char c) {
    return (((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z'))) ? CF_TRUE
                                                                      : CF_FALSE;
}

static cf_bool format_hex(char c) {
    return (format_digit(c) || ((c >= 'a') && (c <= 'f')) || ((c >= 'A') && (c <= 'F')))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool format_among(char c, const char* set) {
    return ((c != '\0') && (strchr(set, c) != NULL)) ? CF_TRUE : CF_FALSE;
}

/* How many of the bytes from `i` on are digits. */
static size_t format_digits(const char* p, size_t n, size_t i) {
    size_t k = i;

    while ((k < n) && format_digit(p[k])) {
        ++k;
    }
    return k - i;
}

/* RFC 2673, 3.2: four numbers of 0 to 255 without a zero in front. */
static cf_bool format_ipv4(const char* p, size_t n) {
    size_t i = 0;
    int    part;

    for (part = 0; part < 4; ++part) {
        const size_t k = format_digits(p, n, i);
        unsigned     v = 0;
        size_t       j;

        if ((k == 0u) || (k > 3u) || ((k > 1u) && (p[i] == '0'))) {
            return CF_FALSE;
        }
        for (j = 0; j < k; ++j) {
            v = (v * 10u) + (unsigned)(p[i + j] - '0');
        }
        i += k;
        if (v > 255u) {
            return CF_FALSE;
        }
        if (part < 3) {
            if ((i == n) || (p[i] != '.')) {
                return CF_FALSE;
            }
            ++i;
        }
    }
    return (i == n) ? CF_TRUE : CF_FALSE;
}

/* RFC 4291, 2.2: eight groups of up to four hexadecimal digits, "::" once in the
   place of one or more of them, an IPv4 address in that of the last two. */
static cf_bool format_ipv6(const char* p, size_t n) {
    size_t  i      = 0;
    size_t  groups = 0;
    cf_bool gap    = CF_FALSE;

    if ((n >= 2u) && (p[0] == ':') && (p[1] == ':')) {
        gap = CF_TRUE;
        i   = 2;
    }
    while (i < n) {
        size_t k = i;

        while ((k < n) && format_hex(p[k])) {
            ++k;
        }
        if ((k < n) && (p[k] == '.')) {
            if (!format_ipv4(p + i, n - i)) {
                return CF_FALSE;
            }
            groups += 2u;
            break;
        }
        if ((k == i) || ((k - i) > 4u)) {
            return CF_FALSE;
        }
        ++groups;
        i = k;
        if (i < n) {
            if ((p[i] != ':') || ((i + 1u) == n)) {
                return CF_FALSE; /* another byte, or a lone ':' at the end */
            }
            ++i;
            if (p[i] == ':') {
                if (gap != CF_FALSE) {
                    return CF_FALSE;
                }
                gap = CF_TRUE;
                ++i;
            }
        }
    }
    return (gap ? (groups < 8u) : (groups == 8u)) ? CF_TRUE : CF_FALSE;
}

/* RFC 1123, 2.1: labels of letters, digits and '-', which is at neither end. */
static cf_bool format_hostname(const char* p, size_t n) {
    size_t start = 0;
    size_t i;

    if ((n == 0u) || (n > FORMAT_HOST_MAX)) {
        return CF_FALSE;
    }
    for (i = 0; i <= n; ++i) {
        if ((i == n) || (p[i] == '.')) {
            if ((i == start) || ((i - start) > FORMAT_LABEL_MAX) || (p[start] == '-') ||
                (p[i - 1u] == '-')) {
                return CF_FALSE;
            }
            start = i + 1u;
        } else if (!format_letter(p[i]) && !format_digit(p[i]) && (p[i] != '-')) {
            return CF_FALSE;
        } else {
            /* one more of the label */
        }
    }
    return CF_TRUE;
}

/* RFC 3986: whether the bytes are unreserved, percent-encoded or a sub-delim, or in
   `more`. */
static cf_bool format_uri_part(const char* p, size_t n, const char* more) {
    size_t i = 0;

    while (i < n) {
        if (p[i] == '%') {
            if (((n - i) < 3u) || !format_hex(p[i + 1u]) || !format_hex(p[i + 2u])) {
                return CF_FALSE;
            }
            i += 3u;
        } else if (format_letter(p[i]) || format_digit(p[i]) ||
                   format_among(p[i], "-._~!$&'()*+,;=") || format_among(p[i], more)) {
            ++i;
        } else {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* 3.2.2: what is between the brackets, an IPv6 address or "v1.something". */
static cf_bool format_uri_literal(const char* p, size_t n) {
    size_t i = 1;

    if ((n == 0u) || ((p[0] != 'v') && (p[0] != 'V'))) {
        return format_ipv6(p, n);
    }
    while ((i < n) && format_hex(p[i])) {
        ++i;
    }
    return ((i > 1u) && ((i + 1u) < n) && (p[i] == '.') &&
            (memchr(p + i, '%', n - i) == NULL))
               ? format_uri_part(p + i + 1u, n - i - 1u, ":")
               : CF_FALSE;
}

/* 3.2: [ userinfo "@" ] host [ ":" port ]. */
static cf_bool format_uri_authority(const char* p, size_t n) {
    const char* at   = (const char*)memchr(p, '@', n);
    size_t      i    = 0;
    size_t      host = 0;

    if (at != NULL) {
        host = (size_t)(at - p) + 1u;
        if (!format_uri_part(p, host - 1u, ":")) {
            return CF_FALSE;
        }
    }
    i = host;
    if ((i < n) && (p[i] == '[')) {
        const char* close = (const char*)memchr(p + i, ']', n - i);

        if ((close == NULL) ||
            !format_uri_literal(p + i + 1u, (size_t)(close - p) - i - 1u)) {
            return CF_FALSE;
        }
        i = (size_t)(close - p) + 1u;
    } else {
        while ((i < n) && (p[i] != ':')) {
            ++i;
        }
        if (!format_uri_part(p + host, i - host, "")) {
            return CF_FALSE;
        }
    }
    return ((i == n) ||
            ((p[i] == ':') && (format_digits(p, n, i + 1u) == (n - i - 1u))))
               ? CF_TRUE
               : CF_FALSE;
}

/* RFC 3986, 3: with a scheme; what has none is a reference and no URI. */
static cf_bool format_uri(const char* p, size_t n) {
    const char* hash = (const char*)memchr(p, '#', n);
    size_t      end  = (hash != NULL) ? (size_t)(hash - p) : n;
    size_t      i    = 0;

    while ((i < end) &&
           (format_letter(p[i]) ||
            ((i > 0u) && (format_digit(p[i]) || format_among(p[i], "+-."))))) {
        ++i;
    }
    if ((i == 0u) || (i == end) || (p[i] != ':') ||
        ((hash != NULL) && !format_uri_part(hash + 1, n - end - 1u, ":@/?"))) {
        return CF_FALSE;
    }
    ++i;
    if (((end - i) >= 2u) && (p[i] == '/') && (p[i + 1u] == '/')) {
        size_t k = i + 2u;

        i = k;
        while ((k < end) && (p[k] != '/') && (p[k] != '?')) {
            ++k;
        }
        if (!format_uri_authority(p + i, k - i)) {
            return CF_FALSE;
        }
        i = k;
    }
    return format_uri_part(p + i, end - i, ":@/?"); /* the path and the query */
}

/* RFC 4122, 3, of any version. */
static cf_bool format_uuid(const char* p, size_t n) {
    size_t i;

    if (n != 36u) {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        const cf_bool dash =
            ((i == 8u) || (i == 13u) || (i == 18u) || (i == 23u)) ? CF_TRUE : CF_FALSE;

        if (dash ? (p[i] != '-') : !format_hex(p[i])) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The two digits at `p`, or 100. */
static int format_two(const char* p) {
    return (format_digit(p[0]) && format_digit(p[1]))
               ? (((p[0] - '0') * 10) + (p[1] - '0'))
               : 100;
}

/* RFC 3339, 5.6, full-date, and 5.7: a day that the month has. */
static cf_bool format_date(const char* p, size_t n) {
    int century;
    int year;
    int month;
    int day;
    int days = 31;

    if ((n != 10u) || (p[4] != '-') || (p[7] != '-')) {
        return CF_FALSE;
    }
    century = format_two(p);
    year    = format_two(p + 2);
    month   = format_two(p + 5);
    day     = format_two(p + 8);
    if ((century > 99) || (year > 99) || (month < 1) || (month > 12)) {
        return CF_FALSE;
    }
    if (month == 2) {
        /* A year of a full century leaps when the century does. */
        const int leaps = (year == 0) ? century : year;

        days = ((leaps % 4) == 0) ? 29 : 28;
    } else if ((month == 4) || (month == 6) || (month == 9) || (month == 11)) {
        days = 30;
    } else {
        /* 31 */
    }
    return ((day >= 1) && (day <= days)) ? CF_TRUE : CF_FALSE;
}

/* RFC 3339, 5.6, date-time. A leap second is the last of a day in UTC; whether that
   day had one is a table's to say, and there is none here. */
static cf_bool format_date_time(const char* p, size_t n) {
    size_t i = 19;
    int    hour;
    int    minute;
    int    second;
    int    utc; /* the minute of the day */

    if ((n < 20u) || !format_date(p, 10) || ((p[10] != 'T') && (p[10] != 't')) ||
        (p[13] != ':') || (p[16] != ':')) {
        return CF_FALSE;
    }
    hour   = format_two(p + 11);
    minute = format_two(p + 14);
    second = format_two(p + 17);
    if ((hour > 23) || (minute > 59) || (second > 60)) {
        return CF_FALSE;
    }
    if (p[i] == '.') {
        const size_t k = format_digits(p, n, i + 1u);

        if (k == 0u) {
            return CF_FALSE;
        }
        i += k + 1u;
    }
    utc = (hour * 60) + minute;
    if (((n - i) == 6u) && ((p[i] == '+') || (p[i] == '-')) && (p[i + 3u] == ':')) {
        const int hours   = format_two(p + i + 1u);
        const int minutes = format_two(p + i + 4u);
        const int away    = (hours * 60) + minutes;

        if ((hours > 23) || (minutes > 59)) {
            return CF_FALSE;
        }
        utc += (p[i] == '+') ? (1440 - away) : away;
    } else if (((n - i) != 1u) || ((p[i] != 'Z') && (p[i] != 'z'))) {
        return CF_FALSE;
    } else {
        /* UTC */
    }
    return ((second < 60) || ((utc % 1440) == 1439)) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_text_format_holds(cf_text_format f, const char* p, size_t n) {
    cf_bool ok = CF_FALSE;

    switch (f) {
    case CF_FORMAT_NONE:
        ok = CF_TRUE;
        break;
    case CF_FORMAT_IPV4:
        ok = format_ipv4(p, n);
        break;
    case CF_FORMAT_IPV6:
        ok = format_ipv6(p, n);
        break;
    case CF_FORMAT_HOSTNAME:
        ok = format_hostname(p, n);
        break;
    case CF_FORMAT_URI:
        ok = format_uri(p, n);
        break;
    case CF_FORMAT_UUID:
        ok = format_uuid(p, n);
        break;
    case CF_FORMAT_DATE:
        ok = format_date(p, n);
        break;
    case CF_FORMAT_DATE_TIME:
        ok = format_date_time(p, n);
        break;
    default:
        break;
    }
    return ok;
}
