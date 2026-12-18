# Decimal array index: two-digit pilot

Base: ConfigForge dev `08161c4b498bbd582dffb66a5bfc131476d82dfb`.
The current shared flattener already calls `cf_u64_to_text` directly for
ordinary array indices; the historical `cf_vformat` profile is not the
current ordinary array path. A separate declared-list path (`fl_split`)
still calls `cf_fmt` twice per element; not modified here.

The isolated candidate renders each 32-bit index backwards into ten
bytes of scratch in two-digit groups, with a one-digit tail. The byte
slice is appended only after the original capacity check. No public
interface, index overflow limit, or key-space behavior is changed.

GCC 14.2 Release, C89 production build, native x86-64 AMD EPYC 9V74,
one CPU affinity. Elapsed CPU covers decoding a resident CBOR array and
building flat keys, not generating the fixture, resolving the keyspace,
or file I/O. The first decode per process verifies every numeric key,
typed value, and count against independent expected values. Two rounds
of 15 interleaved triples per size; A/A uses a byte-identical baseline.
Deltas are medians of the paired changes, not ratios of medians.

| Array | Pairs round 1 | Pairs round 2 | A/A round 1 | A/A round 2 |
|---|---:|---:|---:|---:|
| 8 items | -0.33% | +1.41% | +1.46% | +0.12% |
| 10,000 items | -5.60% | -6.14% | -1.90% | -1.52% |

Three focused CTests passed (port, serialize, layering); all 180 timed
process runs verified their warm-up keys and values. The linked benchmark
`size` text column grew from 268382 to 268990 bytes (+608 B, including
read-only data). There is no clear result for short arrays. No 32-bit,
big-endian, native Windows/macOS or hosted CI claim; do not merge from
this pilot alone.

Reproduce in a clean checkout of the base. Configure with
`cmake -S . -B BUILD -G Ninja -DCMAKE_BUILD_TYPE=Release -DCF_C89_ONLY=ON`.
Build `test_serialize test_port` and run the two units plus
`gate.layering`. Call `bash EVIDENCE/build-bench.sh BUILD EVIDENCE/base`,
copy base to `EVIDENCE/aa`, apply `EVIDENCE/pairs.patch` and rebuild
the same targets. Use the build script again for `EVIDENCE/pairs`. In
the evidence directory run `python3 run.py`, pinned to one available CPU.

Retain for later: compare a table-free 32-bit helper to isolate arithmetic
width from the digit table; measure the declared-list path independently;
try [Ryū](https://github.com/ulfjack/ryu) or
[Dragonbox](https://github.com/jk-jeon/dragonbox) only as separate
floating-point candidates, with byte, signed-zero, subnormal and
round-trip checks. Keep formatted error/diagnostic paths unchanged.
