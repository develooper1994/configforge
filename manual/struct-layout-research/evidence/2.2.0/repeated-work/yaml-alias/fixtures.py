"""Shared deterministic YAML fixtures for native and simulated runs."""
import random
from pathlib import Path
import sys

def documents(seed):
    r = random.Random(seed)
    def seq(n):
        return ''.join(f'  - "text_{r.randrange(1 << 32)}"\n' for _ in range(n))
    return {
        'large_replayed': ('orig: &sample\n'+seq(4200)+
                          'copies:\n' + '  - *sample\n'*18, 12),
        'small_replayed': ('orig: &sample\n'+seq(6)+
                          'copies:\n' + '  - *sample\n'*192, 600),
        'single': ('orig: &sample\n'+seq(4200)+'copy: *sample\n', 60),
        'no_alias': ('orig:\n'+seq(4200), 80),
    }

if __name__ == '__main__':
    folder = Path(sys.argv[1])
    folder.mkdir(parents=True, exist_ok=True)
    for name, (payload, _) in documents(int(sys.argv[2])).items():
        (folder / (name + '.yaml')).write_text(payload, encoding='ascii')
