/*
 * tlv.c - tag, length, value, by a layout the program gives (D-93). C89.
 *
 * TLV has no one standard, so the program describes its own: how wide a
 * tag and a length are, in which byte order, how the document ends, and
 * what each tag is - its key and its type. cf_tlv_codec checks the layout
 * whole and makes a codec that reads it through decode_self (D-92), the
 * layout its data; the library copies nothing of it.
 *
 * Every value is placed by the byte its tag starts at, "<name>, byte <n>",
 * the place a hex dump of the file shows it. A length is checked against
 * the bytes left before its value is read, so a length of four gigabytes
 * costs nothing; a tag is found in its table by binary search.
 *
 * Read as a stream (M-6), the bytes in hand are a window over the feed, moved
 * up before each element's head and value; the input's end is not known, and
 * is where the feed says so. A value longer than the window is gathered when
 * its type wants its bytes, and passed over when it does not; a nest is read
 * element by element, however long.
 *
 * With the other readers since the serialization library was made a
 * target of its own: the layout's keys are checked by the key space's
 * rule, copied.
 */

#include "doc_sink_internal.h"
#include "tlv_internal.h"
#include "window_internal.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_TLV

/* ------------------------------------------------------------------ *
 * A tag shown in a message
 * ------------------------------------------------------------------ */

/* A KLV key: a SMPTE universal label (ST 298), 16 bytes. */
#define TLV_KEY 16u
/* The digits of the longest tag there is, and a NUL. */
#define TLV_HEX ((2u * TLV_KEY) + 1u)

static const char tlv_digits[] = "0123456789ABCDEF";

/* `v` as two uppercase hexadecimal digits for each of `width` bytes:
   cf_fmt's %x takes an unsigned int, which may be 16 bits, so the digits
   are made here. */
static void tlv_hex(char out[TLV_HEX], cf_u32 v, unsigned width) {
    const unsigned n = (width > 4u) ? 8u : (width * 2u);
    unsigned       i;

    for (i = 0; i < n; ++i) {
        out[i] = tlv_digits[(v >> (4u * (n - 1u - i))) & 0xFu];
    }
    out[n] = '\0';
}

/* ------------------------------------------------------------------ *
 * KLV's levels
 * ------------------------------------------------------------------ */

/* How the elements of one level of a KLV document are written (SMPTE ST 336).
   The level's own key says it, so a layout does not. All 0 in the other kinds. */
typedef struct tlv_set {
    cf_bool  keyed;        /* by 16-byte keys: the document, and a universal set */
    unsigned tag_width;    /* in a local set: 1, 2 or 4 bytes; 0 a BER object
                              identifier's part, seven bits a byte               */
    unsigned length_width; /* 1, 2 or 4 bytes; 0 BER's */
} tlv_set;

/* The level inside the element with this key. CF_FALSE when the key is of no
   universal or local set: of one value, or of a pack, which writes no tags. */
static cf_bool tlv_set_of(const unsigned char* key, tlv_set* in) {
    static const unsigned char label[5]   = {0x06, 0x0E, 0x2B, 0x34, 0x02};
    static const unsigned      tags[4]    = {1u, 0u, 2u, 4u};
    static const unsigned      lengths[4] = {0u, 1u, 2u, 4u};
    const unsigned             how        = key[5];

    if ((memcmp(key, label, sizeof label) != 0) || (how > 0x7Fu) ||
        (((how & 7u) != 1u) && ((how & 7u) != 3u))) {
        return CF_FALSE;
    }
    in->keyed        = ((how & 7u) == 1u) ? CF_TRUE : CF_FALSE;
    in->tag_width    = tags[(how >> 3) & 3u];
    in->length_width = lengths[(how >> 5) & 3u];
    return CF_TRUE;
}

/* The outermost level. */
static void tlv_set_top(const cf_tlv_layout* l, tlv_set* in) {
    (void)memset(in, 0, sizeof *in);
    in->keyed = (l->kind == CF_TLV_KLV) ? CF_TRUE : CF_FALSE;
}

/* A key's entry: the 16 bytes that its `more` points at. The check of the layout
   saw them. */
static const unsigned char* tlv_key_of(const cf_tlv_tag* t) {
    return ((const cf_tlv_tag_more*)t->more)->key;
}

/* ------------------------------------------------------------------ *
 * The layout's checks
 * ------------------------------------------------------------------ */

/* The type's word, with its article: "an int". */
const char* cfi_tlv_type_word(int type) {
    static const char* const words[] = {"a text", "an int",   "a uint",
                                        "a bool", "a real",   "a bcd",
                                        "a hex",  "a record", "a nest"};
    return ((type >= CF_TLV_TEXT) && (type <= CF_TLV_NEST)) ? words[type - 1]
                                                            : "a type";
}

static const char* tlv_name(const cf_tlv_layout* l) {
    return (l->name != NULL) ? l->name : "";
}

static cf_bool tlv_bad(cf_error* err, const cf_tlv_layout* l, const char* what) {
    return cf_error_set(err, CF_E_DEFINITION, NULL, l->name, "layout '%s': %s",
                        tlv_name(l), what);
}

static unsigned tlv_field(const cf_tlv_layout* l, size_t at) {
    const void* whole = l;
    unsigned    v     = 0u;

    if (l->size >= (at + sizeof(v))) {
        (void)memcpy(&v, &((const unsigned char*)whole)[at], sizeof v);
    }
    return v;
}

void cfi_tlv_more_of(const cf_tlv_layout* l, cfi_tlv_more* m) {
    const cf_bool implied =
        ((l->flags & CF_TLV_IMPLIED_LENGTH) != 0u) ? CF_TRUE : CF_FALSE;

    m->field_order = tlv_field(l, offsetof(cf_tlv_layout, field_order));
    m->tag_bits    = tlv_field(l, offsetof(cf_tlv_layout, tag_bits));
    m->length_bits = tlv_field(l, offsetof(cf_tlv_layout, length_bits));
    m->by_width =
        (implied || (m->field_order == CF_TLV_ORDER_TVL)) ? CF_TRUE : CF_FALSE;
    m->any = (implied || (m->field_order != 0u) || (m->tag_bits != 0u) ||
              (m->length_bits != 0u))
                 ? CF_TRUE
                 : CF_FALSE;
}

/* The bytes of a tag in its layout: the tag width for FIXED; for BER, its
   identifier's, which are the number's bytes (EMV's 9F02 is two). */
static unsigned tlv_ber_bytes(cf_u32 tag) {
    unsigned n = 1;

    while ((n < 4u) && ((tag >> (8u * n)) != 0u)) {
        ++n;
    }
    return n;
}

static unsigned tlv_tag_bytes(const cf_tlv_layout* l, const tlv_set* in, cf_u32 tag) {
    if (l->kind == CF_TLV_KLV) {
        return (in->tag_width != 0u) ? in->tag_width : tlv_ber_bytes(tag);
    }
    if (l->kind == CF_TLV_SIMPLE) {
        return 1u;
    }
    if (l->kind == CF_TLV_BER) {
        return tlv_ber_bytes(tag);
    }
    return (l->tag_width != 0u) ? l->tag_width : 1u; /* 0 in a packed head */
}

/* A tag's digits, for a message: of `key` in a keyed level, else of `tag`. */
static void tlv_show(char out[TLV_HEX], const cf_tlv_layout* l, const tlv_set* in,
                     const unsigned char* key, cf_u32 tag) {
    size_t i;

    if (!in->keyed || (key == NULL)) {
        tlv_hex(out, tag, tlv_tag_bytes(l, in, tag));
        return;
    }
    for (i = 0u; i < TLV_KEY; ++i) {
        /* a level that is keyed read the key before it read anything else */
        const unsigned c = key[i]; /* NOLINT(clang-analyzer-*) */

        out[2u * i]        = tlv_digits[c >> 4];
        out[(2u * i) + 1u] = tlv_digits[c & 0xFu];
    }
    out[(size_t)TLV_KEY * 2u] = '\0';
}

/* A BER tag's first identifier byte: its class, its constructed bit and
   its number, or 1F when the number follows (X.690 section 8.1.2). */
static unsigned tlv_ber_first(cf_u32 tag) {
    return (unsigned)((tag >> (8u * (tlv_ber_bytes(tag) - 1u))) & 0xFFu);
}

static cf_bool tlv_ber_constructed(cf_u32 tag) {
    return ((tlv_ber_first(tag) & 0x20u) != 0u) ? CF_TRUE : CF_FALSE;
}

/* Whether `tag` is one BER identifier: one byte whose number is under
   31, or 1F and then bytes whose top bit says another follows, the last
   with it clear. */
static cf_bool tlv_ber_ident(cf_u32 tag) {
    unsigned n = tlv_ber_bytes(tag), i;

    if ((tlv_ber_first(tag) & 0x1Fu) != 0x1Fu) {
        return (n == 1u) ? CF_TRUE : CF_FALSE;
    }
    if (n < 2u) {
        return CF_FALSE;
    }
    /* The bytes after the first, the last of them at the bottom. */
    for (i = 0; (i + 1u) < n; ++i) {
        unsigned b = (unsigned)((tag >> (8u * i)) & 0xFFu);

        if (i == 0u) {
            if ((b & 0x80u) != 0u) {
                return CF_FALSE; /* the last says another follows */
            }
        } else if ((b & 0x80u) == 0u) {
            return CF_FALSE; /* one before the last says none does */
        } else {
            /* every other case needs nothing */
        }
    }
    return CF_TRUE;
}

/* Whether `tag` fits a FIXED layout's tag width, or is a SIMPLE-TLV tag:
   one byte, 01 to FE. In a KLV local set, whether the set's tags hold it. */
static cf_bool tlv_fits(const cf_tlv_layout* l, const tlv_set* in, cf_u32 tag) {
    if (l->kind == CF_TLV_KLV) {
        const unsigned bits = (in->tag_width != 0u) ? (8u * in->tag_width) : 28u;

        return ((bits >= 32u) || ((tag >> bits) == 0u)) ? CF_TRUE : CF_FALSE;
    }
    if (l->kind == CF_TLV_SIMPLE) {
        return ((tag >= 0x01u) && (tag <= 0xFEu)) ? CF_TRUE : CF_FALSE;
    }
    if ((l->kind != CF_TLV_FIXED) || (l->tag_width >= 4u)) {
        return CF_TRUE;
    }
    if (l->tag_width == 0u) { /* a packed head */
        cfi_tlv_more m;

        cfi_tlv_more_of(l, &m);
        return ((tag >> m.tag_bits) == 0u) ? CF_TRUE : CF_FALSE;
    }
    return ((tag >> (8u * l->tag_width)) == 0u) ? CF_TRUE : CF_FALSE;
}

/* A format's name: one segment of a key. */
static cf_bool tlv_name_ok(const char* name) {
    if ((name == NULL) || (strchr(name, '.') != NULL)) {
        return CF_FALSE;
    }
    return cf_key_valid(name, strlen(name));
}

/* Whether the width suits the type. */
static cf_bool tlv_width_ok(int type, unsigned w) {
    switch (type) {
    case CF_TLV_INT:
    case CF_TLV_UINT:
        return ((w == 0u) || (w == 1u) || (w == 2u) || (w == 4u) || (w == 8u))
                   ? CF_TRUE
                   : CF_FALSE;
    case CF_TLV_BOOL:
        return (w <= 1u) ? CF_TRUE : CF_FALSE;
    case CF_TLV_REAL:
        return ((w == 4u) || (w == 8u)) ? CF_TRUE : CF_FALSE;
    case CF_TLV_NEST:
        return (w == 0u) ? CF_TRUE : CF_FALSE;
    default:
        return CF_TRUE;
    }
}

/* A BER entry: one identifier, and a nest exactly when constructed - a
   constructed tag's value is more TLV, and a primitive one's is not. */
static cf_bool tlv_check_ber(const cf_tlv_layout* l, const cf_tlv_tag* t,
                             const char* hex, cf_error* err) {
    if (!tlv_ber_ident(t->tag)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': tag 0x%s is not one BER identifier",
                            tlv_name(l), hex);
    }
    if ((t->type == CF_TLV_NEST) && !tlv_ber_constructed(t->tag)) {
        return cf_error_set(
            err, CF_E_DEFINITION, NULL, l->name,
            "layout '%s': tag 0x%s is a nest and its constructed bit is not "
            "set",
            tlv_name(l), hex);
    }
    if ((t->type != CF_TLV_NEST) && ((t->flags & CF_TLV_SKIP) == 0u)) {
        if (tlv_ber_constructed(t->tag) != CF_FALSE) {
            return cf_error_set(
                err, CF_E_DEFINITION, NULL, l->name,
                "layout '%s': tag 0x%s has its constructed bit set, and its "
                "entry is not a nest",
                tlv_name(l), hex);
        }
    }
    return CF_TRUE;
}

/* The key of entry `at` of a keyed table: 16 bytes in its `more`, and no number. */
static cf_bool tlv_check_key(const cf_tlv_layout* l, const cf_tlv_tag* t, size_t at,
                             cf_error* err) {
    const cf_tlv_tag_more* m = (const cf_tlv_tag_more*)t->more;

    if ((m == NULL) ||
        (m->size < (offsetof(cf_tlv_tag_more, key_len) + sizeof m->key_len)) ||
        (m->key == NULL) || (m->key_len != TLV_KEY)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': entry %zu has no 16-byte key: point its "
                            "`more` at a cf_tlv_tag_more",
                            tlv_name(l), at);
    }
    if (t->tag != 0u) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': entry %zu has a tag beside its key: leave "
                            "tag 0",
                            tlv_name(l), at);
    }
    return CF_TRUE;
}

/* A nest in a KLV layout: in a keyed level its key says how its members are
   written; in a local set they are written as the set's own. */
static cf_bool tlv_check_set(const cf_tlv_layout* l, const cf_tlv_tag* t,
                             const tlv_set* in, const char* hex, cf_error* err) {
    tlv_set inside;

    if ((t->type != CF_TLV_NEST) || !in->keyed || tlv_set_of(tlv_key_of(t), &inside)) {
        return CF_TRUE;
    }
    return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                        "layout '%s': tag 0x%s is a nest and its key is not a "
                        "universal or local set's",
                        tlv_name(l), hex);
}

/* Whether `t` is listed after `prev`, as it has to be. */
static cf_bool tlv_ascends(const tlv_set* in, const cf_tlv_tag* prev,
                           const cf_tlv_tag* t) {
    if (in->keyed != CF_FALSE) {
        return (memcmp(tlv_key_of(prev), tlv_key_of(t), TLV_KEY) < 0) ? CF_TRUE
                                                                      : CF_FALSE;
    }
    return (prev->tag < t->tag) ? CF_TRUE : CF_FALSE;
}

/* One entry of a table of the level `in`; `prev` is the one before it, or NULL. */
static cf_bool tlv_check_tag(const cf_tlv_layout* l, const tlv_set* in,
                             const cf_tlv_tag* t, const cf_tlv_tag* prev,
                             cf_error* err) {
    char hex[TLV_HEX];
    char before[TLV_HEX];

    tlv_show(hex, l, in, in->keyed ? tlv_key_of(t) : NULL, t->tag);
    if ((prev != NULL) && !tlv_ascends(in, prev, t)) {
        tlv_show(before, l, in, in->keyed ? tlv_key_of(prev) : NULL, prev->tag);
        return cf_error_set(
            err, CF_E_DEFINITION, NULL, l->name,
            "layout '%s': 0x%s is listed after 0x%s: list a table's tags "
            "in ascending order, each once",
            tlv_name(l), hex, before);
    }
    if (!tlv_fits(l, in, t->tag)) {
        tlv_hex(hex, t->tag, 4u);
        if (l->kind == CF_TLV_SIMPLE) {
            return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                                "layout '%s': tag 0x%s is not a SIMPLE-TLV tag, one "
                                "byte from 01 to FE",
                                tlv_name(l), hex);
        }
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': tag 0x%s is wider than a tag", tlv_name(l),
                            hex);
    }
    if (((l->flags & CF_TLV_END) != 0u) && (t->tag == l->end_tag)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': tag 0x%s is the end tag", tlv_name(l), hex);
    }
    if (!in->keyed && (t->more != NULL)) {
        return cf_error_set(
            err, CF_E_DEFINITION, NULL, l->name,
            "layout '%s': tag 0x%s has `more` set, which this library does "
            "not know",
            tlv_name(l), hex);
    }
    if ((t->flags & ~(unsigned)(CF_TLV_SKIP | CF_TLV_LIST)) != 0u) {
        return cf_error_set(
            err, CF_E_DEFINITION, NULL, l->name,
            "layout '%s': tag 0x%s has flags %u that this library does not "
            "know",
            tlv_name(l), hex, t->flags);
    }
    if ((t->type < CF_TLV_TEXT) || (t->type > CF_TLV_NEST)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': tag 0x%s has type %d, not a CF_TLV_ type",
                            tlv_name(l), hex, t->type);
    }
    if ((l->kind == CF_TLV_BER) && !tlv_check_ber(l, t, hex, err)) {
        return CF_FALSE;
    }
    if ((l->kind == CF_TLV_KLV) && !tlv_check_set(l, t, in, hex, err)) {
        return CF_FALSE;
    }
    if (t->key == NULL) {
        if ((t->type != CF_TLV_RECORD) && ((t->flags & CF_TLV_SKIP) == 0u)) {
            return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                                "layout '%s': tag 0x%s has no key", tlv_name(l), hex);
        }
    } else if (!cf_key_valid(t->key, strlen(t->key))) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': tag 0x%s: '%s' is not a valid key",
                            tlv_name(l), hex, t->key);
    } else {
        /* every other case needs nothing */
    }
    if (!tlv_width_ok(t->type, t->width)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': tag 0x%s: %s of %u bytes", tlv_name(l), hex,
                            cfi_tlv_type_word(t->type), t->width);
    }
    if ((t->width == 0u) &&
        (tlv_field(l, offsetof(cf_tlv_layout, field_order)) == CF_TLV_ORDER_TVL)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': tag 0x%s has no width, and TVL needs each "
                            "tag's width: the length comes after the value",
                            tlv_name(l), hex);
    }
    if ((t->order != 0) && (t->order != CF_TLV_BIG) && (t->order != CF_TLV_LITTLE)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': tag 0x%s: say the byte order: CF_TLV_BIG or "
                            "CF_TLV_LITTLE, or 0 for the layout's",
                            tlv_name(l), hex);
    }
    if (t->type == CF_TLV_NEST) {
        if ((t->inner == NULL) != (t->ninner == 0u)) {
            return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                                "layout '%s': tag 0x%s: a nest's tags and their count "
                                "disagree",
                                tlv_name(l), hex);
        }
    } else if ((t->inner != NULL) || (t->ninner != 0u)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': tag 0x%s: only a nest has tags inside",
                            tlv_name(l), hex);
    } else {
        /* every other case needs nothing */
    }
#if !CF_WITH_REAL
    if (t->type == CF_TLV_REAL) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': tag 0x%s is a real, and this build has no "
                            "floating point support",
                            tlv_name(l), hex);
    }
#endif
    return CF_TRUE;
}

/* A table being checked, and the level it is read in. */
typedef struct tlv_level {
    const cf_tlv_tag* tags;
    tlv_set           in;
} tlv_level;

/* Whether `next` is one of the tables being checked around it: a nest
   that holds its own table, or one around it, is a recursive layout, read
   as deep as the document goes and no deeper than CF_MAX_DEPTH. */
static cf_bool tlv_on_path(const tlv_level* path, int depth, const tlv_level* next) {
    int i;

    for (i = 0; i < depth; ++i) {
        if ((path[i].tags == next->tags) && (path[i].in.keyed == next->in.keyed) &&
            (path[i].in.tag_width == next->in.tag_width)) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* A table and every table inside it, to CF_MAX_DEPTH levels; `path`
   holds the tables around it, `depth` of them, and then this one. */
static cf_bool tlv_check_table(const cf_tlv_layout* l, size_t n, tlv_level* path,
                               int depth, cf_error* err) {
    const cf_tlv_tag* tags = path[depth].tags;
    size_t            i;

    for (i = 0; i < n; ++i) {
        tlv_level next;

        if (path[depth].in.keyed && !tlv_check_key(l, &tags[i], i, err)) {
            return CF_FALSE;
        }
        if (!tlv_check_tag(l, &path[depth].in, &tags[i],
                           (i > 0u) ? &tags[i - 1u] : NULL, err)) {
            return CF_FALSE;
        }
        if (tags[i].type != CF_TLV_NEST) {
            continue;
        }
        next.tags = tags[i].inner;
        next.in   = path[depth].in;
        if (next.in.keyed != CF_FALSE) {
            (void)tlv_set_of(tlv_key_of(&tags[i]), &next.in);
        }
        if (tlv_on_path(path, depth + 1, &next) != CF_FALSE) {
            continue;
        }
        if ((depth + 1) >= CF_MAX_DEPTH) {
            return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                                "layout '%s': tables nest deeper than %d levels",
                                tlv_name(l), (int)CF_MAX_DEPTH);
        }
        path[depth + 1] = next;
        if (!tlv_check_table(l, tags[i].ninner, path, depth + 1, err)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The widths and the byte order of a head that is not packed. */
static cf_bool tlv_check_widths(const cf_tlv_layout* l, cf_error* err) {
    if ((l->tag_width < 1u) || (l->tag_width > 4u)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': a tag is 1 to 4 bytes wide, not %u",
                            tlv_name(l), l->tag_width);
    }
    if ((l->length_width < 1u) || (l->length_width > 4u)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': a length is 1 to 4 bytes wide, not %u",
                            tlv_name(l), l->length_width);
    }
    if ((l->order != CF_TLV_BIG) && (l->order != CF_TLV_LITTLE)) {
        return tlv_bad(err, l, "say the byte order: CF_TLV_BIG or CF_TLV_LITTLE");
    }
    return CF_TRUE;
}

/* A head packed into one byte. */
static cf_bool tlv_check_packed(const cf_tlv_layout* l, const cfi_tlv_more* m,
                                cf_error* err) {
    if ((m->tag_bits == 0u) || (m->length_bits == 0u) || (m->tag_bits > 7u) ||
        (m->length_bits > 7u) || ((m->tag_bits + m->length_bits) != 8u)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': a packed head is one byte: the bits are %u "
                            "and %u",
                            tlv_name(l), m->tag_bits, m->length_bits);
    }
    if ((l->tag_width != 0u) || (l->length_width != 0u)) {
        return tlv_bad(err, l,
                       "a packed head has no widths: leave tag_width and length_width "
                       "0");
    }
    if (l->order != 0) {
        return tlv_bad(err, l,
                       "a packed head has no byte order: leave order 0, and say a "
                       "tag's own where it is little-endian");
    }
    return CF_TRUE;
}

/* What a fixed layout says beyond its widths, each where it means something. */
static cf_bool tlv_check_more(const cf_tlv_layout* l, const cfi_tlv_more* m,
                              cf_error* err) {
    const cf_bool packed =
        ((m->tag_bits != 0u) || (m->length_bits != 0u)) ? CF_TRUE : CF_FALSE;
    const cf_bool implied =
        ((l->flags & CF_TLV_IMPLIED_LENGTH) != 0u) ? CF_TRUE : CF_FALSE;

    if (l->kind != CF_TLV_FIXED) {
        return tlv_bad(err, l,
                       "field order, a packed head and an implied length are the fixed "
                       "layout's");
    }
    if (m->field_order > CF_TLV_ORDER_TVL) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': field_order is %u, not a CF_TLV_ORDER_ value",
                            tlv_name(l), m->field_order);
    }
    if (packed && !tlv_check_packed(l, m, err)) {
        return CF_FALSE;
    }
    if (((packed ? 1 : 0) + (implied ? 1 : 0) + ((m->field_order != 0u) ? 1 : 0)) > 1) {
        return tlv_bad(err, l,
                       "a packed head, an implied length and another field order do "
                       "not go together");
    }
    if (implied && ((l->flags & CF_TLV_END_LENGTH) != 0u)) {
        return tlv_bad(err, l,
                       "CF_TLV_IMPLIED_LENGTH and CF_TLV_END_LENGTH contradict each "
                       "other");
    }
    if (m->by_width && (l->unknown != CF_TLV_UNKNOWN_REFUSE)) {
        return tlv_bad(err, l,
                       "a tag that is not listed cannot be passed over where the width "
                       "of an entry says the length: leave unknown "
                       "CF_TLV_UNKNOWN_REFUSE");
    }
    if ((packed || (m->field_order == CF_TLV_ORDER_LTV)) &&
        ((l->flags & (CF_TLV_END | CF_TLV_END_LENGTH)) == CF_TLV_END)) {
        return tlv_bad(err, l,
                       "an end tag has a length here, written with it or before it: "
                       "set CF_TLV_END_LENGTH");
    }
    return CF_TRUE;
}

/* The layout's own fields, then its tables. */
static cf_bool tlv_check(const cf_tlv_layout* l, cf_error* err) {
    unsigned     known = CF_TLV_END | CF_TLV_END_LENGTH | CF_TLV_PADDING | CF_TLV_DER |
                         CF_TLV_IMPLIED_LENGTH | CF_TLV_TAG_LOW;
    tlv_level    path[CF_MAX_DEPTH];
    cfi_tlv_more m;

    path[0].tags = l->tags;
    tlv_set_top(l, &path[0].in);
    cfi_tlv_more_of(l, &m);
    if (!tlv_name_ok(l->name)) {
        return cf_error_set(
            err, CF_E_DEFINITION, NULL, l->name,
            "layout '%s': '%s' is not a format's name: lowercase letters, "
            "digits, '_' and '-'",
            tlv_name(l), tlv_name(l));
    }
    if ((l->kind < CF_TLV_FIXED) || (l->kind > CF_TLV_KLV)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': kind %d is not CF_TLV_FIXED, CF_TLV_BER, "
                            "CF_TLV_SIMPLE or CF_TLV_KLV",
                            tlv_name(l), l->kind);
    }
    if ((l->kind == CF_TLV_KLV) &&
        ((l->tag_width != 0u) || (l->length_width != 0u) || (l->order != 0))) {
        return tlv_bad(err, l,
                       "KLV has no widths to set: its keys say them; leave tag_width, "
                       "length_width and order 0");
    }
    if ((l->kind == CF_TLV_SIMPLE) &&
        ((l->tag_width != 0u) || (l->length_width != 0u) || (l->order != 0))) {
        return tlv_bad(err, l,
                       "SIMPLE-TLV has no widths to set: its tag is one byte and its "
                       "length one, or FF and two more; leave tag_width, length_width "
                       "and order 0");
    }
    if (m.any && !tlv_check_more(l, &m, err)) {
        return CF_FALSE;
    }
    if ((l->kind == CF_TLV_FIXED) && (m.tag_bits == 0u) && !tlv_check_widths(l, err)) {
        return CF_FALSE;
    }
    if ((l->flags & ~known) != 0u) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': flags %u that this library does not know",
                            tlv_name(l), l->flags);
    }
    if (((l->flags & CF_TLV_END_LENGTH) != 0u) && ((l->flags & CF_TLV_END) == 0u)) {
        return tlv_bad(err, l, "CF_TLV_END_LENGTH is for an end tag: set CF_TLV_END");
    }
    if ((l->kind == CF_TLV_KLV) && ((l->flags & CF_TLV_END) != 0u)) {
        return tlv_bad(err, l, "KLV has no end tag");
    }
    if (((l->flags & CF_TLV_PADDING) != 0u) &&
        ((l->kind == CF_TLV_FIXED) || (l->kind == CF_TLV_KLV))) {
        return tlv_bad(err, l, "CF_TLV_PADDING is BER-TLV's and SIMPLE-TLV's");
    }
    if (((l->flags & CF_TLV_TAG_LOW) != 0u) && (m.tag_bits == 0u)) {
        return tlv_bad(err, l, "CF_TLV_TAG_LOW is a packed head's: set tag_bits");
    }
    if (((l->flags & CF_TLV_DER) != 0u) && (l->kind != CF_TLV_BER)) {
        return tlv_bad(err, l, "CF_TLV_DER is BER-TLV's: its shortest forms");
    }
    if (((l->flags & CF_TLV_END) != 0u) && !tlv_fits(l, &path[0].in, l->end_tag)) {
        char hex[TLV_HEX];
        tlv_hex(hex, l->end_tag, 4u);
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': the end tag 0x%s is wider than a tag",
                            tlv_name(l), hex);
    }
    if ((l->unknown < CF_TLV_UNKNOWN_REFUSE) || (l->unknown > CF_TLV_UNKNOWN_KEEP)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, l->name,
                            "layout '%s': unknown is %d, not a CF_TLV_UNKNOWN_ value",
                            tlv_name(l), l->unknown);
    }
    if ((l->tags == NULL) != (l->ntags == 0u)) {
        return tlv_bad(err, l, "the tags and their count disagree");
    }
    return tlv_check_table(l, l->ntags, path, 0, err);
}

/* ------------------------------------------------------------------ *
 * Reading
 * ------------------------------------------------------------------ */

typedef struct tlv_scan {
    const unsigned char* base;
    const cf_tlv_layout* l;
    cfi_tlv_more         more;
    tlv_set              in;   /* the level that is read: KLV's */
    size_t               head; /* the longest head there is */
    const char*          name;
    const cf_doc_sink*   out;
    cf_error*            err;
    int                  depth; /* the document is 1, each nest and list one more */
    size_t               off;   /* where `base` is in the document */
    cfi_window*          w;     /* a stream: `base` is its window; else NULL */
    size_t               total; /* the document's size, once `cut` */
    cf_bool              cut;   /* the input ended inside a nest or a value */
    cfi_gather           keep;  /* a value longer than the window */
    cfi_gather           ran;   /* size_t: where each open level's lists ended */
    size_t               nran;
    char                 where[CF_PATH_MAX + 32];
    char                 text[256];          /* hex text, without the sink's storage */
    char                 ukey[4u + TLV_HEX]; /* "tag-" and an unknown tag's digits */
} tlv_scan;

#define TLV_UNKNOWN_END ((size_t)-1)
/* The longest head: a tag of four bytes and a length of five. */
#define TLV_HEAD 9u
/* The same of KLV: a key, and a length of nine. */
#define TLV_HEAD_KLV (TLV_KEY + 9u)

static const unsigned char* tlv_ptr(const tlv_scan* s, size_t at) {
    return s->base + (at - s->off);
}

/* A stream's window moved up to `at`, with `want` bytes there or as many as the
   level has. Where the input ends first, the top level ends there; a nest was
   cut. */
static cf_bool tlv_more(tlv_scan* s, size_t at, size_t want, size_t* end, cf_bool top) {
    const char* p = NULL;
    size_t      got;

    if (!cfi_streamed(s->w)) {
        return CF_TRUE;
    }
    if (want > (*end - at)) {
        want = *end - at;
    }
    cfi_window_take(s->w, at - s->off);
    got     = cfi_window_peek(s->w, &p, want);
    s->base = (const unsigned char*)p;
    s->off  = at;
    if (got >= want) {
        return CF_TRUE;
    }
    if (cfi_window_failed(s->w) != CF_FALSE) {
        return CF_FALSE;
    }
    if (top != CF_FALSE) {
        *end = at + got;
        return CF_TRUE;
    }
    s->cut   = CF_TRUE;
    s->total = at + got;
    return CF_FALSE;
}

/* "<name>, byte <n>: <what>" */
static cf_bool tlv_fail(tlv_scan* s, size_t off, int reason, const char* what) {
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name, "%s, byte %zu: %s", s->name,
                       off, what);
    cf_error_place_at(s->err, reason, 0, 0, off);
    return CF_FALSE;
}

/* `n` bytes as one unsigned number in `order`. */
static cf_u64 tlv_number(const unsigned char* p, size_t n, int order) {
    cf_u64 v = 0;
    size_t i;

    for (i = 0; i < n; ++i) {
        v = (v << 8) | (cf_u64)p[(order == CF_TLV_LITTLE) ? (n - 1u - i) : i];
    }
    return v;
}

/* A BER identifier at `*at`: the first byte, and when its number is 1F
   the bytes that follow while their top bit is set, four at most. */
static cf_bool tlv_ber_tag(tlv_scan* s, size_t* at, size_t end, cf_u32* tag) {
    size_t   start = *at;
    unsigned b;

    if (*at >= end) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: a tag cut short: 0 bytes are left", s->name,
                           *at);
        cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, *at);
        return CF_FALSE;
    }
    b    = *tlv_ptr(s, (*at)++);
    *tag = b;
    if ((b & 0x1Fu) != 0x1Fu) {
        return CF_TRUE;
    }
    do {
        if (*at >= end) {
            (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                               "%s, byte %zu: a tag cut short: %zu bytes are left",
                               s->name, start, end - start);
            cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
            return CF_FALSE;
        }
        if ((*at - start) >= 4u) {
            return tlv_fail(s, start, CF_REASON_SYNTAX, "a tag longer than 4 bytes");
        }
        b = *tlv_ptr(s, (*at)++);
        /* DER (X.690 section 10.1): the number in the fewest bytes, so no
           leading 80, and the long form only for 31 and more. */
        if (((s->l->flags & CF_TLV_DER) != 0u) &&
            ((((*at - start) == 2u) && ((b == 0x80u) || (b < 0x1Fu))))) {
            return tlv_fail(s, start, CF_REASON_SYNTAX,
                            "a tag that is not the shortest form, which DER does not "
                            "allow");
        }
        *tag = (*tag << 8) | b;
    } while ((b & 0x80u) != 0u);
    return CF_TRUE;
}

/* A BER length (X.690 section 8.1.3): under 80 the short form; 81 to 84
   that many bytes follow, big-endian, longer than needed or not. Up to 88 in
   KLV, whose writers leave room for a length they do not know yet. */
static cf_bool tlv_ber_len(tlv_scan* s, size_t start, size_t* at, size_t end,
                           cf_u64* len) {
    const size_t most = (s->l->kind == CF_TLV_KLV) ? 8u : 4u;
    unsigned     b;
    size_t       k;

    if (*at >= end) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: a length cut short: 0 bytes are left",
                           s->name, start);
        cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
        return CF_FALSE;
    }
    b = *tlv_ptr(s, (*at)++);
    if (b < 0x80u) {
        *len = b;
        return CF_TRUE;
    }
    if (b == 0x80u) {
        return tlv_fail(
            s, start, CF_REASON_UNSUPPORTED,
            "an indefinite length, which ISO/IEC 7816-4, EMV and KLV do not use");
    }
    k = b & 0x7Fu;
    if (k > most) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: a length of %u bytes", s->name, start,
                           (unsigned)k);
        cf_error_place_at(s->err, CF_REASON_TOO_LONG, 0, 0, start);
        return CF_FALSE;
    }
    if ((end - *at) < k) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: a length cut short: %zu bytes are left",
                           s->name, start, end - *at);
        cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
        return CF_FALSE;
    }
    *len = tlv_number(tlv_ptr(s, *at), k, CF_TLV_BIG);
    /* DER (X.690 section 10.1): the short form when it holds the length,
       and no leading zero byte in the long one. */
    if (((s->l->flags & CF_TLV_DER) != 0u) &&
        ((*len < 0x80u) || (*tlv_ptr(s, *at) == 0u))) {
        return tlv_fail(s, start, CF_REASON_SYNTAX,
                        "a length that is not the shortest form, which DER does not "
                        "allow");
    }
    *at += k;
    return CF_TRUE;
}

/* A SIMPLE-TLV tag (ISO/IEC 7816-4 section 5.4.2): one byte, 01 to FE. */
static cf_bool tlv_simple_tag(tlv_scan* s, size_t* at, size_t end, cf_u32* tag) {
    if (*at >= end) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: a tag cut short: 0 bytes are left", s->name,
                           *at);
        cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, *at);
        return CF_FALSE;
    }
    if ((*tlv_ptr(s, *at) == 0x00u) || (*tlv_ptr(s, *at) == 0xFFu)) {
        return tlv_fail(s, *at, CF_REASON_SYNTAX, "a SIMPLE-TLV tag of 00 or FF");
    }
    *tag = *tlv_ptr(s, (*at)++);
    return CF_TRUE;
}

/* A SIMPLE-TLV length: 00 to FE, or FF and two bytes, big-endian, read
   whatever they say (a length below FF in the long form included: the
   standard has no strict form). */
static cf_bool tlv_simple_len(tlv_scan* s, size_t start, size_t* at, size_t end,
                              cf_u64* len) {
    unsigned b;

    if (*at >= end) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: a length cut short: 0 bytes are left",
                           s->name, start);
        cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
        return CF_FALSE;
    }
    b = *tlv_ptr(s, (*at)++);
    if (b != 0xFFu) {
        *len = b;
        return CF_TRUE;
    }
    if ((end - *at) < 2u) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: a length cut short: %zu bytes are left",
                           s->name, start, end - *at);
        cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
        return CF_FALSE;
    }
    *len = tlv_number(tlv_ptr(s, *at), 2u, CF_TLV_BIG);
    *at += 2u;
    return CF_TRUE;
}

/* Padding passed over: with CF_TLV_PADDING, a 00 or FF byte where a tag
   would begin (ISO/IEC 7816-4 section 5.2.2.1). */
static void tlv_pad(const tlv_scan* s, size_t* at, size_t end) {
    if ((s->l->flags & CF_TLV_PADDING) == 0u) {
        return;
    }
    while ((*at < end) &&
           ((*tlv_ptr(s, *at) == 0x00u) || (*tlv_ptr(s, *at) == 0xFFu))) {
        ++*at;
    }
}

/* The next element's head in hand, the padding before it passed over. */
static cf_bool tlv_next(tlv_scan* s, size_t* at, size_t* end, cf_bool top) {
    size_t from;

    if (!cfi_streamed(s->w)) {
        tlv_pad(s, at, *end);
        return CF_TRUE;
    }
    do {
        size_t seen;

        if (!tlv_more(s, *at, s->head, end, top)) {
            return CF_FALSE;
        }
        from = *at;
        seen = ((*end - from) > s->head) ? (from + s->head) : *end;
        tlv_pad(s, at, seen);
    } while (*at != from);
    return CF_TRUE;
}

/* An element's head. */
typedef struct tlv_head {
    cf_u32        tag;
    cf_u64        len;
    size_t        tail;         /* the bytes of a length that is after the value */
    cf_bool       ends;         /* the end tag */
    unsigned char key[TLV_KEY]; /* in a keyed level, in place of `tag` */
} tlv_head;

/* A tag's digits, for a message. */
static void tlv_shown(char out[TLV_HEX], const tlv_scan* s, const tlv_head* h) {
    tlv_show(out, s->l, &s->in, h->key, h->tag);
}

static cf_bool tlv_tag_cut(tlv_scan* s, size_t start, size_t end) {
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                       "%s, byte %zu: a tag cut short: %zu bytes are left", s->name,
                       start, end - start);
    cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
    return CF_FALSE;
}

/* A local set's tag as a part of an object identifier (X.690 section 8.19.2):
   seven bits a byte, a set top bit says that another follows. */
static cf_bool tlv_oid_tag(tlv_scan* s, size_t* at, size_t end, cf_u32* tag) {
    const size_t start = *at;
    cf_u32       v     = 0u;
    unsigned     b;

    do {
        if (*at >= end) {
            return tlv_tag_cut(s, start, end);
        }
        if ((*at - start) >= 4u) {
            return tlv_fail(s, start, CF_REASON_SYNTAX, "a tag longer than 4 bytes");
        }
        b = *tlv_ptr(s, *at);
        if ((*at == start) && (b == 0x80u)) {
            return tlv_fail(s, start, CF_REASON_SYNTAX,
                            "a tag that begins with 80, which adds nothing to it");
        }
        v = (v << 7) | (cf_u32)(b & 0x7Fu);
        ++*at;
    } while ((b & 0x80u) != 0u);
    *tag = v;
    return CF_TRUE;
}

/* The tag at `*at`, advancing past it. */
static cf_bool tlv_tag_read(tlv_scan* s, size_t* at, size_t end, tlv_head* h) {
    size_t w = s->l->tag_width;

    if (s->l->kind == CF_TLV_BER) {
        return tlv_ber_tag(s, at, end, &h->tag);
    }
    if (s->l->kind == CF_TLV_SIMPLE) {
        return tlv_simple_tag(s, at, end, &h->tag);
    }
    if (s->l->kind == CF_TLV_KLV) {
        w = s->in.keyed ? TLV_KEY : s->in.tag_width;
        if (w == 0u) {
            return tlv_oid_tag(s, at, end, &h->tag);
        }
    }
    if ((end - *at) < w) {
        return tlv_tag_cut(s, *at, end);
    }
    if (s->in.keyed != CF_FALSE) {
        h->tag = 0u;
        (void)memcpy(h->key, tlv_ptr(s, *at), TLV_KEY);
    } else {
        h->tag = (cf_u32)tlv_number(tlv_ptr(s, *at), w, s->l->order);
    }
    *at += w;
    return CF_TRUE;
}

/* The length at `*at`, advancing past it; `start` is the element's. */
static cf_bool tlv_len_read(tlv_scan* s, size_t start, size_t* at, size_t end,
                            cf_u64* len) {
    size_t w = s->l->length_width;

    if (s->l->kind == CF_TLV_BER) {
        return tlv_ber_len(s, start, at, end, len);
    }
    if (s->l->kind == CF_TLV_SIMPLE) {
        return tlv_simple_len(s, start, at, end, len);
    }
    if (s->l->kind == CF_TLV_KLV) {
        w = s->in.length_width;
        if (w == 0u) {
            return tlv_ber_len(s, start, at, end, len);
        }
    }
    if ((end - *at) < w) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: a length cut short: %zu bytes are left",
                           s->name, start, end - *at);
        cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
        return CF_FALSE;
    }
    *len = tlv_number(tlv_ptr(s, *at), w, s->l->order);
    *at += w;
    return CF_TRUE;
}

/* The entry for `tag` in an ascending table, or NULL. */
static const cf_tlv_tag* tlv_find_tag(const cf_tlv_tag* tags, size_t n, cf_u32 tag) {
    size_t lo = 0;
    size_t hi = n;

    while (lo < hi) {
        size_t mid = lo + ((hi - lo) / 2u);
        if (tags[mid].tag == tag) {
            return &tags[mid];
        }
        if (tags[mid].tag < tag) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

/* The same for the key of a keyed level. */
static const cf_tlv_tag* tlv_find_key(const cf_tlv_tag* tags, size_t n,
                                      const unsigned char* key) {
    size_t lo = 0u;
    size_t hi = n;

    while (lo < hi) {
        const size_t mid = lo + ((hi - lo) / 2u);
        const int    way = memcmp(tlv_key_of(&tags[mid]), key, TLV_KEY);

        if (way == 0) {
            return &tags[mid];
        }
        if (way < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

static const cf_tlv_tag* tlv_find(const tlv_scan* s, const cf_tlv_tag* tags, size_t n,
                                  const tlv_head* h) {
    return s->in.keyed ? tlv_find_key(tags, n, h->key) : tlv_find_tag(tags, n, h->tag);
}

/* The sink refused something named `key`, or an element with no name. */
static cf_bool tlv_refused(tlv_scan* s, size_t start, const char* key) {
    if (key == NULL) {
        return tlv_fail(s, start, CF_REASON_STORAGE, "the value could not be recorded");
    }
    (void)cf_error_set(s->err, CF_E_KEY, NULL, s->name,
                       "%s, byte %zu: '%s' is not a valid key", s->name, start, key);
    cf_error_place_at(s->err, CF_REASON_KEY, 0, 0, start);
    return CF_FALSE;
}

/* One scalar under `key` - NULL for a list's element - placed at its tag. */
static cf_bool tlv_emit(tlv_scan* s, size_t start, const char* key, const cf_value* v,
                        cf_bool textual) {
    cf_loc at;
    size_t klen = (key != NULL) ? strlen(key) : 0;

    (void)cf_fmt(s->where, sizeof s->where, "%s, byte %zu", s->name, start);
    at.file = s->where;
    at.line = 0;
    at.col  = 0;
    if (!s->out->scalar(s->out->ctx, key, klen, v, textual, &at)) {
        return tlv_refused(s, start, key);
    }
    return CF_TRUE;
}

/* Packed decimal: two digits a byte, the high nibble first. */
static cf_bool tlv_bcd(tlv_scan* s, const char* key, const char* hex, size_t start,
                       const unsigned char* p, size_t n) {
    cf_u64   u = 0;
    cf_value v;
    size_t   i;

    if (n > 9u) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: tag 0x%s has %U digits, more than an integer "
                           "holds",
                           s->name, start, hex, (cf_u64)n * 2u);
        cf_error_place_at(s->err, CF_REASON_NUMBER_RANGE, 0, 0, start);
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        unsigned hi = (unsigned)(p[i] >> 4);
        unsigned lo = (unsigned)(p[i] & 0xFu);

        if ((hi > 9u) || (lo > 9u)) {
            (void)cf_error_set(
                s->err, CF_E_SOURCE, NULL, s->name,
                "%s, byte %zu: tag 0x%s holds a nibble that is not a digit", s->name,
                start, hex);
            cf_error_place_at(s->err, CF_REASON_NUMBER, 0, 0, start);
            return CF_FALSE;
        }
        u = (u * 100u) + ((cf_u64)hi * 10u) + lo;
    }
    cf_value_int(&v, (cf_i64)u);
    return tlv_emit(s, start, key, &v, CF_FALSE);
}

/* Any bytes, as lowercase hexadecimal text: in the sink's text storage,
   or for a short value in the scanner's own. */
static cf_bool tlv_hexval(tlv_scan* s, const char* key, const char* hex, size_t start,
                          const unsigned char* p, size_t n) {
    static const char digits[] = "0123456789abcdef";
    char*             t;
    cf_value          v;
    size_t            i;

    if (cfi_doc_sink_has_text(s->out) != CF_FALSE) {
        t = s->out->reserve_text(s->out->ctx, (2u * n) + 1u);
        if (t == NULL) {
            return cf_error_set(s->err, CF_E_MEMORY, NULL, s->name,
                                "no room to write a TLV value as text");
        }
    } else if (n <= 127u) {
        t = s->text;
    } else {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: tag 0x%s needs sink text storage", s->name,
                           start, hex);
        cf_error_place_at(s->err, CF_REASON_STORAGE, 0, 0, start);
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        t[2u * i]        = digits[p[i] >> 4];
        t[(2u * i) + 1u] = digits[p[i] & 0xFu];
    }
    t[2u * n] = '\0';
    cf_value_text(&v, t, 2u * n);
    return tlv_emit(s, start, key, &v, CF_FALSE);
}

static cf_bool tlv_text(tlv_scan* s, const char* key, const char* hex, size_t start,
                        const unsigned char* p, size_t n) {
    cf_value v;

    while ((n > 0u) && (p[n - 1u] == 0u)) {
        --n;
    }
    if (memchr(p, 0, n) != NULL) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: tag 0x%s is text with a NUL inside", s->name,
                           start, hex);
        cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, start);
        return CF_FALSE;
    }
    if (!cf_text_is_utf8((const char*)p, n)) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: tag 0x%s is text that is not UTF-8", s->name,
                           start, hex);
        cf_error_place_at(s->err, CF_REASON_UTF8, 0, 0, start);
        return CF_FALSE;
    }
    cf_value_text(&v, (const char*)p, n);
    return tlv_emit(s, start, key, &v, CF_FALSE);
}

static cf_bool tlv_integer(tlv_scan* s, const cf_tlv_tag* e, const char* key,
                           const char* hex, size_t start, const unsigned char* p,
                           size_t n) {
    int      order = (e->order != 0) ? e->order : s->l->order;
    cf_u64   u;
    cf_value v;

    if ((n < 1u) || (n > 8u)) {
        (void)cf_error_set(
            s->err, CF_E_SOURCE, NULL, s->name,
            "%s, byte %zu: tag 0x%s is %U bytes, and an integer is 1 to 8", s->name,
            start, hex, (cf_u64)n);
        cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, start);
        return CF_FALSE;
    }
    u = tlv_number(p, n, order);
    if (e->type == CF_TLV_INT) {
        if ((n < 8u) && ((u >> ((8u * n) - 1u)) != 0u)) {
            u |= ~(cf_u64)0 << (8u * n); /* sign-extended from the top bit */
        }
        cf_value_int(&v, (cf_i64)u);
    } else {
        if (u > (cf_u64)CF_I64_MAX) {
            (void)cf_error_set(
                s->err, CF_E_SOURCE, NULL, s->name,
                "%s, byte %zu: tag 0x%s is %U, past the largest integer a "
                "configuration holds",
                s->name, start, hex, u);
            cf_error_place_at(s->err, CF_REASON_NUMBER_RANGE, 0, 0, start);
            return CF_FALSE;
        }
        cf_value_int(&v, (cf_i64)u);
    }
    return tlv_emit(s, start, key, &v, CF_FALSE);
}

#if CF_WITH_REAL
/* A single or a double by its bit pattern; Infinity and NaN are text, as
   CBOR's are. */
static cf_bool tlv_real(tlv_scan* s, const cf_tlv_tag* e, const char* key, size_t start,
                        const unsigned char* p, size_t n) {
    int    order = (e->order != 0) ? e->order : s->l->order;
    cf_u64 bits  = tlv_number(p, n, order);
    double d = (n == 4u) ? cf_f64_from_f32_bits((cf_u32)bits) : cf_f64_from_bits(bits);
    cf_value v;

    bits = cf_f64_bits(d);
    if (((bits >> 52) & 0x7FFu) == 0x7FFu) {
        const char* t = "nan";

        if ((bits & (((cf_u64)1 << 52) - 1u)) == 0) {
            t = ((bits >> 63) != 0) ? "-inf" : "inf";
        }
        cf_value_text(&v, t, strlen(t));
        return tlv_emit(s, start, key, &v, CF_TRUE);
    }
    cf_value_real(&v, d);
    return tlv_emit(s, start, key, &v, CF_FALSE);
}
#endif

static cf_bool tlv_seq(tlv_scan* s, size_t at, size_t end, const cf_tlv_tag* tags,
                       size_t n, cf_bool top);

/* One level deeper - a nest, or a list's array - as the flattener and
   every other reader count them. */
static cf_bool tlv_enter(tlv_scan* s, size_t start) {
    if ((s->depth + 1) > CF_MAX_DEPTH) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: nests deeper than %d levels", s->name, start,
                           (int)CF_MAX_DEPTH);
        cf_error_place_at(s->err, CF_REASON_DEPTH, 0, 0, start);
        return CF_FALSE;
    }
    ++s->depth;
    return CF_TRUE;
}

static cf_bool tlv_leave(tlv_scan* s) {
    --s->depth;
    if (!s->out->end(s->out->ctx)) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s: the document could not be recorded", s->name);
        cf_error_place(s->err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* A nest: a table under `key` (NULL: a list's element) whose members are
   the `n` bytes at `at`, read with `tags`. */
static cf_bool tlv_nest(tlv_scan* s, const char* key, const cf_tlv_tag* tags,
                        size_t ntags, size_t start, size_t at, size_t n,
                        const tlv_head* h) {
    const tlv_set around = s->in;

    if (!tlv_enter(s, start)) {
        return CF_FALSE;
    }
    if (!s->out->begin_table(s->out->ctx, key, (key != NULL) ? strlen(key) : 0)) {
        return tlv_refused(s, start, key);
    }
    if (around.keyed != CF_FALSE) {
        (void)tlv_set_of(h->key, &s->in); /* it is a set: the layout was checked */
    }
    if (!tlv_seq(s, at, at + n, tags, ntags, CF_FALSE)) {
        return CF_FALSE;
    }
    s->in = around;
    return tlv_leave(s);
}

/* A tag the layout does not name, by its policy: refused, skipped, or kept
   under "tag-" and its digits, as hex - or, a BER constructed one, as a
   table whose members are unknown too. */
static cf_bool tlv_unknown(tlv_scan* s, const tlv_head* h, const char* hex,
                           size_t start, const unsigned char* p, size_t at, size_t n) {
    size_t i;

    if (s->l->unknown == CF_TLV_UNKNOWN_SKIP) {
        return CF_TRUE;
    }
    if (s->l->unknown != CF_TLV_UNKNOWN_KEEP) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: tag 0x%s is not in the layout '%s'", s->name,
                           start, hex, tlv_name(s->l));
        cf_error_place_at(s->err, CF_REASON_UNSUPPORTED, 0, 0, start);
        return CF_FALSE;
    }
    (void)memcpy(s->ukey, "tag-", 4);
    for (i = 0; hex[i] != '\0'; ++i) {
        s->ukey[4u + i] = (char)cf_to_lower((unsigned char)hex[i]);
    }
    s->ukey[4u + i] = '\0';
    if ((s->l->kind == CF_TLV_BER) && tlv_ber_constructed(h->tag)) {
        return tlv_nest(s, s->ukey, NULL, 0, start, at, n, h);
    }
    return tlv_hexval(s, s->ukey, hex, start, p, n);
}

/* Whether the element's value is elements, read one by one. */
static cf_bool tlv_descends(const tlv_scan* s, const cf_tlv_tag* e, cf_u32 tag) {
    if (e != NULL) {
        return (((e->flags & CF_TLV_SKIP) == 0u) && (e->type == CF_TLV_NEST))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    return ((s->l->unknown == CF_TLV_UNKNOWN_KEEP) && (s->l->kind == CF_TLV_BER) &&
            tlv_ber_constructed(tag))
               ? CF_TRUE
               : CF_FALSE;
}

/* The `n` bytes at `at` of a stream's value longer than the window: gathered
   when its type reads bytes of any number, else passed over, NULL - every other
   type refuses such a length before it reads one. */
static cf_bool tlv_long(tlv_scan* s, const cf_tlv_tag* e, size_t at, size_t n,
                        const unsigned char** p) {
    cf_bool full = CF_FALSE;
    cf_bool reads;
    size_t  got;

    if (e == NULL) {
        reads = (s->l->unknown == CF_TLV_UNKNOWN_KEEP) ? CF_TRUE : CF_FALSE;
    } else {
        reads = (((e->flags & CF_TLV_SKIP) == 0u) &&
                 ((e->type == CF_TLV_TEXT) || (e->type == CF_TLV_HEX)))
                    ? CF_TRUE
                    : CF_FALSE;
    }
    *p = NULL;
    if (reads != CF_FALSE) {
        got = cfi_window_gather(s->w, s->out, &s->keep, 0u, (cf_u64)n, &full);
        *p  = (const unsigned char*)s->keep.p;
    } else {
        got = cfi_window_skip(s->w, (cf_u64)n);
    }
    s->off = at + got;
    if (full != CF_FALSE) {
        return cf_error_set(s->err, CF_E_MEMORY, NULL, s->name,
                            "no room for a TLV value of %zu bytes", n);
    }
    if ((got < n) && !cfi_window_failed(s->w)) {
        s->cut   = CF_TRUE;
        s->total = at + got;
    }
    return (got == n) ? CF_TRUE : CF_FALSE;
}

/* One element whose entry is `e`, under `key` (NULL: a list's element):
   its value is `n` bytes at `at`. */
static cf_bool tlv_element(tlv_scan* s, const cf_tlv_tag* e, const char* key,
                           const tlv_head* h, size_t start, size_t at, size_t n) {
    const unsigned char* p = tlv_ptr(s, at);
    char                 hex[TLV_HEX];
    cf_value             v;

    if (cfi_streamed(s->w) && (n > (size_t)CF_STREAM_WINDOW) &&
        !tlv_descends(s, e, h->tag) && !tlv_long(s, e, at, n, &p)) {
        return CF_FALSE;
    }
    tlv_shown(hex, s, h);
    if (e == NULL) {
        return tlv_unknown(s, h, hex, start, p, at, n);
    }
    if ((e->flags & CF_TLV_SKIP) != 0u) {
        return CF_TRUE; /* the layout knows it, and chose not to read it */
    }
    if (e->type == CF_TLV_RECORD) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: tag 0x%s is a record of %U bytes, which the "
                           "layout does not read",
                           s->name, start, hex, (cf_u64)n);
        cf_error_place_at(s->err, CF_REASON_UNSUPPORTED, 0, 0, start);
        return CF_FALSE;
    }
    if ((e->width != 0u) && (n != e->width)) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: tag 0x%s is %U bytes, and its entry says %u",
                           s->name, start, hex, (cf_u64)n, e->width);
        cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, start);
        return CF_FALSE;
    }
    switch (e->type) {
    case CF_TLV_TEXT:
        return tlv_text(s, key, hex, start, p, n);
    case CF_TLV_INT:
    case CF_TLV_UINT:
        return tlv_integer(s, e, key, hex, start, p, n);
    case CF_TLV_BCD:
        return tlv_bcd(s, key, hex, start, p, n);
    case CF_TLV_HEX:
        return tlv_hexval(s, key, hex, start, p, n);
    case CF_TLV_NEST:
        return tlv_nest(s, key, e->inner, e->ninner, start, at, n, h);
    case CF_TLV_BOOL:
        if (n != 1u) {
            (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                               "%s, byte %zu: tag 0x%s is %U bytes, and a bool is one",
                               s->name, start, hex, (cf_u64)n);
            cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, start);
            return CF_FALSE;
        }
        if ((s->l->flags & CF_TLV_DER) != 0u) {
            /* DER's BOOLEAN (X.690 section 11.1): FALSE 00, TRUE FF. */
            if ((p[0] != 0x00u) && (p[0] != 0xFFu)) {
                return tlv_fail(s, start, CF_REASON_SYNTAX,
                                "a boolean that is not 00 and not FF, which DER does "
                                "not allow");
            }
        } else if (p[0] > 1u) {
            (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                               "%s, byte %zu: tag 0x%s holds %u, and a bool is 0 or 1",
                               s->name, start, hex, (unsigned)p[0]);
            cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, start);
            return CF_FALSE;
        } else {
            /* every other case needs nothing */
        }
        cf_value_bool(&v, (p[0] != 0u) ? CF_TRUE : CF_FALSE);
        return tlv_emit(s, start, key, &v, CF_FALSE);
#if CF_WITH_REAL
    case CF_TLV_REAL:
        return tlv_real(s, e, key, start, p, n);
#endif
    default:
        break;
    }
    return tlv_fail(s, start, CF_REASON_UNSUPPORTED,
                    "a type this reader does not read");
}

/* A head packed into one byte. */
static void tlv_packed(const tlv_scan* s, size_t* at, tlv_head* h) {
    const unsigned b = *tlv_ptr(s, *at);

    if ((s->l->flags & CF_TLV_TAG_LOW) != 0u) {
        h->tag = b & ((1u << s->more.tag_bits) - 1u);
        h->len = b >> s->more.tag_bits;
    } else {
        h->tag = b >> s->more.length_bits;
        h->len = b & ((1u << s->more.length_bits) - 1u);
    }
    ++*at;
}

/* The length of a value that its entry's width gives. */
static cf_bool tlv_by_width(tlv_scan* s, size_t start, size_t* at, size_t end,
                            const cf_tlv_tag* tags, size_t n, tlv_head* h) {
    const cf_tlv_tag* e = tlv_find(s, tags, n, h);

    if (e == NULL) {
        char hex[TLV_HEX];

        tlv_shown(hex, s, h);
        return tlv_unknown(s, h, hex, start, NULL, *at, 0u);
    }
    if (e->width == 0u) {
        return tlv_len_read(s, start, at, end, &h->len);
    }
    h->len  = e->width;
    h->tail = (s->more.field_order == CF_TLV_ORDER_TVL) ? s->l->length_width : 0u;
    return CF_TRUE;
}

/* The head of the element at `*at`, there is one, advancing past it; `end_too` where
   the end tag may stand. */
static cf_bool tlv_head_read(tlv_scan* s, size_t* at, size_t end,
                             const cf_tlv_tag* tags, size_t n, cf_bool end_too,
                             tlv_head* h) {
    const size_t  start = *at;
    const cf_bool ltv = (s->more.field_order == CF_TLV_ORDER_LTV) ? CF_TRUE : CF_FALSE;

    h->len  = 0u;
    h->tail = 0u;
    if (s->more.tag_bits != 0u) {
        tlv_packed(s, at, h);
    } else if ((ltv && !tlv_len_read(s, start, at, end, &h->len)) ||
               !tlv_tag_read(s, at, end, h)) {
        return CF_FALSE;
    } else {
        /* the length, where it is not read yet, follows */
    }
    h->ends = (end_too && (h->tag == s->l->end_tag)) ? CF_TRUE : CF_FALSE;
    if (ltv || (s->more.tag_bits != 0u)) {
        return CF_TRUE;
    }
    if (h->ends != CF_FALSE) {
        return (((s->l->flags & CF_TLV_END_LENGTH) == 0u) ||
                tlv_len_read(s, start, at, end, &h->len))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    return s->more.by_width ? tlv_by_width(s, start, at, end, tags, n, h)
                            : tlv_len_read(s, start, at, end, &h->len);
}

/* The length that is after a value of `len` bytes, which has to say the same. */
static cf_bool tlv_tail(tlv_scan* s, size_t start, size_t* at, size_t* end, cf_bool top,
                        const tlv_head* h) {
    cf_u64 said = 0u;

    if (!tlv_more(s, *at, h->tail, end, top) ||
        !tlv_len_read(s, start, at, *end, &said)) {
        return CF_FALSE;
    }
    if (said != h->len) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: the length says %U, the tag is %U wide",
                           s->name, start, said, h->len);
        cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, start);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* Where an earlier run of the tag of `e` in this level, from `from` to `upto`,
   ended; 0 when there was none. The elements were read once already. */
static size_t tlv_ran_before(tlv_scan* s, size_t from, size_t upto, const cf_tlv_tag* e,
                             const cf_tlv_tag* tags, size_t n) {
    size_t ended = 0;

    for (;;) {
        tlv_head h;

        tlv_pad(s, &from, upto);
        if (from >= upto) {
            break;
        }
        if (!tlv_head_read(s, &from, upto, tags, n, CF_FALSE, &h)) {
            break;
        }
        from += (size_t)h.len + h.tail;
        if (s->in.keyed ? (memcmp(h.key, tlv_key_of(e), TLV_KEY) == 0)
                        : (h.tag == e->tag)) {
            ended = from;
        }
    }
    return ended;
}

/* The gathered bytes as what they are: a place a slot. */
static size_t* tlv_ran_at(const tlv_scan* s) {
    void* at = s->ran.p;

    return (size_t*)at;
}

/* The element of a list tag `e`, at `start`: the array opens at its first
   element, and a second run of it is refused, as INI's name[] lines are
   (D-60) - it would restart the count. `*open` is the list open here; `slot`
   is where a stream, which cannot read the level again, notes the list's end. */
static cf_bool tlv_list(tlv_scan* s, const cf_tlv_tag* e, const cf_tlv_tag** open,
                        size_t level, size_t slot, size_t start, const cf_tlv_tag* tags,
                        size_t n) {
    size_t ended;

    if (*open == e) {
        return CF_TRUE;
    }
    ended = (cfi_streamed(s->w)) ? tlv_ran_at(s)[slot]
                                 : tlv_ran_before(s, level, start, e, tags, n);
    if (ended != 0u) {
        char hex[TLV_HEX];

        tlv_show(hex, s->l, &s->in, s->in.keyed ? tlv_key_of(e) : NULL, e->tag);
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: tag 0x%s continues a list that ended at byte "
                           "%zu",
                           s->name, start, hex, ended);
        cf_error_place_at(s->err, CF_REASON_STRUCTURE, 0, 0, start);
        return CF_FALSE;
    }
    if (!tlv_enter(s, start)) {
        return CF_FALSE;
    }
    if (!s->out->begin_array(s->out->ctx, e->key, strlen(e->key))) {
        return tlv_refused(s, start, e->key);
    }
    *open = e;
    return CF_TRUE;
}

/* Whether `e` is read as a list: flagged so, and not skipped. */
static cf_bool tlv_is_list(const cf_tlv_tag* e) {
    if ((e == NULL) || ((e->flags & CF_TLV_LIST) == 0u)) {
        return CF_FALSE;
    }
    return ((e->flags & CF_TLV_SKIP) == 0u) ? CF_TRUE : CF_FALSE;
}

/* The list open in this level, if any, closed. */
static cf_bool tlv_close(tlv_scan* s, const cf_tlv_tag** open) {
    if (*open == NULL) {
        return CF_TRUE;
    }
    *open = NULL;
    return tlv_leave(s);
}

/* A place for the end of each list of a stream's level, `n` tags. */
static cf_bool tlv_lists(tlv_scan* s, size_t n) {
    if (!cfi_streamed(s->w) || (n == 0u)) {
        return CF_TRUE;
    }
    if (!cf_sink_grow(s->out, &s->ran.p, &s->ran.cap, s->nran * sizeof(size_t),
                      (s->nran + n) * sizeof(size_t))) {
        return cf_error_set(s->err, CF_E_MEMORY, NULL, s->name,
                            "no room for a level of %zu tags", n);
    }
    (void)memset(s->ran.p + (s->nran * sizeof(size_t)), 0, n * sizeof(size_t));
    s->nran += n;
    return CF_TRUE;
}

/* An element that says more bytes than the `left` there are. */
static cf_bool tlv_over(tlv_scan* s, size_t start, const tlv_head* h, size_t left) {
    const cf_u64 len = h->len;
    char         hex[TLV_HEX];

    if (s->more.by_width != CF_FALSE) {
        (void)cf_error_set(
            s->err, CF_E_SOURCE, NULL, s->name,
            "%s, byte %zu: a value cut short: %zu bytes are left, the tag is "
            "%U wide",
            s->name, start, left, len);
        cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
        return CF_FALSE;
    }
    tlv_shown(hex, s, h);
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                       "%s, byte %zu: tag 0x%s says %U bytes, and %zu are left",
                       s->name, start, hex, len, left);
    cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
    return CF_FALSE;
}

/* Nothing may follow the end tag, which ended at `at`. */
static cf_bool tlv_done(tlv_scan* s, size_t at, size_t end) {
    if (cfi_streamed(s->w) != CF_FALSE) {
        cfi_window_take(s->w, at - s->off);
        s->off = at;
        end    = at + cfi_window_skip(s->w, ~(cf_u64)0);
        if (cfi_window_failed(s->w) != CF_FALSE) {
            return CF_FALSE;
        }
    }
    if (at != end) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: %zu bytes after the end tag", s->name, at,
                           end - at);
        cf_error_place_at(s->err, CF_REASON_TRAILING, 0, 0, at);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* The elements from `at` to `end` of one table; the top level ends at the
   end tag when the layout has one. */
static cf_bool tlv_seq(tlv_scan* s, size_t at, size_t end, const cf_tlv_tag* tags,
                       size_t n, cf_bool top) {
    const cf_tlv_layout* l     = s->l;
    const cf_tlv_tag*    open  = NULL;
    const size_t         level = at;
    const size_t         slots = s->nran;

    if (!tlv_lists(s, n)) {
        return CF_FALSE;
    }
    for (;;) {
        size_t            start;
        tlv_head          h;
        cf_u64            len;
        const cf_tlv_tag* e;
        const char*       key;
        size_t            slot;

        if (!tlv_next(s, &at, &end, top)) {
            return CF_FALSE;
        }
        if (at >= end) {
            break;
        }
        start = at;
        if (!tlv_head_read(
                s, &at, end, tags, n,
                (top && ((l->flags & CF_TLV_END) != 0u)) ? CF_TRUE : CF_FALSE, &h)) {
            return CF_FALSE;
        }
        len = h.len;
        if (h.ends != CF_FALSE) {
            if (!tlv_close(s, &open)) {
                return CF_FALSE;
            }
            if (len != 0u) {
                (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                                   "%s, byte %zu: the end tag has a length of %U; it "
                                   "must be 0",
                                   s->name, start, len);
                cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, start);
                return CF_FALSE;
            }
            return tlv_done(s, at, end);
        }
        if ((len <= (cf_u64)(end - at)) &&
            !tlv_more(s, at,
                      (len > (cf_u64)CF_STREAM_WINDOW) ? (size_t)CF_STREAM_WINDOW
                                                       : (size_t)len,
                      &end, top)) {
            return CF_FALSE;
        }
        if (len > (cf_u64)(end - at)) {
            return tlv_over(s, start, &h, end - at);
        }
        e    = tlv_find(s, tags, n, &h);
        slot = (e != NULL) ? (slots + (size_t)(e - tags)) : slots;
        if ((open != NULL) && (e != open)) {
            if (!tlv_close(s, &open)) {
                return CF_FALSE;
            }
        }
        key = (e != NULL) ? e->key : NULL;
        if (tlv_is_list(e) != CF_FALSE) {
            if (!tlv_list(s, e, &open, level, slot, start, tags, n)) {
                return CF_FALSE;
            }
            key = NULL; /* an element of the list's array */
        }
        if (!tlv_element(s, e, key, &h, start, at, (size_t)len)) {
            /* The whole read has it that the outermost says too much. */
            if (!top || !s->cut) {
                return CF_FALSE;
            }
            tlv_set_top(l, &s->in);
            return tlv_over(s, start, &h, s->total - at);
        }
        at += (size_t)len;
        if ((h.tail != 0u) && !tlv_tail(s, start, &at, &end, top, &h)) {
            return CF_FALSE;
        }
        if (cfi_streamed(s->w) && tlv_is_list(e)) {
            tlv_ran_at(s)[slot] = at;
        }
    }
    s->nran = slots;
    if (!tlv_close(s, &open)) {
        return CF_FALSE;
    }
    if (top && ((l->flags & CF_TLV_END) != 0u)) {
        char hex[TLV_HEX];

        tlv_hex(hex, l->end_tag, tlv_tag_bytes(l, &s->in, l->end_tag));
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s: the document ends at byte %zu without the end tag 0x%s",
                           s->name, end, hex);
        cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, end);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* The document, `n` bytes of it where that is known. */
static cf_bool tlv_document(tlv_scan* s, size_t n) {
    if (!tlv_more(s, 0u, 1u, &n, CF_TRUE)) {
        return CF_FALSE;
    }
    if (n == 0u) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s: the document is empty", s->name);
        cf_error_place_at(s->err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    if (!s->out->begin_table(s->out->ctx, NULL, 0)) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name, "%s: sink refused",
                           s->name);
        cf_error_place(s->err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    if (!tlv_seq(s, 0, n, s->l->tags, s->l->ntags, CF_TRUE)) {
        return CF_FALSE;
    }
    if (!s->out->end(s->out->ctx)) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s: the document could not be recorded", s->name);
        cf_error_place(s->err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* What the layout says of the read as a whole. */
static void tlv_begin(tlv_scan* s) {
    cfi_tlv_more_of(s->l, &s->more);
    tlv_set_top(s->l, &s->in);
    s->head = TLV_HEAD;
    if (s->l->kind == CF_TLV_KLV) {
        s->head = TLV_HEAD_KLV;
    }
}

static cf_bool tlv_decode(const cf_codec* self, const cf_blob* in,
                          const cf_doc_sink* out, cf_error* err) {
    tlv_scan s;

    (void)memset(&s, 0, offsetof(tlv_scan, where));
    s.base = (const unsigned char*)in->p;
    s.l    = (const cf_tlv_layout*)self->data;
    tlv_begin(&s);
    s.name  = (in->name != NULL) ? in->name : "<tlv>";
    s.out   = out;
    s.err   = err;
    s.depth = 1;
    return tlv_document(&s, (in->p != NULL) ? in->n : 0);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool tlv_decode_stream(const cf_codec* self, cf_feed* in,
                                 const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    tlv_scan   s;

    if (!cfi_window_sink(&w, in, out, err)) {
        return CF_FALSE;
    }
    (void)memset(&s, 0, offsetof(tlv_scan, where));
    s.base = (const unsigned char*)w.buf;
    s.l    = (const cf_tlv_layout*)self->data;
    tlv_begin(&s);
    s.name  = (in->name != NULL) ? in->name : "<feed>";
    s.out   = out;
    s.err   = err;
    s.depth = 1;
    s.w     = &w;
    return tlv_document(&s, TLV_UNKNOWN_END);
}
#define TLV_STREAM tlv_decode_stream
#else
#define TLV_STREAM NULL
#endif

const cf_tlv_layout* cfi_tlv_layout_of(const cf_codec* c) {
    return ((c != NULL) && (c->decode_self == tlv_decode))
               ? (const cf_tlv_layout*)c->data
               : NULL;
}

/* A layout with its size: CF_TLV_LAYOUT_INIT's, or a later one's. */
static cf_bool tlv_sized(const cf_tlv_layout* l) {
    if (l == NULL) {
        return CF_FALSE;
    }
    return (l->size >= offsetof(cf_tlv_layout, ntags) + sizeof(size_t)) ? CF_TRUE
                                                                        : CF_FALSE;
}

cf_bool cf_tlv_codec_sized(cf_codec* out, size_t out_size, const cf_tlv_layout* layout,
                           cf_error* err) {
    if ((out == NULL) || (out_size < offsetof(cf_codec, data) + sizeof(const void*))) {
        return cf_error_set(
            err, CF_E_DEFINITION, NULL, (layout != NULL) ? layout->name : NULL,
            "this cf_codec is %zu bytes, from before 1.5, and has no room "
            "for a layout",
            out_size);
    }
    (void)memset(out, 0, out_size);
    if (!tlv_sized(layout)) {
        return cf_error_set(
            err, CF_E_DEFINITION, NULL, (layout != NULL) ? layout->name : NULL,
            "layout '%s': no layout, or one without its size "
            "(CF_TLV_LAYOUT_INIT)",
            ((layout != NULL) && (layout->name != NULL)) ? layout->name : "");
    }
    if (!tlv_check(layout, err)) {
        return CF_FALSE;
    }
    out->size       = (out_size < sizeof *out) ? out_size : sizeof *out;
    out->name       = layout->name;
    out->extensions = layout->extensions;
    out->caps = CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS | CF_CODEC_BINARY |
                CF_CODEC_SCHEMA | CF_CODEC_NAMED_ONLY;
    out->decode_self = tlv_decode;
    out->data        = layout;
    if (out_size >= offsetof(cf_codec, decode_stream) + sizeof out->decode_stream) {
        out->decode_stream = TLV_STREAM;
    }
    return CF_TRUE;
}

#else /* !CF_WITH_TLV */

cf_bool cf_tlv_codec_sized(cf_codec* out, size_t out_size, const cf_tlv_layout* layout,
                           cf_error* err) {
    (void)out;
    (void)out_size;
    if (layout != NULL && layout->name != NULL) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, layout->name,
                            "'%s' is a TLV layout, and this build was compiled without "
                            "CF_WITH_TLV",
                            layout->name);
    }
    return cf_error_set(
        err, CF_E_CAPABILITY, NULL, NULL,
        "a TLV layout, and this build was compiled without CF_WITH_TLV");
}

#endif /* CF_WITH_TLV */
