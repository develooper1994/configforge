/* test_keyspace.c - flat key space, provenance chain, determinism. */
#include "configforge/cf_keyspace.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

/* Precedence ranks, lower wins. */
enum { SRC_CLI = 0, SRC_ENV = 1, SRC_USER = 2, SRC_SYS = 3, SRC_DEFAULT = 4 };

static void add_int(cf_keyspace* ks, const char* k, int src, cf_i64 n, const char* at) {
    cf_value v;
    cf_value_int(&v, n);
    check(cf_ks_add(ks, k, strlen(k), src, &v, at), "add int");
}

static void add_text(cf_keyspace* ks, const char* k, int src, const char* s,
                     const char* at) {
    cf_value v;
    cf_value_text(&v, s, strlen(s));
    check(cf_ks_add(ks, k, strlen(k), src, &v, at), "add text");
}

static void test_key_validation(void) {
    check(cf_key_valid("server.port", 11), "dotted key valid");
    check(cf_key_valid("a", 1), "single segment valid");
    check(cf_key_valid("server.listeners.0.port", 23), "index segment valid");
    check(cf_key_valid("tls_min-version", 15), "underscore and dash valid");

    check(!cf_key_valid("", 0), "empty rejected");
    check(!cf_key_valid(".a", 2), "leading dot rejected");
    check(!cf_key_valid("a.", 2), "trailing dot rejected");
    check(!cf_key_valid("a..b", 4), "empty segment rejected");
    check(!cf_key_valid("a b", 3), "space rejected");

    /* Uppercase is rejected rather than folded. Folding is how two
       distinct keys quietly become one, and in a Turkish locale a
       libc fold would not even agree with itself across systems. */
    check(!cf_key_valid("Server.Port", 11), "uppercase rejected");
    check(!cf_key_valid("SERVER_PORT", 11), "env spelling rejected as a key");

    /* D-310: XML's prefix and its text beside attributes, and nothing that a
       reference, "${key:-text}" or "${name::text}", would read another way. */
    check(cf_key_valid("p:port", 6) && cf_key_valid("a.xmlns:p2.b", 12), "a prefix");
    check(cf_key_valid("#text", 5) && cf_key_valid("a.#text", 7), "the text beside");
    check(!cf_key_valid(":a", 2) && !cf_key_valid("a:", 2) &&
              !cf_key_valid("a.:b", 4) && !cf_key_valid("a:.b", 4),
          "a colon at an end of a segment rejected");
    check(!cf_key_valid("a:-b", 4) && !cf_key_valid("a-:b", 4) &&
              !cf_key_valid("a::b", 4),
          "a colon that a reference would take rejected");
    check(!cf_key_valid("#", 1) && !cf_key_valid("a#b", 3) && !cf_key_valid("##a", 3) &&
              !cf_key_valid("a.#", 3) && !cf_key_valid("#:a", 3),
          "a number sign that begins no name rejected");

    check(cf_key_segments("a.b.c", 5) == 3, "three segments");
    check(cf_key_segments("a", 1) == 1, "one segment");
    check(cf_key_segments("bad key", 7) == 0, "invalid key has no segments");
}

static void test_precedence(cf_arena* ar) {
    cf_keyspace     ks;
    const cf_entry* e;
    const cf_value* v;

    check(cf_ks_init(&ks, ar, 4), "keyspace init");

    /* Deliberately out of precedence order, to prove the chain is
       ordered by rank and not by arrival. */
    add_int(&ks, "server.port", SRC_DEFAULT, 8080, NULL);
    add_int(&ks, "server.port", SRC_USER, 3000, "app.toml:14:3");
    add_int(&ks, "server.port", SRC_ENV, 9090, "MYAPP_SERVER_PORT");
    add_text(&ks, "server.host", SRC_DEFAULT, "0.0.0.0", NULL);

    cf_ks_resolve(&ks);

    v = cf_ks_get(&ks, "server.port", 11);
    check(v != NULL && v->type == CF_TYPE_INT && v->u.i == 9090,
          "highest precedence wins");

    e = cf_ks_find(&ks, "server.port", 11);
    check(e != NULL, "entry found");
    if (e == NULL) {
        return;
    }
    check(e->selected != NULL && e->selected->source == SRC_ENV,
          "selected is the env candidate");

    /* The whole point: the losers are still there, in order, with the
       reason they lost. A resolver that discarded them could not
       explain itself afterwards. */
    {
        const cf_candidate* c = e->chain;
        check(c != NULL && c->source == SRC_ENV && c->outcome == CF_OUT_SELECTED,
              "chain[0] env selected");
        if (c == NULL) {
            return;
        }
        check(c->at != NULL && strcmp(c->at, "MYAPP_SERVER_PORT") == 0,
              "chain[0] keeps its location");
        c = c->next;
        check(c != NULL && c->source == SRC_USER && c->outcome == CF_OUT_SHADOWED,
              "chain[1] user shadowed");
        if (c == NULL) {
            return;
        }
        check(c->at != NULL && strcmp(c->at, "app.toml:14:3") == 0,
              "chain[1] keeps file:line:col");
        check(c->value.u.i == 3000, "shadowed value still readable");
        c = c->next;
        check(c != NULL && c->source == SRC_DEFAULT && c->outcome == CF_OUT_SHADOWED,
              "chain[2] default shadowed");
        check(c != NULL && c->next == NULL, "chain ends");
    }

    check(cf_ks_count(&ks) == 2, "two distinct keys");
    check(cf_ks_get(&ks, "no.such.key", 11) == NULL, "absent key is NULL");
}

static void test_rejected_is_skipped(cf_arena* ar) {
    cf_keyspace     ks;
    const cf_entry* e;
    const cf_value* v;
    cf_value        bad;

    cf_ks_init(&ks, ar, 4);
    cf_value_int(&bad, 1);
    /* Rejection is recorded when the value is read, not patched in
       afterwards: that is where a conversion or range failure actually
       happens. */
    check(cf_ks_reject(&ks, "a.b", 3, SRC_ENV, &bad, "ENV", "out of range"),
          "rejected candidate recorded");
    add_int(&ks, "a.b", SRC_DEFAULT, 2, NULL);

    cf_ks_resolve(&ks);

    v = cf_ks_get(&ks, "a.b", 3);
    check(v != NULL && v->u.i == 2, "rejected candidate is skipped");

    e = cf_ks_find(&ks, "a.b", 3);
    check(e->chain->outcome == CF_OUT_REJECTED, "rejection survives resolve");
    check(e->chain->reason != NULL, "rejection reason retained");
}

/* Within one source the later occurrence wins. That is the convention
   everywhere a source can repeat a key, and getting it backwards made a
   response file beat the arguments typed after it. */
static void test_later_occurrence_wins(cf_arena* ar) {
    cf_keyspace         ks;
    const cf_value*     v;
    const cf_entry*     e;
    const cf_candidate* c;

    cf_ks_init(&ks, ar, 4);
    add_int(&ks, "a.b", SRC_CLI, 1, "argv[1]");
    add_int(&ks, "a.b", SRC_CLI, 2, "argv[2]");
    add_int(&ks, "a.b", SRC_CLI, 3, "argv[3]");
    add_int(&ks, "a.b", SRC_DEFAULT, 99, NULL);
    cf_ks_resolve(&ks);

    v = cf_ks_get(&ks, "a.b", 3);
    check(v != NULL && v->u.i == 3, "the last of three wins");

    /* And the earlier ones are shadowed rather than dropped, so
       explain() can still show that the option was given twice. */
    e = cf_ks_find(&ks, "a.b", 3);
    c = (e != NULL) ? e->chain : NULL;
    check(c != NULL && c->value.u.i == 3, "chain leads with the winner");
    c = (c != NULL) ? c->next : NULL;
    check(c != NULL && c->value.u.i == 2, "then the one before it");
    c = (c != NULL) ? c->next : NULL;
    check(c != NULL && c->value.u.i == 1, "then the first");

    /* Rank still beats order: a later default does not overtake an
       earlier command line. */
    c = (c != NULL) ? c->next : NULL;
    check(c != NULL && c->value.u.i == 99,
          "and the lower-precedence source is last whenever it arrived");
}

static void test_sorted_and_search(cf_arena* ar) {
    cf_keyspace ks;
    size_t      i;

    cf_ks_init(&ks, ar, 2);
    add_int(&ks, "z.z", SRC_DEFAULT, 1, NULL);
    add_int(&ks, "a.a", SRC_DEFAULT, 2, NULL);
    add_int(&ks, "m.m", SRC_DEFAULT, 3, NULL);
    add_int(&ks, "b.b", SRC_DEFAULT, 4, NULL);
    add_int(&ks, "c.c", SRC_DEFAULT, 5, NULL); /* forces a grow */
    cf_ks_resolve(&ks);

    check(cf_ks_count(&ks) == 5, "five keys after growth");
    check(cf_ks_is_sorted(&ks), "sorted invariant holds");
    for (i = 1; i < cf_ks_count(&ks); ++i) {
        const cf_entry* p = cf_ks_at(&ks, i - 1);
        const cf_entry* q = cf_ks_at(&ks, i);
        check(cf_key_cmp(p->key, p->keylen, q->key, q->keylen) < 0,
              "entries in byte order");
    }
    check(cf_ks_get(&ks, "m.m", 3) != NULL, "binary search finds middle");
    check(cf_ks_get(&ks, "a.a", 3) != NULL, "binary search finds first");
    check(cf_ks_get(&ks, "z.z", 3) != NULL, "binary search finds last");
    check(cf_ks_get(&ks, "n.n", 3) == NULL, "binary search rejects absent");
}

static void build(cf_keyspace* ks, cf_arena* ar, int reverse) {
    cf_ks_init(ks, ar, 4);
    if (reverse) {
        add_text(ks, "server.host", SRC_DEFAULT, "0.0.0.0", NULL);
        add_int(ks, "server.port", SRC_ENV, 9090, "E");
        add_int(ks, "server.port", SRC_DEFAULT, 8080, NULL);
    } else {
        add_int(ks, "server.port", SRC_DEFAULT, 8080, NULL);
        add_int(ks, "server.port", SRC_ENV, 9090, "OTHER_NAME");
        add_text(ks, "server.host", SRC_DEFAULT, "0.0.0.0", NULL);
    }
    cf_ks_resolve(ks);
}

static void test_determinism(cf_arena* ar) {
    cf_keyspace a, b;

    build(&a, ar, 0);
    build(&b, ar, 1);

    /* Same resolved configuration, different insertion order and
       different locations: the digest must agree, because it is over
       the resolved values and not over how they got there. */
    check(cf_ks_digest(&a) == cf_ks_digest(&b),
          "digest is independent of insertion order");

    {
        cf_keyspace c;
        cf_ks_init(&c, ar, 4);
        add_int(&c, "server.port", SRC_ENV, 9091, NULL);
        add_text(&c, "server.host", SRC_DEFAULT, "0.0.0.0", NULL);
        cf_ks_resolve(&c);
        check(cf_ks_digest(&a) != cf_ks_digest(&c),
              "digest changes when a value changes");
    }
    {
        cf_keyspace d;
        cf_ks_init(&d, ar, 4);
        add_text(&d, "server.port", SRC_ENV, "9090", NULL);
        add_text(&d, "server.host", SRC_DEFAULT, "0.0.0.0", NULL);
        cf_ks_resolve(&d);
        check(cf_ks_digest(&a) != cf_ks_digest(&d),
              "digest distinguishes int 9090 from text 9090");
    }
}

static void test_exhaustion(void) {
    static char buf[4096];
    cf_arena*   ar = cf_arena_fixed(buf, sizeof buf);
    cf_keyspace ks;
    int         added = 0;
    char        key[32];
    int         i;

    check(cf_ks_init(&ks, ar, 4), "init inside a fixed arena");
    /* A key space whose init failed must refuse work rather than
       crash: found by AddressSanitizer, not by reading. */
    {
        cf_keyspace dead;
        cf_value    v;
        static char tiny[8];
        cf_arena*   small = cf_arena_fixed(tiny, sizeof tiny);
        cf_value_int(&v, 1);
        dead.cands = NULL;
        check(!cf_ks_init(&dead, small, 4) || small == NULL,
              "init fails in a hopeless arena");
        check(!cf_ks_add(&dead, "a.b", 3, 0, &v, NULL),
              "a failed key space refuses adds");
    }
    for (i = 0; i < 500; ++i) {
        cf_value v;
        size_t   n = (size_t)cf_fmt(key, sizeof key, "k.%d", i);
        cf_value_int(&v, (cf_i64)i);
        if (!cf_ks_add(&ks, key, n, SRC_DEFAULT, &v, NULL)) {
            break;
        }
        ++added;
    }
    /* Exhaustion must be a clean refusal, not a crash and not silent
       growth. This is the freestanding contract. */
    check(added > 0, "some keys fit");
    check(added < 500, "arena refuses once full");
    cf_ks_resolve(&ks);
    /* Resolution needs scratch space of its own, so a space built to
       the very edge of a fixed arena may not be resolvable. Either
       outcome is acceptable; silently producing a wrong count is not. */
    check(cf_ks_count(&ks) == (size_t)added || cf_ks_count(&ks) == 0,
          "count is exact or resolution refused, never wrong");
}

/* Exercise both merge-buffer parities and an odd tail, including a
   single element, keys with shared prefixes and ties within one rank. */
static void test_group_boundaries(cf_arena* ar) {
    static const unsigned    counts[] = {1u, 3u, 5u, 9u, 17u, 33u};
    static const char* const keys[]   = {"app.a", "app.ab", "app.b"};
    size_t                   k;

    for (k = 0; k < sizeof counts / sizeof counts[0]; ++k) {
        cf_keyspace ks;
        unsigned    last[3]          = {0u, 0u, 0u};
        unsigned    counts_by_key[3] = {0u, 0u, 0u};
        unsigned    i;
        unsigned    n = counts[k];

        if (!cf_ks_init(&ks, ar, n)) {
            check(CF_FALSE, "group fixture initializes");
            return;
        }
        for (i = 0; i < n; ++i) {
            unsigned key = (2u * i + 1u) % 3u;
            if (key == 2u) {
                cf_value v;
                cf_value_int(&v, (cf_i64)i);
                check(cf_ks_reject(&ks, keys[key], strlen(keys[key]), SRC_USER, &v,
                                   "same rank", "refused"),
                      "rejected-only final group keeps its candidates");
            } else {
                add_int(&ks, keys[key], SRC_USER, (cf_i64)i, "same rank");
            }
            last[key] = i;
            ++counts_by_key[key];
        }
        if (!cf_ks_resolve(&ks)) {
            check(CF_FALSE, "group fixture resolves");
            return;
        }
        check(cf_ks_count(&ks) == (n == 1u ? 1u : 3u), "every distinct key survives");
        for (i = 0; i < 3u; ++i) {
            const cf_entry*     e = cf_ks_find(&ks, keys[i], strlen(keys[i]));
            const cf_candidate* c;
            unsigned            len = 0u;
            if (counts_by_key[i] == 0u) {
                check(e == NULL, "an absent group stays absent");
                continue;
            }
            check(e != NULL &&
                      (i == 2u ? e->selected == NULL
                               : e->selected == e->chain && e->selected != NULL),
                  "only a group with an eligible candidate selects its chain head");
            if (e == NULL || e->chain == NULL) {
                continue;
            }
            for (c = e->chain; c != NULL && len < n; c = c->next) {
                check(c->value.type == CF_TYPE_INT &&
                          c->value.u.i == (cf_i64)last[i] - (cf_i64)(3u * len),
                      "every tied occurrence keeps newest-first order");
                check(c->outcome ==
                          (i == 2u ? CF_OUT_REJECTED
                                   : (len == 0u ? CF_OUT_SELECTED : CF_OUT_SHADOWED)),
                      "candidate outcomes are unchanged across group boundaries");
                ++len;
            }
            check(c == NULL && len == counts_by_key[i],
                  "a group ends here, even when the next key shares its prefix");
        }
    }
}

static void add_three_groups(cf_keyspace* ks) {
    add_int(ks, "app.a", SRC_USER, 1, NULL);
    add_int(ks, "app.ab", SRC_USER, 2, NULL);
    add_int(ks, "app.a", SRC_USER, 3, NULL);
}

/* Calibrate three fixed limits without assuming pointer size, alignment,
   or arena header width: no sort buffer, one buffer, two buffers only. */
static void test_group_resolution_exhaustion(void) {
    static char buf[4096];
    cf_arena*   ar = cf_arena_fixed(buf, sizeof buf);
    cf_keyspace ks;
    size_t      limits[3], overhead, i;

    if (ar == NULL || !cf_ks_init(&ks, ar, 3u)) {
        check(CF_FALSE, "group allocation fixture initializes");
        return;
    }
    add_three_groups(&ks);
    overhead  = sizeof buf - cf_arena_capacity(ar);
    limits[0] = overhead + cf_arena_used(ar);
    for (i = 1u; i < 3u; ++i) {
        if (cf_arena_alloc(ar, 3u * sizeof(cf_cand_rec*)) == NULL) {
            check(CF_FALSE, "calibrate the sort buffer footprint");
            return;
        }
        limits[i] = overhead + cf_arena_used(ar);
    }
    cf_arena_free(ar);
    for (i = 0u; i < 3u; ++i) {
        ar = cf_arena_fixed(buf, limits[i]);
        if (ar == NULL || !cf_ks_init(&ks, ar, 3u)) {
            check(CF_FALSE, "group fixture fits before resolution");
            return;
        }
        add_three_groups(&ks);
        check(!cf_ks_resolve(&ks) && cf_ks_count(&ks) == 0u,
              "fixed arena refusal never exposes a partial key group");
        cf_arena_free(ar);
    }
}

/* One alignment charge; the caller's mutable source strings stay unrelated
   to the copies. Embedded zero bytes do not shorten the value. */
static void test_fixed_candidate_strings(void) {
    static unsigned char buffer[8192];
    cf_arena*            ar = cf_arena_fixed(buffer, sizeof buffer);
    cf_keyspace          ks;
    cf_value             v;
    char                 key[]      = "aa";
    char                 value[]    = {'b', '\0', 'c'};
    char                 location[] = "where:1";
    size_t               before, delta, alignment, remaining;
    const cf_entry*      e;
    const cf_candidate*  selected;

    if (ar == NULL || !cf_ks_init(&ks, ar, 4u)) {
        check(CF_FALSE, "packed fixture initializes");
        return;
    }
    cf_value_text(&v, value, sizeof value);
    before = cf_arena_used(ar);
    check(cf_ks_add(&ks, key, strlen(key), SRC_USER, &v, location),
          "packed strings fit");
    delta  = cf_arena_used(ar) - before;
    before = cf_arena_used(ar);
    check(cf_arena_alloc(ar, sizeof key + sizeof value + 1u + sizeof location) != NULL,
          "reference single reservation fits");
    check(delta == cf_arena_used(ar) - before,
          "candidate strings charge alignment once");

    key[0]      = 'z';
    value[2]    = 'z';
    location[0] = 'z';
    check(cf_ks_resolve(&ks), "packed keys resolve");
    e        = cf_ks_find(&ks, "aa", 2u);
    selected = e != NULL ? e->selected : NULL;
    if (selected == NULL) {
        check(CF_FALSE, "packed key survives caller mutation");
        return;
    }
    check(selected->value.type == CF_TYPE_TEXT && selected->value.u.t.n == 3u &&
              memcmp(selected->value.u.t.p, "b\0c", 4u) == 0,
          "packed text preserves length, embedded zero and terminator");
    check(selected->at != NULL && strcmp(selected->at, "where:1") == 0,
          "packed provenance survives caller mutation");
    cf_arena_free(ar);

    ar = cf_arena_fixed(buffer, sizeof buffer);
    if (ar == NULL || !cf_ks_init(&ks, ar, 4u)) {
        check(CF_FALSE, "initialize the fixed refusal fixture");
        return;
    }
    before = cf_arena_used(ar);
    if (cf_arena_alloc(ar, 1u) == NULL) {
        check(CF_FALSE, "calibrate fixed allocation alignment");
        return;
    }
    alignment = cf_arena_used(ar) - before;
    remaining = cf_arena_capacity(ar) - cf_arena_used(ar);
    remaining -= remaining % alignment;
    if (remaining != 0u && cf_arena_alloc(ar, remaining) == NULL) {
        check(CF_FALSE, "fill the fixed arena without prior refusal");
        return;
    }
    before = cf_arena_used(ar);
    check(!cf_ks_add(&ks, "aa", 2u, SRC_USER, &v, location) && ks.ncand == 0u,
          "refused fixed candidate is never published");
    check(cf_arena_used(ar) == before, "refused candidate consumes no arena space");
    check(cf_ks_resolve(&ks) && cf_ks_count(&ks) == 0u,
          "nothing resolves from the refused candidate");
    cf_arena_free(ar);
}

static void* capped_take(void* context, size_t bytes) {
    const size_t* cap = (const size_t*)context;

    return bytes <= *cap ? malloc(bytes) : NULL;
}

static void capped_release(void* context, void* p) {
    (void)context;
    free(p);
}

/* Separate dynamic reservations fit this allocator. Joining them would
   reject the same input, despite the allocator having enough total memory. */
static void test_candidate_custom_allocation_limit(void) {
    static char  text[8100];
    static char  at[300];
    size_t       cap = 8200u;
    cf_allocator allocator;
    cf_arena*    ar;
    cf_keyspace  ks;
    cf_value     v;

    allocator.alloc   = capped_take;
    allocator.release = capped_release;
    allocator.ctx     = &cap;
    ar                = cf_arena_new(&allocator, 1024u);
    if (ar == NULL || !cf_ks_init(&ks, ar, 1u)) {
        check(CF_FALSE, "capped dynamic keyspace initializes");
        cf_arena_free(ar);
        return;
    }
    memset(text, 'v', sizeof text);
    memset(at, 'a', sizeof at - 1u);
    at[sizeof at - 1u] = '\0';
    cf_value_text(&v, text, sizeof text);
    check(cf_ks_add(&ks, "single", 6u, SRC_USER, &v, at),
          "dynamic candidate fits separate bounded allocations");
    check(cf_ks_resolve(&ks) && cf_ks_count(&ks) == 1u,
          "bounded allocator resolves the entire candidate");
    cf_arena_free(ar);
}

/* Whatever the place it starts from, a walk finds what the search finds. */
static void test_near(cf_arena* ar) {
    enum { KEYS = 9 };
    cf_keyspace ks;
    size_t      n, start, k;
    int         wrong = 0;

    for (n = 0; n <= (size_t)KEYS; ++n) {
        check(cf_ks_init(&ks, ar, 4), "keyspace init");
        for (k = 0; k < n; ++k) {
            char key[4];

            key[0] = 'k';
            key[1] = (char)('1' + 2 * (int)(k % 4u)); /* 1 3 5 7: absent between */
            key[2] = (char)('a' + (int)(k / 4u));
            key[3] = '\0';
            add_int(&ks, key, SRC_CLI, (cf_i64)k, NULL);
        }
        check(cf_ks_resolve(&ks), "resolved");
        for (start = 0; start <= n + 1u; ++start) {
            for (k = 0; k < 9u * 4u; ++k) {
                size_t          walk = start;
                char            key[4];
                const cf_entry* e;

                key[0] = 'k';
                key[1] = (char)('0' + (int)(k % 9u));
                key[2] = (char)('a' + (int)(k / 9u));
                key[3] = '\0';
                e      = cf_ks_find(&ks, key, 3);
                wrong += cfi_ks_near(&ks, key, 3, &walk) != e;
                wrong += e != NULL && walk != (size_t)(e - cf_ks_at(&ks, 0)) + 1u;
                wrong += walk > n;
            }
        }
    }
    check(wrong == 0, "a walk finds what the search finds");
}

/* A key of three letters: `n` of 0 to 124, in the order of the keys. */
static void key_of(unsigned n, char* key) {
    key[0] = (char)('a' + (int)(n / 25u));
    key[1] = (char)('a' + (int)((n / 5u) % 5u));
    key[2] = (char)('a' + (int)(n % 5u));
    key[3] = '\0';
}

/* Lehmer's generator with 48271, by Schrage's method: nothing wraps. `*seed` is not 0.
 */
static unsigned next_of(unsigned* seed) {
    const unsigned a = 48271u * (*seed % 44488u);
    const unsigned b = 3399u * (*seed / 44488u);

    *seed = (a > b) ? (a - b) : (a + (0x7FFFFFFFu - b));
    return *seed >> 8;
}

/* What two key spaces with the same candidates differ in. */
static unsigned differs(const cf_keyspace* a, const cf_keyspace* b) {
    unsigned wrong = cf_ks_count(a) != cf_ks_count(b);
    size_t   i;

    for (i = 0; i < cf_ks_count(a) && wrong == 0; ++i) {
        const cf_entry*     x = cf_ks_at(a, i);
        const cf_entry*     y = cf_ks_at(b, i);
        const cf_candidate* c = x->chain;
        const cf_candidate* d = y->chain;

        wrong += strcmp(x->key, y->key) != 0;
        wrong += (x->selected == NULL) != (y->selected == NULL);
        wrong += x->selected != NULL && y->selected != NULL &&
                 x->selected->value.u.i != y->selected->value.u.i;
        for (; c != NULL && d != NULL; c = c->next, d = d->next) {
            wrong += c->value.u.i != d->value.u.i || c->outcome != d->outcome ||
                     c->source != d->source;
        }
        wrong += c != NULL || d != NULL;
    }
    return wrong;
}

/* Defaults put into their places are where sorting everything has them. */
static void test_take_defaults(void) {
    unsigned seed  = 7u;
    unsigned wrong = 0;
    unsigned round;

    for (round = 0; round < 400u; ++round) {
        cf_arena*          ar  = cf_arena_new(NULL, 0);
        const unsigned     n   = next_of(&seed) % 60u;
        const unsigned     gap = 1u + (next_of(&seed) % 40u);
        const cf_cand_rec* was;
        cf_keyspace        ks;
        cf_keyspace        all;
        cf_value           v;
        char               key[4];
        unsigned           i;
        size_t             first;

        cf_ks_init(&ks, ar, 1);
        cf_ks_init(&all, ar, 1);
        for (i = 0; i < n; ++i) {
            const int source = (int)(next_of(&seed) % 6u) * 10;

            key_of(next_of(&seed) % 125u, key);
            cf_value_int(&v, (cf_i64)i);
            check(cf_ks_add(&ks, key, 3, source, &v, NULL) &&
                      cf_ks_add(&all, key, 3, source, &v, NULL),
                  "a candidate is added");
        }
        check(cf_ks_resolve(&ks), "the first are resolved");
        first       = cf_ks_candidate_count(&ks);
        was         = ks.cands;
        ks.resolved = CF_FALSE;
        for (i = next_of(&seed) % gap; i < 125u; i += 1u + (next_of(&seed) % gap)) {
            /* Every eighth round has one that is not in its order. */
            key_of(((round % 8u) == 7u) ? (124u - i) : i, key);
            cf_value_int(&v, 1000 + (cf_i64)i);
            check(cf_ks_add_default(&ks, key, 3, 40, &v) &&
                      cf_ks_add_default(&all, key, 3, 40, &v),
                  "a default is added");
        }
        check(cfi_ks_take_defaults(&ks, first, was), "the defaults are taken");
        check(cf_ks_resolve(&all), "all are resolved");
        wrong += differs(&ks, &all);
        cf_arena_free(ar);
    }
    check(wrong == 0, "a default goes where sorting has it");
}

int main(void) {
    cf_arena* ar = cf_arena_new(NULL, 0);

    test_key_validation();
    test_precedence(ar);
    test_rejected_is_skipped(ar);
    test_later_occurrence_wins(ar);
    test_sorted_and_search(ar);
    test_determinism(ar);
    test_exhaustion();
    test_fixed_candidate_strings();
    test_candidate_custom_allocation_limit();
    test_near(ar);
    test_take_defaults();
    test_group_boundaries(ar);
    test_group_resolution_exhaustion();

    cf_arena_free(ar);
    return cf_test_done();
}
