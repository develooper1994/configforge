from pathlib import Path
import sys
p=Path(sys.argv[1])/'lib/serialize/src/cbor.c'
s=p.read_text()
start=s.index('    if (n < 24u && out->buf')
end=s.index('\nstatic void cbor_put_int',start)
s=s[:start]+'''    if (n <= 255u && out->buf != NULL && out->len < out->cap) {
        size_t h = n < 24u ? 1u : 2u;
        if (n + h < out->cap - out->len) {
            unsigned char* dest = (unsigned char*)out->buf + out->len;
            if (h == 1u) {
                dest[0] = (unsigned char)(0x60u | (unsigned)n);
            } else {
                dest[0] = 0x78u;
                dest[1] = (unsigned char)n;
            }
            if (n != 0) {
                memcpy(dest + h, p, n);
            }
            out->len += n + h;
            return;
        }
    }
    cbor_put_text(out, p, n, CF_FALSE);
}
'''+s[end:]
p.write_text(s)
