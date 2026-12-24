/*
 * formats.c - `configforge codec formats`: every built-in codec, with its
 * extensions and what kind of format it is (cf_codec_kind). The
 * markdown form is the table in docs/Formats.md between its markers,
 * and a test holds the page to it. C89.
 */

#include "codec.h"

#include "configforge/cf_serialize.h"

#include <stdio.h>
#include <string.h>

/* The extensions of a codec as a person lists them: ".json, .jsn". */
static void ext_list(const char* ext, char* out, size_t cap) {
    size_t n = 0;

    for (; ext != NULL && *ext != '\0' && n + 3 < cap; ++ext) {
        if (*ext == ';') {
            out[n++] = ',';
            out[n++] = ' ';
        } else {
            out[n++] = *ext;
        }
    }
    out[n] = '\0';
}

/* Spec properties are separate from the capabilities of this build. */
enum {
    TAG_TEXT      = 1u << 0,
    TAG_BINARY    = 1u << 1,
    TAG_SELF      = 1u << 2,
    TAG_SCHEMA    = 1u << 3,
    TAG_DELIMITER = 1u << 4,
    TAG_LENGTH    = 1u << 5,
    TAG_COUNT     = 1u << 6,
    TAG_FIXED     = 1u << 7,
    TAG_VARINT    = 1u << 8,
    TAG_BREAK     = 1u << 9
};

static const struct {
    const char* name;
    unsigned    bit;
} format_tags[] = {{"text", TAG_TEXT},
                   {"binary", TAG_BINARY},
                   {"self-describing", TAG_SELF},
                   {"schema-required", TAG_SCHEMA},
                   {"delimiter", TAG_DELIMITER},
                   {"length-prefixed", TAG_LENGTH},
                   {"item-count", TAG_COUNT},
                   {"fixed-width", TAG_FIXED},
                   {"varint", TAG_VARINT},
                   {"break-marker", TAG_BREAK}};

static const struct {
    const char* name;
    unsigned    bits;
} wire_tags[] = {{"ini", TAG_DELIMITER},
                 {"json", TAG_DELIMITER},
                 {"json5", TAG_DELIMITER},
                 {"toml", TAG_DELIMITER},
                 {"yaml", TAG_DELIMITER},
                 {"xml", TAG_DELIMITER},
                 {"properties", TAG_DELIMITER},
                 {"cbor", TAG_LENGTH | TAG_COUNT | TAG_FIXED | TAG_BREAK}};

static unsigned tag_bit(const char* name) {
    size_t i;
    for (i = 0; i < sizeof format_tags / sizeof format_tags[0]; ++i) {
        if (strcmp(name, format_tags[i].name) == 0) {
            return format_tags[i].bit;
        }
    }
    return 0u;
}

static unsigned codec_tags(const cf_codec* c) {
    unsigned bits = ((c->caps & CF_CODEC_BINARY) != 0 ? TAG_BINARY : TAG_TEXT) |
                    ((c->caps & CF_CODEC_SCHEMA) != 0 ? TAG_SCHEMA : TAG_SELF);
    size_t   i;
    for (i = 0; i < sizeof wire_tags / sizeof wire_tags[0]; ++i) {
        if (strcmp(c->name, wire_tags[i].name) == 0) {
            return bits | wire_tags[i].bits;
        }
    }
    return bits;
}

static cf_bool tags_match(unsigned bits, unsigned wanted, cf_bool any) {
    unsigned matched = bits & wanted;
    return (wanted == 0u || (any ? matched != 0u : matched == wanted)) ? CF_TRUE
                                                                       : CF_FALSE;
}

/* The ways the format called `name` is read, as a person lists them. */
static void reads_list(const char* name, char* out, size_t cap) {
    static const struct {
        const char* name;
        unsigned    bit;
    } ways[]       = {{"events", CF_READS_EVENTS},
                      {"tree", CF_READS_DOM},
                      {"stream", CF_READS_STREAM},
                      {"lazily", CF_READS_LAZY},
                      {"in situ", CF_READS_IN_SITU}};
    unsigned reads = 0u;
    size_t   n     = 0;
    size_t   i;

    (void)cf_format_reads(name, &reads);
    for (i = 0; i < sizeof ways / sizeof ways[0]; ++i) {
        const size_t len = strlen(ways[i].name);

        if ((reads & ways[i].bit) != 0u && n + len + 3u < cap) {
            if (n != 0) {
                memcpy(out + n, ", ", 2);
                n += 2;
            }
            memcpy(out + n, ways[i].name, len);
            n += len;
        }
    }
    out[n] = '\0';
}

static void print_row(const char* name, const char* ext, const char* kind,
                      unsigned bits, cf_bool markdown, cf_bool show_tags) {
    char reads[64];

    reads_list(name, reads, sizeof reads);
    if (markdown) {
        printf("| %s | %s | %s | %s |", name, ext, kind, reads);
    } else {
        printf("%-11s %-22s %s", name, ext, kind);
        if (reads[0] != '\0') {
            printf(" (as %s)", reads);
        }
    }
    if (show_tags) {
        size_t i;
        for (i = 0; i < sizeof format_tags / sizeof format_tags[0]; ++i) {
            if ((bits & format_tags[i].bit) != 0u) {
                printf(" #%s", format_tags[i].name);
            }
        }
        if (markdown) {
            fputs(" |", stdout);
        }
    }
    putchar('\n');
}

static int formats_usage(void) {
    fputs("codec: formats [--format text|markdown] [--tag NAME]... "
          "[--match all|any] [--support read|write|planned] [--show-tags]\n",
          stderr);
    return 2;
}

int codec_formats(int argc, char** argv) {
    cf_bool  markdown = CF_FALSE, any = CF_FALSE, show_tags = CF_FALSE;
    cf_bool  planned = CF_FALSE;
    unsigned wanted = 0u, support = 0u;
    size_t   i;
    int      a;

    for (a = 0; a < argc; ++a) {
        const char* arg = argv[a];
        if (strcmp(arg, "--show-tags") == 0) {
            show_tags = CF_TRUE;
            continue;
        }
        if (a + 1 == argc) {
            return formats_usage();
        }
        ++a;
        if (strcmp(arg, "--format") == 0) {
            if (strcmp(argv[a], "markdown") == 0) {
                markdown = CF_TRUE;
            } else if (strcmp(argv[a], "text") != 0) {
                fprintf(stderr, "codec: formats prints text or markdown, not '%s'\n",
                        argv[a]);
                return 2;
            }
        } else if (strcmp(arg, "--tag") == 0) {
            unsigned bit = tag_bit(argv[a]);
            if (bit == 0u) {
                fprintf(stderr, "codec: unknown format tag '%s'\n", argv[a]);
                return 2;
            }
            wanted |= bit;
        } else if (strcmp(arg, "--match") == 0) {
            if (strcmp(argv[a], "any") == 0) {
                any = CF_TRUE;
            } else if (strcmp(argv[a], "all") == 0) {
                any = CF_FALSE;
            } else {
                return formats_usage();
            }
        } else if (strcmp(arg, "--support") == 0) {
            if (strcmp(argv[a], "read") == 0) {
                support |= CF_CODEC_READ;
            } else if (strcmp(argv[a], "write") == 0) {
                support |= CF_CODEC_WRITE;
            } else if (strcmp(argv[a], "planned") == 0) {
                planned = CF_TRUE;
            } else {
                return formats_usage();
            }
        } else {
            return formats_usage();
        }
    }
    if (planned && support != 0u) {
        return formats_usage();
    }
    if (markdown) {
        if (show_tags) {
            fputs("| Format | Extensions | Kind | Read as | Tags |\n"
                  "| ------ | ---------- | ---- | ------- | ---- |\n",
                  stdout);
        } else {
            fputs("| Format | Extensions | Kind | Read as |\n"
                  "| ------ | ---------- | ---- | ------- |\n",
                  stdout);
        }
    }
    if (planned) {
        static const struct {
            const char* name;
            const char* kind;
            unsigned    bits;
        } plans[] = {
            {"thrift", "planned (X-23)",
             TAG_BINARY | TAG_SCHEMA | TAG_LENGTH | TAG_COUNT | TAG_FIXED | TAG_VARINT},
            {"flatbuffers", "planned (X-24)",
             TAG_BINARY | TAG_SCHEMA | TAG_LENGTH | TAG_COUNT | TAG_FIXED},
            {"capnproto", "planned (X-25)",
             TAG_BINARY | TAG_SCHEMA | TAG_COUNT | TAG_FIXED}};

        for (i = 0; i < sizeof plans / sizeof plans[0]; ++i) {
            if (tags_match(plans[i].bits, wanted, any)) {
                print_row(plans[i].name, "-", plans[i].kind, plans[i].bits, markdown,
                          show_tags);
            }
        }
        return 0;
    }
    for (i = 0; i < cf_codec_count(); ++i) {
        const cf_codec* c    = cf_codec_at(i);
        unsigned        bits = codec_tags(c);
        char            ext[64];
        char            kind[160];

        if ((c->caps & support) != support || !tags_match(bits, wanted, any)) {
            continue;
        }
        ext_list(c->extensions, ext, sizeof ext);
        cf_codec_kind(c, kind, sizeof kind);
        print_row(c->name, ext, kind, bits, markdown, show_tags);
    }
    return 0;
}
