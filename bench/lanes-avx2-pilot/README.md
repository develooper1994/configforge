# Shared lanes AVX2 pilot

Opt-in 2.4.0 development evidence. The existing `lanes_ops` table is the
common interface; there is no JSON-specific path, no mutable global
backend choice, and no change in default built backends. Build the
standalone library with GCC or Clang on x86-64:

```sh
cmake -S lib/lanes -B build-lanes-avx -DCMAKE_BUILD_TYPE=Release -DLANES_ENABLE_AVX2=ON
cmake --build build-lanes-avx --target lanes test_lanes test_lanes_prefix test_lanes_swar32 test_lanes_swar_all
ctest --test-dir build-lanes-avx -R '^unit\.test_lanes($|_)' --output-on-failure
cc -O2 -Ilib/lanes/include bench/lanes-avx2-pilot/matrix.c build-lanes-avx/liblanes.a -o /tmp/lanes-matrix
/tmp/lanes-matrix > /tmp/lanes-matrix.csv
```

AVX2 is selected only through the generic CPU/OS capability check.
ISA instructions live in targeted functions; short calls remain in
generic wrappers before entering a vector function. `LANES_CPU_PROBE=OFF`
omits probes and permits scalar or SWAR only in this pilot; that setting
with AVX2 is a configure error. Fixed-target SIMD without dispatch, full
product runtime controls, and ARM64 NEON are not implemented by this
change. Resolve and retain a table per input context; do not probe CPU
capabilities inside the parser loop. Small inputs can choose the
portable table directly. `digits8` calls the scalar operation; UTF-8
uses a vector ASCII prefix and scalar validation for the non-ASCII
suffix. No API/ABI additions and no release-gate changes.

## What ran

EPYC 9V74 x86-64, GCC 14.2.0, generic Release, no global AVX2 compiler
flag. Standalone opt-in tests 4/4: the three exhaustive backend test
variants each made 5,794,373 checks with no failure; prefix isolation
made 22 checks. CPU-probe-OFF separately passed 2/2 and the library
disassembly had neither CPUID nor XGETBV. The incompatible option pair
was rejected at configure time. Separate GCC coverage verified visits
to all six wide functions. Disassembly of the selector object showed
no YMM/ZMM block instructions; the backend object showed YMM and no
ZMM/opmask instructions. These are local artifact checks, not proof for
all compilers, LTO modes or target platforms. Local ASan+UBSan passed
2/2 with leak checking unavailable in the sandbox; leak coverage and
native ARM64 still need separate runs.

The matrix forces three backend identities once and holds inputs
identical. 21 CPU samples per case with rotating order, 16/64/4096-byte
spans and an exact 8-byte digits case; no CLI, I/O or parser throughput
claim. `matrix-before-policy.csv` is the earlier vector-entry design,
`matrix.csv` is the byte-length-gated version. Representative median
times per call:

| Workload | SWAR64 | Gated AVX2 |
| --- | ---: | ---: |
| find_byte, 4096-byte miss | 337 ns | 81 ns |
| find_any, 4096-byte miss, JSON-like set | 2445 ns | 111 ns |
| ASCII UTF-8, 4096 bytes | 1785 ns | 76 ns |
| ASCII prefix, 16 bytes | 4.83 ns | 6.26 ns |
| find_byte, 16 bytes | 5.04 ns | 6.39 ns |
| Dense UTF-8, 4096 bytes | 3662 ns | 3833 ns |

The long scans benefited, but short calls still pay some routing cost
and dense UTF-8 is not an acceleration claim. Early match numbers
should be compared as per-call latency, not as full-span throughput.
The backend object contributes 2437 bytes of text on this build; that
is not a linked product size or stack/RSS report.

## Pipeline boundary

Keep one immutable backend selection per parse context and pass spans
or small masks to the grammar and directly to the requested consumer.
Do not serialize and parse an intermediate document between phases,
or assume a whole-document token tape is necessary. Keep ownership,
error precedence and scratch limits explicit. This change builds the
shared primitive layer only; existing format readers and their output
behavior are not changed. The next acceptance steps are native NEON,
portable/fixed configurations and a bounded reader integration with
matched correctness and end-to-end workload measurements.
