/*
 * test_wrapper_reflect.cpp - cf::load of a struct that has no CF_FIELDS, by C++26's
 * reflection (Y-53): built where the compiler has it (GCC 16 with -freflection).
 */

#include <configforge/configforge.hpp>

#include "cf_test.h"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace {

enum class Level { debug, info, warn };

struct Named {
    int left;
    int right;
};
CF_FIELDS(Named, (left, 1), (right, 2, cf::key("other.right")))

struct Elsewhere {}; /* another library's annotation */

// clang-format off
struct Server {
    std::string                          host = "0.0.0.0";
    [[=cf::in(1, 65535), =Elsewhere{}]] int port = 8080;
    std::chrono::seconds                 timeout = std::chrono::seconds(30);
};
struct Mirror {
    std::string                          url;
    int                                  weight = 1;
};
struct Settings {
    [[=cf::secret]] std::string          token;
    Server                               server;
    Named                                named;
    Level                                level = Level::info;
    std::optional<int>                   workers;
    std::vector<int>                     ports = {80, 443};
    [[=cf::in(0, 2)]] std::vector<Mirror> mirrors = {};
};
// clang-format on

} // namespace

static bool from(const std::vector<cf_pair>& pairs, Settings& out, cf::Error& err) {
    cf::Builder b;
    b.memory("file", CF_RANK_USER_FILE, pairs.data(), pairs.size())
        .unknown(CF_UNKNOWN_REJECT);
    return cf::try_load(out, err, b);
}

int main() {
    Settings  s;
    cf::Error err;

    check(!from({}, s, err), "a member with no default is required");
    check_text(err.key(), "token", "by its name");
    check(from({{"token", "t"}}, s, err), err.message());
    check(s.server.host == "0.0.0.0" && s.server.port == 8080 &&
              s.server.timeout == std::chrono::seconds(30) && s.level == Level::info &&
              !s.workers && s.ports.size() == 2 && s.named.right == 2,
          "the struct's own defaults");
    check(from({{"token", "t"},
                {"server.port", "9"},
                {"level", "warn"},
                {"workers", "3"},
                {"other.right", "5"}},
               s, err),
          err.message());
    check(s.server.port == 9 && s.level == Level::warn && s.workers == 3 &&
              s.named.right == 5,
          "what is set, and a CF_FIELDS where there is one");
    check(!from({{"token", "t"}, {"server.port", "0"}}, s, err), "an annotated range");
    check_text(err.key(), "server.port", "is the key's");

    check(s.mirrors.empty(), "a list of tables is empty");
    check(from({{"token", "t"}, {"mirrors.0.url", "u"}, {"mirrors.count", "1"}}, s,
               err) &&
              s.mirrors.size() == 1 && s.mirrors[0].url == "u" &&
              s.mirrors[0].weight == 1,
          "and one when there is one");
    check(!from({{"token", "t"}, {"mirrors.count", "1"}}, s, err), "a table's own");
    check_text(err.key(), "mirrors.0.url", "contract");

    const cf::Contract<Settings> contract;
    const cf_pair                token = {"token", "hunter2"};
    const cf::Config             cfg = cf::Builder()
                                           .define(contract)
                                           .memory("file", CF_RANK_USER_FILE, &token, 1)
                                           .create();
    check(static_cast<bool>(cfg), cfg.error().message());
    lacks(cfg.explain("token").c_str(), "hunter2", "an annotated secret is not shown");
    return cf_test_done();
}
