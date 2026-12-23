# INI/TOML shared writer follow-up

The measured candidate is #299 at
`9651efcfa4a13091e97bb3fb731ebaa331962e80`. Control `dev` was
`96f782f6e9fee712b94d9f2b87097752001f0cfa`. The move from the original
candidate base only altered claims, plans, and a keyspace test; those
files were copied into the candidate tree for this native build.
Both builds use GCC 14.2.0 Release on Linux on AMD EPYC 9V74. These
measurements are not Windows/ARM performance results.

1. [Full CLI retest](follow-up.log): 5,220 randomized A/A and A/B
   process observations, 1,170 exact result/error checks, and 8/8
   focused tests. The earlier concern for **large, normal INI** did
   not repeat (-0.36%, -1.08%, +3.12%). Tiny **compact INI** showed
   +6.63% to +7.26% CPU across three seeds, vs A/A +1.42% to +1.80%.
2. [Writer-only isolation](writer-metrics.log): 1,368 measurements
   with randomized order, 24 matching buffer lengths/digests. Tiny
   compact INI writer measured -1.51%, -2.30%, -4.17%, rather than
   slowing down; tiny normal INI was faster in this microbenchmark.
   This is not proof of an end-to-end speedup or of the cause of
   the first result.
3. [Fresh compact end-to-end isolation](ini-isolation.log):
   1,776 randomized observations across four arms (baseline twice,
   #299, and narrower path/header-only variant), 12 exact three-way
   output comparisons. With different seeded keys and values,
   tiny compact INI in #299 was +0.37% to +1.90%; the A/A spread
   was -6.46% to +4.76%. The earlier +7% signal did not reproduce.
   The narrower variant gave -1.26%, -0.92%, +4.84% for the same
   cases, without a clear end-to-end win.
   Raw paired measurements are in [ini-isolation.csv](ini-isolation.csv).

Deep shares do not get merged for a microbenchmark win alone.
Keep #299 in draft pending a tighter cross-over retest of the *same*
12-key compact inputs where the +7% appeared, and a current-base CI.
No reproducible advantage was established for the narrow variant.
The linked CLI .text sections were 181,014 B (baseline), 181,462 B
(#299), and 181,270 B (narrow); the baseline and #299 files were
both 279,984 B.

To reproduce, build control and #299 in `bbase` and `bslim`, run
[follow_up.py](follow_up.py) with `bslim`, and compile the same
[writer_probe.c](writer_probe.c) against each serialization archive
and its headers into `writer-base` and `writer-cand`. Run
[time_writer.py](time_writer.py) from their parent directory.
For [isolate_ini.py](isolate_ini.py), also build `bnarrow` from #299
with its shared dotted path and header code intact but its key/equals
write calls restored to their old implementations. Run measurements
separately so the variants do not interfere with each other.
