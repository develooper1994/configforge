# Sharing the bounded LF primitive between INI reader and writer

Exact control: #298 c559c819427da4a9d6b1f0567f33745131f21630, with the #297 writer and #298 reader. No product change in this experiment. CMake 4.5.1/Ninja Release, Linux AMD EPYC 9V74 and GCC 14.2, pinned single CPU. Each experiment uses two independent seeds, randomized A/A and paired variants; 13 and 15 repetitions. Total 3808 timed CLI calls. Each group has 580 exact status/stdout/stderr comparisons, including malformed, CRLF and EOF fixtures. Bench modes: read = check INI; roundtrip = INI → INI; write = JSON → INI (held fixed input reader; not a writer-only microbenchmark).

Four designs:
- **shared (pointer)**: common LF primitive, retains the reader’s scalar scan and writer’s existing ≥64 suffix policy, but expresses the suffix via pointer return. Linked text unchanged; reader object code unchanged. Medium write and conversion regressed by roughly 9–13% in both seeds; not adopted. This localized difference does not by itself prove the machine-code root cause.
- **adaptive**: common prefix/long scan used at both call sites. Reads improve on long/comment workloads, but medium write and round-trip regressed ~9–11%; +376 linked text bytes. Not adopted.
- **indexed**: share only the bounded scalar loop with an index; writer keeps the existing memchr threshold. Medium write/roundtrip neutral in both fresh seeds; no consistent overall speedup. Linked .text **−16 B**, data/BSS unchanged. This is a simplicity candidate, not a throughput claim; validate old-compiler/emit-off/standalone and combined build before considering adoption.
- **adaptive_read**: use the prefix/long candidate on reader only; writer source unchanged. Comment-heavy read ~15–16% and roundtrip ~12–16% lower CPU; long read ~12–15%, long roundtrip mixed ~3–9% lower. Medium write regression disappeared; short round-trip +1.5–2.0% medians with two seeds, not enough to claim no regression. Linked .text +376 B; stage separately only after further short-input check and #298 disposition.

## What transfers to TOML
Source comparison at this exact code base: both already use cf_text tracking, whitespace utilities and cf_sink. TOML marks comments with CF_SYN_TOML_COMMENT; cf_text_comment must validate UTF-8 and disallowed control bytes and handle CRLF. An INI-only LF search is not a replacement for that TOML path. Candidate worth a separate TOML test after the INI gate: share the key-and-equals sink write used by INI and the two named branches in toml_enc_lead. Keep header/prefix, array comma, quoting/escaping and reader grammar separate; pass the exact same sink contract, especially bounded/clipped, count-only and overlapping input behavior. No TOML timing or implementation in this experiment.

Columns: seed shape operation percentage deltas for A/A, variant one, variant two. Negative means less CPU.

```text
580 exact deterministic transcripts
134639 comments read -1.38 -2.05 -16.26
134639 comments roundtrip 0.76 1.81 -13.9
134639 long-mixed read 0.53 0.3 -10.31
134639 long-mixed roundtrip 2.65 -0.35 -6.25
134639 long-mixed write -1.35 1.52 0.19
134639 long-plain read -0.47 -3.69 -15.73
134639 long-plain roundtrip 1.15 0.05 -3.01
134639 long-plain write 1.66 -0.14 -1.12
134639 medium read -1.49 0.22 -2.43
134639 medium roundtrip -1.48 13.24 10.98
134639 medium write 1.3 12.86 8.78
134639 short read 5.12 2.31 2.14
134639 short roundtrip -1.02 3.03 5.06
134639 short write -0.2 1.38 2.16
134639 tiny read 2.03 2.81 3.42
134639 tiny roundtrip 2.52 2.01 -0.21
134639 tiny write 1.68 -0.11 1.35
794281 comments read -0.19 -1.34 -14.92
794281 comments roundtrip -3.66 -2.26 -16.29
794281 long-mixed read 0.15 0.0 -12.28
794281 long-mixed roundtrip 0.68 -0.75 -5.88
794281 long-mixed write -0.6 -1.33 -2.57
794281 long-plain read 3.31 1.12 -11.16
794281 long-plain roundtrip -0.82 -1.06 -5.36
794281 long-plain write 0.95 -2.47 0.9
794281 medium read -1.99 -2.05 -3.23
794281 medium roundtrip 1.58 11.44 9.17
794281 medium write -0.92 9.17 10.79
794281 short read 1.96 1.64 0.17
794281 short roundtrip 2.52 3.6 3.0
794281 short write 1.48 1.81 3.82
794281 tiny read 4.14 -1.05 -0.11
794281 tiny roundtrip -0.32 2.61 1.39
794281 tiny write -2.33 0.92 -0.41
```

Second group (indexed/adaptive_read):

```text
580 exact deterministic transcripts
479120 comments read 1.99 -0.63 -15.99
479120 comments roundtrip 2.23 -0.91 -16.4
479120 long-mixed read 2.68 2.96 -11.93
479120 long-mixed roundtrip 1.48 -0.73 -5.38
479120 long-mixed write 0.41 -2.27 0.82
479120 long-plain read 1.98 0.0 -14.23
479120 long-plain roundtrip 1.95 -0.85 -5.82
479120 long-plain write 1.01 3.6 0.27
479120 medium read -2.7 0.31 0.29
479120 medium roundtrip 0.3 -1.32 -1.24
479120 medium write 0.24 -0.52 0.03
479120 short read -8.11 -4.55 -2.62
479120 short roundtrip 0.55 -2.32 1.95
479120 short write 2.57 -1.08 0.2
479120 tiny read 1.43 0.32 1.19
479120 tiny roundtrip 6.53 0.74 1.55
479120 tiny write -0.32 0.43 0.94
711370 comments read 1.23 0.77 -14.96
711370 comments roundtrip -1.47 0.04 -12.06
711370 long-mixed read 0.87 2.18 -15.37
711370 long-mixed roundtrip -1.0 1.35 -2.92
711370 long-mixed write 1.05 1.64 1.4
711370 long-plain read -0.57 1.2 -12.43
711370 long-plain roundtrip -1.29 -2.24 -8.62
711370 long-plain write 0.55 -0.18 -0.53
711370 medium read 0.16 -0.08 -4.25
711370 medium roundtrip 0.07 -1.11 -0.85
711370 medium write -0.43 -0.26 0.71
711370 short read -0.91 0.73 -0.64
711370 short roundtrip -1.44 -1.01 1.53
711370 short write -0.23 -4.39 1.63
711370 tiny read 0.3 2.5 -0.2
711370 tiny roundtrip 1.41 4.55 1.95
711370 tiny write 1.28 1.61 -4.07
```

Raw native measurements: [first group](shared-raw.csv), [second group](refine-raw.csv).

## Reproduction harness

```python
import csv,json,os,random,statistics,subprocess,tempfile
from pathlib import Path
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
roles=['control','aa','shared','adaptive']
def cmd(v,op,fn):
 q=[f'./b-{"control" if v=="aa" else v}/tools/bin/configforge','codec','check' if op=='read' else 'convert',str(fn),'--as','json' if op=='write' else 'ini']
 return q if op=='read' else q+['--to','ini']
def outcome(v,op,p):
 a=subprocess.run(cmd(v,op,p),capture_output=True);return a.returncode,a.stdout,a.stderr
tests={}; parity=0
for seed in (134639,794281):
 r=random.Random(seed)
 for shape,n,w in [('tiny',12,7),('short',4096,12),('medium',4096,65),('long-plain',4096,512),('long-mixed',4096,512),('comments',4096,512)]:
  records={}; p=Path(f'{shape}-{seed}.ini');j=Path(f'{shape}-{seed}.json')
  with p.open('w') as out:
   for i in range(n):
    k=f'k{i:06d}';s=''.join(r.choices('abcdefghijklmnopqrstuvwxyz',k=r.randint(max(1,w//2),w)))
    if shape=='comments':out.write(('# ' if i%2 else '; ')+s+'\n');continue
    if (shape=='long-mixed' and i%2==0) or (shape=='medium' and i%4==0) or (shape=='short' and i%3==0):s=s[:2]+' '+s[2:]
    records[k]=s;out.write(k+' = '+s+'\n')
  j.write_text(json.dumps(records))
  for op in ('read','write','roundtrip'):
   if shape=='comments' and op=='write':continue
   f=j if op=='write' else p; a=outcome('control',op,f); assert a[0]==0,(op,shape,a[2])
   for v in ('shared','adaptive'):assert a==outcome(v,op,f),(seed,shape,op,v);parity+=1
   tests[seed,shape,op]=f
 p=Path(f'edge-{seed}.ini')
 for i in range(64):
  sep=r.choice(['\n','\r\n','\r'])
  tokens=['# comment with \r embedded','item = value\r','[a] # section comment','[oops','item[] = a','item[0] = b','item = "x"','invalid trailing','= no key','[a] invalid','item = '+('q'*r.randint(0,200))]
  p.write_bytes((sep.join(r.choices(tokens,k=r.randint(1,20)))+r.choice(['',sep])).encode())
  for op in ('read','roundtrip'):
   a=outcome('control',op,p)
   for v in ('shared','adaptive'):assert a==outcome(v,op,p),(seed,i,v);parity+=1
print(parity,'exact deterministic transcripts',flush=True)
r=random.Random(394158)
runs=[(k,i) for k in tests for i in range(13)];r.shuffle(runs)
stats={}
with open('shared-raw.csv','w') as f:
 w=csv.writer(f);w.writerow('seed shape operation trial variant cpu_ns rss_kib'.split())
 for (seed,shape,op),trial in runs:
  k=(seed,shape,op);data={};order=roles.copy(); r.shuffle(order)
  for v in order:
   with tempfile.TemporaryFile() as out:
    p=subprocess.Popen(cmd(v,op,tests[k]),stdout=out,stderr=subprocess.DEVNULL)
    _,s,u=os.wait4(p.pid,0);p.returncode=os.waitstatus_to_exitcode(s);assert p.returncode==0
   data[v]=round(1e9*(u.ru_utime+u.ru_stime));w.writerow([*k,trial,v,data[v],u.ru_maxrss])
  stats.setdefault(k,[]).append(tuple(100*(data[v]/data['control']-1) for v in roles[1:]))
for k, vals in sorted(stats.items()):
 print(*k,*(round(statistics.median(i),2) for i in zip(*vals)),flush=True)
```

Use the same harness with roles indexed/adaptive_read, fresh seeds 711370/479120 and 15 trials for the second group.
