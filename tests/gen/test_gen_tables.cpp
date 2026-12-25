/*
 * test_gen_tables.cpp - the header that `configforge gen --lang cpp` writes for a
 * schema with lists (D-278): a std::vector for each, of values and of structs,
 * and read(), which fills them all.
 *
 * The build generates gen_tables.hpp from tables.schema.json with the gen
 * program it built, and compiles it here as C++98.
 */

#include "gen_tables.hpp"

#include <string>

#include "../support/cf_test.h"

template <size_t N> static cf::Config configured(const cf_pair (&pairs)[N]) {
    return cf::Builder()
        .define(gen_tables::Contract())
        .memory("memory", CF_RANK_USER_FILE, pairs, N)
        .create();
}

static void test_lists() {
    static const cf_pair pairs[] = {
        {"n", "7"},
        {"flags.count", "3"},
        {"flags.0", "true"},
        {"flags.1", "false"},
        {"flags.2", "true"},
        {"srv.up.count", "2"},
        {"srv.up.0.host", "a"},
        {"srv.up.0.tls.key", "secret"},
        {"srv.up.0.tags.count", "2"},
        {"srv.up.0.tags.0", "x"},
        {"srv.up.0.tags.1", "y"},
        {"srv.up.0.path.count", "2"},
        {"srv.up.0.path.0.max", "5"},
        {"srv.up.0.path.1.name", "/b"},
        {"srv.up.1.host", "b"},
        {"only.count", "1"},
        {"only.0.in.count", "1"},
        {"only.0.in.0.a", "false"},
    };
    const cf::Config cfg = configured(pairs);

    check(cfg.valid(), cfg.error().message());
    if (!cfg.valid()) {
        return;
    }
    const gen_tables::Settings s = gen_tables::read(cfg);

    check(s.n == 7, "a value beside the lists");
    check(s.flags.size() == 3u && s.flags[0] && !s.flags[1] && s.flags[2],
          "a list of booleans");
    check(s.srv.up.size() == 2u, "a struct for each table");
    if (s.srv.up.size() == 2u) {
        const gen_tables::SrvUp& a = s.srv.up[0];
        const gen_tables::SrvUp& b = s.srv.up[1];

        check(a.host == "a" && b.host == "b", "each has its own");
        check(a.tls_key == "secret", "a member with a dot");
        check(b.tls_key == "k", "and its default where it is not set");
        check(a.tags.size() == 2u && a.tags[1] == "y", "a list of texts in a table");
        check(b.tags.empty() && b.path.empty(), "a list that is not set is empty");
        check(a.path.size() == 2u, "a list of tables in a table");
        if (a.path.size() == 2u) {
            check(a.path[0].name == "/" && a.path[0].max == 5, "its first element");
            check(a.path[1].name == "/b" && a.path[1].max == 0, "and its second");
        }
    }
    check(s.only.size() == 1u && s.only[0].in.size() == 1u && !s.only[0].in[0].a,
          "a table with nothing but a list");
}

/* 10 is after 9 and not after 1. */
static void test_order() {
    static const cf_pair pairs[] = {
        {"srv.up.count", "11"}, {"srv.up.0.host", "0"}, {"srv.up.1.host", "1"},
        {"srv.up.2.host", "2"}, {"srv.up.3.host", "3"}, {"srv.up.4.host", "4"},
        {"srv.up.5.host", "5"}, {"srv.up.6.host", "6"}, {"srv.up.7.host", "7"},
        {"srv.up.8.host", "8"}, {"srv.up.9.host", "9"}, {"srv.up.10.host", "x"},
    };
    const cf::Config           cfg = configured(pairs);
    const gen_tables::Settings s   = gen_tables::read(cfg);

    check(cfg.valid(), cfg.error().message());
    check(s.srv.up.size() == 11u, "eleven elements");
    if (s.srv.up.size() == 11u) {
        check(s.srv.up[2].host == "2" && s.srv.up[10].host == "x", "by their number");
    }
}

static void test_none() {
    static const cf_pair       pairs[] = {{"n", "1"}};
    const cf::Config           cfg     = configured(pairs);
    const gen_tables::Settings s       = gen_tables::read(cfg);

    check(cfg.valid(), cfg.error().message());
    check(s.srv.up.empty() && s.only.empty() && s.flags.empty(), "no list is set");
}

/* What a list has to have is the contract's. */
static void test_refused() {
    static const cf_pair pairs[] = {{"srv.up.count", "1"}, {"srv.up.0.tls.key", "x"}};
    const cf::Config     cfg     = configured(pairs);

    check(!cfg.valid(), "a table without its required member");
    has(cfg.error().message(), "srv.up.0.host", "which is named");
}

int main() {
    test_lists();
    test_order();
    test_none();
    test_refused();
    return cf_test_done();
}
