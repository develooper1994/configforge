#include <configforge/configforge.h>
#include <stdio.h>
#include <string.h>

static int emit(cf_sink* out, const char* key, size_t n, int compact) {
    const cf_codec* c = cf_codec_by_name("ini");
    union {
        cf_value align;
        char bytes[CF_ENCODER_STATE_MAX];
    } state;
    cf_doc_sink enc;
    cf_value v;
    if (c == NULL || c->encoder == NULL || c->encoder_state_size > sizeof state.bytes) return 0;
    memset(&enc, 0, sizeof enc);
    if (!c->encoder(out, state.bytes, &enc)) return 0;
    if (compact) ((cf_encoder_head*)(void*)state.bytes)->flags = CF_ENCODE_COMPACT;
    cf_value_text(&v, "z", 1);
    return enc.begin_table(enc.ctx, NULL, 0) &&
           enc.scalar(enc.ctx, key, n, &v, CF_FALSE, NULL) &&
           enc.end(enc.ctx);
}
int main(void) {
    static const size_t positions[] = {7, 10, 12, 42};
    size_t p, cap, i, prefix;
    int compact;
    cf_sink out;
    char buf[64];
    for (compact = 0; compact != 2; ++compact) {
        for (prefix = 0; prefix <= 3; ++prefix) {
            cf_sink_init(&out, NULL, 0);
            cf_sink_write(&out, "pre", prefix);
            if (!emit(&out, "letters", 7, compact) ||
                out.len != prefix + 7 + (compact ? 1u : 3u) + 2) return 1;
            for (p = 0; p < sizeof positions / sizeof positions[0]; ++p) {
                for (cap = 0; cap <= 21; ++cap) {
                    for (i = 0; i < sizeof buf; ++i) buf[i] = (char)('a' + (int)(i % 26));
                    cf_sink_init(&out, buf + 8, cap);
                    cf_sink_write(&out, "pre", prefix);
                    if (!emit(&out, buf + positions[p], 7, compact)) return 2;
                    cf_sink_terminate(&out);
                    if (fprintf(stdout,"%lu %u\n",(unsigned long)out.len,(unsigned)cf_sink_overflowed(&out))<0 ||
                        fwrite(buf,1,sizeof buf,stdout)!=sizeof buf) return 2;
                }
            }
        }
    }
    return 0;
}
