/*
 * test_wrapper_load.cpp - cf::load (Y-53, D-256): a struct whose CF_FIELDS is its
 * contract, each type a member can have, what is refused and in which words, and that
 * a struct is not touched by a read that failed.
 */

#include <configforge/cf_platform_file.h>
#include <configforge/configforge.hpp>

#include "cf_test.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
#if CF_CPP17
#include <filesystem>
#include <optional>
#endif

namespace app {

enum class Level { debug, info, warn };
CF_ENUM(Level, (debug), (info), (warn, "warning"))

/* A type of the program's own, read from a text. */
class Address {
  public:
    Address() : port(0) {
    }
    explicit Address(const std::string& s) : port(0) {
        const size_t colon = s.find(':');
        if (colon == std::string::npos) {
            refuse("an address is host:port");
        }
        host = s.substr(0, colon);
        port = std::stoi(s.substr(colon + 1));
    }
    std::string host;
    int         port;

  private:
    static void refuse(const char* why) {
#if CF_CPP_EXCEPTIONS
        throw std::invalid_argument(why);
#else
        std::fprintf(stderr, "%s\n", why);
        std::abort();
#endif
    }
};

struct Server {
    std::string          host;
    std::uint16_t        port;
    std::chrono::seconds timeout;
};
CF_FIELDS(Server, (host, "0.0.0.0"),
          (port, 8080, 1, 65535, cf::doc("The port to listen on"),
           cf::flags(CF_RESTART)),
          (timeout, std::chrono::seconds(30), std::chrono::seconds(1),
           std::chrono::hours(1)))

struct Settings {
    std::string              token;
    Server                   server;
    Level                    level;
    Address                  peer;
    std::vector<int>         ports;
    std::vector<std::string> tags;
    std::vector<Level>       levels;
    bool                     tls;
    std::int64_t             big;
    std::string              mode;
    int                      own  = 7;
    std::vector<int>         mine = {1, 2};
};
CF_FIELDS(Settings, (token, cf::secret), (server), (level, Level::info),
          (peer, "localhost:1"), (ports, cf::list(80, 443), cf::in(1, 65535)),
          (tags, cf::list("a", "b")), (levels, cf::list(Level::warn)), (tls, false),
          (big, 5000000000LL), (mode, "r", cf::among("r", "w"), cf::key("open.mode")),
          (own, cf::own, 0, 10), (mine, cf::own))

} // namespace app

/* At the global scope as well, and one member. */
struct One {
    int port;
};
CF_FIELDS(One, (port, cf::in(1, 9)))

template <typename S>
static bool from(const std::vector<cf_pair>& pairs, S& out, cf::Error& err) {
    cf::Builder b;
    b.memory("file", CF_RANK_USER_FILE, pairs.data(), pairs.size())
        .unknown(CF_UNKNOWN_REJECT);
    return cf::try_load(out, err, b);
}

template <typename S>
static void refused(const std::vector<cf_pair>& pairs, const char* key,
                    const char* says) {
    S         s = S();
    cf::Error err;
    check(!from(pairs, s, err), says);
    check_text(err.key(), key, "the key it is about");
    has(err.message(), says, "and why");
}

static void test_defaults() {
    app::Settings s = app::Settings();
    cf::Error     err;
    check(from({{"token", "t"}}, s, err), err.message());
    check(s.token == "t" && s.server.host == "0.0.0.0" && s.server.port == 8080,
          "texts and integers");
    check(s.server.timeout == std::chrono::seconds(30), "a duration");
    check(s.level == app::Level::info, "an enumeration");
    check(s.peer.host == "localhost" && s.peer.port == 1,
          "a type of the program's own");
    check(s.ports == std::vector<int>({80, 443}) && s.tags.size() == 2 &&
              s.tags[1] == "b" &&
              s.levels == std::vector<app::Level>({app::Level::warn}),
          "lists");
    check(!s.tls && s.big == 5000000000LL && s.mode == "r",
          "a bool, 64 bits, a choice");
    check(s.own == 7 && s.mine == std::vector<int>({1, 2}), "the struct's own values");
}

static void test_values() {
    app::Settings s = app::Settings();
    cf::Error     err;
    check(from({{"token", "t"},
                {"server.host", "h"},
                {"server.port", "9"},
                {"server.timeout", "1m30s"},
                {"level", "warning"},
                {"peer", "web:443"},
                {"ports.count", "1"},
                {"ports.0", "7"},
                {"levels.count", "2"},
                {"levels.0", "debug"},
                {"levels.1", "info"},
                {"tls", "true"},
                {"open.mode", "w"},
                {"own", "3"}},
               s, err),
          err.message());
    check(s.server.host == "h" && s.server.port == 9 &&
              s.server.timeout == std::chrono::seconds(90),
          "a section");
    check(s.level == app::Level::warn && s.peer.port == 443, "by its text");
    check(s.ports == std::vector<int>({7}) && s.levels.size() == 2 &&
              s.levels[0] == app::Level::debug,
          "lists replaced");
    check(s.tls && s.mode == "w" && s.own == 3, "and the rest");
}

static void test_refusals() {
    refused<app::Settings>({}, "token", "required");
    refused<app::Settings>({{"token", "t"}, {"server.port", "70000"}}, "server.port",
                           "65535");
    refused<app::Settings>({{"token", "t"}, {"server.port", "0"}}, "server.port", "1");
    refused<app::Settings>({{"token", "t"}, {"server.timeout", "2h"}}, "server.timeout",
                           "");
    refused<app::Settings>({{"token", "t"}, {"server.timeout", "1500"}},
                           "server.timeout", "not a whole number of its type's units");
    refused<app::Settings>({{"token", "t"}, {"level", "loud"}}, "level", "warning");
#if CF_CPP_EXCEPTIONS
    refused<app::Settings>({{"token", "t"}, {"peer", "nowhere"}}, "peer",
                           "file: peer: an address is host:port");
#endif
    refused<app::Settings>({{"token", "t"}, {"open.mode", "x"}}, "open.mode", "");
    refused<app::Settings>({{"token", "t"}, {"nope", "1"}}, "nope", "nope");
    refused<app::Settings>({{"token", "t"}, {"ports.count", "1"}, {"ports.0", "0"}},
                           "ports", "");
    refused<One>({}, "port", "required");
    refused<One>({{"port", "10"}}, "port", "9");

    One       o = {5};
    cf::Error err;
    check(!from({{"port", "x"}}, o, err) && o.port == 5, "the struct is as it was");
    check(from({{"port", "4"}}, o, err) && o.port == 4, "and filled when it reads");
}

/* Definitions no contract can have. */
struct Half {
    int n;
};
CF_FIELDS(Half, (n, 1, 0))
struct Wide {
    std::uint8_t n;
};
CF_FIELDS(Wide, (n, 1, 0, 256))
struct Outside {
    std::uint8_t n;
};
CF_FIELDS(Outside, (n, 300))
struct Unnamed {
    app::Level l;
};
CF_FIELDS(Unnamed, (l, static_cast<app::Level>(9)))
struct Untaken {
    app::Address a;
};
CF_FIELDS(Untaken, (a, "nowhere"))
struct Above {
    std::uint64_t n;
};
CF_FIELDS(Above, (n, 18446744073709551615ULL))
struct Fine {
    std::chrono::milliseconds t;
};
CF_FIELDS(Fine, (t, std::chrono::microseconds(1500)))

static void test_definitions() {
    refused<Half>({}, "n", "two ends");
    refused<Wide>({}, "n", "wider than its type");
    refused<Outside>({}, "n", "");
    refused<Unnamed>({}, "l", "not among the values");
#if CF_CPP_EXCEPTIONS
    refused<Untaken>({}, "a", "host:port");
#endif
    refused<Above>({}, "n", "greatest integer");
    refused<Fine>({}, "t", "whole number of milliseconds");

    const cf::Contract<Half> half;
    check(!cf::Builder().define(half).create(), "and create() refuses it too");
}

#if CF_WITH_REAL
struct Numbers {
    signed char                   small;
    std::uint64_t                 big;
    float                         single;
    double                        real;
    std::chrono::microseconds     fine;
    std::chrono::hours            coarse;
    std::chrono::duration<double> part;
};
CF_FIELDS(Numbers, (small, -5), (big, 0u), (single, 0.5), (real, 2, 0, 10),
          (fine, std::chrono::seconds(1)), (coarse, std::chrono::minutes(120)),
          (part, std::chrono::milliseconds(1500)))

static void test_numbers() {
    Numbers   n = Numbers();
    cf::Error err;
    check(from({}, n, err), err.message());
    check(n.small == -5 && n.big == 0 && n.single == 0.5f && n.real == 2.0,
          "their defaults");
    check(n.fine.count() == 1000000 && n.coarse.count() == 2 && n.part.count() == 1.5,
          "durations of any unit");
    check(from({{"small", "-128"},
                {"big", "9223372036854775807"},
                {"real", "9.5"},
                {"fine", "3ms"},
                {"part", "250ms"}},
               n, err),
          err.message());
    check(n.small == -128 && n.big == 9223372036854775807ULL && n.real == 9.5 &&
              n.fine.count() == 3000 && n.part.count() == 0.25,
          "their values");
    refused<Numbers>({{"small", "128"}}, "small", "127");
    refused<Numbers>({{"big", "-1"}}, "big", "0");
    refused<Numbers>({{"single", "1e300"}}, "single", "outside its type's range");
    refused<Numbers>({{"coarse", "90m"}}, "coarse", "units");
}
#endif

#if CF_CPP_EXCEPTIONS
/* A secret's refusal has nothing of the value. */
struct Hidden {
    app::Address a;
};
CF_FIELDS(Hidden, (a, cf::secret))

static void test_secret() {
    Hidden    h;
    cf::Error err;
    check(!from({{"a", "hunter2"}}, h, err), "refused");
    lacks(err.message(), "hunter2", "without the value");
    lacks(err.message(), "host:port", "or what the type said of it");
}

struct Marked {
    std::vector<Hidden> many;
};
CF_FIELDS(Marked, (many, cf::secret))

static void test_marked_list() {
    Marked    m;
    cf::Error err;
    check(!from({}, m, err), "a list of structs that is marked");
    has(err.message(), "a list of structs is not secret; their members are", "says so");
}

static void test_throws() {
    static char arg0[] = "app", arg1[] = "--port=3", arg2[] = "--port=30";
    char*       good[] = {arg0, arg1, nullptr};
    char*       bad[]  = {arg0, arg2, nullptr};
    cf::Builder b("app", 2, good);
    check(cf::load<One>("app", 2, good).port == 3, "one call");
    check(cf::load<One>(b).port == 3, "and with a builder");
    try {
        (void)cf::load<One>("app", 2, bad);
        check(0, "refused");
    } catch (const cf::Error& e) {
        check_text(e.key(), "port", "as a cf::Error");
    }
    try {
        (void)cf::load<One>("app", 2, bad);
        check(0, "refused");
    } catch (const std::exception& e) {
        has(e.what(), "port", "as a std::exception");
    }
}
#endif

/* What the contract says of a member is what it was given. */
static void test_contract() {
    const cf_pair                     token = {"token", "hunter2"};
    const cf::Contract<app::Settings> contract;
    const cf::Config cfg = cf::Builder()
                               .define(contract)
                               .memory("file", CF_RANK_USER_FILE, &token, 1)
                               .create();
    check(static_cast<bool>(cfg), cfg.error().message());
    lacks(cfg.explain("token").c_str(), "hunter2", "a secret is not shown");
#if CF_WITH_EMIT && CF_WITH_REPORT
    has(cfg.schema("t").c_str(), "The port to listen on", "a member's text");
#endif
}

#if CF_CPP17
struct Modern {
    std::optional<int>                 workers;
    std::optional<std::string>         name;
    std::optional<int>                 given = 5;
    std::optional<app::Level>          level;
    std::filesystem::path              dir;
    std::vector<std::filesystem::path> files;
};
CF_FIELDS(Modern, (workers, cf::in(1, 64)), (name), (given, cf::own), (level),
          (dir, std::filesystem::path("/var") / "app"), (files, cf::list("a", "b")))

static void test_modern() {
    Modern    m;
    cf::Error err;
    check(from({}, m, err), err.message());
    check(!m.workers && !m.name && m.given == 5 && !m.level, "nothing when unset");
    check(m.dir == std::filesystem::path("/var/app") && m.files.size() == 2, "paths");
    check(from({{"workers", "8"}, {"level", "debug"}, {"dir", "/t\xc3\xbc"}}, m, err),
          err.message());
    check(m.workers == 8 && m.level == app::Level::debug, "what is set");
    check(m.dir.wstring() == L"/t\u00fc", "a path is UTF-8");
    refused<Modern>({{"workers", "65"}}, "workers", "64");
}
#endif

/* A std::vector of a struct is a list of tables (C-50, D-270). */
struct Path {
    std::string name;
    int         max;
};
CF_FIELDS(Path, (name), (max, 10, 1, 100))

struct Upstream {
    std::string              host;
    std::uint16_t            port;
    std::vector<std::string> tags;
    std::vector<Path>        path;
    app::Server              admin;
};
CF_FIELDS(Upstream, (host), (port, 80, 1, 65535), (tags, cf::list("x")),
          (path, cf::own), (admin))

struct Balancer {
    std::vector<Upstream> upstream;
    std::vector<Path>     spare;
    std::vector<Path>     few;
};
CF_FIELDS(Balancer, (upstream, cf::in(1, 2), cf::doc("The servers")), (spare, cf::own),
          (few, cf::own, 0, 1, cf::key("a.few")))

struct Tree {
    std::vector<Tree> left;
    std::vector<Tree> right;
};
CF_FIELDS(Tree, (left, cf::own), (right, cf::own))

struct Whole {
    int n;
};
CF_FIELDS(Whole, (n, 1, cf::key("all.n")))
struct Wholes {
    std::vector<Whole> each;
};
CF_FIELDS(Wholes, (each, cf::own))

struct Full {
    std::vector<Path> each = {Path()};
};
CF_FIELDS(Full, (each, cf::own))

static void test_tables() {
    Balancer  b;
    cf::Error err;
    check(from({{"upstream.count", "2"},
                {"upstream.0.host", "a"},
                {"upstream.0.tags.0", "p"},
                {"upstream.0.tags.count", "1"},
                {"upstream.0.path.0.name", "/"},
                {"upstream.0.path.1.name", "/x"},
                {"upstream.0.path.1.max", "3"},
                {"upstream.0.path.count", "2"},
                {"upstream.1.host", "b"},
                {"upstream.1.port", "9"},
                {"upstream.1.admin.port", "7"}},
               b, err),
          err.message());
    if (b.upstream.size() != 2) {
        check(false, "two tables");
        return;
    }
    const Upstream& one = b.upstream[0];
    const Upstream& two = b.upstream[1];
    check(one.host == "a" && one.port == 80 && one.tags.size() == 1 &&
              one.tags[0] == "p" && one.admin.port == 8080,
          "a table has what is set, and the defaults");
    check(one.path.size() == 2 && one.path[0].max == 10 && one.path[1].name == "/x" &&
              one.path[1].max == 3,
          "a list of tables in a table");
    check(two.port == 9 && two.tags.size() == 1 && two.tags[0] == "x" &&
              two.path.empty() && two.admin.port == 7,
          "the second is its own");
    check(b.spare.empty() && b.few.empty(), "cf::own is none");

    refused<Balancer>({}, "upstream.count", "required");
    refused<Balancer>({{"upstream.count", "1"}}, "upstream.0.host", "required");
    refused<Balancer>(
        {{"upstream.count", "1"}, {"upstream.0.host", "a"}, {"upstream.0.port", "0"}},
        "upstream.0.port", "65535");
    refused<Balancer>(
        {{"upstream.count", "1"}, {"upstream.0.host", "a"}, {"upstream.0.hots", "a"}},
        "upstream.0.hots", "unknown");
    refused<Balancer>(
        {{"upstream.count", "1"}, {"upstream.0.host", "a"}, {"a.few.count", "2"}},
        "a.few.count", "0..1");
    refused<Tree>({}, "left", "inside itself");
    refused<Wholes>({}, "each.*.n", "whole key");
    refused<Full>({}, "each", "empty");
}

/* A map from std::string is one whose names the user picks (Y-69, D-291). */
struct Fleet {
    std::map<std::string, Upstream>      server;
    std::unordered_map<std::string, int> labels;
    std::map<std::string, std::string>   tokens;
    std::map<std::string, Path>          far;
};
CF_FIELDS(Fleet, (server), (labels, cf::own, 1, 9), (tokens, cf::secret),
          (far, cf::own, cf::key("a.far")))

struct Knot {
    std::map<std::string, Path> at;
};
CF_FIELDS(Knot, (at, cf::own, 1, 2))
struct Filled {
    std::map<std::string, int> given = {{"a", 1}};
};
CF_FIELDS(Filled, (given, cf::own))
struct Valued {
    std::map<std::string, int> given;
};
CF_FIELDS(Valued, (given, 3))

struct Deep {
    std::map<std::string, Whole> each;
};
CF_FIELDS(Deep, (each))

static void test_maps() {
    Fleet     f;
    cf::Error err;

    f.server["old"].host = "old";
    check(from({{"server.beta.host", "b"},
                {"server.alpha.host", "a"},
                {"server.alpha.port", "9"},
                {"server.alpha.path.0.name", "/"},
                {"server.alpha.path.count", "1"},
                {"labels.x", "3"},
                {"tokens.t", "s"},
                {"a.far.away.name", "z"}},
               f, err),
          err.message());
    check(f.server.size() == 2 && f.server["alpha"].host == "a" &&
              f.server["alpha"].port == 9 && f.server["alpha"].path.size() == 1,
          "a table under its name");
    check(f.server["beta"].port == 80 && f.server["beta"].tags.size() == 1 &&
              f.server["beta"].admin.port == 8080,
          "with the defaults of its struct");
    check(f.labels.size() == 1 && f.labels["x"] == 3 && f.tokens["t"] == "s",
          "a value under its name");
    check(f.far.size() == 1 && f.far["away"].max == 10, "cf::key is the map's");
    check(from({}, f, err), err.message());
    check(f.server.empty() && f.labels.empty(), "none at all");

    refused<Fleet>({{"server.a.port", "1"}}, "server.a.host", "required");
    refused<Fleet>({{"server.a.host", "a"}, {"server.a.hots", "a"}}, "server.a.hots",
                   "unknown");
    refused<Fleet>({{"labels.x", "10"}}, "labels.x", "1..9");
    refused<Knot>({}, "at", "cf::own, cf::key and cf::doc");
    refused<Filled>({}, "given", "empty");
    refused<Valued>({}, "given", "no default but cf::own");
    refused<Deep>({}, "each.<name>.n", "whole key");
}

#ifdef CF_TEST_REFUSED
struct Bare {
    int n;
};
static const cf::Contract<Bare> bare;
#endif

struct Named {
    int         port;
    std::string url;
};
CF_FIELDS(Named, (port, 80, 1, 65535, cf::env("PORT"), cf::env("HTTP_PORT")),
          (url, "", cf::env("DATABASE_URL")))

struct Twice {
    int a;
    int b;
};
CF_FIELDS(Twice, (a, 1, cf::env("ONE")), (b, 2, cf::env("ONE")))

static void test_variables() {
    static char               port[] = "HTTP_PORT=8081";
    static char               url[]  = "DATABASE_URL=pg://h";
    char*                     env[]  = {port, url, nullptr};
    cf::Error                 err;
    cf::Builder               b;
    const cf::Contract<Named> named;
    const cf::Contract<Twice> twice;
    Named                     n;

    b.env("env", CF_RANK_ENV, "APP_", env).define(named);
    const cf::Config c = b.create();
    check(c && named.read(c, n, err) && n.port == 8081 && n.url == "pg://h",
          "cf::env names a member's variables");
    cf::Builder b2;
    b2.define(twice);
    check(!b2.create(), "a variable of two members is refused");
}

struct Job {
    std::string              source;
    int                      verbose;
    int                      port;
    std::vector<std::string> files;
};
CF_FIELDS(Job, (source, cf::argument), (verbose, 0, cf::alias("v"), cf::counted),
          (port, 80, cf::alias("p"), cf::alias("listen")),
          (files, cf::own, cf::argument))

static void test_command_line() {
    static char             line[6][8] = {"prog", "a", "-vvp81", "b", "c", "-v"};
    char*                   argv[6];
    cf::Error               err;
    cf::Builder             b;
    const cf::Contract<Job> job;
    Job                     j;

    for (int i = 0; i < 6; ++i) {
        argv[i] = line[i];
    }
    b.define(job).cli("cli", CF_RANK_CLI, 6, argv);
    const cf::Config c = b.create();
    check(c && job.read(c, j, err) && j.source == "a" && j.verbose == 3 &&
              j.port == 81 && j.files.size() == 2 && j.files[1] == "c",
          "letters, counts and arguments");
    cf::Builder b2;
    b2.defineText("t", "").alias("t", "t").argument("t").cli("cli", CF_RANK_CLI, 5,
                                                             argv);
    check(!b2.create(), "an option that is none, and an argument too many");
}

enum class Verb { serve, build };
CF_ENUM(Verb, (serve), (build))

struct Tool {
    Verb command;
    bool verbose;
};
CF_FIELDS(Tool, (command, cf::command), (verbose, false))

struct Plain {
    int  n;
    bool verbose;
};
CF_FIELDS(Plain, (n, 1), (verbose, false))

struct Told {
    Plain                        inner;
    std::map<std::string, Plain> each;
    bool                         dump;
};
CF_FIELDS(Told, (inner, cf::doc("What it does"), cf::key("in")),
          (each, cf::doc("Each by its name")), (dump, false, cf::hidden))

static void test_usage() {
    cf::Builder b;

    if (cf_has_feature("members") == CF_FALSE) {
        return; /* a map of a struct needs them */
    }
    b.define(cf::Contract<Told>());
    const cf::Config  c    = b.create();
    const std::string text = c ? c.usage("tool", "TOOL_") : std::string();
    check(text.find("\n[in] What it does\n") != std::string::npos, "a section's text");
    check(text.find("\n[each] Each by its name\n") != std::string::npos, "a map's");
    check(text.find("env TOOL_IN_VERBOSE") != std::string::npos, "the variable");
    check(text.find("dump") == std::string::npos, "a hidden member");
}

struct Spare {
    int         n;
    std::string host;
};
CF_FIELDS(Spare, (n, 7, cf::nullable), (host))

struct Bare {
    std::vector<int>   n;
    std::vector<Spare> each;
};
CF_FIELDS(Bare, (n, cf::own, cf::nullable), (each, cf::own, cf::nullable))

/* A vector does not say that there is no list: written back, there is still none. */
static void test_nullable_list() {
    const cf::Contract<Bare> bare;
    cf::Error                err;
    Bare                     b;
    cf::Builder              made;

    (void)std::remove(CF_TEST_NAME "-bare.json");
    made.overrides("user", CF_RANK_USER_FILE, CF_TEST_NAME "-bare.json").define(bare);
    const cf::Config c = made.create();
    check(c && bare.read(c, b, err), "no list");
    cf::Edit e(c, "user");
    check(bare.edit(c, e, b, err) && e.size() == 0, "is no change");
    b.n.push_back(1);
    check(bare.edit(c, e, b, err) && e.size() == 2, "and one is");
    cf::Edit twice(c, "user");
    b.each.resize(1);
    check(bare.edit(c, twice, b, err) && twice.size() > 2, "two lists");
    b.each.clear();
    check(bare.edit(c, twice, b, err) && twice.size() == 2,
          "a list given and then none");
}

static void test_nullable() {
    cf::Error                 err;
    Spare                     s;
    cf::Builder               b;
    const cf::Contract<Spare> spare;

    if (cf_has_feature("json") == CF_FALSE) {
        return;
    }
    check(spill(CF_TEST_NAME "-null.json", "{\"n\": null, \"host\": \"h\"}") != 0,
          "a file");
    b.file("f", CF_RANK_USER_FILE, CF_TEST_NAME "-null.json").define(spare);
    const cf::Config c = b.create();
    check(bool(c) && spare.read(c, s, err) && s.n == 7 && s.host == "h",
          "a null leaves the default");

    cf::Builder again;
    check(spill(CF_TEST_NAME "-null.json", "{\"host\": null}") != 0, "another");
    again.file("f", CF_RANK_USER_FILE, CF_TEST_NAME "-null.json").define(spare);
    check(!again.create(), "a null where there may be none");
}

struct Serve {
    std::string root;
    int         port;
};
CF_FIELDS(Serve, (root, cf::argument), (port, 80, cf::alias("p")))

struct Build {
    std::string path;
};
CF_FIELDS(Build, (path, "out", cf::alias("p")))

static void test_commands() {
    static char               line[5][8] = {"prog", "serve", "-p", "81", "www"};
    char*                     argv[5];
    cf::Error                 err;
    cf::Builder               b;
    const cf::Contract<Tool>  tool;
    const cf::Contract<Serve> serve("serve");
    const cf::Contract<Build> build("build");
    Tool                      t;
    Serve                     s;

    for (int i = 0; i < 5; ++i) {
        argv[i] = line[i];
    }
    b.define(tool).define(serve).define(build).cli("cli", CF_RANK_CLI, 5, argv);
    const cf::Config c = b.create();
    check(c && tool.read(c, t, err) && t.command == Verb::serve &&
              serve.read(c, s, err) && s.port == 81 && s.root == "www",
          "a command and its struct");
    cf::Builder b2;
    b2.define(tool).define(serve).define(build).cli("cli", CF_RANK_CLI, 2, argv);
    check(!b2.create(), "its argument is required");
}

/* Of this build of the test alone: they run side by side. */
#ifndef CF_TEST_NAME
#define CF_TEST_NAME "test_wrapper_load"
#endif

#if CF_WITH_REAL
typedef float      Share;
static const Share k_half  = 0.5F;
static const Share k_tenth = 0.1F;
#else
typedef int        Share;
static const Share k_half  = 5;
static const Share k_tenth = 1;
#endif

struct Peer {
    std::string host;
    Share       load;
};
CF_FIELDS(Peer, (host), (load, k_half))

struct Window {
    int                                width;
    Verb                               verb;
    std::chrono::seconds               wait;
    std::vector<std::string>           recent;
    std::vector<Peer>                  peers;
    std::map<std::string, Peer>        by;
    std::map<std::string, std::string> labels;
};
CF_FIELDS(Window, (width, 640, 1, 9999), (verb, Verb::serve),
          (wait, std::chrono::seconds(5)), (recent, cf::own), (peers, cf::own),
          (by, cf::own), (labels, cf::own))

static cf::Config window_open(const cf::Contract<Window>& w) {
    cf::Builder b;
    b.define(w).overrides("user", CF_RANK_USER_FILE, CF_TEST_NAME ".json");
    return b.create();
}

/* The current directory is in no project of the marker, so only it is looked in. */
static void test_searched() {
#if CF_WITH_SEARCH && !CF_PLATFORM_NONE /* it has no directory to begin in */
    static const char* const files[] = {"no.json", CF_TEST_NAME ".json", 0};
    static const char* const roots[] = {"no-such-marker", 0};
    cf::Builder              b;

    check(spill(CF_TEST_NAME ".json", "{\"n\": 4}"), "a file to find");
    b.search_up("project", CF_RANK_USER_FILE, files, 0, 0, roots)
        .app_files("cf-no-such-program", "json");
    const cf::Config c = b.create();
    check(c && cf_get_int(c.raw(), "n", -1) == 4, "found where it is");
    (void)std::remove(CF_TEST_NAME ".json");
#endif
}

static bool backwards(const std::string& text, std::string& out, std::string& why) {
    why = "no text";
    out.assign(text.rbegin(), text.rend());
    return !text.empty();
}

static cf_bool same(const char* text, size_t n, char* out, size_t cap, size_t* need,
                    void*, char*, size_t) {
    *need = n;
    if (n <= cap) {
        std::memcpy(out, text, n);
    }
    return CF_TRUE;
}

static void test_profiles() {
    static const char doc[] = "{\"n\": 1, \"envs\": {\"live\": {\"n\": 2}}}";
    cf::Builder       b;

    check(spill(CF_TEST_NAME ".json", doc), "a file with a profile");
    b.profiles("live", "envs").file("file", CF_RANK_USER_FILE, CF_TEST_NAME ".json");
    const cf::Config c = b.create();
    check(c && cf_get_int(c.raw(), "n", 0) == 2, "the profile's");
    (void)std::remove(CF_TEST_NAME ".json");

    check(spill(CF_TEST_NAME "-a.json", "{\"n\": 3}"), "a file to choose");
    cf::Builder by;
    by.defineText("which", "a")
        .fileBy("which", CF_TEST_NAME "-*.json", CF_RANK_USER_FILE, "x");
    const cf::Config d = by.create();
    check(d && cf_get_int(d.raw(), "x.n", 0) == 3, "the file that a value chose");
    (void)std::remove(CF_TEST_NAME "-a.json");
}

static void test_decoded() {
    int        calls = 0;
    const auto count = [&calls](const std::string& text, std::string& out,
                                std::string& why) {
        ++calls;
        return backwards(text, out, why);
    };
    cf_pair pair = {"key", "${same::a} ${vault::cba}"};
    {
        cf::Builder b;
        b.memory("file", CF_RANK_USER_FILE, &pair, 1);
        b.decoder("vault", count).decoder("same", same, 0, CF_DECODES_PLAIN);
        b.defineText("key", "", CF_SENSITIVE);
        const cf::Config c = b.create();
        check(c && std::string(cf_get_text(c.raw(), "key", "")) == "a abc" &&
                  calls == 1,
              "a callable decodes");
    }
    pair.value = "${vault::}";
    {
        cf::Builder b;
        b.memory("file", CF_RANK_USER_FILE, &pair, 1);
        b.decoder("vault", count);
        b.defineText("key", "", CF_SENSITIVE);
        const cf::Config c = b.create();
        check(!c && std::strstr(c.error().message(), "no text") != 0,
              "and says why it does not");
    }
}

static void test_written_back() {
    const cf::Contract<Window> contract("ui");
    cf::Error                  err;
    Window                     w;
    Window                     again;

    (void)std::remove(CF_TEST_NAME ".json");
    {
        const cf::Config c = window_open(contract);
        check(c && contract.read(c, w, err), "a window of defaults");
        cf::Edit none(c, "user");
        check(contract.edit(c, none, w, err) && none.size() == 0, "nothing to write");
        w.width  = 800;
        w.verb   = Verb::build;
        w.wait   = std::chrono::seconds(9);
        w.recent = {"a", "b"};
        w.peers.resize(1);
        w.peers[0].host = "h";
        w.peers[0].load = k_tenth;
        w.by["x"]       = w.peers[0];
        w.labels["k"]   = "v";
        cf::Edit e(c, "user");
        check(contract.edit(c, e, w, err) && e.commit("test", &err), err.message());
        w.labels["a.b"] = "v";
        cf::Edit bad(c, "user");
        check(!contract.edit(c, bad, w, err), "a name with a dot");
        w.labels.erase("a.b");
        cf::Edit cut(c, "user");
        cut.set("ui.labels.k", std::string("a\0b", 3));
        check(!cut.commit("test", &err), "a text with a NUL is not cut");
    }
    const cf::Config c = window_open(contract);
    check(c && contract.read(c, again, err) && again.width == 800 &&
              again.verb == Verb::build && again.wait == w.wait &&
              again.recent == w.recent && again.peers.size() == 1 &&
              again.by.count("x") == 1 && again.labels == w.labels,
          "the window as it was");
#if CF_WITH_REAL
    {
        Window   odd = again;
        cf::Edit nan(c, "user");

        odd.peers[0].load = std::numeric_limits<float>::quiet_NaN();
        check(contract.edit(c, nan, odd, err) && nan.size() != 0, "a NaN is a change");
    }
#endif
    again.recent.pop_back();
    again.by.clear();
    cf::Edit e(c, "user");
    check(contract.edit(c, e, again, err) && e.commit(0, &err), err.message());
    const cf::Config last = window_open(contract);
    check(last && contract.read(last, w, err) && w.recent.size() == 1 && w.by.empty() &&
              w.peers.size() == 1,
          "shorter");
    (void)std::remove(CF_TEST_NAME ".json");
}

struct Formats {
    std::string              url;
    std::vector<std::string> peers;
};
CF_FIELDS(Formats, (url, "https://example.org/", cf::format(CF_FORMAT_URI)),
          (peers, cf::list("::1"), cf::format(CF_FORMAT_IPV6)))

struct Unformed {
    std::string day;
};
CF_FIELDS(Unformed, (day, "today", cf::format(CF_FORMAT_DATE)))

static void test_formats() {
    static char                  bad[] = "APP_PEERS=::1,localhost";
    char*                        env[] = {bad, nullptr};
    const cf::Contract<Formats>  formats;
    const cf::Contract<Unformed> unformed;
    cf::Builder                  b;
    b.define(formats);
    check(bool(b.create()), "cf::format takes what is of it");
    cf::Builder b2;
    b2.env("env", CF_RANK_ENV, "APP_", env).define(formats);
    check(!b2.create(), "and refuses an element that is not");
    cf::Builder b3;
    b3.define(unformed);
    check(!b3.create(), "and a default");
}

struct Stepped {
    int              block;
    std::vector<int> sizes;
};
CF_FIELDS(Stepped, (block, 4096, cf::step(512)),
          (sizes, cf::list(8), cf::step(8), cf::flags(CF_UNIQUE)))

static bool stepped(const char* one, const char* two) {
    std::string                 a(one), b(two);
    char*                       env[] = {&a[0], &b[0], nullptr};
    const cf::Contract<Stepped> contract;
    cf::Builder                 from;
    from.env("env", CF_RANK_ENV, "APP_", env).define(contract);
    return bool(from.create());
}

static void test_steps() {
    check(stepped("APP_BLOCK=1024", "APP_SIZES=8,16"), "multiples, each once");
    check(!stepped("APP_BLOCK=1000", "APP_SIZES=8,16"), "no multiple");
    check(!stepped("APP_BLOCK=1024", "APP_SIZES=8,12"), "one of the list is none");
    check(!stepped("APP_BLOCK=1024", "APP_SIZES=8,16,8"), "one of the list twice");
}

static void test_under() {
    const cf::Contract<Stepped> a("disk.a"), b("disk.b");
    char                        size[] = "APP_DISK__B__BLOCK=1024";
    char*                       env[]  = {size, nullptr};
    cf::Builder                 from;
    from.env("env", CF_RANK_ENV, "APP_", env).define(a).define(b);
    from.unknown(CF_UNKNOWN_REJECT);
    const cf::Config cfg = from.create();
    Stepped          s, t;
    cf::Error        err;

    check(bool(cfg) && a.read(cfg, s, err) && b.read(cfg, t, err), "both are read");
    check(s.block == 4096 && t.block == 1024, "each from its own keys");
}

int main() {
    test_defaults();
    test_under();
    test_steps();
    test_formats();
    test_variables();
    test_command_line();
    test_commands();
    test_usage();
    test_nullable();
    if (cf_has_feature("json") != CF_FALSE && cf_has_feature("dir") != CF_FALSE) {
        test_searched();
    }
    if (cf_has_feature("json") != CF_FALSE && cf_has_feature("include") != CF_FALSE) {
        test_profiles();
    }
    test_decoded();
    if (cf_has_feature("json") != CF_FALSE && cf_has_feature("emit") != CF_FALSE &&
        cf_has_feature("writeback") != CF_FALSE &&
        cf_has_feature("members") != CF_FALSE) {
#if !CF_PLATFORM_NONE /* it writes no file */
        test_written_back();
        test_nullable_list();
#else
        (void)&test_written_back;
        (void)&test_nullable_list;
#endif
    }
    test_values();
    test_refusals();
    if (cf_has_feature("members") != CF_FALSE) {
        test_tables();
        test_maps();
    }
    test_definitions();
#if CF_WITH_REAL
    test_numbers();
#endif
#if CF_CPP_EXCEPTIONS
    test_secret();
    test_marked_list();
    test_throws();
#endif
    test_contract();
#if CF_CPP17
    test_modern();
#endif
    return cf_test_done();
}
