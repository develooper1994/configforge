# Shared INI/TOML writer operations

The candidate shares three private operations: append an already formatted
section-name component, write a single-bracket header, and write a name with
its equals separator. Each writer still decides when to write those pieces.
TOML's keys, inline containers, array separators, table rules, and value
grammar stay separate from INI's. No reader logic or public API changes.

## Comparison

Baseline: `fd655b968fded2e042e0ab26562149106e0ba09f`. Native AMD EPYC 9V74,
Linux x86-64, GCC 14.2.0, CMake 4.5.1, Ninja, Release. The harness pins itself
and its children to one available CPU. Each format has tiny (12 writes),
key/section/text-heavy (4,000), and large (15,000) fixtures in compact and
normal mode. Each of three seeded fixture sets ran a shuffled two-baseline
(A/A) and candidate (A/B) triplet, 15 times per workload after untimed
warmup. Measurements are process CPU time with output discarded; output,
exit status, and error text are checked separately. See [all paired
medians](medians.txt) and [raw timings for this candidate](timings.csv).

| Variant | Linked codec .text vs baseline | Disposition |
|---|---:|---|
| Shared code, fused key write inlined for both formats | +2,176 B | Not selected: larger for a small TOML effect |
| Shared code, fused TOML key write kept out of line | +768 B | Not selected: mixed sample-level effects |
| Shared code, fused key write kept only for INI | +448 B | Selected for review; no speed claim |

The selected CLI executable kept the same total file size (279,984 B), with
identical data and BSS sizes. Several workload medians moved in both
directions, including INI large/normal (+0.25%, +1.56%, +1.72%). This is a
maintainability change, not a speed result; confirm when collecting more
benchmarks before adopting it. Maximum difference in exit status, output
bytes, diagnostic text and diagnostic locations: zero over 1,170 paired CLI
commands for each of the three variants. The retained writer keeps the
original INI fast path and TOML clipping/counting behavior; a direct encoder
test compares overlapping inputs, both formatting styles and tight buffers
against the forward-writing reference.

Release checks: 21 targeted codec, TOML, serialization and metadata gates,
including strict C90 amalgamation. Standalone SDK: 4/4 with ASan/UBSan
(LeakSanitizer disabled in the sandbox because its tracer check is blocked).
The compile-only minimal `CF_PLATFORM=none`, file/emit-off SDK passed.
The native static SDK's defined global symbol list is unchanged.
No Windows, ARM, big-endian, or Cortex-M runtime speed is inferred.

## Reproduce

Build the baseline and this branch side by side with a Release CMake/Ninja
configuration into `bbase` and `bslim`, respectively. With Python 3 on
Linux, run the following from their parent build directory (substitute the
actual path to this evidence directory in the source tree):

```sh
python3 path/to/evidence/2.2.0/ini-toml-shared-writer/measure.py bslim
```

This writes fixtures under `fixtures-bslim/` and `timings-bslim.csv`.
The comparison uses ConfigForge before and after, not a different codec
or a different validation mode. A separate TOML optimization should
start from an identified writer bottleneck, not reintroduce broad fusion
solely to share more machine code.
