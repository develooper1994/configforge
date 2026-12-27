// cfb_compare - one cell of the comparison: one library reading one document
// (D-111, docs/plan/P-word-at-a-time.md, P-1b).
//
//   cfb_compare --list
//   cfb_compare --lib <name> --doc <file> --mode speed|count|memory|probe|write
//               [--reps N] [--strict|--loose] [--cold] [--dump <file>]
//
// One JSON object on one line, except `--mode probe`, which prints one text
// line a library, format and mode. The documents are read as files, made by
// `cf_bench --emit-docs`: this program generates nothing, so every library is
// given the same bytes. `--mode count` parses once, in cfb_cell, which is
// what `valgrind --tool=callgrind --toggle-collect=cfb_cell` counts.
// `--mode write` (P-11, D-167) times each library printing the document it has
// read, compact, to a buffer in memory; `--dump` keeps the last repetition's bytes.
#include "touch.h"

#include <sys/resource.h>
#include <time.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <set>
#include <utility>
#include <string>
#include <vector>

std::vector<const Adapter*>& cfb_registry();

namespace {

double now() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

// One document: the bytes, with 64 bytes of padding that are zero (simdjson
// reads past the end; the rest ignore it). `many-tiny` is a .bin of documents
// of 20 to 64 bytes and an .idx of their lengths, four bytes each.
struct Input {
    std::string         path;
    char*               data = nullptr;
    size_t              n    = 0;
    std::vector<size_t> lens; // many-tiny: one length a document
};

bool read_whole(const std::string& path, char** data, size_t* n) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    char* b = static_cast<char*>(std::malloc((size_t)sz + 64));
    if (!b) {
        std::fclose(f);
        return false;
    }
    size_t got = std::fread(b, 1, (size_t)sz, f);
    std::fclose(f);
    std::memset(b + got, 0, 64);
    *data = b;
    *n    = got;
    return got == (size_t)sz;
}

bool load(Input& in, const std::string& path) {
    in.path = path;
    if (!read_whole(path, &in.data, &in.n))
        return false;
    if (path.size() > 4 && path.compare(path.size() - 4, 4, ".bin") == 0) {
        std::string idx = path.substr(0, path.size() - 4) + ".idx";
        char*       d;
        size_t      n;
        if (!read_whole(idx, &d, &n))
            return false;
        for (size_t i = 0; i + 4 <= n; i += 4) {
            const unsigned char* u = reinterpret_cast<const unsigned char*>(d + i);
            in.lens.push_back((size_t)u[0] | ((size_t)u[1] << 8) |
                              ((size_t)u[2] << 16) | ((size_t)u[3] << 24));
        }
        std::free(d);
    }
    return true;
}

bool parse_all(const Adapter* a, const Input& in, bool strict, Touch& t) {
    if (in.lens.empty())
        return a->parse(in.data, in.n, strict, t);
    const char* p  = in.data;
    bool        ok = true;
    for (size_t len : in.lens) {
        ok = a->parse(p, len, strict, t) && ok;
        p += len;
    }
    return ok;
}

} // namespace

// The one function that parses once; callgrind collects it and nothing else
// (--toggle-collect=cfb_cell): extern "C", so that its name is the plain one.
#ifdef CFB_NO_NOINLINE
#define CFB_NOINLINE
#else
#define CFB_NOINLINE __attribute__((noinline))
#endif

extern "C" CFB_NOINLINE bool cfb_cell(const Adapter* a, const Input* in, bool strict,
                                      Touch* t) {
    return parse_all(a, *in, strict, *t);
}

// Everything lazy in a library (a dispatch table, a first allocation) happens
// here, outside what is counted.
extern "C" __attribute__((noinline)) bool cfb_warm(const Adapter* a, const Input* in,
                                                   bool strict, Touch* t) {
    return parse_all(a, *in, strict, *t);
}

namespace {

void print_touch(const Touch& t) {
    std::printf("\"touch\":{\"containers\":%llu,\"strings\":%llu,\"string_bytes\":%llu,"
                "\"numbers\":%llu,\"bools\":%llu,\"nulls\":%llu,\"acc\":%llu}",
                (unsigned long long)t.containers, (unsigned long long)t.strings,
                (unsigned long long)t.string_bytes, (unsigned long long)t.numbers,
                (unsigned long long)t.bools, (unsigned long long)t.nulls,
                (unsigned long long)t.acc);
}

std::string base_name(const std::string& p) {
    size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}

// "json-mixed-16.json" -> size 16
int size_of_name(const std::string& b) {
    size_t dot  = b.find_last_of('.');
    size_t dash = b.find_last_of('-', dot);
    if (dot == std::string::npos || dash == std::string::npos)
        return 0;
    return std::atoi(b.substr(dash + 1, dot - dash - 1).c_str());
}

std::string format_of(const std::string& b) {
    size_t      dot = b.find_last_of('.');
    std::string ext = dot == std::string::npos ? "" : b.substr(dot + 1);
    if (ext == "cfg")
        return "libconfig";
    if (ext == "bin")
        return b.substr(0, b.find('-'));
    return ext;
}

const Adapter* find_adapter(const std::string& lib, const std::string& format) {
    for (const Adapter* a : cfb_registry())
        if ((lib == a->name || lib == a->lib) && format == a->format)
            return a;
    return nullptr;
}

int cmp_double(const void* x, const void* y) {
    double a = *static_cast<const double*>(x), b = *static_cast<const double*>(y);
    return a < b ? -1 : a > b ? 1 : 0;
}

// ---- the probes: eight documents a format a reader may or may not check ----

struct Probe {
    const char* format;
    const char* name;
    std::string doc; // empty: the format cannot say it
};

std::string rep(const std::string& s, int n) {
    std::string r;
    for (int i = 0; i < n; ++i)
        r += s;
    return r;
}

std::vector<Probe> probes() {
    std::vector<Probe> p;
    auto               add = [&](const char* f, const char* n, std::string d) {
        p.push_back({f, n, d});
    };
    // JSON
    add("json", "invalid-utf8", "{\"a\":\"\xff\xfe\"}");
    add("json", "duplicate-key", "{\"a\":1,\"a\":2}");
    add("json", "int-past-int64", "{\"a\":9223372036854775808}");
    add("json", "truncated", "{\"a\":[1,2");
    add("json", "trailing-text", "{\"a\":1} x");
    add("json", "nesting-100", "{\"a\":" + rep("[", 100) + rep("]", 100) + "}");
    add("json", "lone-surrogate", "{\"a\":\"\\ud800\"}");
    add("json", "nul-in-string", "{\"a\":\"x\\u0000y\"}");
    // YAML
    add("yaml", "invalid-utf8", "a: \"\xff\"\n");
    add("yaml", "duplicate-key", "a: 1\na: 2\n");
    add("yaml", "int-past-int64", "a: 9223372036854775808\n");
    add("yaml", "truncated", "a: [1, 2");
    add("yaml", "trailing-text", "a: 1\n- b\n");
    add("yaml", "nesting-100", "a: " + rep("[", 100) + rep("]", 100) + "\n");
    add("yaml", "lone-surrogate", "a: \"\\ud800\"\n");
    add("yaml", "nul-in-string", "a: \"x\\0y\"\n");
    // TOML
    add("toml", "invalid-utf8", "a = \"\xff\"\n");
    add("toml", "duplicate-key", "a = 1\na = 2\n");
    add("toml", "int-past-int64", "a = 9223372036854775808\n");
    add("toml", "truncated", "a = [1, 2");
    add("toml", "trailing-text", "a = 1\n]\n");
    add("toml", "nesting-100", "a = " + rep("[", 100) + rep("]", 100) + "\n");
    add("toml", "lone-surrogate", "a = \"\\ud800\"\n");
    add("toml", "nul-in-string", "a = \"x\\u0000y\"\n");
    // CBOR
    add("cbor", "invalid-utf8", std::string("\xa1\x61\x61\x61\xff", 5));
    add("cbor", "duplicate-key", std::string("\xa2\x61\x61\x01\x61\x61\x02", 7));
    add("cbor", "int-past-int64",
        std::string("\xa1\x61\x61\x1b\x80\x00\x00\x00\x00\x00\x00\x00", 12));
    add("cbor", "truncated", std::string("\xa1\x61\x61\x82\x01", 5));
    add("cbor", "trailing-text", std::string("\xa1\x61\x61\x01\x00", 5));
    add("cbor", "nesting-100",
        std::string("\xa1\x61\x61", 3) + rep(std::string("\x81", 1), 99) +
            std::string("\x01", 1));
    add("cbor", "lone-surrogate", std::string("\xa1\x61\x61\x63\xed\xa0\x80", 7));
    add("cbor", "nul-in-string", std::string("\xa1\x61\x61\x63x\x00y", 7));
    // MessagePack
    add("msgpack", "invalid-utf8", std::string("\x81\xa1\x61\xa1\xff", 5));
    add("msgpack", "duplicate-key", std::string("\x82\xa1\x61\x01\xa1\x61\x02", 7));
    add("msgpack", "int-past-int64",
        std::string("\x81\xa1\x61\xcf\x80\x00\x00\x00\x00\x00\x00\x00", 12));
    add("msgpack", "truncated", std::string("\x81\xa1\x61\x92\x01", 5));
    add("msgpack", "trailing-text", std::string("\x81\xa1\x61\x01\xc1", 5));
    add("msgpack", "nesting-100",
        std::string("\x81\xa1\x61", 3) + rep(std::string("\x91", 1), 99) +
            std::string("\x01", 1));
    add("msgpack", "lone-surrogate", std::string("\x81\xa1\x61\xa3\xed\xa0\x80", 7));
    add("msgpack", "nul-in-string", std::string("\x81\xa1\x61\xa3x\x00y", 7));
    // BSON: its integers are signed, so none is past int64
    add("bson", "invalid-utf8",
        std::string("\x0e\0\0\0\x02\x61\0\x02\0\0\0\xff\0\0", 14));
    add("bson", "duplicate-key",
        std::string("\x13\0\0\0\x10\x61\0\x01\0\0\0\x10\x61\0\x02\0\0\0\0", 19));
    add("bson", "int-past-int64", "");
    add("bson", "truncated", std::string("\x0c\0\0\0\x10\x61\0\x01\0", 9));
    add("bson", "trailing-text", std::string("\x0c\0\0\0\x10\x61\0\x01\0\0\0\0]", 13));
    std::string in("\x05\0\0\0\0", 5);
    for (int i = 0; i < 100; ++i) {
        std::string at(1, (char)((in.size() + 8) & 0xFF));
        at += (char)((in.size() + 8) >> 8);
        in = at + std::string("\0\0\x03\x61\0", 5) + in + std::string(1, '\0');
    }
    add("bson", "nesting-100", in);
    add("bson", "lone-surrogate",
        std::string("\x10\0\0\0\x02\x61\0\x04\0\0\0\xed\xa0\x80\0\0", 16));
    add("bson", "nul-in-string",
        std::string("\x10\0\0\0\x02\x61\0\x04\0\0\0x\0y\0\0", 16));
    // INI
    add("ini", "invalid-utf8", "a = \xff\n");
    add("ini", "duplicate-key", "a = 1\na = 2\n");
    add("ini", "int-past-int64", "");
    add("ini", "truncated", "[sec\na = 1\n");
    add("ini", "trailing-text", "a = 1\nnoequals\n");
    std::string sec = "[a";
    for (int i = 1; i < 100; ++i)
        sec += ".a";
    add("ini", "nesting-100", sec + "]\nx = 1\n");
    add("ini", "lone-surrogate", "");
    add("ini", "nul-in-string", std::string("a = x\0y\n", 8));
    // XML
    add("xml", "invalid-utf8", "<r><a>\xff</a></r>");
    add("xml", "duplicate-key", "<r><a>1</a><b>1</b><a>2</a></r>");
    add("xml", "int-past-int64", "");
    add("xml", "truncated", "<r><a>1</a>");
    add("xml", "trailing-text", "<r><a>1</a></r>x");
    add("xml", "nesting-100",
        "<r>" + rep("<a>", 100) + "1" + rep("</a>", 100) + "</r>");
    add("xml", "lone-surrogate", "<r><a>&#xD800;</a></r>");
    add("xml", "nul-in-string", "<r><a>x&#0;y</a></r>");
    return p;
}

int do_probe(const std::string& lib) {
    std::vector<Probe> all = probes();
    for (const Adapter* a : cfb_registry()) {
        if (!lib.empty() && lib != a->name && lib != a->lib)
            continue;
        for (int strict = 1; strict >= 0; --strict) {
            std::printf("%s %s %s", a->name, a->format, strict ? "strict" : "loose");
            for (const Probe& pr : all) {
                if (std::strcmp(pr.format, a->format) != 0)
                    continue;
                if (pr.doc.empty()) {
                    std::printf(" %s=n/a", pr.name);
                    continue;
                }
                std::string buf = pr.doc;
                buf.append(64, '\0');
                Touch t;
                bool  ok = a->parse(buf.data(), pr.doc.size(), strict != 0, t);
                std::printf(" %s=%s", pr.name, ok ? "read" : "refuse");
            }
            std::printf("\n");
        }
    }
    return 0;
}

constexpr size_t MAX_LOOKUP_KEYS = 1000;

bool read_lookup_keys(const std::string& path, std::vector<LookupKey>& keys) {
    std::ifstream         file(path, std::ios::binary);
    std::set<std::string> seen;
    std::string           line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        size_t tab = line.find('\t');
        if (keys.size() == MAX_LOOKUP_KEYS || tab == std::string::npos || tab == 0 ||
            tab > 511 || tab + 2 != line.size() || line.front() == '.' ||
            line[tab - 1] == '.' || line.find("..") < tab ||
            line.find('\0') != std::string::npos)
            return false;
        ScalarKind kind;
        switch (line.back()) {
        case 's':
            kind = SK_STR;
            break;
        case 'n':
            kind = SK_NULL;
            break;
        case 'b':
            kind = SK_BOOL;
            break;
        case 'i':
            kind = SK_INT;
            break;
        case 'r':
            kind = SK_REAL;
            break;
        default:
            return false;
        }
        std::string key = line.substr(0, tab);
        if (!seen.insert(key).second)
            return false;
        keys.push_back({std::move(key), kind});
    }
    return file.eof() && !file.bad() && !keys.empty();
}

int lookup_cell(const Adapter* a, const Input& in, bool strict, int reps,
                const std::vector<LookupKey>& keys) {
    Touch  warm;
    size_t found = a->lookup(in.data, in.n, strict, keys.data(), keys.size(), warm);
    bool   ok    = found == keys.size();
    double best_parse  = std::numeric_limits<double>::infinity();
    double best_lookup = std::numeric_limits<double>::infinity();
    if (reps <= 0)
        reps = 9;
    for (int r = 0; r < reps && ok; ++r) {
        // Alternate which measurement goes first; parsing and teardown are
        // identical in both runs, with file IO and key validation outside.
        for (int pass = 0; pass < 2 && ok; ++pass) {
            bool   lookup = ((r % 2) != pass);
            Touch  t;
            double start = now();
            size_t got =
                a->lookup(in.data, in.n, strict, lookup ? keys.data() : nullptr,
                          lookup ? keys.size() : 0, t);
            double elapsed = now() - start;
            if (lookup) {
                found       = got;
                ok          = got == keys.size();
                best_lookup = std::min(best_lookup, elapsed);
            } else {
                ok         = got == 0;
                best_parse = std::min(best_parse, elapsed);
            }
        }
    }
    double delta = ok ? best_lookup - best_parse : 0;
    std::printf("\"mode\":\"lookup\",\"accepted\":%s,\"lookups\":%zu,\"found\":%zu,"
                "\"ns_per_lookup\":%.2f,\"parse_ms\":%.6f,\"noise\":%s,",
                ok ? "true" : "false", keys.size(), found == SIZE_MAX ? 0 : found,
                std::max(0.0, delta) * 1e9 / static_cast<double>(keys.size()),
                ok ? best_parse * 1000.0 : 0.0, delta < 0 ? "true" : "false");
    print_touch(warm);
    std::printf("}\n");
    return 0;
}

// The timer an adapter's `write` is given: begin() and end() bracket the writing
// call and nothing else.
double g_write_t0, g_write_secs;

void write_begin() {
    g_write_t0 = now();
}
void write_end() {
    g_write_secs = now() - g_write_t0;
}

int write_cell(const Adapter* a, const Input& in, int reps, int size_mib,
               const std::string& dump) {
    if (!a->write) {
        std::printf(
            "\"mode\":\"write\",\"accepted\":false,\"reason\":\"no writer\"}\n");
        return 0;
    }
    if (reps <= 0)
        reps = size_mib >= 256 ? 3 : 9;
    std::vector<double> v;
    WriteResult         last;
    bool                ok = true;
    {
        WriteResult warm; // one untimed round, as speed has
        ok = a->write(in.data, in.n, write_begin, write_end, warm);
    }
    for (int r = 0; r < reps && ok; ++r) {
        WriteResult w;
        w.want_dump  = !dump.empty() && r == reps - 1;
        g_write_secs = 0;
        ok           = a->write(in.data, in.n, write_begin, write_end, w);
        if (!ok)
            break;
        v.push_back(w.bytes / 1048576.0 / (g_write_secs > 1e-9 ? g_write_secs : 1e-9));
        last = std::move(w);
    }
    if (!ok) {
        std::printf(
            "\"mode\":\"write\",\"accepted\":false,\"reason\":\"write failed\"}\n");
        return 0;
    }
    if (!dump.empty()) {
        FILE* f = std::fopen(dump.c_str(), "wb");
        if (!f ||
            std::fwrite(last.dump.data(), 1, last.dump.size(), f) != last.dump.size()) {
            std::fprintf(stderr, "cfb_compare: cannot write %s\n", dump.c_str());
            if (f)
                std::fclose(f);
            return 3;
        }
        std::fclose(f);
    }
    std::qsort(v.data(), v.size(), sizeof(double), cmp_double);
    std::printf("\"mode\":\"write\",\"accepted\":true,\"mib_s\":%.2f,"
                "\"best_mib_s\":%.2f,\"bytes\":%zu,\"fnv\":\"%016llx\",\"reps\":%d}\n",
                v[v.size() / 2], v.back(), last.bytes, (unsigned long long)last.fnv,
                reps);
    return 0;
}

void usage() {
    std::fprintf(stderr,
                 "usage: cfb_compare --list | --list-lookup | --list-write | --lib "
                 "<name> --doc <file> --mode "
                 "speed|count|memory|probe|lookup|write [--keys <file>] [--reps N] "
                 "[--strict|--loose] [--cold] [--dump <file>]\n");
}

} // namespace

int main(int argc, char** argv) {
    std::string lib, doc, keyfile, dump, mode = "speed";
    int         reps   = 0;
    bool        strict = true, cold = false, list = false, list_lookup = false,
                list_write = false;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--lib" && i + 1 < argc)
            lib = argv[++i];
        else if (a == "--doc" && i + 1 < argc)
            doc = argv[++i];
        else if (a == "--mode" && i + 1 < argc)
            mode = argv[++i];
        else if (a == "--keys" && i + 1 < argc)
            keyfile = argv[++i];
        else if (a == "--reps" && i + 1 < argc)
            reps = std::atoi(argv[++i]);
        else if (a == "--strict")
            strict = true;
        else if (a == "--loose")
            strict = false;
        else if (a == "--dump" && i + 1 < argc)
            dump = argv[++i];
        else if (a == "--list-write")
            list_write = true;
        else if (a == "--cold")
            cold = true;
        else if (a == "--list")
            list = true;
        else if (a == "--list-lookup")
            list_lookup = true;
        else {
            usage();
            return 2;
        }
    }
    if (list || list_lookup || list_write) {
        for (const Adapter* a : cfb_registry()) {
            if (list_lookup && a->lookup == nullptr)
                continue;
            if (list_write && a->write == nullptr)
                continue;
            std::printf("{\"adapter\":\"%s\",\"lib\":\"%s\",\"format\":\"%s\","
                        "\"version\":\"%s\"}\n",
                        a->name, a->lib, a->format, a->version);
        }
        return 0;
    }
    if (mode == "probe")
        return do_probe(lib);
    if (lib.empty() || doc.empty()) {
        usage();
        return 2;
    }
    std::string    b = base_name(doc);
    const Adapter* a = find_adapter(lib, format_of(b));
    if (!a) {
        std::fprintf(stderr, "cfb_compare: no adapter %s for %s\n", lib.c_str(),
                     format_of(b).c_str());
        return 3;
    }
    Input in;
    if (!load(in, doc)) {
        std::fprintf(stderr, "cfb_compare: cannot read %s\n", doc.c_str());
        return 3;
    }
    std::vector<LookupKey> lookup_keys;
    if (mode == "lookup" && (!a->lookup || !in.lens.empty() || cold ||
                             !read_lookup_keys(keyfile, lookup_keys))) {
        std::fprintf(stderr,
                     "cfb_compare: lookup needs a supported adapter and a key file\n");
        return 3;
    }
    int size_mib = size_of_name(b);
    std::printf("{\"lib\":\"%s\",\"format\":\"%s\",\"doc\":\"%s\",\"size_mib\":%d,"
                "\"strict\":%s,",
                a->name, a->format, b.c_str(), size_mib, strict ? "true" : "false");

    if (mode == "lookup")
        return lookup_cell(a, in, strict, reps, lookup_keys);
    if (mode == "count") {
        Touch warm, t;
        cfb_warm(a, &in, strict, &warm);
        bool ok = cfb_cell(a, &in, strict, &t);
        std::printf("\"mode\":\"count\",\"accepted\":%s,\"bytes\":%zu,",
                    ok ? "true" : "false", in.n);
        print_touch(t);
        std::printf("}\n");
        return 0;
    }
    if (mode == "write")
        return write_cell(a, in, reps, size_mib, dump);
    if (mode == "memory") {
        rusage r0, r1;
        Touch  t;
        getrusage(RUSAGE_SELF, &r0);
        bool ok = cfb_cell(a, &in, strict, &t);
        getrusage(RUSAGE_SELF, &r1);
        std::printf("\"mode\":\"memory\",\"accepted\":%s,\"peak_growth_kib\":%ld,"
                    "\"maxrss_kib\":%ld,",
                    ok ? "true" : "false", r1.ru_maxrss - r0.ru_maxrss, r1.ru_maxrss);
        print_touch(t);
        std::printf("}\n");
        return 0;
    }
    if (mode != "speed") {
        usage();
        return 2;
    }

    // speed: one warm-up, then `reps` runs of at least 200 ms each, repeated
    // inside the run for a small document.
    if (reps <= 0)
        reps = size_mib >= 256 ? 3 : 9;
    Touch  t0;
    double w0    = now();
    bool   ok    = cfb_warm(a, &in, strict, &t0);
    double one   = now() - w0;
    long   inner = one >= 0.2 ? 1 : (long)(0.2 / (one > 1e-6 ? one : 1e-6)) + 1;
    if (inner > 100000)
        inner = 100000;
    std::vector<double> v;
    double              total_bytes = (double)(in.lens.empty() ? in.n : in.n);
    for (int r = 0; r < reps; ++r) {
        double read_secs = 0;
        if (cold) {
            // drop the page cache and read the file again: what a first read costs
            if (FILE* f = std::fopen("/proc/sys/vm/drop_caches", "w")) {
                std::fputs("3\n", f);
                std::fclose(f);
            }
            char*  d;
            size_t n;
            double r0 = now();
            if (read_whole(in.path, &d, &n))
                std::free(d);
            read_secs = now() - r0;
        }
        double t1 = now();
        for (long k = 0; k < inner; ++k) {
            Touch t;
            ok = parse_all(a, in, strict, t) && ok;
        }
        double secs = (now() - t1) / (double)inner + read_secs;
        v.push_back(total_bytes / 1048576.0 / secs);
    }
    std::qsort(v.data(), v.size(), sizeof(double), cmp_double);
    double best = v.back(), median = v[v.size() / 2];
    std::printf("\"mode\":\"%s\",\"accepted\":%s,\"mib_s\":%.2f,\"best_mib_s\":%.2f,"
                "\"reps\":%d,\"inner\":%ld,\"bytes\":%zu,",
                cold ? "cold" : "speed", ok ? "true" : "false", median, best, reps,
                inner, in.n);
    print_touch(t0);
    std::printf("}\n");
    return 0;
}
