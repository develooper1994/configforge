# INI: stop reclassifying text after a quote trigger
Exploratory, not a product change. Control is exact PR #295 head `252ec23d14b6c0a778e19a743838f025a321317d`. Candidate differs only in `ini_text_form` in `lib/serialize/src/ini_writer.c`. The first space/tab/CR/quote/#/semicolon fixes the quotation decision. The rest still must be checked for LF. The experiment delegated that suffix scan to `memchr`; newline rejection and boundary apostrophes remain unchanged.

Native Linux x86-64 AMD EPYC 9V74, Debian GCC 14.2.0, Release, static codec; CPU-affined, subprocess user + system CPU, nine shuffled trials per seed and case. A/A uses the same control binary twice. Workload: complete ConfigForge CLI JSON input → INI output; compares exact exit status, output and diagnostics before timing. Five shapes, two seeds. The line-break case keeps the original warning and omission. 200,000 randomized scalar classifications matched under ASan and UBSan (LeakSanitizer disabled because the runner does not support it).

Median paired deltas; lower is better. Values are per seed, not merged into an average.

| Workload | Candidate vs control | A/A |
|---|---|---|
| 4096 keys, long quote-triggering text | −19.26%, −19.35% | −2.14%, −1.21% |
| 4096 keys, long mixed text | −8.32%, −10.56% | +1.81%, −2.22% |
| 4096 keys, long plain text | +1.28%, +1.78% | −0.52%, +1.08% |
| 64 keys, short mixed text | +1.76%, +7.71% | +3.99%, +2.00% |

Codec text section increased by 64 B, visible executable filesize unchanged in this build; no general RSS or cross-platform performance claim. A short-input regression remains possible. Do not fold into #295. Next: keep the original short-input route and avoid calling the library scanner for a short remainder; measure with more short, mostly-plain, late-trigger and embedded/freestanding cases before proposing a default. This measures INI output, not JSON-reader speed.

## Reproduction
Build the control and candidate from the above commit in `b-control` and `b-candidate`, CMake Ninja Release with BUILD_TESTING and CF_BUILD_TESTING off; build targets configforge_front and configforge_codec. Use the replacement below only in the candidate.

```c
static int ini_text_form(const char* p, size_t n) {
    int    form = (n == 0) ? 1 : 0;
    size_t i;

    for (i = 0; i < n; ++i) {
        if (p[i] == '\n') {
            return -1;
        }
        if (p[i] == ' ' || p[i] == '\t' || p[i] == '\r' || p[i] == '"' || p[i] == '#' ||
            p[i] == ';') {
            return i + 1 < n && memchr(p + i + 1, '\n', n - i - 1) != NULL ? -1 : 1;
        }
    }
    if (n >= 2 && p[0] == '\'' && p[n - 1] == '\'') {
        form = 1;
    }
    return form;
}

```

CLI harness:

```python
import csv, json, os, random, statistics, subprocess, tempfile
from pathlib import Path
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
def cmd(variant,p): return [f'./b-{variant}/tools/bin/configforge','codec','convert',str(p),'--as','json','--to','ini']
shapes=[('small-mixed',64,12,'mixed'),('long-plain',4096,768,'plain'),('long-mixed',4096,768,'mixed'),('long-quoted',4096,768,'quoted'),('malformed-value',64,40,'bad')]
cases={}
for seed in [66271,992891]:
 for tag,n,width,mode in shapes:
  r=random.Random(seed); vals={}
  for i in range(n):
   b=r.choices('abcdefghijklmopqrstuvwxyz',k=r.randrange(width//2,width+1))
   if mode=='quoted' or mode=='mixed' and i%2==0:b[r.randrange(len(b)//2+1)]=r.choice(' #;"\t')
   if mode=='bad' and i==n-1:b[-1]='\n'
   vals[f'k{i:05d}']=''.join(b)
  path=Path(f'{tag}-{seed}.json');path.write_text(json.dumps(vals,ensure_ascii=True))
  old,new=[subprocess.run(cmd(v,path),capture_output=True) for v in ['control','candidate']]
  assert (old.returncode,old.stdout,old.stderr)==(new.returncode,new.stdout,new.stderr), (tag,old.stderr,new.stderr)
  assert old.returncode==0 and bool(b'left out' in old.stderr)==(mode=='bad'),(tag,old.stderr)
  cases[(seed,tag)]=path
print(len(cases),'exact CLI output/status/stderr cases',flush=True)
with open('cli-raw.csv','w') as f:
 w=csv.writer(f);w.writerow(['seed','workload','rep','variant','cpu_ns','rss_kib']); metrics={}
 rng=random.Random(8291)
 pairs=[(s,t,r) for s,t in cases if t!='malformed-value' for r in range(9)]
 rng.shuffle(pairs)
 for s,t,r in pairs:
  order=['control','aa','candidate'];rng.shuffle(order); m={}
  for v in order:
   with tempfile.TemporaryFile() as out:
    p=subprocess.Popen(cmd('control' if v=='aa' else v,cases[(s,t)]),stdout=out,stderr=subprocess.DEVNULL)
    _,stat,u=os.wait4(p.pid,0); p.returncode=os.waitstatus_to_exitcode(stat); assert not p.returncode
   m[v]=round((u.ru_utime+u.ru_stime)*1e9);w.writerow([s,t,r,v,m[v],u.ru_maxrss])
  metrics.setdefault((s,t),[]).append((100*(m['aa']/m['control']-1),100*(m['candidate']/m['control']-1)))
 for k,a in sorted(metrics.items()):
  print(*k,*(round(statistics.median(i),2) for i in zip(*a)),flush=True)
```

Raw CLI observations:

```csv
seed,workload,rep,variant,cpu_ns,rss_kib
66271,long-plain,3,control,15710000,27992
66271,long-plain,3,candidate,14895000,27992
66271,long-plain,3,aa,14846000,27992
66271,small-mixed,7,aa,1149000,27992
66271,small-mixed,7,control,981000,27992
66271,small-mixed,7,candidate,1245000,27992
66271,long-mixed,1,aa,16137000,27992
66271,long-mixed,1,control,15850000,27992
66271,long-mixed,1,candidate,13966000,27992
66271,long-plain,6,aa,15031000,27992
66271,long-plain,6,candidate,15294000,27992
66271,long-plain,6,control,15164000,27992
992891,long-quoted,1,control,17239000,27992
992891,long-quoted,1,candidate,14338000,27992
992891,long-quoted,1,aa,17681000,27992
66271,long-mixed,0,control,15508000,27992
66271,long-mixed,0,candidate,14129000,27992
66271,long-mixed,0,aa,15298000,27992
66271,long-mixed,8,candidate,14068000,27992
66271,long-mixed,8,control,15344000,27992
66271,long-mixed,8,aa,15299000,27992
992891,long-plain,2,candidate,14727000,27992
992891,long-plain,2,aa,14595000,27992
992891,long-plain,2,control,14470000,27992
992891,long-plain,8,control,14375000,27992
992891,long-plain,8,aa,14825000,27992
992891,long-plain,8,candidate,15689000,27992
992891,long-plain,4,control,15244000,27992
992891,long-plain,4,aa,14917000,27992
992891,long-plain,4,candidate,15275000,27992
992891,long-mixed,3,candidate,14397000,27992
992891,long-mixed,3,aa,15556000,27992
992891,long-mixed,3,control,15435000,27992
992891,long-quoted,6,control,17104000,27992
992891,long-quoted,6,aa,16686000,27992
992891,long-quoted,6,candidate,13666000,27992
66271,long-quoted,4,control,17062000,27992
66271,long-quoted,4,aa,16746000,27992
66271,long-quoted,4,candidate,14208000,27992
66271,long-quoted,3,control,17419000,27992
66271,long-quoted,3,aa,16845000,27992
66271,long-quoted,3,candidate,13574000,27992
66271,long-quoted,2,candidate,14937000,27992
66271,long-quoted,2,control,16707000,27992
66271,long-quoted,2,aa,16724000,27992
992891,long-plain,6,aa,15537000,27992
992891,long-plain,6,control,15040000,27992
992891,long-plain,6,candidate,15169000,27992
66271,long-mixed,3,aa,15881000,27992
66271,long-mixed,3,candidate,14408000,27992
66271,long-mixed,3,control,15564000,27992
66271,long-quoted,1,control,16814000,27992
66271,long-quoted,1,candidate,13542000,27992
66271,long-quoted,1,aa,16455000,27992
66271,long-plain,2,control,15019000,27992
66271,long-plain,2,candidate,15626000,27992
66271,long-plain,2,aa,14550000,27992
66271,long-quoted,8,aa,16384000,27992
66271,long-quoted,8,control,38525000,27992
66271,long-quoted,8,candidate,14312000,27992
992891,small-mixed,1,candidate,1244000,27992
992891,small-mixed,1,aa,1015000,27992
992891,small-mixed,1,control,949000,27992
66271,long-plain,0,candidate,15265000,27992
66271,long-plain,0,control,14789000,27992
66271,long-plain,0,aa,14688000,27992
992891,small-mixed,3,candidate,1141000,27992
992891,small-mixed,3,control,1338000,27992
992891,small-mixed,3,aa,1181000,27992
992891,long-plain,1,candidate,15524000,27992
992891,long-plain,1,control,14800000,27992
992891,long-plain,1,aa,14588000,27992
992891,long-mixed,6,candidate,14440000,27992
992891,long-mixed,6,aa,15510000,27992
992891,long-mixed,6,control,16446000,27992
992891,small-mixed,7,control,1072000,27992
992891,small-mixed,7,aa,1045000,27992
992891,small-mixed,7,candidate,993000,27992
66271,long-mixed,5,control,16463000,27992
66271,long-mixed,5,candidate,14104000,27992
66271,long-mixed,5,aa,15644000,27992
992891,long-quoted,8,control,16941000,27992
992891,long-quoted,8,aa,16930000,27992
992891,long-quoted,8,candidate,13441000,27992
992891,long-quoted,4,candidate,14121000,27992
992891,long-quoted,4,control,17433000,27992
992891,long-quoted,4,aa,17143000,27992
992891,long-plain,0,aa,15312000,27992
992891,long-plain,0,candidate,14697000,27992
992891,long-plain,0,control,14619000,27992
992891,long-mixed,7,control,15978000,27992
992891,long-mixed,7,aa,15623000,27992
992891,long-mixed,7,candidate,13942000,27992
992891,small-mixed,2,candidate,1093000,27992
992891,small-mixed,2,aa,1018000,27992
992891,small-mixed,2,control,989000,27992
66271,long-quoted,7,candidate,13738000,27992
66271,long-quoted,7,aa,16511000,27992
66271,long-quoted,7,control,16829000,27992
992891,long-plain,5,control,14826000,27992
992891,long-plain,5,candidate,15517000,27992
992891,long-plain,5,aa,15127000,27992
66271,long-plain,7,aa,15519000,27992
66271,long-plain,7,candidate,15423000,27992
66271,long-plain,7,control,14992000,27992
992891,long-mixed,1,candidate,14200000,27992
992891,long-mixed,1,control,15913000,27992
992891,long-mixed,1,aa,15467000,27992
66271,long-mixed,4,control,15830000,27992
66271,long-mixed,4,aa,16535000,27992
66271,long-mixed,4,candidate,14413000,27992
992891,long-plain,7,aa,14993000,27992
992891,long-plain,7,candidate,15728000,27992
992891,long-plain,7,control,14833000,27992
992891,long-mixed,2,candidate,14375000,27992
992891,long-mixed,2,aa,15682000,27992
992891,long-mixed,2,control,16073000,27992
66271,long-quoted,0,candidate,13929000,27992
66271,long-quoted,0,aa,16801000,27992
66271,long-quoted,0,control,17251000,27992
992891,long-mixed,4,control,16687000,27992
992891,long-mixed,4,candidate,14352000,27992
992891,long-mixed,4,aa,15634000,27992
992891,long-quoted,0,candidate,14127000,27992
992891,long-quoted,0,aa,16647000,27992
992891,long-quoted,0,control,16785000,27992
992891,long-mixed,0,aa,15922000,27992
992891,long-mixed,0,candidate,14143000,27992
992891,long-mixed,0,control,15674000,27992
66271,small-mixed,5,aa,1094000,27992
66271,small-mixed,5,candidate,1144000,27992
66271,small-mixed,5,control,1114000,27992
66271,long-quoted,5,control,16655000,27992
66271,long-quoted,5,candidate,13585000,27992
66271,long-quoted,5,aa,16422000,27992
992891,long-quoted,5,aa,17167000,27992
992891,long-quoted,5,control,37587000,27992
992891,long-quoted,5,candidate,14367000,27992
66271,long-mixed,6,aa,16352000,27992
66271,long-mixed,6,control,15625000,27992
66271,long-mixed,6,candidate,14564000,27992
66271,long-plain,8,candidate,14880000,27992
66271,long-plain,8,control,14692000,27992
66271,long-plain,8,aa,15701000,27992
992891,long-quoted,2,aa,17050000,27992
992891,long-quoted,2,control,17504000,27992
992891,long-quoted,2,candidate,14068000,27992
66271,small-mixed,1,aa,1095000,27992
66271,small-mixed,1,control,988000,27992
66271,small-mixed,1,candidate,974000,27992
66271,long-quoted,6,aa,16456000,27992
66271,long-quoted,6,candidate,13712000,27992
66271,long-quoted,6,control,17128000,27992
992891,small-mixed,6,candidate,1122000,27992
992891,small-mixed,6,aa,991000,27992
992891,small-mixed,6,control,973000,27992
66271,small-mixed,8,aa,996000,27992
66271,small-mixed,8,candidate,1384000,27992
66271,small-mixed,8,control,1360000,27992
992891,long-mixed,5,candidate,15440000,27992
992891,long-mixed,5,control,15752000,27992
992891,long-mixed,5,aa,15951000,27992
66271,long-plain,4,candidate,15664000,27992
66271,long-plain,4,aa,14996000,27992
66271,long-plain,4,control,15074000,27992
992891,small-mixed,4,candidate,1187000,27992
992891,small-mixed,4,aa,1124000,27992
992891,small-mixed,4,control,1102000,27992
66271,small-mixed,2,aa,998000,27992
66271,small-mixed,2,control,966000,27992
66271,small-mixed,2,candidate,963000,27992
66271,small-mixed,3,candidate,1298000,27992
66271,small-mixed,3,control,1349000,27992
66271,small-mixed,3,aa,1479000,27992
66271,small-mixed,0,aa,1393000,27992
66271,small-mixed,0,candidate,996000,27992
66271,small-mixed,0,control,1289000,27992
992891,small-mixed,0,aa,1404000,27992
992891,small-mixed,0,candidate,964000,27992
992891,small-mixed,0,control,947000,27992
992891,small-mixed,8,candidate,1180000,27992
992891,small-mixed,8,control,1323000,27992
992891,small-mixed,8,aa,1262000,27992
992891,long-quoted,7,candidate,14927000,27992
992891,long-quoted,7,aa,16943000,27992
992891,long-quoted,7,control,17151000,27992
66271,long-mixed,7,candidate,14445000,27992
66271,long-mixed,7,aa,15995000,27992
66271,long-mixed,7,control,15685000,27992
66271,long-mixed,2,control,15781000,27992
66271,long-mixed,2,candidate,14689000,27992
66271,long-mixed,2,aa,15719000,27992
66271,long-plain,5,control,15092000,27992
66271,long-plain,5,candidate,14857000,27992
66271,long-plain,5,aa,15431000,27992
66271,small-mixed,4,candidate,1122000,27992
66271,small-mixed,4,control,1031000,27992
66271,small-mixed,4,aa,974000,27992
66271,long-plain,1,candidate,14914000,27992
66271,long-plain,1,control,14864000,27992
66271,long-plain,1,aa,14938000,27992
992891,long-plain,3,candidate,15079000,27992
992891,long-plain,3,aa,15006000,27992
992891,long-plain,3,control,15365000,27992
66271,small-mixed,6,candidate,1112000,27992
66271,small-mixed,6,aa,1017000,27992
66271,small-mixed,6,control,978000,27992
992891,long-mixed,8,control,15839000,27992
992891,long-mixed,8,aa,15687000,27992
992891,long-mixed,8,candidate,14969000,27992
992891,long-quoted,3,control,16506000,27992
992891,long-quoted,3,candidate,13312000,27992
992891,long-quoted,3,aa,16714000,27992
992891,small-mixed,5,candidate,1195000,27992
992891,small-mixed,5,aa,1085000,27992
992891,small-mixed,5,control,1005000,27992
```
