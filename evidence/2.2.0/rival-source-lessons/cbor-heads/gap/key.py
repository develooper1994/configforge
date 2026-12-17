from pathlib import Path
import sys
p=Path(sys.argv[1])/'lib/serialize/src/cbor.c'
s=p.read_text()
at=s.index('static void cbor_put_int(')
f='''/* Short names are literal text, not values awaiting reference escaping. */
static void cbor_put_key(cf_sink* out, const char* p, size_t n) {
    if (n < 24u && out->buf != NULL && out->len < out->cap &&
        n + 1u < out->cap - out->len) {
        unsigned char* dest = (unsigned char*)out->buf + out->len;
        dest[0] = (unsigned char)(0x60u | (unsigned)n);
        if (n != 0) {
            memcpy(dest + 1, p, n);
        }
        out->len += n + 1u;
    } else {
        cbor_put_text(out, p, n, CF_FALSE);
    }
}
'''
s=s[:at]+f+s[at:]
a='        cbor_put_text(e->out, name, n, CF_FALSE);'
assert s.count(a)==2
s=s.replace(a,'        cbor_put_key(e->out, name, n);')
p.write_text(s)
