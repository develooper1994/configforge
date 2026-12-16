"""Inspect actual native layout via compiler-emitted symbol sizes."""
import pathlib
import re
import shlex
import subprocess
import sys

root = pathlib.Path(sys.argv[1]).resolve()
evidence = pathlib.Path(__file__).resolve().parent
defs = {'toml': ('toml_open', 'toml_item', 'toml_node'),
        'yaml': ('yaml_ev',), 'cbor': ('cbor_head',), 'ini': ('ini_names',)}
print('variant\ttype\tbytes')
for variant in ('base', 'tagged', 'secondary'):
    build = root / 'base' / 'build'
    for name, types in defs.items():
        if variant == 'tagged' and name != 'toml':
            continue
        target = f'CMakeFiles/configforge_serialize.dir/lib/serialize/src/{name}.c.o'
        log = subprocess.check_output(['ninja', '-t', 'commands', target], cwd=build, text=True)
        cmd = shlex.split(log.splitlines()[-1])
        sample = root / (variant + '-' + name + '-sizeof.c')
        sample.write_text(pathlib.Path(cmd[-1]).read_text())
        if variant != 'base':
            patch = evidence / ('toml-item.patch' if variant == 'tagged' else
                                name + '-secondary.patch')
            subprocess.run(['patch', '-s', str(sample), str(patch)], check=True)
        with sample.open('a') as dest:
            dest.write('\n' + ''.join(f'char measured_{t}[sizeof({t})];\n' for t in types))
        obj = sample.with_suffix('.o')
        subprocess.run(cmd[:cmd.index('-MD')] + ['-o', str(obj), '-c', str(sample)],
                       cwd=build, check=True)
        for line in subprocess.check_output(['nm', '-S', obj], text=True).splitlines():
            m = re.search(r'^\S+ ([0-9a-f]+) B measured_(\w+)$', line)
            if m:
                print(variant, m[2], int(m[1], 16), sep='\t')
