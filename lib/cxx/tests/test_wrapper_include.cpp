/*
 * test_wrapper_include.cpp - "$include" through the C++03 wrapper
 * (Builder::fileWithOptions, Y-42, D-228). Built as C++98.
 */

#include <configforge/configforge.hpp>

#include <cstdio>
#include <cstring>
#include <string>

#include "cf_test.h"

#if CF_WITH_TOML
int main() {
    if (!cf_has_feature("include")) {
        std::puts("skipped: no includes in this build");
        return 0;
    }
    if (!cf_platform_has_files()) {
        std::puts("skipped: no files to write here");
        return 0;
    }
    check(spill("cf_wi_base.toml", "port = 1\nhost = \"h\"\n"), "wrote the base");
    check(spill("cf_wi_app.toml", "\"$include\" = \"cf_wi_base.toml\"\nport = 9000\n"),
          "wrote the app");

    {
        cf::Config cfg =
            cf::Builder()
                .fileWithOptions("app", CF_RANK_USER_FILE, "cf_wi_app.toml", "include")
                .defineInt("port", 1, 0, 100000)
                .defineText("host", "none")
                .create();
        check(cfg.valid(), "an include reads through the wrapper");
        if (!cfg) {
            std::printf("  %s\n", cfg.error().message());
            return 1;
        }
        check(cfg.text("host") == "h", "the included key");
        check(cfg.get<int>("port", 0) == 9000, "its own key wins");
    }
    {
        cf::Config off = cf::Builder()
                             .file("app", CF_RANK_USER_FILE, "cf_wi_app.toml")
                             .defineInt("port", 1, 0, 100000)
                             .create();
        check(!off.valid(), "off by default");
    }
    {
        cf::Config bad =
            cf::Builder()
                .fileWithOptions("app", CF_RANK_USER_FILE, "cf_wi_app.toml", "nope")
                .create();
        check(!bad.valid(), "a name that is no extension is refused");
    }
    {
        check(spill("./cf_wi_rel.toml", "data = \"x\"\n"), "wrote it");
        cf::Config rel = cf::Builder()
                             .defineText("data", "here", CF_FILE_RELATIVE)
                             .file("app", CF_RANK_USER_FILE, "./cf_wi_rel.toml")
                             .create();
        check(rel.get<std::string>("data", "") == "./x", "relative to its file");
    }
    {
        check(spill("cf_wi_part.toml", "[a.B]\nC = 1\n[a.me]\nport = 7\n"), "wrote it");
        cf::Config part =
            cf::Builder()
                .filePart("app", CF_RANK_USER_FILE, "cf_wi_part.toml", "a.me", "it")
                .create();
        check(part.get<int>("it.port", 0) == 7, "a part, under a key");
    }
    return cf_test_done();
}
#else
int main() {
    std::puts("skipped: no TOML in this build");
    return 0;
}
#endif
