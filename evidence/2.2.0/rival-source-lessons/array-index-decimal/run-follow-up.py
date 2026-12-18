import csv
import random
import statistics
import subprocess
import sys

rng = random.Random(427)
with open("raw-follow-up.csv", "w", newline="") as f:
    csvout = csv.writer(f)
    csvout.writerow(("round", "items", "trial", "variant", "cpu_seconds"))
    for phase in (1, 2):
        for n, reps in ((8, 24000), (10000, 64)):
            results = {"base": [], "aa": [], "pairs": [], "narrow": []}
            for trial in range(15):
                order = list(results)
                rng.shuffle(order)
                for v in order:
                    t = float(subprocess.check_output([f"./{v}", str(n), str(reps)]))
                    results[v].append(t)
                    csvout.writerow((phase,n,trial,v,t))
            b = results["base"]
            print(phase,n,*(f"{v}={statistics.median(xs)/reps*1e6:.3f}us,{statistics.median((y/x-1)*100 for x,y in zip(b,xs)):+.2f}%" for v,xs in results.items()),flush=True)
