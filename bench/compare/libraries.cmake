# The libraries the comparison reads the same documents through, each pinned
# by the commit that is fetched (D-111). Read by scripts/bench/fetch.cmake and
# by bench/compare/CMakeLists.txt, and by scripts/bench/page.py for the page.
#
# A release tag is named where there is one, and the commit is what is
# fetched; they were checked against each other with `git ls-remote --tags`
# (the peeled ^{} line of an annotated tag). A library with no usable release
# is pinned at a commit of its default branch at least 30 days old, with its
# date. Never a branch name, never "latest". A version changes only by a commit
# that also reruns the baseline (bench/baseline/instructions.json).
#
# Chosen on 2026-11-22: the newest release tag at least 30 days old.
#
# expat is not here: it is the system's (libexpat1-dev); its version is
# recorded in the results.
#
# c4core is not here either: rapidyaml 0.16.0 carries it inside its own tree
# (ext/c4core, no submodule), so the one commit below is both.

set(CFB_LIB_NAMES
    yyjson
    simdjson
    rapidjson
    cjson
    libyaml
    rapidyaml
    tomlc17
    tomlpp
    tinycbor
    mpack
    msgpack-c
    libbson
    inih
    libconfig
    libconfuse
    libucl
    pugixml
    libxml2)

set(LIB_yyjson_URL "https://github.com/ibireme/yyjson")
set(LIB_yyjson_TAG "0.13.0")
set(LIB_yyjson_COMMIT "6447536015f3d600f3d65323b10976103b337ca7")
set(LIB_yyjson_DATE "2026-09-08")
set(LIB_yyjson_LICENSE "MIT")

set(LIB_simdjson_URL "https://github.com/simdjson/simdjson")
set(LIB_simdjson_TAG "v5.5.0")
set(LIB_simdjson_COMMIT "a4d43ea3620344f64e058a896ed9c9237f57d924")
set(LIB_simdjson_DATE "2026-12-20")
set(LIB_simdjson_LICENSE "Apache-2.0 OR MIT")

# RapidJSON's last release is a 2016 tag that does not build with today's
# compilers: the default branch, master, at its newest commit 30 days old.
set(LIB_rapidjson_URL "https://github.com/Tencent/rapidjson")
set(LIB_rapidjson_TAG "")
set(LIB_rapidjson_COMMIT "297637bc0a0f00dc504dbc1a47ebdaa577f8ae19")
set(LIB_rapidjson_DATE "2026-11-03")
set(LIB_rapidjson_LICENSE "MIT")

set(LIB_cjson_URL "https://github.com/DaveGamble/cJSON")
set(LIB_cjson_TAG "v1.7.19")
set(LIB_cjson_COMMIT "c859b25da02955fef659d658b8f324b5cde87be3")
set(LIB_cjson_DATE "2025-09-09")
set(LIB_cjson_LICENSE "MIT")

# 0.2.6 (2026-11-20) is two days old, and 0.2.6-rc.1 a release candidate.
set(LIB_libyaml_URL "https://github.com/yaml/libyaml")
set(LIB_libyaml_TAG "0.2.7")
set(LIB_libyaml_COMMIT "1ebd83d894d4fc476a23977e85a2164c28aadf6b")
set(LIB_libyaml_DATE "2026-11-23")
set(LIB_libyaml_LICENSE "MIT")

set(LIB_rapidyaml_URL "https://github.com/biojppm/rapidyaml")
set(LIB_rapidyaml_TAG "v0.16.0")
set(LIB_rapidyaml_COMMIT "f8ac8dd50f4f7916579d55a05ebf9c6488e52670")
set(LIB_rapidyaml_DATE "2026-07-21")
set(LIB_rapidyaml_LICENSE "MIT")

# tomlc17 has no release tag: master (main), 2026-10-22.
set(LIB_tomlc17_URL "https://github.com/cktan/tomlc17")
set(LIB_tomlc17_TAG "R261116")
set(LIB_tomlc17_COMMIT "bfc5b9cd953daa07d095dc7e893954b2115ee8e0")
set(LIB_tomlc17_DATE "2026-11-16")
set(LIB_tomlc17_LICENSE "MIT")

# v3.5.0 (2026-11-22) is a day old.
set(LIB_tomlpp_URL "https://github.com/marzer/tomlplusplus")
set(LIB_tomlpp_TAG "v3.5.2")
set(LIB_tomlpp_COMMIT "2a9b0e63044640a395b332620f55a31b0468c055")
set(LIB_tomlpp_DATE "2026-12-22")
set(LIB_tomlpp_LICENSE "MIT")

set(LIB_tinycbor_URL "https://github.com/intel/tinycbor")
set(LIB_tinycbor_TAG "v7.1")
set(LIB_tinycbor_COMMIT "da6421f2b5b91e3468c0af7265117427ea73f19e")
set(LIB_tinycbor_DATE "2026-10-23")
set(LIB_tinycbor_LICENSE "MIT")

set(LIB_mpack_URL "https://github.com/ludocode/mpack")
set(LIB_mpack_TAG "v1.1.1")
set(LIB_mpack_COMMIT "79d3fcd3e04338b06e82d01a62f4aa98c7bad5f7")
set(LIB_mpack_DATE "2023-01-08")
set(LIB_mpack_LICENSE "MIT")

set(LIB_msgpack-c_URL "https://github.com/msgpack/msgpack-c")
set(LIB_msgpack-c_TAG "c-7.0.2")
set(LIB_msgpack-c_COMMIT "e17beb371b59459a13b48e166a11e123bda5bf93")
set(LIB_msgpack-c_DATE "2026-08-25")
set(LIB_msgpack-c_LICENSE "BSL-1.0")

# libbson is a part of the MongoDB C driver's repository.
set(LIB_libbson_URL "https://github.com/mongodb/mongo-c-driver")
set(LIB_libbson_TAG "2.6.1")
set(LIB_libbson_COMMIT "278b25d8387b3d8454098dde4f27152b81961d1e")
set(LIB_libbson_DATE "2026-12-09")
set(LIB_libbson_LICENSE "Apache-2.0")

# r63 (2026-11-01) is 21 days old.
set(LIB_inih_URL "https://github.com/benhoyt/inih")
set(LIB_inih_TAG "r63")
set(LIB_inih_COMMIT "611ab51f8dd7ec583543815b0de693495045fbf8")
set(LIB_inih_DATE "2026-11-02")
set(LIB_inih_LICENSE "BSD-3-Clause")

# libconfig (LGPL-2.1-or-later) is in the comparison only (L-15b): fetched when
# the comparison's libraries are, built into cfb_compare, a tool that is never
# shipped, and linked into nothing ConfigForge ships. v1.8.3 is a lightweight
# tag (ls-remote shows no peeled ^{} line): the tag's own commit is the pin.
# lib/grammar.c and lib/scanner.c are in its git tree, generated.
set(LIB_libconfig_URL "https://github.com/hyperrealm/libconfig")
set(LIB_libconfig_TAG "v1.8.3")
set(LIB_libconfig_COMMIT "a211339ea575bb1253e3e24eee47089249f6bda1")
set(LIB_libconfig_DATE "2026-10-21")
set(LIB_libconfig_LICENSE "LGPL-2.1-or-later")

# libConfuse and libucl are in the whole comparison alone (D-281, whole/): neither
# reads a syntax that a reader of another library here reads too.
set(LIB_libconfuse_URL "https://github.com/libconfuse/libconfuse")
set(LIB_libconfuse_TAG "v3.4")
set(LIB_libconfuse_COMMIT "45b0d08f83190ed20511cfd612e195e6e2d17377")
set(LIB_libconfuse_DATE "2026-08-16")
set(LIB_libconfuse_LICENSE "ISC")

set(LIB_libucl_URL "https://github.com/vstakhov/libucl")
set(LIB_libucl_TAG "0.10.0")
set(LIB_libucl_COMMIT "d6659c1255042b832af2bf47e6c565319e1671ff")
set(LIB_libucl_DATE "2026-10-31")
set(LIB_libucl_LICENSE "BSD-2-Clause")

# pugixml: a tree read in place, the C++ library programs use for XML.
set(LIB_pugixml_URL "https://github.com/zeux/pugixml")
set(LIB_pugixml_TAG "v1.16")
set(LIB_pugixml_COMMIT "c8033ce9d039e7f9d134877c363397b3cfe20816")
set(LIB_pugixml_DATE "2026-06-15")
set(LIB_pugixml_LICENSE "MIT")

# libxml2's SAX2 parser is in the comparison, and the diffs job of ci.yml reads
# it too (K-4d, tests/fuzz/xmldiff.c). Chosen on 2026-12-12 by the same rule:
# the newest release tag at least 30 days old (v2.15.4 is the newest,
# 2026-09-01; `git ls-remote --tags` shows its peeled ^{} line, the commit
# below). CFB_FUZZ_LIB_NAMES: what only the diffs job reads; nothing now.
set(CFB_FUZZ_LIB_NAMES "")

set(LIB_libxml2_URL "https://github.com/GNOME/libxml2")
set(LIB_libxml2_TAG "v2.15.4")
set(LIB_libxml2_COMMIT "96498992efa48d52b0e8b83058bd88dbdaf153c1")
set(LIB_libxml2_DATE "2026-09-01")
set(LIB_libxml2_LICENSE "MIT")
