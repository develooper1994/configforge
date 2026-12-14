import shlex,subprocess
from pathlib import Path
d=Path.cwd()
for build,name in [('build0','baseline'),('build1','candidate')]:
    wd=d/build/'tools'/'codec'
    args=shlex.split((wd/'CMakeFiles/configforge_codec.dir/link.txt').read_text())
    args[args.index('-o')+1]=str(d/(name+'.alloc'))
    args += ['-Wl,--wrap=malloc','-Wl,--wrap=free',str(d/'allocations.o')]
    subprocess.run(args,cwd=wd,check=True)
