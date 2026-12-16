# Grouping the codec's quoted output writes

Baseline 134e287ab7b6b86e9f064c1342ae8d0ecc681123. Linux x86-64,
AMD EPYC 9V74, GCC 14.2.0, Release, default options. Tests cover the
public `configforge-codec dump` and `textconv` commands, not parser-only
throughput. Output is redirected to /dev/null in timing runs, so this
compares process CPU cost, not disk or terminal throughput.

The old formatter passed each ordinary byte to stdio individually even
with stdio buffering. The revision emits each contiguous ordinary text
run and each complete escape in one write. The formatter still scans
the source and keeps no additional document buffer. UTF-8 bytes are
copied as bytes, and control/quote/backslash escaping is unchanged.
A separate block-only trial slowed escape-heavy textconv by 3.3–3.9%;
grouping complete escapes as well removed that tradeoff in these runs.

| Input | Dump CPU delta, two runs | Textconv CPU delta, two runs |
| --- | ---: | ---: |
| Long ordinary text | -68.5%, -70.1% | -57.6%, -56.8% |
| Mixed fields and escapes | -25.8%, -30.6% | -18.8%, -19.2% |
| Escape-heavy text | -9.3%, -8.4% | -2.9%, -3.9% |

Each comparison is a paired median; negative means less CPU. There are
14 A/B and 8 A/A pairs per cohort and seed, randomized by order. The
first escape-heavy textconv interval crosses zero, so no consistent
win is claimed there. The A/A controls include some noise. The linked
codec text section went from 240864 to 239504 bytes (-1360); data and BSS
did not change. Peak RSS, native ARM and terminal throughput not measured.

Each seed compares 328 full exit/stdout/stderr transcripts between
baseline and candidate. The CLI and Git integration checks passed 12/12
locally; an exact new regression case tests leading, adjacent and
trailing escapes, ordinary tails and empty strings.

Build both trees with CMake Release (target `configforge_codec`). Copy
the original binary as check-base and the revision as check-alt.
Copy run.py.txt to run.py and run with seeds 48067129 and 818800179.
The first two recorded series (33252347, 8989621) were the discarded
block-only design. Small text samples are reproduced by tiny.py.txt
with seeds 794485112 and 201110005.

The two 6000-tiny-field sequences (22 A/B and 11 A/A per mode/seed)
showed no resolved effect: dump medians -1.1% and -3.8%; textconv +0.4%
and +1.2%, all four intervals crossing zero. The CLI is not assumed to
speed up for every document shape.
