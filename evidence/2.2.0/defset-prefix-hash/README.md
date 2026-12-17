# Definition key prefix hashing experiment

Baseline: dev 134e287ab7b6b86e9f064c1342ae8d0ecc681123.
AMD EPYC 9V74, Linux x86-64, GCC 14.2.0, Release, default options, not
PGO. One logical CPU. This times builder definition registration and
builder teardown, not parsing, seal or lookup. Untimed verification
builds the full result and checks every registered value in each process.

The index still compares exact key bytes and probes the full key for a
duplicate first. It now reuses the raw FNV state for successive prefixes,
including intervening separators. The hash fold, lookups, fallback,
error order, defaults, allocation and public layout are unchanged.
The new definition test includes a deep list parent, duplicate, similar
non-descendant, and list insertion over an existing descendant.

| Dotted key pieces / definitions | Trial 1 | Trial 2 |
| --- | ---: | ---: |
| 1 / 512 | +0.33% | -0.35% |
| 2 / 512 | -0.23% | +1.41% |
| 4 / 512 | -3.51% | -3.96% |
| 5 / 32, longer segments | -12.70% | -11.86% |
| 8 / 512 | -15.88% | -14.64% |
| 16 / 512 | -39.24% | -34.48% |

Numbers are paired medians of process CPU time; negative is less CPU.
Each series uses a different seed, shuffled cohorts and direction, with
14 A/B and 7 A/A per cohort. First/second 95% bootstrap intervals:
8 pieces [-20.96,-13.32]/[-17.24,-9.29], 16 pieces
[-41.75,-37.28]/[-39.33,-32.00]. Shallow intervals cross zero in both
series. Linked probe text +416 bytes (485138 to 485554), data and BSS
unchanged. No native ARM, 32-bit or cache-counter claims. This is a
draft experiment, not a general ConfigForge speed claim.

Build baseline and candidate separately using `cmake -S SOURCE -B BUILD
-G Ninja -DCMAKE_BUILD_TYPE=Release` and targets `configforge
configforge_serialize`. Copy probe.c.txt to probe.c, then for each build:

```sh
gcc -Wall -Wextra -Werror -O3 -I"$build/generated" \
  $(find "$source/lib" -type d -name include -printf ' -I%p') \
  probe.c "$build/libconfigforge.a" "$build/libconfigforge_serialize.a" -lm -o check-base
```

Use check-try for the candidate. Copy run.py.txt to run.py and run in
the directory containing both executables. For confirm.csv use seed
66192945 instead of 981126, and first/second cohort repetitions
520/400 instead of 300/300. See raw timing.csv and confirm.csv.

## Follow-up: avoid byte-at-a-time separator search

The earlier table describes the original PR algorithm, not the bounded
separator-search revision. On the formatted original draft (3f3f4e4),
a held-out run added wider two-part keys. Its shallow confirmation
(seed 610931117, 30 A/B and 16 A/A per cohort) showed +1.63%
[+0.54,+2.05] with 32 keys and +3.61% [+1.96,+6.52] with 512 keys.
Those results are why the original draft was not merged.

The revised loop uses a bounded `memchr` between separators while
retaining incremental FNV and exact index probes. Key validation has
already rejected leading, trailing and doubled dots. Search starts
after the delimiter on subsequent iterations; hashing still starts at
that delimiter, so each byte contributes exactly once to the prefix.

Same host/compiler and dev baseline, wider held-out keys, two fresh seeds:

| Parts / definitions | Bounded search I | Bounded search II |
| --- | ---: | ---: |
| 1 / 32 | +0.25% | +0.18% |
| 1 / 512 | -0.52% | -1.51% |
| 2 / 32 | -6.65% | -6.03% |
| 2 / 512 | -0.73% | -2.40% |
| 8 / 512 | -22.54% | -23.09% |
| 16 / 512 | -45.74% | -48.01% |

Positive is slower. The 1-part and 2-part/512 confidence intervals cross
zero in both series. The 2-part/32 and deep improvements repeat. Probe
text: baseline 485138 B, original 485554 B, revised 485426 B (+288 B vs
dev); data/BSS unchanged. No general parsing speed or native embedded
performance claim. Raw files: holdout.csv, shallow-confirm.csv, memchr.csv
and memchr-confirm.csv. The holdout script expects check-base and check-try.
For bounded search, use the revised executable as check-try and seeds
629178367 and 29284533 (26 and 31 pairs per cohort). For the original
shallow confirmation, use seed 610931117, 46 pairs, and cohorts
(2,32,5200,28) and (2,512,900,24) in the script's tuple order.

Focused definition/list tests passed, and the C parity probe matched all
7,330 transcript lines (results, error codes/messages, index capacity,
definition count and arena use) across normal and fixed arenas, including
11 successful no-index fallback operations. Transcript SHA-256:
e2a342feb62516c11717d0043cb1273db94768b68cc83cc60a3d3106a7c8b46f.
Build parity.c.txt the same way as the timing probe with -DCF_INTERNAL_API=1.
