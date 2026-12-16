# Pack immutable keyspace byte strings in a fixed arena

Baseline `e554a6ef9bc19d32c631a40ffc0e44f85e09b4c1`. The resolver stores
separate, independently aligned allocations for the copy of the key, the
text value (if present), and the location (if present). They all belong to
the same candidate; within one allocation their byte-only slices do not
need independent alignment. No public structs or byte formats changed.

## Start broad, reject a concrete regression

The [unconditional prototype](arena-strings.patch) co-allocates the copies.
A bounded custom allocator that will grant up to 8,200 bytes per request
accepts the original separate key, 8,100-byte text and 299-byte location.
It refuses the larger single request in the unconditional prototype.
The old probe completes; the unconditional one returns 14 (candidate not
allocated). This is a real compatibility regression, not timing noise;
**do not merge this prototype**. Both still passed the existing focused tests,
so the explicit allocation-cap case matters.

The [narrow prototype](arena-strings-fixed-only.patch) only packs in
caller-owned fixed arenas; all heap/custom allocation requests retain the
existing algorithm. It accepts the capped probe with the same 10,256 arena
bytes and 12,128 allocator peak bytes as baseline. This is an experimental
specialization by allocation contract, not by file format or benchmark input.

## Native proof and limits

GCC 14.2 x86-64 Linux, AMD EPYC 9V74, CMake Release. [Raw table](alloc-result.tsv):
128 fixture cohorts, three builds; identical candidate transcripts for
successful repeated loads, including values/types, full candidate chains,
selection, flags, source rank and location. Fixtures cover dynamic and fixed
INI/JSON/TOML and a no-decoder memory/source or direct keyspace control.
`unit.test_alloc`, `unit.test_keyspace`, `unit.test_file` and
`unit.test_diff` passed on all three builds.

| Fixed path, 2,048 keys | Baseline arena bytes | Fixed-only arena bytes | Difference |
| --- | ---: | ---: | ---: |
| INI, full file build median | 686,720 | 668,440 | −18,280 |
| JSON, full file build median | 690,584 | 677,272 | −13,312 |
| TOML, full file build median | 994,896 | 977,376 | −17,520 |
| Direct short keyspace | 393,216 | 376,832 | −16,384 |

In the direct short case binary search verified the smallest *supplied*
buffer changed from 393,304 to 376,920 bytes, including arena/header bytes.
Each build refused one byte below its own boundary. All three successful
direct boundary transcripts had SHA-256
`16a9792af67672471623f3ba6cbccb249d2fb37ec8d98b19d9b939f7ee250847`.
Dynamic heap observations (total alloc count, peak, and retained allocator
requests, not OS RSS) in the narrow prototype match the original allocation
path. See raw output; CPU totals were not evaluated with an A/A control and
are **not** release performance evidence. Object size is compiler-specific;
no final binary-size claim. No cross-target run yet for this candidate.
The narrower path is evidence only; clean up common record initialization,
review invalid value ownership and exact error propagation, and run
32-bit/big-endian fixed-profile and normal CI before considering promotion.

## Reproduce

Build exact baseline and the two independent patches in separate Release
builds as `ROOT/{base,new,fixed-only}`. Compile [probe-full.c](probe-full.c)
for each with GCC `-O2 -std=c89 -pedantic-errors -Wall -Wextra -Werror
-DCF_INTERNAL_API=1`, its `staged/include`, its `libconfigforge.a`, and
`-lm` as `ROOT/{base,new,fixed-only}/probe`. Run
`python3 alloc-runner.py "$ROOT"`. No special fixture treatment is in either
prototype; the capped allocator counts requested bytes, not libc overhead.
