import sys
from pathlib import Path
src=Path(sys.argv[1])/'lib/serialize/src/ini.c'
s=src.read_text()
start=s.index('#if CF_WITH_EMIT')
start=s.index('\n',start)+1
end=s.index('const cf_codec cf_codec_ini',start)
writer=s[start:end]
assert 'static cf_bool ini_encoder(' in writer and 'static cf_bool ini_decode(' not in writer
protos='''
const cf_codec* __real_cf_codec_by_name(const char*);
const cf_codec* __real_cf_codec_by_path(const char*);
const cf_codec* __wrap_cf_codec_by_name(const char*);
const cf_codec* __wrap_cf_codec_by_path(const char*);
const void* probe_get_decode_identity(void);
'''
# Verify actual substitution by a deliberately aborting writer on request.
wrapper='''
static cf_bool probe_fail_writer(cf_sink* out, void* state, cf_doc_sink* sink) {
    (void)out; (void)state; (void)sink;
    abort();
    return CF_FALSE;
}

static const cf_codec* pick(const cf_codec* c) {
    static cf_codec r;
    const char* mode;
    if (c == NULL || strcmp(c->name, "ini") != 0) return c;
    mode = getenv("CF_INI_PROBE");
    if (mode == NULL) return c;
    if (c->encoder_state_size != sizeof(ini_enc) || sizeof(r) != c->size) abort();
    r = *c;
    if (strcmp(mode,"fused") == 0) r.encoder = ini_encoder;
    else if (strcmp(mode,"test-fail") == 0) r.encoder = probe_fail_writer;
    else if (strcmp(mode,"original") != 0) abort();
    if (r.decode != c->decode) abort();
    return &r;
}
const cf_codec* __wrap_cf_codec_by_name(const char* name) {
    return pick(__real_cf_codec_by_name(name));
}
const cf_codec* __wrap_cf_codec_by_path(const char* path) {
    return pick(__real_cf_codec_by_path(path));
}
'''
Path(sys.argv[2]).write_text('#include <configforge/cf_serialize.h>\n#include <stdlib.h>\n#include <string.h>\n'+protos.replace('const void* probe_get_decode_identity(void);','')+writer+wrapper)
