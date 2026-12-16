# Diff source names: one lookup does not mean a faster report

Baseline `e554a6ef9bc19d32c631a40ffc0e44f85e09b4c1`; candidate is only
[reuse-diff-source-name.patch](../reuse-diff-source-name.patch). Cache the
read-only source name locally in `diff_json_origin`; no change to sensitivity
selection, provenance, builder, output encoding, or location handling.

AMD EPYC 9V74 x86-64, Debian GCC 14.2, CMake Release, benchmark pinned to guest
CPU 0. Full and short-buffer rendering and sizing were checked by the probe.
Each workload used 12 fresh seeds and alternating paired A/B and identical
binary A/A blocks. Each seed's eight processes rendered exactly the same
bytes. The uninstrumented timing is CPU time for repeated complete JSON-lines
renders of already built snapshots; no file I/O or source loading is timed.
`unit.test_diff` passed on both builds, including redaction and origin tests.

| Sources | Changed keys | A/B median CPU | A/A median absolute variation | A/B wins |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 32 | +1.93% | 5.29% | 6/12 |
| 1 | 1,024 | +1.03% | 5.38% | 4/12 |
| 8 | 1,024 | +0.59% | 5.30% | 6/12 |
| 16 | 1,024 | −3.13% | 5.86% | 8/12 |
| 16 | 2,048 | +0.73% | 5.85% | 5/12 |

GCC assembly of the actual origin helper has two rank-walk loop bodies before
and one after. This checks that the removal survives compilation; it is not
a wall-time result. A linker wrapper cannot count these calls as the compiler
inlines the lookup inside the same translation unit. The apparent best case
did not repeat for the larger 16-source report, and all medians were smaller
than the respective A/A variation. Keep as **evidence only**, no speed claim
or specialized path. Preserve the public builder's 16-source bound; an
initial attempt with 32 producers was rejected, not benchmarked.

Reproduce: build two CMake Release trees, `ROOT/{base,new}`, with baseline
and candidate. Compile the same [probe.c](probe.c) for each with GCC
`-O2 -std=c89 -pedantic-errors -Wall -Wextra -Werror`, its
`staged/include`, its `libconfigforge.a`, and `-lm`; place it as
`ROOT/{base,new}/probe`. Run
`python3 pair.py "$ROOT" pairs.tsv`. The [raw run](pairs.tsv) has
480 per-process rows with output SHA-256/sizes; the runner independently
checks byte-for-byte equality and validates JSON, source identity and row
count before comparing timings.
