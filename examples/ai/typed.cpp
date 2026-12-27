// The C++ header: the same contract, owned objects, no frees.
#include <configforge/configforge.hpp>

#include <cstdio>

int main(int argc, char** argv) {
    // start:1
    cf::Config cfg = cf::Builder("myapp", argc, argv)
                         .defineInt("server.port", 8080, 1, 65535)
                         .create();
    if (!cfg) { // no exception: ask the object
        std::fprintf(stderr, "%s\n", cfg.error().message());
        return 1;
    }
    std::printf("port %d\n", cfg.get<int>("server.port", 0));
    std::fputs(cfg.explain("server.port").c_str(), stdout);
    // end:1
    return 0;
}
