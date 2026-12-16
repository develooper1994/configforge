# Native C pilot: select an integer without materializing ignored JSON text

Benchmark-only extension of ConfigForge dev 225ba1720370e3afa277bb785e75938ae7d2c62e. The
existing reader, UTF-8 precheck, key handling, numeric conversion and error paths
are shared. No public header, CLI option, CMake default, or release changed.
Without the private build macro the probe hook does not compile.

- DOM: sample sink builds a tree and copies every scalar text payload; it is a
  comparison baseline, not the proposed cf_dom API.
- SAX: same codec, event sink with reusable scratch; constructs no tree.
- Select: only produces the selected integer (or missing/wrong-type result).
  All grammar, including ignored escapes, is still validated. Only ignored string
  values skip the copying/replay step; numbers and keys are still decoded.
- Index: validates the same document first and captures the selected numeric span.
  One-time snapshot writes all bytes to a private temporary file; then a tight
  loop seeks and reads just the span and converts it to a long on this LP64 host.
  This measures byte-range access in a warm process, not filesystem device I/O,
  index persistence, cold-start latency or arbitrary untrusted sidecars.
  The original corpus is owned by this harness with no concurrent writer.

## Reproduction

From the repository root on Linux (C89 probe, GCC 14.2, static Release):

```sh
cmake -S . -B build-projection -DBUILD_SHARED_LIBS=OFF \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-DCF_PROJECTION_PILOT
cmake --build build-projection --target configforge_serialize
src="$PWD"
cd evidence/2.2.0/json-reading-modes-native
cc -std=c89 -pedantic -Wall -Wextra -Werror -O3 \
  -I"$src/build-projection/staged/include" -I"$src" probe.c \
  "$src/build-projection/libconfigforge_serialize.a" -lm -o probe
cc -Wall -Wextra -Werror -O2 rss.c -o rss
python3 run.py
```

848 native Release mode runs and the same 848 ASan/UBSan runs agreed, including
ignored-branch malformed UTF-8/escapes, trailing junk, duplicate keys, BOM/CRLF,
signed integer extremes, missing, wrong type and parent replacement. Failing
cases compared status, code, reason, offset, line, column and message.
The Debug sanitizer harness needed a 32768 B build stack ceiling locally
(the instrumented serialization library had a 2272 B maximum); the Release
budget/defaults were unchanged. LeakSanitizer disabled in the sandbox.
The feature-off Release build and normal CLI check worked; symbol absent
from its static library. No other platform or full-suite claim.

## Scope and results

AMD EPYC 9V74, Linux x86-64, GCC 14.2. Two seeds per workload, 11 measured
rounds per seed after one omitted warm-up, randomized order; two SAX runs
per round for A/A. C clock() decode CPU excludes the initial file read;
whole-process RSS measured by a small C wait4 launcher. Raw trials are
in trials.csv; indexed snapshot cost is reported separately.

| Workload | DOM ms / MiB | SAX ms / MiB | Select ms / MiB | Index validation ms / extra snapshot ms |
| --- | ---: | ---: | ---: | ---: |
| Small (~35 KiB) | 0.098 / 0.93 | 0.077 / 0.93 | 0.073 / 0.90 | 0.073 / 0.019 |
| Plain (~8.6 MiB) | 24.571 / 26.43 | 16.487 / 9.42 | 16.486 / 9.43 | 16.101 / 2.114 |
| Escape-heavy (~6.8 MiB) | 107.967 / 17.92 | 101.476 / 7.68 | 49.925 / 7.67 | 49.602 / 2.178 |

On escape-heavy text, projection used 50.8% less decode CPU versus SAX.
The plain and small comparisons provide no broad speed result. RSS was
roughly unchanged relative to SAX; the large savings were from not building
the tree. Warm index lookup requested four bytes per call; it did not avoid
the first full validation or snapshot. All benchmark claims are workload-specific.
