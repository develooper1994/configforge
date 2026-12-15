import json,os,random,statistics,subprocess,sys
from pathlib import Path
work=Path(sys.argv[1]); exe=Path(sys.argv[2]).resolve()
os.sched_setaffinity(0, {min(os.sched_getaffinity(0))})
for seed in (14015, 29215):
 rng=random.Random(seed);suffix=lambda: ''.join(rng.choice('abcdefgh0123456789') for _ in range(31))
 for case,n,rep,loops in [('tiny',24,1,400),('plain',3800,3,8),('entity',2500,3,8),('long',96,500,8)]:
  def value():
   if case=='entity': return ('w&amp;&lt;&#x20AC;'+suffix())*rep
   return ('w'+suffix())*rep
  raw=('<config>'+''.join(f'<k{i}> {value()} </k{i}>' for i in range(n))+'</config>').encode()
  file=work/(str(seed)+'-'+case+'.xml');file.write_bytes(raw)
  records=[]
  modes=[[0,1] for _ in range(9)]
  for order in modes:
   rng.shuffle(order);pair={}
   for mode in order:
    result=subprocess.check_output([exe,file,str(loops),str(mode)],text=True).split()
    pair[mode]=(float(result[0]),list(map(int,result[1:])))
   assert pair[0][1]==pair[1][1]
   records.append([pair[0][0],pair[1][0]])
  result={"seed":seed,"case":case,"bytes":len(raw),"loops":loops,
          "columns":["workspace_calls","sum_workspace_bytes","scalars","decoded_text_bytes","key_bytes","tables","arrays","ends","configforge_xml_realloc_calls","configforge_xml_sum_requested_bytes","witness"],
          "counts":pair[0][1],"cpu_ns_pairs":records,
          "median_count_ns":statistics.median(x[0] for x in records),
          "median_copy_ns":statistics.median(x[1] for x in records),
          "median_pair_extra_pct":statistics.median((b/a-1)*100 for a,b in records)}
  print(json.dumps(result),flush=True)
