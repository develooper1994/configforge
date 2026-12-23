# INI quote suffix: preserve the short-text path
Second native experiment, isolated from PR #295. Both builds use exact `252ec23d14b6c0a778e19a743838f025a321317d`; only the candidate changes `ini_writer.c`. Values shorter than 64 bytes use the original scanner. In the long scanner, after the first quote trigger, remaining suffixes under 64 bytes use a scalar LF scan; longer suffixes use `memchr`. This candidate is not a change to dev.

Linux AMD EPYC 9V74, GCC 14.2, CMake/Ninja Release, same codec executables and harness as the first experiment. Native, pinned CPU, shuffle A/A and candidate, 9 paired trials per case and seed. Complete JSON-to-INI conversion, exact output/status/stderr before timing. Positive CPU delta means slower. Small mixed differed by +2.73% and +0.37%; not a replicated regression and not proof of zero cost. The 4096-short-field case was neutral; the long cases with quote triggers repeatedly benefited. Text section +192 bytes, executable file size unchanged (279984 bytes). No platform-wide speed claim. Keep separate from #295; verify a fresh native repetition, ARM/Windows correctness, and Cortex-M code/stack impact before proposing adoption.

16 CLI parity cases, 200000 seeded randomized classifier cases, 302527 boundary/trigger/LF classification comparisons. ASan+UBSan for classifier tests (not the timed builds; LeakSanitizer unavailable). To reproduce, build as in first experiment and apply the diff below; run the supplied CLI harness. For the classifier checks extract both implementations in separate objects, expose as old/new and compare exactly.

## Native medians (seed, workload, A/A %, candidate %)

```text
16 exact CLI output/status/stderr cases
129873 boundary 0.73 0.42
129873 late-trigger -0.43 0.1
129873 long-mixed 0.28 -8.19
129873 long-plain 0.42 -0.37
129873 long-quoted 0.09 -16.8
129873 small-many -1.4 -0.63
129873 small-mixed -1.23 2.73
815029 boundary -2.69 0.52
815029 late-trigger 0.95 0.6
815029 long-mixed -0.18 -8.42
815029 long-plain -1.13 -0.65
815029 long-quoted -0.8 -15.11
815029 small-many -0.22 -0.8
815029 small-mixed -1.31 0.37
```

## Candidate diff

```diff
@@ -127,6 +127,34 @@
     return form;
 }
 
+static int ini_text_form_long(const char* p, size_t n) {
+    int    form = (n == 0) ? 1 : 0;
+    size_t i;
+
+    for (i = 0; i < n; ++i) {
+        if (p[i] == '\n') {
+            return -1;
+        }
+        if (p[i] == ' ' || p[i] == '\t' || p[i] == '\r' || p[i] == '"' || p[i] == '#' ||
+            p[i] == ';') {
+            ++i;
+            if (n - i >= 64) {
+                return memchr(p + i, '\n', n - i) != NULL ? -1 : 1;
+            }
+            for (; i < n; ++i) {
+                if (p[i] == '\n') {
+                    return -1;
+                }
+            }
+            return 1;
+        }
+    }
+    if (n >= 2 && p[0] == '\'' && p[n - 1] == '\'') {
+        form = 1;
+    }
+    return form;
+}
+
 static void ini_name_eq(cf_sink* out, const char* name, size_t n, cf_bool compact) {
     const char* eq = compact ? "=" : " = ";
     size_t      m  = compact ? 1u : 3u;
@@ -157,7 +185,8 @@
     (void)textual;
     (void)at;
     if (v->type == CF_TYPE_TEXT) {
-        form = ini_text_form(v->u.t.p, v->u.t.n);
+        form = v->u.t.n >= 64 ? ini_text_form_long(v->u.t.p, v->u.t.n)
+                             : ini_text_form(v->u.t.p, v->u.t.n);
         if (form < 0) {
             return CF_FALSE;
         }
```

## CLI harness

```python
import csv, json, os, random, statistics, subprocess, tempfile
from pathlib import Path
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
def cmd(variant,p): return [f'./b-{variant}/tools/bin/configforge','codec','convert',str(p),'--as','json','--to','ini']
shapes=[('small-mixed',64,12,'mixed'),('small-many',4096,12,'mixed'),('boundary',4096,96,'mixed'),('late-trigger',4096,768,'late'),('long-plain',4096,768,'plain'),('long-mixed',4096,768,'mixed'),('long-quoted',4096,768,'quoted'),('malformed-value',64,40,'bad')]
cases={}
for seed in [129873,815029]:
 for tag,n,width,mode in shapes:
  r=random.Random(seed); vals={}
  for i in range(n):
   b=r.choices('abcdefghijklmopqrstuvwxyz',k=r.randrange(width//2,width+1))
   if mode=='quoted' or mode=='mixed' and i%2==0:b[r.randrange(len(b)//2+1)]=r.choice(' #;"\t')
   if mode=='late':b[-1]=';'
   if mode=='bad' and i==n-1:b[-1]='\n'
   vals[f'k{i:05d}']=''.join(b)
  path=Path(f'{tag}-{seed}.json');path.write_text(json.dumps(vals,ensure_ascii=True))
  old,new=[subprocess.run(cmd(v,path),capture_output=True) for v in ['control','candidate']]
  assert (old.returncode,old.stdout,old.stderr)==(new.returncode,new.stdout,new.stderr), (tag,old.stderr,new.stderr)
  assert old.returncode==0 and bool(b'left out' in old.stderr)==(mode=='bad'),(tag,old.stderr)
  cases[(seed,tag)]=path
print(len(cases),'exact CLI output/status/stderr cases',flush=True)
with open('gated-raw.csv','w') as f:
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

## Boundary test

```c
#include <stdio.h>
#include <string.h>
int old(const char *,size_t);
int new(const char *,size_t);
int main(void) {
    const size_t lens[]={0,1,2,62,63,64,65,66,126,127,128,129,130,255,256,257};
    char b[257];
    size_t a,n,i,j,count=0;
    for(a=0;a<sizeof lens/sizeof lens[0];++a) {
        n=lens[a];
        for(i=0;i<=n;++i) for(j=0;j<=n;++j) {
            memset(b,'x',n);
            if(i<n)b[i]=';';
            if(j<n)b[j]='\n';
            if(old(b,n)!=new(b,n))return 1;
            ++count;
        }
        if(n>1){memset(b,'x',n);b[0]=b[n-1]='\'';if(old(b,n)!=new(b,n))return 2;++count;}
    }
    printf("%zu boundary/trigger/LF checks exact\n",count);
    return 0;
}
```

## Raw measurements

```csv
seed,workload,rep,variant,cpu_ns,rss_kib
129873,boundary,6,candidate,3678000,27680
129873,boundary,6,control,3881000,27680
129873,boundary,6,aa,3919000,27680
815029,long-quoted,4,candidate,13875000,27680
815029,long-quoted,4,control,16325000,27680
815029,long-quoted,4,aa,16859000,27680
815029,long-quoted,5,candidate,13677000,27680
815029,long-quoted,5,control,15770000,27680
815029,long-quoted,5,aa,15628000,27680
815029,boundary,1,candidate,3722000,27680
815029,boundary,1,aa,3580000,27680
815029,boundary,1,control,3703000,27680
815029,long-mixed,1,control,15088000,27680
815029,long-mixed,1,aa,14784000,27680
815029,long-mixed,1,candidate,13817000,27680
815029,long-mixed,6,control,16229000,27680
815029,long-mixed,6,candidate,13659000,27680
815029,long-mixed,6,aa,14737000,27680
815029,small-many,4,control,2742000,27680
815029,small-many,4,aa,2736000,27680
815029,small-many,4,candidate,2712000,27680
815029,boundary,6,candidate,3676000,27680
815029,boundary,6,control,3601000,27680
815029,boundary,6,aa,3872000,27680
815029,late-trigger,0,aa,14627000,27680
815029,late-trigger,0,candidate,14159000,27680
815029,late-trigger,0,control,14075000,27680
815029,small-many,1,control,2689000,27680
815029,small-many,1,aa,2632000,27680
815029,small-many,1,candidate,2721000,27680
815029,small-many,5,candidate,2670000,27680
815029,small-many,5,aa,2624000,27680
815029,small-many,5,control,2704000,27680
129873,long-plain,6,candidate,14695000,27680
129873,long-plain,6,aa,14025000,27680
129873,long-plain,6,control,14305000,27680
815029,long-plain,8,control,14273000,27680
815029,long-plain,8,candidate,14197000,27680
815029,long-plain,8,aa,14110000,27680
815029,small-mixed,8,aa,1053000,27680
815029,small-mixed,8,candidate,1004000,27680
815029,small-mixed,8,control,1067000,27680
815029,small-many,3,candidate,2647000,27680
815029,small-many,3,control,2646000,27680
815029,small-many,3,aa,2677000,27680
129873,long-quoted,5,control,15970000,27680
129873,long-quoted,5,aa,15926000,27680
129873,long-quoted,5,candidate,13180000,27680
129873,long-quoted,3,aa,15711000,27680
129873,long-quoted,3,candidate,13173000,27680
129873,long-quoted,3,control,15689000,27680
129873,long-plain,1,candidate,14214000,27680
129873,long-plain,1,aa,14297000,27680
129873,long-plain,1,control,14267000,27680
815029,boundary,5,candidate,3667000,27680
815029,boundary,5,aa,3688000,27680
815029,boundary,5,control,3664000,27680
129873,long-quoted,1,control,17031000,27680
129873,long-quoted,1,candidate,13403000,27680
129873,long-quoted,1,aa,15481000,27680
815029,long-mixed,5,candidate,13704000,27680
815029,long-mixed,5,aa,14693000,27680
815029,long-mixed,5,control,14735000,27680
129873,late-trigger,3,aa,14396000,27680
129873,late-trigger,3,candidate,14282000,27680
129873,late-trigger,3,control,14136000,27680
129873,long-mixed,5,aa,15142000,27680
129873,long-mixed,5,candidate,13709000,27680
129873,long-mixed,5,control,15099000,27680
815029,long-quoted,6,control,16021000,27680
815029,long-quoted,6,candidate,13105000,27680
815029,long-quoted,6,aa,15605000,27680
815029,small-mixed,0,aa,1091000,27680
815029,small-mixed,0,control,973000,27680
815029,small-mixed,0,candidate,971000,27680
815029,late-trigger,5,aa,14387000,27680
815029,late-trigger,5,control,14252000,27680
815029,late-trigger,5,candidate,14210000,27680
129873,late-trigger,0,candidate,14189000,27680
129873,late-trigger,0,control,14033000,27680
129873,late-trigger,0,aa,14119000,27680
129873,long-quoted,2,aa,18016000,27680
129873,long-quoted,2,control,16569000,27680
129873,long-quoted,2,candidate,13354000,27680
129873,small-many,2,aa,2800000,27680
129873,small-many,2,control,2633000,27680
129873,small-many,2,candidate,2669000,27680
815029,long-plain,4,aa,14628000,27680
815029,long-plain,4,candidate,14128000,27680
815029,long-plain,4,control,14036000,27680
129873,late-trigger,1,candidate,33853000,27680
129873,late-trigger,1,aa,15072000,27680
129873,late-trigger,1,control,14277000,27680
129873,long-plain,3,aa,14217000,27680
129873,long-plain,3,candidate,14199000,27680
129873,long-plain,3,control,14158000,27680
815029,late-trigger,8,candidate,14362000,27680
815029,late-trigger,8,control,14125000,27680
815029,late-trigger,8,aa,14316000,27680
129873,boundary,7,candidate,3676000,27680
129873,boundary,7,aa,3598000,27680
129873,boundary,7,control,3572000,27680
129873,boundary,3,candidate,3578000,27680
129873,boundary,3,aa,3535000,27680
129873,boundary,3,control,3541000,27680
129873,late-trigger,4,aa,15053000,27680
129873,late-trigger,4,control,14302000,27680
129873,late-trigger,4,candidate,15033000,27680
129873,long-quoted,6,candidate,13518000,27680
129873,long-quoted,6,control,15908000,27680
129873,long-quoted,6,aa,15894000,27680
815029,boundary,4,aa,3685000,27680
815029,boundary,4,candidate,3620000,27680
815029,boundary,4,control,3596000,27680
815029,long-plain,1,aa,14587000,27680
815029,long-plain,1,candidate,14360000,27680
815029,long-plain,1,control,14092000,27680
129873,small-many,4,candidate,2749000,27680
129873,small-many,4,control,2651000,27680
129873,small-many,4,aa,2614000,27680
815029,long-plain,2,candidate,14561000,27680
815029,long-plain,2,aa,14236000,27680
815029,long-plain,2,control,14391000,27680
129873,long-quoted,4,candidate,13391000,27680
129873,long-quoted,4,aa,15639000,27680
129873,long-quoted,4,control,15772000,27680
129873,small-mixed,3,control,1068000,27680
129873,small-mixed,3,candidate,1006000,27680
129873,small-mixed,3,aa,1012000,27680
815029,long-plain,0,control,16745000,27680
815029,long-plain,0,candidate,14396000,27680
815029,long-plain,0,aa,14092000,27680
129873,boundary,4,candidate,3673000,27680
129873,boundary,4,control,3605000,27680
129873,boundary,4,aa,3632000,27680
129873,long-mixed,1,candidate,13949000,27680
129873,long-mixed,1,control,14923000,27680
129873,long-mixed,1,aa,14998000,27680
815029,small-mixed,1,candidate,1115000,27680
815029,small-mixed,1,aa,1004000,27680
815029,small-mixed,1,control,980000,27680
129873,long-quoted,7,candidate,13729000,27680
129873,long-quoted,7,aa,17005000,27680
129873,long-quoted,7,control,16560000,27680
129873,late-trigger,2,control,15554000,27680
129873,late-trigger,2,aa,15486000,27680
129873,late-trigger,2,candidate,14788000,27680
815029,long-mixed,8,control,15597000,27680
815029,long-mixed,8,candidate,13977000,27680
815029,long-mixed,8,aa,14900000,27680
129873,long-mixed,7,candidate,13748000,27680
129873,long-mixed,7,aa,15008000,27680
129873,long-mixed,7,control,14932000,27680
129873,long-plain,4,candidate,14153000,27680
129873,long-plain,4,control,14296000,27680
129873,long-plain,4,aa,14991000,27680
815029,small-mixed,6,control,1142000,27680
815029,small-mixed,6,candidate,1027000,27680
815029,small-mixed,6,aa,1016000,27680
129873,long-mixed,4,candidate,14119000,27680
129873,long-mixed,4,control,15378000,27680
129873,long-mixed,4,aa,15028000,27680
815029,late-trigger,3,candidate,14372000,27680
815029,late-trigger,3,aa,14220000,27680
815029,late-trigger,3,control,14309000,27680
129873,small-mixed,8,aa,1047000,27680
129873,small-mixed,8,candidate,1014000,27680
129873,small-mixed,8,control,1060000,27680
129873,boundary,1,candidate,3655000,27680
129873,boundary,1,control,3774000,27680
129873,boundary,1,aa,3615000,27680
129873,long-plain,0,candidate,14646000,27680
129873,long-plain,0,control,14194000,27680
129873,long-plain,0,aa,14244000,27680
815029,small-many,8,control,2781000,27680
815029,small-many,8,aa,2682000,27680
815029,small-many,8,candidate,2740000,27680
815029,small-many,2,control,2657000,27680
815029,small-many,2,aa,2662000,27680
815029,small-many,2,candidate,2710000,27680
129873,late-trigger,7,candidate,14727000,27680
129873,late-trigger,7,aa,14478000,27680
129873,late-trigger,7,control,14712000,27680
815029,small-many,7,candidate,2836000,27680
815029,small-many,7,control,2652000,27680
815029,small-many,7,aa,2683000,27680
129873,small-many,6,aa,2674000,27680
129873,small-many,6,control,2694000,27680
129873,small-many,6,candidate,2643000,27680
129873,long-plain,8,control,14958000,27680
129873,long-plain,8,aa,14072000,27680
129873,long-plain,8,candidate,14031000,27680
815029,small-mixed,5,control,1021000,27680
815029,small-mixed,5,candidate,1027000,27680
815029,small-mixed,5,aa,980000,27680
129873,long-mixed,8,candidate,14061000,27680
129873,long-mixed,8,control,15531000,27680
129873,long-mixed,8,aa,15085000,27680
815029,late-trigger,1,control,14358000,27680
815029,late-trigger,1,aa,14222000,27680
815029,late-trigger,1,candidate,14350000,27680
815029,long-plain,6,control,14280000,27680
815029,long-plain,6,candidate,14187000,27680
815029,long-plain,6,aa,14118000,27680
129873,boundary,0,control,3693000,27680
129873,boundary,0,candidate,3577000,27680
129873,boundary,0,aa,3610000,27680
129873,long-mixed,2,aa,15676000,27680
129873,long-mixed,2,candidate,13820000,27680
129873,long-mixed,2,control,15760000,27680
815029,late-trigger,2,aa,14638000,27680
815029,late-trigger,2,candidate,14796000,27680
815029,late-trigger,2,control,14429000,27680
815029,boundary,2,control,3712000,27680
815029,boundary,2,aa,3620000,27680
815029,boundary,2,candidate,3581000,27680
129873,long-plain,2,aa,14449000,27680
129873,long-plain,2,candidate,14371000,27680
129873,long-plain,2,control,13943000,27680
815029,late-trigger,6,control,14289000,27680
815029,late-trigger,6,aa,14192000,27680
815029,late-trigger,6,candidate,14173000,27680
815029,long-plain,3,control,14563000,27680
815029,long-plain,3,aa,14366000,27680
815029,long-plain,3,candidate,14144000,27680
129873,boundary,5,candidate,3693000,27680
129873,boundary,5,aa,3624000,27680
129873,boundary,5,control,3585000,27680
129873,small-many,7,control,2705000,27680
129873,small-many,7,candidate,2688000,27680
129873,small-many,7,aa,2661000,27680
815029,late-trigger,4,candidate,14862000,27680
815029,late-trigger,4,aa,14512000,27680
815029,late-trigger,4,control,14512000,27680
129873,long-plain,7,aa,14384000,27680
129873,long-plain,7,control,14195000,27680
129873,long-plain,7,candidate,14088000,27680
815029,long-mixed,0,aa,15060000,27680
815029,long-mixed,0,control,14857000,27680
815029,long-mixed,0,candidate,13635000,27680
129873,late-trigger,5,control,14348000,27680
129873,late-trigger,5,aa,14113000,27680
129873,late-trigger,5,candidate,14247000,27680
815029,small-mixed,7,candidate,1066000,27680
815029,small-mixed,7,aa,971000,27680
815029,small-mixed,7,control,967000,27680
815029,small-mixed,4,aa,970000,27680
815029,small-mixed,4,candidate,998000,27680
815029,small-mixed,4,control,951000,27680
129873,late-trigger,6,control,14268000,27680
129873,late-trigger,6,candidate,14008000,27680
129873,late-trigger,6,aa,14206000,27680
815029,long-mixed,2,candidate,13677000,27680
815029,long-mixed,2,aa,14777000,27680
815029,long-mixed,2,control,14804000,27680
129873,long-mixed,0,aa,15052000,27680
129873,long-mixed,0,control,14763000,27680
129873,long-mixed,0,candidate,13608000,27680
815029,boundary,7,control,3679000,27680
815029,boundary,7,aa,3580000,27680
815029,boundary,7,candidate,3698000,27680
815029,long-plain,5,candidate,14855000,27680
815029,long-plain,5,control,15146000,27680
815029,long-plain,5,aa,14453000,27680
815029,small-many,6,control,2739000,27680
815029,small-many,6,aa,2617000,27680
815029,small-many,6,candidate,2717000,27680
815029,long-quoted,1,aa,16352000,27680
815029,long-quoted,1,control,16673000,27680
815029,long-quoted,1,candidate,14153000,27680
815029,long-mixed,4,control,15196000,27680
815029,long-mixed,4,aa,15221000,27680
815029,long-mixed,4,candidate,13870000,27680
129873,long-quoted,0,control,15760000,27680
129873,long-quoted,0,candidate,13113000,27680
129873,long-quoted,0,aa,15774000,27680
129873,small-mixed,1,candidate,1053000,27680
129873,small-mixed,1,aa,990000,27680
129873,small-mixed,1,control,1025000,27680
815029,long-quoted,8,candidate,14255000,27680
815029,long-quoted,8,control,15940000,27680
815029,long-quoted,8,aa,15812000,27680
815029,long-quoted,0,candidate,13132000,27680
815029,long-quoted,0,control,15706000,27680
815029,long-quoted,0,aa,16078000,27680
815029,long-quoted,2,aa,16274000,27680
815029,long-quoted,2,candidate,13432000,27680
815029,long-quoted,2,control,15654000,27680
815029,small-mixed,2,control,1086000,27680
815029,small-mixed,2,candidate,1006000,27680
815029,small-mixed,2,aa,998000,27680
129873,small-many,3,aa,2749000,27680
129873,small-many,3,control,3544000,27680
129873,small-many,3,candidate,2718000,27680
815029,long-quoted,3,control,16959000,27680
815029,long-quoted,3,aa,16079000,27680
815029,long-quoted,3,candidate,13353000,27680
129873,late-trigger,8,control,14366000,27680
129873,late-trigger,8,candidate,14076000,27680
129873,late-trigger,8,aa,13981000,27680
129873,small-many,0,candidate,2802000,27680
129873,small-many,0,aa,2702000,27680
129873,small-many,0,control,2654000,27680
129873,small-mixed,2,control,1047000,27680
129873,small-mixed,2,candidate,1022000,27680
129873,small-mixed,2,aa,984000,27680
815029,long-quoted,7,aa,17666000,27680
815029,long-quoted,7,control,16081000,27680
815029,long-quoted,7,candidate,13143000,27680
815029,boundary,3,control,3724000,27680
815029,boundary,3,candidate,3641000,27680
815029,boundary,3,aa,3573000,27680
129873,small-many,8,control,2693000,27680
129873,small-many,8,candidate,2646000,27680
129873,small-many,8,aa,2661000,27680
815029,long-mixed,3,aa,16508000,27680
815029,long-mixed,3,candidate,14497000,27680
815029,long-mixed,3,control,15193000,27680
129873,boundary,8,aa,3772000,27680
129873,boundary,8,control,3578000,27680
129873,boundary,8,candidate,3593000,27680
815029,boundary,0,control,3870000,27680
815029,boundary,0,candidate,4201000,27680
815029,boundary,0,aa,3678000,27680
129873,small-mixed,5,control,1032000,27680
129873,small-mixed,5,candidate,983000,27680
129873,small-mixed,5,aa,1021000,27680
129873,small-mixed,7,aa,1235000,27680
129873,small-mixed,7,control,976000,27680
129873,small-mixed,7,candidate,1207000,27680
129873,small-mixed,0,control,980000,27680
129873,small-mixed,0,aa,967000,27680
129873,small-mixed,0,candidate,1239000,27680
815029,small-many,0,control,2982000,27680
815029,small-many,0,aa,2989000,27680
815029,small-many,0,candidate,2644000,27680
815029,boundary,8,candidate,3865000,27680
815029,boundary,8,aa,3685000,27680
815029,boundary,8,control,3787000,27680
815029,long-mixed,7,aa,16986000,27680
815029,long-mixed,7,control,15639000,27680
815029,long-mixed,7,candidate,13943000,27680
129873,long-mixed,6,aa,23011000,27680
129873,long-mixed,6,control,15688000,27680
129873,long-mixed,6,candidate,14592000,27680
129873,boundary,2,control,3994000,27680
129873,boundary,2,candidate,3769000,27680
129873,boundary,2,aa,3582000,27680
129873,small-many,5,aa,2689000,27680
129873,small-many,5,candidate,2851000,27680
129873,small-many,5,control,2911000,27680
815029,long-plain,7,control,14696000,27680
815029,long-plain,7,aa,14583000,27680
815029,long-plain,7,candidate,14171000,27680
129873,small-mixed,4,candidate,1061000,27680
129873,small-mixed,4,control,995000,27680
129873,small-mixed,4,aa,996000,27680
129873,small-many,1,control,2682000,27680
129873,small-many,1,candidate,2666000,27680
129873,small-many,1,aa,2637000,27680
129873,long-mixed,3,candidate,14442000,27680
129873,long-mixed,3,aa,16011000,27680
129873,long-mixed,3,control,16244000,27680
129873,small-mixed,6,aa,1100000,27680
129873,small-mixed,6,candidate,1082000,27680
129873,small-mixed,6,control,1026000,27680
129873,long-quoted,8,control,16492000,27680
129873,long-quoted,8,aa,17522000,27680
129873,long-quoted,8,candidate,13793000,27680
815029,late-trigger,7,aa,15034000,27680
815029,late-trigger,7,control,14509000,27680
815029,late-trigger,7,candidate,15181000,27680
815029,small-mixed,3,aa,1055000,27680
815029,small-mixed,3,control,1072000,27680
815029,small-mixed,3,candidate,1076000,27680
129873,long-plain,5,candidate,14482000,27680
129873,long-plain,5,control,14594000,27680
129873,long-plain,5,aa,15278000,27680
```
