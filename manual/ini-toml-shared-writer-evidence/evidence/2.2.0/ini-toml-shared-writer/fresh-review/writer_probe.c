#include <configforge/cf_serialize.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef union statebuf {
    cf_value align;
    char buf[CF_ENCODER_STATE_MAX];
} statebuf;

static unsigned long name_seed;
static char out[4194304];
static char keys[64][33];
static char value_text[160];

int main(int argc, char** argv) {
    const cf_codec* codec;
    cf_value v;
    statebuf state;
    cf_sink sink;
    cf_doc_sink enc;
    unsigned int i, r, j, repeat, count, plen, compact, sections;
    unsigned long total = 0u, digest = 0u;

    if (argc != 7) {
        return 2;
    }
    codec = cf_codec_by_name(argv[1]);
    if (codec == NULL || codec->encoder == NULL || codec->encoder_state_size > sizeof state.buf) {
        return 2;
    }
    count = (unsigned int)strtoul(argv[2], NULL, 10);
    repeat = (unsigned int)strtoul(argv[3], NULL, 10);
    compact = (unsigned int)strtoul(argv[4], NULL, 10);
    sections = (unsigned int)strtoul(argv[5], NULL, 10);
    name_seed = strtoul(argv[6], NULL, 10) % 65521u;
    memset(value_text, 'x', sizeof value_text);
    value_text[6] = ' ';
    for (i = 0; i < 64u; ++i) {
        for (j = 0; j < 32u; ++j) {
            name_seed = (name_seed * 73u + 17u) % 65521u;
            keys[i][j] = (char)('a' + name_seed % 26u);
        }
    }
    plen = sections ? 21u : 9u;
    cf_value_text(&v, value_text, sections ? sizeof value_text : 12u);
    for (r = 0; r < repeat; ++r) {
        cf_sink_init(&sink, out, sizeof out);
        memset(&enc, 0, sizeof enc);
        if (!codec->encoder(&sink, state.buf, &enc)) {
            return 2;
        }
        if (compact) {
            ((cf_encoder_head*)(void*)state.buf)->flags = CF_ENCODE_COMPACT;
        }
        if (!enc.begin_table(enc.ctx, NULL, 0)) {
            return 2;
        }
        for (i = 0; i < count; ++i) {
            if (sections && i % 15u == 0u) {
                if ((i > 0u && !enc.end(enc.ctx)) ||
                    !enc.begin_table(enc.ctx, keys[i % 64u], plen)) {
                    return 2;
                }
            }
            if (!enc.scalar(enc.ctx, keys[i % 64u], plen, &v, CF_FALSE, NULL)) {
                return 2;
            }
        }
        if ((sections && !enc.end(enc.ctx)) || !enc.end(enc.ctx) || cf_sink_overflowed(&sink)) {
            return 2;
        }
        total += (unsigned long)sink.len;
    }
    for (i = 0; i < (unsigned int)sink.len; ++i) {
        digest = (digest * 253u + (unsigned char)out[i]) & 0xFFFFFFFFu;
    }
    printf("%lu %lu\n", total, digest);
    return 0;
}
