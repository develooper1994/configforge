"""Bounded scalar decimal run candidates, independent of rival code."""
from pathlib import Path

src = Path('json-shared.c').read_text()
loop = '''    while (p < stop && cf_is_digit((unsigned char)*p)) {
        w = w * (cf_u64)10u + (cf_u64)(*p - '0');
        ++p;
    }
'''
tail = '    *kept += (size_t)(p - start);'
assert src.count(loop + tail) == 1
for width in (0, 4, 8):
    parts = [f'    while ((size_t)(stop - p) >= {width}u) {{',
             '        unsigned int d;']
    for j in range(width):
        parts += [f"        d = (unsigned int)(unsigned char)p[{j}] - (unsigned int)'0';",
                  '        if (d > 9u) {']
        if j:
            parts += [f'            p += {j};']
        parts += ['            goto digits_done;', '        }',
                  '        w = w * (cf_u64)10u + (cf_u64)d;']
    parts += [f'        p += {width};', '    }']
    # For a delimiter within a bounded block we have already classified it.
    # Skip the post-prefix scan too; it would test that same byte again.
    ordinary = loop + tail + '''
    *mag = w;
    while (p < s->end && cf_is_digit((unsigned char)*p)) {
        ++p;
    }
    s->p = p;
    return (size_t)(p - start);
'''
    assert src.count(ordinary) == 1
    # Both paths retain the same prefix; the old boundary scan is still
    # necessary after a completed 19 digit prefix. A known non-digit is
    # not rescanned. This is a separate cursor branch, not SIMD or SWAR.
    guard = '\n'.join(parts) + '\n' if width else ''
    scalar = ordinary.replace('p < stop && cf_is_digit((unsigned char)*p)',
                              'p < stop').replace(
        '        w = w * (cf_u64)10u + (cf_u64)(*p -', 
        "        if (!cf_is_digit((unsigned char)*p)) goto digits_done;\n"
        '        w = w * (cf_u64)10u + (cf_u64)(*p -', 1)
    replacement = guard + scalar + '''
digits_done:
    *kept += (size_t)(p - start);
    *mag = w;
    s->p = p;
    return (size_t)(p - start);
'''
    Path(f'json-unroll{width}.c').write_text(src.replace(ordinary, replacement))
