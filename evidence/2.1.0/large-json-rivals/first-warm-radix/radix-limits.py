import json,subprocess
from pathlib import Path
p=Path('limit.toml')
codec=Path('build/tools/bin/configforge-codec').resolve()
for n in (38,39,40,41,63):
    text='v=0b'+'1'*n+'\n'
    p.write_text(text)
    r=subprocess.run([codec,'check',p,'--as','toml'],capture_output=True,text=True)
    print(json.dumps(dict(binary_digits=n,value=2**n-1,returncode=r.returncode,
                          stdout=r.stdout.strip(),stderr=r.stderr.strip())))
