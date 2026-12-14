"""A scoped independent oracle: single flat YAML mappings of text to text."""
import hashlib,json,pathlib,subprocess,sys
suite=pathlib.Path(sys.argv[1]).resolve()
bins=pathlib.Path(sys.argv[2]).resolve()
variants=sys.argv[3:]
sha=lambda b:hashlib.sha256(b).hexdigest()
found=list(sorted(suite.glob('*/in.json')))
matches=[]
for f in found:
    raw=f.with_name('in.yaml')
    if not raw.is_file() or f.with_name('error').exists():continue
    try: expected=json.loads(f.read_text())
    except (ValueError,UnicodeError):continue
    if not isinstance(expected,dict) or not all(isinstance(v,str) for v in expected.values()):continue
    canonical=b''.join(f'{len(k.encode())}:{k}{len(v.encode())}:{v}\n'.encode()
                      for k,v in sorted(expected.items()))
    checks={}
    for v in variants:
        result=subprocess.run([bins/v,raw,'exact'],capture_output=True,timeout=8)
        checks[v]=dict(status=result.returncode,exact=(result.returncode==0 and result.stdout==canonical),
                       output_sha256=sha(result.stdout),diagnostic=result.stderr.decode(errors='replace').replace(str(bins.parent)+'/','')[:240])
    matches.append(dict(case=f.parent.name,source_sha256=sha(raw.read_bytes()),expected_sha256=sha(canonical),checks=checks))
assert found and matches
print(json.dumps(dict(corpus_commit='6ad3d2c62885d82fc349026c136ef560838fdf3d',
                      fixture_json_count=len(found),flat_text_count=len(matches),
                      identical_to_oracle={v:sum(x['checks'][v]['exact'] for x in matches) for v in variants},
                      cases=matches)))
