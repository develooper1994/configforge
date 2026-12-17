# INI reader LF-only scan
Experimental only, separate from #297. Exact dev baseline 88700234b13c5d80abc89c1ab931030d6a70a269. INI's line rule is LF only; the general cf_text_eol calls cf_text_break for each byte, although CR and other grammar-specific line endings must not be consumed here. A private loop in INI scans to LF and returns the same pointer. Replace only the three direct INI sites (comments, section-tail and value). CRLF whitespace trimming, line tracking, quote and array handling, sink/ABI, and all other formats are unchanged.

Native AMD EPYC 9V74, GCC 14.2, CMake 4.5.1 Ninja Release, single pinned available CPU. Two independent fresh groups; 11 and 15 paired repetitions respectively per shape/seed/operation; A/A invokes the same control again. 1872 timed CLI invocations, 624 exact status/stdout/stderr comparisons with CR/LF/CRLF, empty, invalid and mixed fixtures. This is native process CPU; no ARM, cache counter, or general INI speed claim. CLI text/code-class sections +328 B; data/BSS unchanged.

Combined ranges across four seeds: codec check comment-heavy -13.6 to -16.6%, long values -11.8 to -14.3%, CRLF -5.3 to -8.1%. Whole INI-to-INI convert comment heavy -11.8 to -15.9%, long values -1.8 to -3.3%, mixed short arrays noisy/no consistent regression. The small-case change is not established. Keep separate; after #297 resolves, rebase, run final SDK/platform tests and compare to current dev before adoption.

Columns: operation, shape, seed, A/A delta %, candidate delta %. Negative is less CPU.

```text
312 exact exit status, stdout and stderr comparisons
check arrays 13057 -0.36 -2.79
check arrays 701853 -0.69 -3.14
check comments 13057 2.17 -13.62
check comments 701853 -3.12 -16.64
check crlf 13057 -0.2 -8.12
check crlf 701853 0.92 -6.4
check long 13057 0.92 -13.85
check long 701853 -2.33 -11.8
check short 13057 0.73 1.59
check short 701853 -0.61 0.09
check tiny 13057 -2.44 -1.22
check tiny 701853 0.58 0.11
convert arrays 13057 1.22 0.82
convert arrays 701853 -0.7 1.48
convert comments 13057 -0.45 -13.29
convert comments 701853 -0.93 -11.75
convert crlf 13057 -0.25 -0.28
convert crlf 701853 -0.32 -0.8
convert long 13057 0.69 -1.78
convert long 701853 -0.28 -2.78
convert short 13057 -1.89 0.12
convert short 701853 3.22 -1.25
convert tiny 13057 -4.43 0.37
convert tiny 701853 1.25 -1.05
312 exact exit status, stdout and stderr comparisons
check arrays 436552 1.76 -0.31
check arrays 719996 1.31 -3.0
check comments 436552 0.03 -14.07
check comments 719996 0.3 -14.36
check crlf 436552 0.07 -5.42
check crlf 719996 -0.79 -5.26
check long 436552 -0.28 -11.8
check long 719996 1.04 -14.34
check short 436552 -3.54 0.65
check short 719996 -0.45 -0.33
check tiny 436552 -5.35 -2.48
check tiny 719996 0.86 0.53
convert arrays 436552 0.47 -0.33
convert arrays 719996 -1.37 -1.18
convert comments 436552 0.59 -14.18
convert comments 719996 -3.29 -15.86
convert crlf 436552 -0.23 -2.27
convert crlf 719996 -0.08 -1.87
convert long 436552 0.36 -2.36
convert long 719996 0.36 -3.32
convert short 436552 0.87 0.53
convert short 719996 -1.12 -1.98
convert tiny 436552 -1.29 0.11
convert tiny 719996 -0.2 0.3
```

## Exact code change

```diff
@@ -53,6 +53,14 @@
 /* A section header becomes a key prefix, so its segments must be legal
    keys. Rejecting here rather than at cf_ks_add means the error can
    point at the line. */
+/* INI treats only LF as a line break: retain CR for the existing trim. */
+static const char* ini_lf_end(const char* p, const char* end) {
+    while (p < end && *p != '\n') {
+        ++p;
+    }
+    return p;
+}
+
 static cf_bool ini_emit_path(const cf_doc_sink* out, const char* path, size_t n,
                              int* depth, cf_error* err, const char* file,
                              unsigned int line, size_t offset) {
@@ -344,7 +352,7 @@
             continue;
         }
         if (*s.p == '#' || *s.p == ';') {
-            s.p = cf_text_eol(CF_NL_LF, s.p, s.end);
+            s.p = ini_lf_end(s.p, s.end);
             continue;
         }
 
@@ -386,7 +394,7 @@
                                        "trailing text after a section "
                                        "header");
             }
-            s.p           = cf_text_eol(CF_NL_LF, s.p, s.end);
+            s.p           = ini_lf_end(s.p, s.end);
             section_start = s.p;
             section_line  = s.tr.line;
             ++names.gen;
@@ -418,7 +426,7 @@
 
             {
                 const char* vstart = s.p;
-                s.p                = cf_text_eol(CF_NL_LF, s.p, s.end);
+                s.p                = ini_lf_end(s.p, s.end);
                 vlen               = cf_text_trim(vstart, (size_t)(s.p - vstart), &val);
             }
             /* Quotes are stripped when they wrap the whole value.
```

## Harness

```python
import csv, os, random, statistics, subprocess, tempfile
from pathlib import Path
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
def cmd(v,kind,fn):
 return [f'./b-{"control" if v=="aa" else v}/tools/bin/configforge','codec',kind,str(fn),'--as','ini']+(['--to','ini'] if kind=='convert' else [])
def compare(kind,fn):
 a,b=(subprocess.run(cmd(v,kind,fn),capture_output=True) for v in ('control','candidate'))
 assert (a.returncode,a.stdout,a.stderr)==(b.returncode,b.stdout,b.stderr),str(fn)
 return a.returncode
def run():
 fixtures={}
 nchecks=0
 for seed in (13057,701853):
  rng=random.Random(seed)
  for tag,n,w in [('tiny',12,5),('short',4096,8),('long',4096,511),('comments',4096,511),('crlf',4096,97),('arrays',4096,30)]:
   fn=Path(f'{tag}-{seed}.ini')
   with fn.open('wb') as f:
    for i in range(n):
     val=''.join(rng.choices('abcdefghijklmopqrstuvwxyz0123456789',k=rng.randint(max(1,w//2),w)))
     if i%61==0 and tag in ('arrays','crlf'):f.write(f'[t{i}]\n'.encode())
     if tag=='comments':s=('#' if i%2 else ';')+val
     elif tag=='arrays':s=f'k{i//2:06d}[] = {val}' if i%61 not in (0,1) else f'k{i:06d}.n = {val}'
     else:s=f'k{i:06d} = {val}'
     f.write((s+ ('\r\n' if tag=='crlf' else '\n')).encode())
   if tag=='arrays':
    # A group is never reopened inside a section; use validation return code as a check.
    pass
   for k in ('check','convert'):
    assert compare(k,fn)==0,(tag,k,seed)
    nchecks+=1
   for k in ('check','convert'): fixtures[(tag,seed,k)]=fn
  a=Path(f'varied-{seed}.ini')
  for i in range(72):
   sep=rng.choice([b'\n',b'\r\n',b'\r'])
   parts=[rng.choice([b'foo = value  ',b'\tfoo\t=\rbar # no comment',b'[section]# okay',b'[broken',b'; comment with \r embedded',b'\r=bad',b'key[] = a',b'key[0] = a',b'other[] = b',b'key[] = c',b'key = "quoted" ',b'bad line',b' \t']) for j in range(rng.randint(1,20))]
   a.write_bytes(sep.join(parts)+rng.choice([b'',sep]))
   for k in ('check','convert'): compare(k,a); nchecks+=1
 print(nchecks,'exact exit status, stdout and stderr comparisons',flush=True)
 rng=random.Random(1351)
 pairs=[(key,rep) for key in fixtures for rep in range(11)]
 rng.shuffle(pairs)
 stats={}
 with open('read-raw.csv','w') as f:
  w=csv.writer(f);w.writerow('shape seed operation repetition variant cpu_ns rss_kib'.split())
  for (tag,seed,k),rep in pairs:
   order=['control','aa','candidate'];rng.shuffle(order);m={}
   for v in order:
    with tempfile.TemporaryFile() as out:
     p=subprocess.Popen(cmd(v,k,fixtures[(tag,seed,k)]),stdout=out,stderr=subprocess.DEVNULL)
     _,status,u=os.wait4(p.pid,0);p.returncode=os.waitstatus_to_exitcode(status)
     assert p.returncode==0
    m[v]=round((u.ru_utime+u.ru_stime)*1e9);w.writerow([tag,seed,k,rep,v,m[v],u.ru_maxrss])
   stats.setdefault((k,tag,seed),[]).append((100*(m['aa']/m['control']-1),100*(m['candidate']/m['control']-1)))
 for key,p in sorted(stats.items()):
  print(*key,*(round(statistics.median(i),2) for i in zip(*p)),flush=True)
run()
```

Raw data: [first group](read-raw.csv), [held-out group](read-heldout-raw.csv).
