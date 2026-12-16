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
