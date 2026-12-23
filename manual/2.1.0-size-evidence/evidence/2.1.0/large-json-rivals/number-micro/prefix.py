from pathlib import Path
p=Path('src/lib/numeric/src/numeric.c')
s=p.read_text()
pre,t=s.split('cf_bool cf_text_to_f64(',1)
old='''        } else if (ndig >= 19) {
            if (fast_ok) {
                big_set_u64(&digits, fast);
            }
            big_mul_u32(&digits, 10);
            if (dv != 0) {
                cf_big dd;
                big_set_u64(&dd, (cf_u64)dv);
                big_add(&digits, &dd);
            }
        }
'''
new='''#if !defined(CF_INTERVAL_F64)
'''+old[:-10]+'''#endif
        }
'''
# Keep the final brace in both configurations.
new='''#if !defined(CF_INTERVAL_F64)
'''+old.rsplit('        }\n',1)[0]+'''#endif
        }
'''
assert t.count(old)==1
t=t.replace(old,new)
old='''            cf_big dd;
            any = 1;'''
assert t.count(old)==1
t=t.replace(old,'''#if !defined(CF_INTERVAL_F64)
            cf_big dd;
#endif
            any = 1;''')
old='''            if (ndig >= 19) {
                if (fast_ok) {
                    big_set_u64(&digits, fast);
                }
                big_mul_u32(&digits, 10);
                if (dv != 0) {
                    big_set_u64(&dd, (cf_u64)dv);
                    big_add(&digits, &dd);
                }
            }
'''
assert t.count(old)==1
t=t.replace(old,'#if !defined(CF_INTERVAL_F64)\n'+old+'#endif\n')
old='''    if (fast_ok && cf_interval_try(fast, exp10, neg, out)) {
        return CF_TRUE;
    }
'''
assert t.count(old)==1
t=t.replace(old,old+'''    if (!fast_ok) {
        int adj = exp10 + ((ndig < CF_PARSE_DIGITS) ? ndig : CF_PARSE_DIGITS) - 19;
        double lower, upper;
        if (!dropped && cf_interval_try(fast, adj, neg, &lower) &&
            cf_interval_try(fast + (cf_u64)1, adj, neg, &upper) &&
            lower == upper) {
            *out = lower;
            return CF_TRUE;
        }
        {
            size_t j;
            unsigned k = 0;
            big_set_u64(&digits, fast);
            for (j = 0; j < i && k < CF_PARSE_DIGITS; ++j) {
                cf_u32 dv;
                if (s[j] == 'e' || s[j] == 'E') {
                    break;
                }
                if (!cf_is_digit((unsigned char)s[j])) {
                    continue;
                }
                dv = (cf_u32)(s[j] - '0');
                if (k == 0 && dv == 0) {
                    continue;
                }
                if (k++ >= 19) {
                    big_mul_u32(&digits, 10);
                    if (dv != 0) {
                        cf_big dd;
                        big_set_u64(&dd, (cf_u64)dv);
                        big_add(&digits, &dd);
                    }
                }
            }
        }
    }
''')
p.write_text(pre+'cf_bool cf_text_to_f64('+t)
