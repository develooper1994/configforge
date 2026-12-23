import sys
from pathlib import Path
p=Path(sys.argv[1])/'lib/serialize/src/cbor.c'
mode=sys.argv[2]
s=p.read_text()
start=s.index('static void cbor_put(cf_sink*')
end=s.index('\n/* A head in its shortest form',start)
f="""static void cbor_put(cf_sink* out, unsigned first, cf_u64 arg, size_t n) {
    unsigned char b[9];
    unsigned char* dest;
    unsigned char* head;

    if (n == 0) {
        b[0] = (unsigned char)first;
        cf_sink_write(out, (const char*)b, 1);
        return;
    }
    dest = b;
DIRECT
    dest[1] = (unsigned char)(arg >> 56u);
    dest[2] = (unsigned char)(arg >> 48u);
    dest[3] = (unsigned char)(arg >> 40u);
    dest[4] = (unsigned char)(arg >> 32u);
    dest[5] = (unsigned char)(arg >> 24u);
    dest[6] = (unsigned char)(arg >> 16u);
    dest[7] = (unsigned char)(arg >> 8u);
    dest[8] = (unsigned char)arg;
    head = dest + (8u - n);
    *head = (unsigned char)first;
ADVANCE
    cf_sink_write(out, (const char*)head, n + 1u);
}
"""
direct="""    if (n == 8u && out->buf != NULL && out->len < out->cap && 9u < out->cap - out->len) {
        dest = (unsigned char*)out->buf + out->len;
    }
"""
adv="""    if (dest != b) {
        out->len += 9u;
        return;
    }
"""
f=f.replace('DIRECT\n',direct if mode=='sd' else '').replace('ADVANCE\n',adv if mode=='sd' else '')
p.write_text(s[:start]+f+s[end:])
