#!/usr/bin/env python3
"""Generate the optional two-word lab variant from the full-width candidate."""
from pathlib import Path
s = Path("toml-radixwide.c").read_text()
a = s.index("static cf_bool toml_radix_int")
b = s.index("static cf_bool toml_number", a)
f = s[a:b]
def once(old, new):
    global f
    assert f.count(old) == 1, old
    f = f.replace(old, new)
once("    cf_u64 acc = 0u;\n    cf_bool any = CF_FALSE;",
"""#if defined(CF_TOML_RADIX_WORD32_EXPERIMENT)
    unsigned int carry_shift = 32u - shift;
    cf_u32 limit = ((cf_u32)~(cf_u32)0) >> shift;
    cf_u32 lo = 0u;
    cf_u32 hi = 0u;
    cf_u64 acc;
#else
    cf_u64 acc = 0u;
#endif
    cf_bool any = CF_FALSE;""")
once("""            if (acc > (CF_U64_MAX >> shift)) {
                overflow = CF_TRUE;
            }
            acc = (acc << shift) | (cf_u64)d;""",
"""#if defined(CF_TOML_RADIX_WORD32_EXPERIMENT)
            /* Word significance is defined by shifts, not memory layout. */
            if (hi > limit) {
                overflow = CF_TRUE;
            }
            hi = (hi << shift) | (lo >> carry_shift);
            lo = (lo << shift) | (cf_u32)d;
#else
            if (acc > (CF_U64_MAX >> shift)) {
                overflow = CF_TRUE;
            }
            acc = (acc << shift) | (cf_u64)d;
#endif""")
once("    if (acc > (cf_u64)CF_I64_MAX) {",
"""#if defined(CF_TOML_RADIX_WORD32_EXPERIMENT)
    acc = ((cf_u64)hi << 32u) | (cf_u64)lo;
#endif
    if (acc > (cf_u64)CF_I64_MAX) {""")
Path("toml-radixword.c").write_text(s[:a] + f + s[b:])
