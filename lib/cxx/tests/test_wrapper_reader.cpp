/*
 * test_wrapper_reader.cpp - cf::LiveReader (Y-11, D-193): a worker's
 * reader through the wrapper. The same pointer while nothing swapped, the
 * new snapshot after a reload, release, and from C++11 Live::reader()
 * and a move. Built as C++98, like every wrapper consumer, and again as
 * C++11 for the parts the header turns on there.
 */

#include <configforge/configforge.hpp>

#include <cstdio>

#include "cf_test.h"

static cf_i64 g_port = 8000;

static cf_builder* build(void* user) {
    cf_builder* b = cf_build(0);
    (void)user;
    cf_builder_int(b, "server.port", g_port, 1, 65535, 0);
    return b;
}

static cf_i64 port_of(const cf_config* c) {
    return c == 0 ? -1 : cf_get_int(c, "server.port", -1);
}

static void test_reader() {
    g_port = 8000;
    cf::Live live(CF_LIVE_MANUAL, build);
    check(live.valid(), "a live");

    cf::LiveReader r(live);
    check(r.valid() && r.generation() == 0, "a reader, generation 0");
    const cf_config* first = r.get();
    check(port_of(first) == 8000 && r.generation() == 1, "the first get");
    check(r.get() == first, "no swap: the same pointer");

    g_port = 8001;
    check(live.reload() == CF_LIVE_SWAPPED, "a reload swaps");
    const cf_config* next = r.get();
    check(port_of(next) == 8001 && r.generation() == 2, "the reader sees the swap");

    r.release();
    check(r.generation() == 0, "release: generation 0");
    check(port_of(r.get()) == 8001, "a get after release");
}

#if CF_CPP11
static void test_reader_cxx11() {
    g_port = 8000;
    cf::Live       live(CF_LIVE_MANUAL, build);
    cf::LiveReader a = live.reader();
    check(a.valid() && port_of(a.get()) == 8000, "Live::reader()");
    cf::LiveReader b(std::move(a));
    check(!a.valid() && b.valid() && port_of(b.get()) == 8000, "a reader moves");
    check(a.get() == nullptr && a.generation() == 0, "the moved-from reader is empty");
}
#endif

int main() {
    if (!cf_has_feature("live")) {
        std::puts("skipped: no reloads in this build");
        return 0;
    }
    test_reader();
#if CF_CPP11
    test_reader_cxx11();
#endif
    return cf_test_done();
}
