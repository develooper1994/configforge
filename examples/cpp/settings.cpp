/*
 * settings.cpp - the program's own struct is its contract, and one call fills
 * it (docs/Guide.md, "C++"). It is the C++11 part of the header.
 *
 *   SETTINGS_TOKEN=x ./settings_cpp --server.port=7000
 */

#include <configforge/configforge.hpp>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

enum class Level { debug, info, warn };
CF_ENUM(Level, (debug), (info), (warn, "warning"))

struct Server {
    std::string          host;
    std::uint16_t        port;
    std::chrono::seconds timeout;
};
CF_FIELDS(Server, (host, "0.0.0.0"), (port, 8080, 1, 65535, cf::doc("Where to listen")),
          (timeout, std::chrono::seconds(30)))

struct Settings {
    std::string      token; /* no default: required */
    Server           server;
    Level            log;
    std::vector<int> peers;
};
CF_FIELDS(Settings, (token, cf::secret), (server), (log, Level::info),
          (peers, cf::list(1, 2)))

int main(int argc, char** argv) {
    try {
        const Settings s = cf::load<Settings>("settings", argc, argv);
        std::printf("%s:%d, timeout %ds, %d peers\n", s.server.host.c_str(),
                    static_cast<int>(s.server.port),
                    static_cast<int>(s.server.timeout.count()),
                    static_cast<int>(s.peers.size()));
    } catch (const cf::Error& e) {
        std::fprintf(stderr, "%s\n", e.message());
        return 1;
    }
    return 0;
}
