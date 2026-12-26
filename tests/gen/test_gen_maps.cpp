/*
 * test_gen_maps.cpp - the header that `configforge gen --lang cpp` writes for a
 * schema with names that the user picks (Y-70, D-291): a std::map for each, of
 * values and of structs, and read(), which fills them all.
 *
 * The build generates gen_maps.hpp from maps.schema.json with the gen program it
 * built, and compiles it here as C++98.
 */

#include "gen_maps.hpp"

#include <string>

#include "../support/cf_test.h"

template <size_t N> static cf::Config configured(const cf_pair (&pairs)[N]) {
    return cf::Builder()
        .define(gen_maps::Contract())
        .memory("memory", CF_RANK_USER_FILE, pairs, N)
        .create();
}

static void test_maps() {
    static const cf_pair pairs[] = {
        {"app.labels.one", "1"},
        {"app.labels.two", "2"},
        {"server.beta.host", "b"},
        {"server.alpha.host", "a"},
        {"server.alpha.port", "9"},
        {"server.alpha.tls.cert", "c"},
        {"server.alpha.env.home", "/root"},
        {"server.alpha.up.count", "1"},
        {"server.alpha.up.0.weight", "5"},
        {"pool.count", "1"},
        {"pool.0.limit.x.max", "7"},
    };
    const cf::Config cfg = configured(pairs);

    check(cfg.valid(), cfg.error().message());
    if (!cfg.valid()) {
        return;
    }
    gen_maps::Settings s = gen_maps::read(cfg);

    check(s.name == "app" && s.app.n == 1, "the values beside the maps");
    check(s.app.labels.size() == 2u && s.app.labels["two"] == 2, "a map of values");
    check(s.server.size() == 2u, "a struct for each name");
    if (s.server.size() == 2u) {
        gen_maps::Server& a = s.server["alpha"];
        gen_maps::Server& b = s.server["beta"];

        check(a.host == "a" && a.port == 9 && a.tls_cert == "c",
              "the first has its own");
        check(b.host == "b" && b.port == 80, "and the second its default");
        check(a.env.size() == 1u && a.env["home"] == "/root", "a map in a map");
        check(b.env.empty() && b.up.empty(), "which is empty without a name");
        check(a.up.size() == 1u && a.up[0].weight == 5, "a list in a map");
    }
    check(s.pool.size() == 1u && s.pool[0].size == 3 && s.pool[0].limit["x"].max == 7,
          "a map in a list");
}

static void test_none() {
    static const cf_pair     pairs[] = {{"name", "x"}};
    const cf::Config         cfg     = configured(pairs);
    const gen_maps::Settings s       = gen_maps::read(cfg);

    check(cfg.valid(), cfg.error().message());
    check(s.server.empty() && s.app.labels.empty() && s.pool.empty(), "no name");
}

static void test_refused() {
    static const cf_pair pairs[] = {{"server.a.port", "1"}};
    const cf::Config     cfg     = configured(pairs);

    check(!cfg.valid() && std::string(cfg.error().key()) == "server.a.host",
          "every name has the contract");
}

int main() {
    test_maps();
    test_none();
    test_refused();
    return cf_test_done();
}
