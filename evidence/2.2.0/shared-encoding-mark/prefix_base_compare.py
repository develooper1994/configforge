"""Extract the original policy for a native C89 parity-only harness."""
from pathlib import Path

file = Path('base/lib/config/src/bridge/file.c').read_text()
a = file.index('static cf_bool file_mark')
b = file.index('\n}', a) + 2
header = '#include "encoding_mark.h"\n#include <stdio.h>\n'
header += 'typedef struct cf_blob { const char* p; size_t n; } cf_blob;\n'
Path('prefix_base_compare.c').write_text(header + file[a:b] + r'''
int main(void) {
    static const unsigned char alphabet[] = {0, 0xFF, 0xFE, 0xEF, 0xBB, 0xBF, '{', 0x80};
    unsigned char bytes[5];
    cf_blob in;
    size_t len, j, i, count = 0, combinations = 1;
    in.p = (const char*)bytes;
    for (len = 0; len <= sizeof bytes; ++len, combinations *= sizeof alphabet) {
        in.n = len;
        for (i = 0; i < combinations; ++i) {
            size_t k = i, skip_a = 99, skip_b = 98;
            unsigned a = 6, b = 7;
            int x, y;
            for (j = 0; j < len; ++j, k /= sizeof alphabet) {
                bytes[j] = alphabet[k % sizeof alphabet];
            }
            x = file_mark(&in, &a, &skip_a);
            y = cfi_encoding_mark(in.p, in.n, &b, &skip_b);
            if (x != y || a != b || skip_a != skip_b) {
                return 1;
            }
            ++count;
        }
    }
    printf("Exact classification/encoding/skip for %lu representative prefixes\n",
           (unsigned long)count);
    return 0;
}
''')
