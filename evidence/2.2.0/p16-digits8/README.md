# P-16: SWAR eight-digit primitive

This is an isolated primitive measurement; no parser is routed to it. Adapted
from #239 against `a0fb4d2`. The scalar path stays available, including for
forced SWAR32, 32-bit unsigned long and big-endian targets.

Linux x86-64, AMD EPYC 9V74, GCC 14.2.0, `-O3`, process CPU clock;
not pinned. Five seeds and alternating paired order, nine measured pairs
per seed and cell after a single warm-up pair; input generation untimed.
The mixed inputs have an expected 1-in-8 invalid blocks. The always-invalid
scenario varies the failing character and its byte position. The one-million
differential checks run before timing, comparing results and output values
with scalar. The seeded standalone pilot and raw samples are beside this file.
CSV columns are seed index, mode (0 valid, 1 mixed, 2 invalid), eight-byte blocks
per span, repetition index, scalar ns/block, SWAR ns/block.

Median scalar/SWAR CPU time ratio (larger is faster):

| Input | 8 bytes | 16 bytes | 64 bytes | 4096 bytes |
| --- | ---: | ---: | ---: | ---: |
| Valid | 1.29 | 1.47 | 1.46 | 1.45 |
| Mixed | 1.30 | 1.45 | 1.37 | 1.40 |
| Invalid | 1.00 | 1.19 | 1.06 | 1.41 |

Some individual runs regressed, especially short invalid spans. These are
warm microbenchmarks, not full-parser, memory, or cross-platform results.
Disassembly showed one 8-byte load and no endian test on this target. Native
unit tests include forced SWAR32; this is not native 32-bit speed evidence.

From the repository root:

```sh
gcc -O3 -Ilib/lanes/include evidence/2.2.0/p16-digits8/pilot.c \
  lib/lanes/src/scalar.c lib/lanes/src/swar.c -o /tmp/p16-pilot
/tmp/p16-pilot > /tmp/p16-samples.csv
```
