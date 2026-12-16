import json, random, statistics, subprocess, sys
from pathlib import Path
root=Path(__file__).resolve().parent
exe=sys.executable
modes=['dom','sax','selective','indexed']
with (root/'trials.jsonl').open('w') as out:
    for rows in (120, 30000):
        for seed in (2371,6217):
            file=root/'bench-input.json'
            subprocess.run([exe,'probe.py','fixture',str(file),str(seed),str(rows)],check=True)
            rng=random.Random(seed+rows)
            for rep in range(6):
                order=modes[:]
                rng.shuffle(order)
                for mode in order:
                    result=json.loads(subprocess.check_output([exe,'probe.py',mode,str(file)]))
                    assert result['value']==7103 and not result['missing']
                    if rep:
                        out.write(json.dumps(dict(result,rows=rows,seed=seed,rep=rep,mode=mode))+'\n')
trials=[json.loads(line) for line in (root/'trials.jsonl').read_text().splitlines()]
for rows in (120,30000):
    for mode in modes:
        cases=[x for x in trials if x['mode']==mode and x['rows']==rows]
        def med(k):return statistics.median(r[k] for r in cases)
        print(rows,mode,*[med(k) for k in ('first_cpu_ns','query_cpu_ns','peak_rss_kib','read_bytes','setup_bytes')])
