/*
 * libfuzzer.c - coverage-guided fuzzing of every reader of untrusted
 * bytes, with libFuzzer.
 *
 * test_fuzz.c mutates blindly from fixed seeds, which is reproducible on
 * every platform and good at regressions, and weak at reaching a path no
 * mutation of the seed happens to reach. libFuzzer keeps the inputs that
 * reached new code and mutates those, so it walks into the parser rather
 * than around it. The two share everything but the loop: this file is
 * test_fuzz.c's readers, fed by libFuzzer instead of by xorshift, and
 * its seeds are test_fuzz.c's corpora (written by fuzz_seeds).
 *
 * One binary per reader, chosen by CF_FUZZ_TARGET, because libFuzzer
 * measures coverage per process and a binary that feeds every reader
 * spends its time on whichever is cheapest.
 */

#define CF_LIBFUZZER 1
#include "../../lib/config/tests/test_fuzz.c"
#if CF_FUZZ_TARGET == 18
#include "lazy_same.h"
#endif

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    static blob v;

    v.n = (size < MAX_INPUT) ? size : MAX_INPUT;
    if (v.n > 0) {
        memcpy(v.b, data, v.n);
    }
#if CF_FUZZ_TARGET == 1
    feed_codec("json", &v);
#elif CF_FUZZ_TARGET == 2
    feed_codec("ini", &v);
#elif CF_FUZZ_TARGET == 3
    feed_codec("toml", &v);
#elif CF_FUZZ_TARGET == 4
    feed_dotenv(&v);
#elif CF_FUZZ_TARGET == 5
    feed_image(&v);
#elif CF_FUZZ_TARGET == 6
    feed_replay(&v);
#elif CF_FUZZ_TARGET == 7
    feed_argv(&v);
#elif CF_FUZZ_TARGET == 8
    feed_codec("yaml", &v);
#elif CF_FUZZ_TARGET == 9
    feed_codec("xml", &v);
#elif CF_FUZZ_TARGET == 10
    feed_codec("properties", &v);
#elif CF_FUZZ_TARGET == 11
    feed_codec("json5", &v);
#elif CF_FUZZ_TARGET == 12
    feed_codec("cbor", &v);
#elif CF_FUZZ_TARGET == 13
    feed_tlv(fz_tlv(), &v);
#elif CF_FUZZ_TARGET == 14
    feed_tlv(fz_ber(), &v);
#elif CF_FUZZ_TARGET == 15
    feed_codec("msgpack", &v);
#elif CF_FUZZ_TARGET == 16
    feed_tlv(fz_der(), &v);
#elif CF_FUZZ_TARGET == 17
    feed_tlv(fz_simple(), &v);
#elif CF_FUZZ_TARGET == 18
    {
        static const char* const lazily[] = {"json", "json5", "cbor"};
        size_t                   i;

        for (i = 0; i < sizeof lazily / sizeof lazily[0]; ++i) {
            const cf_codec* c = cf_codec_by_name(lazily[i]);

            if (c != NULL && lazy_same(c, v.b, v.n) != 0) {
                abort();
            }
        }
    }
#elif CF_FUZZ_TARGET == 19
    feed_codec("bson", &v);
#elif CF_FUZZ_TARGET == 20
    feed_codec("ubjson", &v);
#elif CF_FUZZ_TARGET == 21
    feed_codec("smile", &v);
#elif CF_FUZZ_TARGET == 22
    feed_codec("ion", &v);
#elif CF_FUZZ_TARGET == 23
    feed_codec("bencode", &v);
#elif CF_FUZZ_TARGET == 24
    feed_codec("bplist", &v);
#elif CF_FUZZ_TARGET == 25
    feed_codec("plist", &v);
#elif CF_FUZZ_TARGET == 26
    feed_codec("hcl", &v);
#elif CF_FUZZ_TARGET == 27
    feed_codec("hocon", &v);
#elif CF_FUZZ_TARGET == 28
    feed_codec("kdl", &v);
#elif CF_FUZZ_TARGET == 29
    feed_free(&v);
#elif CF_FUZZ_TARGET == 30
    feed_codec("avro", &v);
#elif CF_FUZZ_TARGET == 31
    feed_protobuf(&v);
#elif CF_FUZZ_TARGET == 32
    feed_schema(&v);
#elif CF_FUZZ_TARGET == 33
    feed_thrift(&v);
#elif CF_FUZZ_TARGET == 34
    feed_thrift_schema(&v);
#elif CF_FUZZ_TARGET == 35
    feed_flatbuffers(&v);
#elif CF_FUZZ_TARGET == 36
    feed_flatbuffers_schema(&v);
#elif CF_FUZZ_TARGET == 37
    feed_capnp(&v);
#elif CF_FUZZ_TARGET == 38
    feed_capnp_schema(&v);
#elif CF_FUZZ_TARGET == 39
    feed_contract(&v);
#elif CF_FUZZ_TARGET == 40
    feed_codec("csv", &v);
#elif CF_FUZZ_TARGET == 41
    feed_codec("tsv", &v);
#elif CF_FUZZ_TARGET == 42
    feed_codec("html", &v);
#elif CF_FUZZ_TARGET == 43
    feed_codec("jsonl", &v);
#else
#error "CF_FUZZ_TARGET names no reader"
#endif
    /* A check the readers' invariants failed is a finding: libFuzzer keeps
       the input of a crash, and nothing of a count. */
    if (g_fail != 0) {
        (void)cf_test_done();
        abort();
    }
    return 0;
}
