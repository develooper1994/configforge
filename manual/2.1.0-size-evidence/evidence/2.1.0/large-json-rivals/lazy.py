from pathlib import Path
p=Path('src/lib/numeric/src/numeric.c');s=p.read_text()
i=s.index('cf_bool cf_text_to_f64(')
a,b=s[:i],s[i:]
start='    big_set_u64(&digits, (cf_u64)0);\n'
assert b.count(start)==1;b=b.replace(start,'')
x='''        } else {
            big_mul_u32(&digits, 10);'''
y='''        } else if (ndig >= 19) {
            if (fast_ok) {
                big_set_u64(&digits, fast);
            }
            big_mul_u32(&digits, 10);'''
assert b.count(x)==1;b=b.replace(x,y)
x='''            big_mul_u32(&digits, 10);
            if (dv != 0) {
                big_set_u64(&dd, (cf_u64)dv);
                big_add(&digits, &dd);
            }'''
y='''            if (ndig >= 19) {
                if (fast_ok) {
                    big_set_u64(&digits, fast);
                }
                big_mul_u32(&digits, 10);
                if (dv != 0) {
                    big_set_u64(&dd, (cf_u64)dv);
                    big_add(&digits, &dd);
                }
            }'''
assert b.count(x)==1;b=b.replace(x,y)
x='    if (big_is_zero(&digits)) {'
assert b.count(x)==1
b=b.replace(x,'''    /* Up to 19 significant digits already fit in fast. Build the
       multiprecision form only when needed, and seed it once. */
    if (fast_ok) {
        big_set_u64(&digits, fast);
    }
'''+x)
p.write_text(a+b)
