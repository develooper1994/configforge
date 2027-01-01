/*
 * test_holds.c - what each format can hold (D-109), held to the codecs.
 *
 * cf_format_holds is the one table of what a format's syntax carries. The
 * converter, the pairs test and the page in docs/Formats.md read it, so
 * this test is where it is held to what each codec says about itself: a
 * bit that contradicts the codec's caps, or a writer added without a row,
 * fails here. It includes cf_serialize.h and nothing above it.
 */

/* The tests' directory defines CF_INTERNAL_API as 1; a program does not. */
#undef CF_INTERNAL_API
#define CF_INTERNAL_API 0

#include <configforge/cf_lazy.h>
#include <configforge/cf_serialize.h>

#include <stdio.h>
#include <string.h>

static int g_failed;

static void check(int ok, const char* what) {
    if (!ok) {
        printf("FAIL: %s\n", what);
        g_failed = 1;
    }
}

static const char* const g_writers[] = {
    "ini",    "json",  "json5", "toml",   "yaml", "cbor",   "msgpack",    "bson",
    "ubjson", "smile", "xml",   "csv",    "tsv",  "jsonl",  "properties", "kdl",
    "hcl",    "hocon", "plist", "bplist", "ion",  "bencode"};

#define WRITERS (sizeof g_writers / sizeof g_writers[0])

static int is_writer(const char* name) {
    size_t i;

    for (i = 0; i < WRITERS; ++i) {
        if (strcmp(g_writers[i], name) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Every bit of `mask` is set in `holds`. */
static int has_all(unsigned holds, unsigned mask) {
    return (holds & mask) == mask;
}

static void test_known(void) {
    size_t   i;
    unsigned untouched = 0x5A5Au;

    for (i = 0; i < WRITERS; ++i) {
        unsigned holds = 0;
        char     what[96];

        sprintf(what, "cf_format_holds knows %s", g_writers[i]);
        check(cf_format_holds(g_writers[i], &holds) == CF_TRUE, what);
        check((holds & ~(unsigned)(CF_HOLDS_ALL | CF_REFUSES_NULL)) == 0u,
              "no bit beyond the table's");
        check(holds != 0, "a format holds something");
    }
    check(cf_format_holds("avro", &untouched) == CF_FALSE && untouched == 0x5A5Au,
          "avro has no writer: false, holds untouched");
    check(cf_format_holds("nosuch", &untouched) == CF_FALSE && untouched == 0x5A5Au,
          "an unknown name: false, holds untouched");
}

/* The table says what the codec says about itself. */
static void test_caps(void) {
    size_t i;

    for (i = 0; i < WRITERS; ++i) {
        const cf_codec* c = cf_codec_by_name(g_writers[i]);
        unsigned        holds;
        char            what[128];

        if (c == NULL) {
            printf("%s is not compiled in; its row is the table's alone\n",
                   g_writers[i]);
            continue;
        }
        holds = 0;
        check(cf_format_holds(g_writers[i], &holds) == CF_TRUE,
              "a compiled-in codec has a row");
        sprintf(what, "%s: arrays of values iff the caps say an array", g_writers[i]);
        check(((c->caps & (CF_CODEC_ARRAYS | CF_CODEC_SCALAR_ARRAYS)) != 0u) ==
                  ((holds & CF_HOLDS_ARRAYS) != 0u),
              what);
        sprintf(what, "%s: empty, table and nested arrays iff CF_CODEC_ARRAYS",
                g_writers[i]);
        if (strcmp(g_writers[i], "xml") == 0) {
            /* An array is its name repeated: of tables, but neither empty
               nor in another (D-308). */
            check((holds & (CF_HOLDS_EMPTY_ARRAY | CF_HOLDS_TABLE_ARRAYS |
                            CF_HOLDS_NESTED_ARRAYS)) == CF_HOLDS_TABLE_ARRAYS,
                  what);
        } else if (strcmp(g_writers[i], "csv") == 0 ||
                   strcmp(g_writers[i], "tsv") == 0) {
            /* The one list is of tables, and names its columns (D-312). */
            check((holds & (CF_HOLDS_EMPTY_ARRAY | CF_HOLDS_TABLE_ARRAYS |
                            CF_HOLDS_NESTED_ARRAYS)) == CF_HOLDS_TABLE_ARRAYS,
                  what);
        } else if (strcmp(g_writers[i], "kdl") == 0) {
            /* An array is a node's arguments, which are values (D-146). */
            check((holds & (CF_HOLDS_EMPTY_ARRAY | CF_HOLDS_TABLE_ARRAYS |
                            CF_HOLDS_NESTED_ARRAYS)) == 0u,
                  what);
        } else if ((c->caps & CF_CODEC_ARRAYS) != 0u) {
            check(has_all(holds, CF_HOLDS_EMPTY_ARRAY | CF_HOLDS_TABLE_ARRAYS |
                                     CF_HOLDS_NESTED_ARRAYS),
                  what);
        } else {
            check((holds & (CF_HOLDS_EMPTY_ARRAY | CF_HOLDS_TABLE_ARRAYS |
                            CF_HOLDS_NESTED_ARRAYS)) == 0u,
                  what);
        }
        sprintf(what, "%s: integers, reals and booleans iff CF_CODEC_TYPED",
                g_writers[i]);
        if (strcmp(g_writers[i], "bencode") == 0) {
            /* Integers are the one type it has beside text (D-142). */
            check((holds & (CF_HOLDS_INT | CF_HOLDS_REAL | CF_HOLDS_BOOL)) ==
                      CF_HOLDS_INT,
                  what);
        } else if ((c->caps & CF_CODEC_TYPED) != 0u) {
            check(has_all(holds, CF_HOLDS_INT | CF_HOLDS_REAL | CF_HOLDS_BOOL), what);
        } else {
            check((holds & (CF_HOLDS_INT | CF_HOLDS_REAL | CF_HOLDS_BOOL)) == 0u, what);
        }
        sprintf(what, "%s: CF_REFUSES_NULL only without CF_HOLDS_NULL", g_writers[i]);
        check((holds & CF_REFUSES_NULL) == 0u || (holds & CF_HOLDS_NULL) == 0u, what);
    }
}

/* A writer the table has no row for fails here. */
static void test_every_writer(void) {
    size_t i;

    for (i = 0; i < cf_codec_count(); ++i) {
        const cf_codec* c = cf_codec_at(i);

        if (c->encoder != NULL && (c->caps & CF_CODEC_WRITE) != 0u) {
            char what[128];

            sprintf(what, "the codec '%s' writes and is one of these", c->name);
            check(is_writer(c->name), what);
        }
    }
}

/* ------------------------------------------------------------------ *
 * The limits: each number is what the format's reader does, read at the
 * limit and one past it.
 * ------------------------------------------------------------------ */

static char   g_doc[4096];
static size_t g_len;

static void put_bytes(const char* s, size_t n) {
    if (g_len + n < sizeof g_doc) {
        memcpy(g_doc + g_len, s, n);
        g_len += n;
        g_doc[g_len] = '\0';
    }
}

static void put(const char* s) {
    put_bytes(s, strlen(s));
}

static void rep(const char* s, size_t times) {
    size_t i;

    for (i = 0; i < times; ++i) {
        put(s);
    }
}

static void put_name(size_t n) {
    size_t i;

    for (i = 0; i < n && g_len + 1u < sizeof g_doc; ++i) {
        g_doc[g_len++] = 'n';
    }
    g_doc[g_len] = '\0';
}

static cf_bool on_open(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool on_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

static cf_bool on_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    (void)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    (void)at;
    return CF_TRUE;
}

static char* on_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc((cf_arena*)ctx, n);
}

static void* on_work(void* ctx, size_t n) {
    return cf_arena_alloc((cf_arena*)ctx, n);
}

/* Decodes g_doc with `c`; -1 when it reads, else the reason it was refused. */
static int decode_reason(const cf_codec* c) {
    cf_arena*   ar = cf_arena_new(NULL, 0);
    cf_doc_sink sink;
    cf_blob     in;
    cf_error    err = CF_ERROR_INIT;
    int         reason;

    if (ar == NULL) {
        return -2;
    }
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = on_open;
    sink.begin_array  = on_open;
    sink.scalar       = on_scalar;
    sink.end          = on_end;
    sink.ctx          = ar;
    sink.reserve_text = on_text;
    sink.reserve_work = on_work;
    cf_blob_mem(&in, g_doc, g_len, "limit");
    reason = cf_codec_decode(c, &in, &sink, &err) ? -1 : (int)err.reason;
    cf_arena_free(ar);
    return reason;
}

/* Whether `c` reads g_doc. */
static int reads(const cf_codec* c) {
    return decode_reason(c) == -1;
}

/* Whether `c` refuses g_doc for `reason`. */
static int refused_with(const cf_codec* c, int reason) {
    return decode_reason(c) == reason;
}

/* `count` tables one inside another below the document, in the syntax
   of `format`, the last holding a value. */
static void deep(const char* format, size_t count) {
    size_t i;

    g_len    = 0;
    g_doc[0] = '\0';
    if (strcmp(format, "json") == 0 || strcmp(format, "json5") == 0) {
        put("{");
        rep("\"a\":{", count);
        put("\"k\":1");
        rep("}", count + 1u);
    } else if (strcmp(format, "ini") == 0 || strcmp(format, "toml") == 0) {
        put("[a");
        rep(".a", count - 1u);
        put("]\nk = 1\n");
    } else if (strcmp(format, "yaml") == 0) {
        for (i = 0; i < count; ++i) {
            rep("  ", i);
            put("a:\n");
        }
        rep("  ", count);
        put("k: 1\n");
    } else if (strcmp(format, "cbor") == 0) {
        for (i = 0; i < count; ++i) {
            put("\xa1\x61\x61");
        }
        put("\xa1\x61\x6b\x01");
    } else if (strcmp(format, "msgpack") == 0) {
        for (i = 0; i < count; ++i) {
            put("\x81\xa1\x61");
        }
        put("\x81\xa1\x6b\x01");
    } else if (strcmp(format, "bson") == 0) {
        /* each document is the one in it, its length, 03 61 00 before it and 00 */
        static const char inner[] = "\x10k\0\1\0\0";
        size_t            size;

        for (i = 0; i <= count; ++i) {
            size = 12u + 8u * (count - i);
            if (i > 0) {
                put_bytes("\3a\0", 3u);
            }
            {
                char n[4];
                n[0] = (char)(unsigned char)(size & 0xFFu);
                n[1] = (char)(unsigned char)((size >> 8) & 0xFFu);
                n[2] = '\0';
                n[3] = '\0';
                put_bytes(n, 4u);
            }
        }
        put_bytes(inner, 7u);
        for (i = 0; i <= count; ++i) {
            put_bytes("", 1u);
        }
    } else if (strcmp(format, "ubjson") == 0) {
        for (i = 0; i < count; ++i) {
            put("{i\1a");
        }
        put("{i\1ki\1");
        for (i = 0; i <= count; ++i) {
            put("}");
        }
    } else if (strcmp(format, "smile") == 0) {
        put(":)\n");
        put_bytes("\0", 1u);
        for (i = 0; i <= count; ++i) {
            put((i == count) ? "\xfa\x80k\xc2"
                             : "\xfa\x80"
                               "a");
        }
        for (i = 0; i <= count; ++i) {
            put("\xfb");
        }
    } else if (strcmp(format, "xml") == 0) {
        put("<r>");
        rep("<a>", count);
        put("<k>1</k>");
        rep("</a>", count);
        put("</r>");
    }
}

/* A header of `plen` bytes of joined path, as one name or, with `dotted`,
   as `a.` and one name. */
static void header(size_t plen, int dotted) {
    g_len    = 0;
    g_doc[0] = '\0';
    put("[");
    if (dotted) {
        put("a.");
        put_name(plen - 2u);
    } else {
        put_name(plen);
    }
    put("]\nk = 1\n");
}

/* A key line whose header and dotted key together are `max_path` bytes
   long, the header of `split` bytes (none for 0), with `extra` more bytes
   in the key. */
static void split_doc(size_t max_path, size_t split, size_t extra) {
    g_len    = 0;
    g_doc[0] = '\0';
    if (split > 0) {
        put("[");
        put_name(split);
        put("]\n");
        put_name(max_path - split - 1u + extra);
    } else {
        put_name(max_path + extra);
    }
    put(" = 1\n");
}

static void test_limits(void) {
    static const char* const names[] = {"ini",  "json",    "json5", "toml", "yaml",
                                        "cbor", "msgpack", "bson",  "xml"};
    size_t                   i;

    for (i = 0; i < sizeof names / sizeof names[0]; ++i) {
        const cf_codec* c         = cf_codec_by_name(names[i]);
        size_t          max_path  = 0;
        size_t          max_depth = 0;
        char            what[128];

        check(cf_format_limits(names[i], &max_path, &max_depth) == CF_TRUE,
              "cf_format_limits knows the format");
        if (c == NULL || !cf_codec_can_read(c)) {
            continue;
        }
        if (max_depth != (size_t)-1) {
            /* TOML judges the joined path (K-5a): where max_depth tables of
               one-byte names and the key do not fit in max_path (the minimal
               profile's CF_KEY_MAX of 64), the deepest document is refused
               for its path, so only the refusal one deeper is checked. */
            cf_bool fits = strcmp(names[i], "toml") != 0 || max_path == (size_t)-1 ||
                           2u * max_depth + 1u <= max_path;
            deep(names[i], max_depth);
            sprintf(what, "%s reads %lu tables below the document", names[i],
                    (unsigned long)max_depth);
            check(!fits || reads(c), what);
            deep(names[i], max_depth + 1u);
            sprintf(what, "%s refuses %lu tables below the document", names[i],
                    (unsigned long)(max_depth + 1u));
            check(strcmp(names[i], "ini") == 0 ? refused_with(c, CF_REASON_DEPTH)
                                               : !reads(c),
                  what);
        }
        if (max_path != (size_t)-1 &&
            (strcmp(names[i], "ini") == 0 || strcmp(names[i], "toml") == 0)) {
            int dotted;

            for (dotted = 0; dotted < 2; ++dotted) {
                size_t plen = strcmp(names[i], "toml") == 0 ? max_path - 2u : max_path;

                header(plen, dotted);
                sprintf(what, "%s reads a header path of %lu bytes (dotted %d)",
                        names[i], (unsigned long)plen, dotted);
                check(reads(c), what);
            }
        }
        if (max_path != (size_t)-1 && strcmp(names[i], "toml") == 0) {
            size_t splits[4];
            size_t j;

            splits[0] = 0u;
            splits[1] = 1u;
            splits[2] = max_path / 2u;
            splits[3] = max_path - 2u;
            for (j = 0; j < sizeof splits / sizeof splits[0]; ++j) {
                split_doc(max_path, splits[j], 0);
                sprintf(what, "toml reads a header of %lu bytes and a key to %lu",
                        (unsigned long)splits[j], (unsigned long)max_path);
                check(reads(c), what);
                split_doc(max_path, splits[j], 1);
                sprintf(what, "toml refuses one byte more after a header of %lu",
                        (unsigned long)splits[j]);
                check(refused_with(c, CF_REASON_TOO_LONG), what);
            }
        }
    }
    check(cf_format_limits("nosuch", &i, &i) == CF_FALSE,
          "an unknown name has no limits");
}

/* cf_format_at runs through the whole table (built or not) and ends. */
static void test_format_at(void) {
    size_t      i;
    size_t      writers = 0;
    unsigned    holds;
    const char* name;

    for (i = 0; (name = cf_format_at(i)) != NULL; ++i) {
        check(cf_format_option(name) != NULL, "every listed format has an option");
        if (cf_format_holds(name, &holds)) {
            check(is_writer(name), "a listed format with holds is a writer");
            ++writers;
        }
        check(i < 64u, "the table ends");
        if (i >= 64u) {
            break;
        }
    }
    check(i >= WRITERS, "the table lists at least every writer");
    check(writers == WRITERS, "exactly the writers have holds");
    check(cf_format_at(i) == NULL && cf_format_at(i + 1u) == NULL,
          "past the end is NULL");
}

static char g_place[256];

static cf_bool place_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                            cf_bool textual, const cf_loc* at) {
    (void)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    strncpy(g_place, at->file, sizeof g_place - 1u);
    g_place[sizeof g_place - 1u] = '\0';
    return CF_TRUE;
}

/* Decodes `bytes` as CBOR and returns the place its scalar was given. */
static const char* cbor_place_of(const cf_codec* c, const char* bytes, size_t n) {
    cf_arena*   ar = cf_arena_new(NULL, 0);
    cf_doc_sink sink;
    cf_blob     in;
    cf_error    err = CF_ERROR_INIT;

    g_place[0] = '\0';
    if (ar == NULL) {
        return "";
    }
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = on_open;
    sink.begin_array  = on_open;
    sink.scalar       = place_scalar;
    sink.end          = on_end;
    sink.ctx          = ar;
    sink.reserve_text = on_text;
    sink.reserve_work = on_work;
    cf_blob_mem(&in, bytes, n, "place");
    check(cf_codec_decode(c, &in, &sink, &err), "the CBOR place document reads");
    cf_arena_free(ar);
    return g_place;
}

/* A scalar's place is "<name>, byte <offset>" of its first byte. */
static void test_cbor_place(void) {
    const cf_codec* c = cf_codec_by_name("cbor");

    if (c == NULL) {
        return;
    }
    check(strcmp(cbor_place_of(c, "\xa1\x61\x78\x01", 4u), "place, byte 3") == 0,
          "a map value's place");
    check(strcmp(cbor_place_of(c, "\xa1\x61\x78\x81\x01", 5u), "place, byte 4") == 0,
          "an array item's place");
}

/* The table's word on each way of reading is what the build's codecs do:
   it is written by hand, and this keeps it from drifting. */
static void test_reads(void) {
    unsigned    reads = 0x55u;
    const char* name;
    size_t      i;

    check(!cf_format_reads("nosuch", &reads) && reads == 0x55u,
          "an unknown name has no ways of reading, and nothing is written");
    check(!cf_format_reads(NULL, &reads) && !cf_format_reads("json", NULL),
          "no name or no place for the answer is refused");
    for (i = 0; (name = cf_format_at(i)) != NULL; ++i) {
        const cf_codec* c = cf_codec_by_name(name);

        check(cf_format_reads(name, &reads) && (reads & CF_READS_EVENTS) != 0u &&
                  (reads & CF_READS_DOM) != 0u,
              name);
        if (c == NULL) {
            continue; /* not in this build */
        }
#if CF_WITH_STREAM
#if defined(CF_YAML_LIBYAML) || defined(CF_YAML_LIBFYAML)
        if (strcmp(name, "yaml") == 0) {
            check(c->decode_stream == NULL, "another library reads YAML whole");
            continue;
        }
#endif
        check(((reads & CF_READS_STREAM) != 0u) == (c->decode_stream != NULL), name);
#endif
#if CF_WITH_LAZY
        {
            cf_error err = CF_ERROR_INIT;
            cf_blob  in;
            cf_lazy* z;

            /* An empty document: refused for what it is, or for the format. */
            cf_blob_mem(&in, "", 0, name);
            z = cf_lazy_open(c, &in, NULL, &err);
            check(((reads & CF_READS_LAZY) != 0u) ==
                      (z != NULL || err.code != (int)CF_E_CAPABILITY),
                  name);
            cf_lazy_free(z);
        }
#endif
    }
}

#define PLACES 3000u

static unsigned char g_many[PLACES * 32u];
static unsigned long g_offsets[PLACES];
static size_t        g_seen;
static int           g_wrong;

static cf_bool places_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    char want[64];

    (void)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    if (g_seen >= PLACES) {
        return CF_FALSE;
    }
    sprintf(want, "places, byte %lu", g_offsets[g_seen]);
    if (strcmp(want, at->file) != 0) {
        g_wrong = 1;
    }
    ++g_seen;
    return CF_TRUE;
}

static cf_bool decode_with(const cf_codec* c, const unsigned char* bytes, size_t n,
                           cf_error* err) {
    cf_arena*   ar = cf_arena_new(NULL, 0);
    cf_doc_sink sink;
    cf_blob     in;
    cf_bool     ok;

    if (ar == NULL) {
        return CF_FALSE;
    }
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = on_open;
    sink.begin_array  = on_open;
    sink.scalar       = places_scalar;
    sink.end          = on_end;
    sink.ctx          = ar;
    sink.reserve_text = on_text;
    sink.reserve_work = on_work;
    cf_blob_mem(&in, (const char*)bytes, n, "places");
    ok = cf_codec_decode(c, &in, &sink, err);
    cf_arena_free(ar);
    return ok;
}

/* The places of a long array of values of 1 to 31 bytes: they go over 99, 999 and 9999
   by steps of any size, and are what counting from the start gives. Then a name of 1 to
   20 bytes with one that is no UTF-8 at either end: refused, whatever stands behind it.
 */
static void test_binary_places(const char* format, unsigned text, unsigned array) {
    const cf_codec* c    = cf_codec_by_name(format);
    unsigned long   seed = 7u;
    size_t          n    = 0;
    size_t          i;
    size_t          len;
    unsigned        end;
    cf_error        err = CF_ERROR_INIT;

    if (c == NULL) {
        return;
    }
    g_many[n++] = (unsigned char)((text == 0x60u) ? 0xA1u : 0x81u);
    g_many[n++] = (unsigned char)(text | 1u);
    g_many[n++] = (unsigned char)'a';
    g_many[n++] = (unsigned char)array;
    g_many[n++] = 0;
    g_many[n++] = 0;
    g_many[n++] = (unsigned char)(PLACES >> 8);
    g_many[n++] = (unsigned char)(PLACES & 255u);
    for (i = 0; i < PLACES; ++i) {
        g_offsets[i] = (unsigned long)n;
        seed         = (seed * 1103515245ul + 12345ul) & 0x7FFFFFFFul;
        if (((seed >> 16) & 1u) != 0u) {
            g_many[n++] = 5; /* the number, in both */
        } else {
            len         = (size_t)((seed >> 17) % 23u);
            g_many[n++] = (unsigned char)(text | (unsigned)len);
            memset(&g_many[n], 'x', len);
            n += len;
        }
    }
    g_seen  = 0;
    g_wrong = 0;
    check(decode_with(c, g_many, n, &err), "a long array of small values reads");
    check(n > 10000u && g_seen == PLACES, "the places go over 9999");
    check(!g_wrong, "each place is the offset of its value");

    for (len = 1; len <= 20u; ++len) {
        for (end = 0; end < 3u; ++end) {
            n           = 0;
            g_many[n++] = (unsigned char)((text == 0x60u) ? 0xA1u : 0x81u);
            g_many[n++] = (unsigned char)(text | (unsigned)len);
            memset(&g_many[n], 'k', len);
            if (end != 2u) {
                g_many[n + ((end == 0u) ? 0u : (len - 1u))] = 0xFFu;
            }
            n += len;
            g_many[n++] = (unsigned char)(text | 20u);
            memset(&g_many[n], 'v', 20);
            n += 20u;
            g_seen       = 0;
            g_offsets[0] = (unsigned long)(len + 2u);
            cf_error_clear(&err);
            check(decode_with(c, g_many, n, &err) == ((end == 2u) ? CF_TRUE : CF_FALSE),
                  "a name is taken whole or refused for its bytes");
        }
    }
}

int main(void) {
    test_known();
    test_reads();
    test_caps();
    test_every_writer();
    test_limits();
    test_format_at();
    test_cbor_place();
    test_binary_places("cbor", 0x60u, 0x9Au);
    test_binary_places("msgpack", 0xA0u, 0xDDu);
    if (g_failed) {
        return 1;
    }
    printf("ok\n");
    return 0;
}
