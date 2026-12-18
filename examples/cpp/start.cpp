/*
 * start.cpp - docs/start/cpp.md: from the build to explain() (D-160).
 *
 *   ./start_cpp                     server.port = 8080, the default
 *   ./start_cpp --server.port=7000  the command line overrides it
 */

#include <configforge/configforge.hpp>

#include <cstdio>

int main(int argc, char** argv) {
    // start:2
    cf::Config cfg = cf::Builder("start", argc, argv)
                         .defineInt("server.port", 8080, 1, 65535)
                         .create();
    // end:2
    // start:3
    if (!cfg) {
        std::fprintf(stderr, "%s\n", cfg.error().message());
        return 1;
    }
    std::printf("server.port = %d\n", cfg.get<int>("server.port", 0));
    // end:3
    // start:5
    std::fputs(cfg.explain("server.port").c_str(), stdout);
    // end:5
    return 0;
}
