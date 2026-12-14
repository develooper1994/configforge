import copy,json,sys
from pathlib import Path
from receipt import compare,validate

base=json.loads(Path(sys.argv[1]).read_text())
validate(base)
assert compare(base,base)=={'scalar_ms':0,'swar_ms':0}
for group,key,bad in [('proof','word_loop_hits',0),('proof','resolved','scalar'),
                      ('proof','scalar_only_request_rc',0),('samples','swar_ms',[1]*10),
                      ('samples','scalar_ms',[float('nan')]*11)]:
    x=copy.deepcopy(base);x[group][key]=bad
    try: validate(x)
    except ValueError: pass
    else: raise AssertionError((group,key))
x=copy.deepcopy(base);x['cohort']['cpu']='other CPU'
try: compare(base,x)
except ValueError: pass
else: raise AssertionError('accepted unlike cohorts')
print('receipt checks: 7/7')
