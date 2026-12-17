# Fixed-arena candidate strings

Baseline: `9e199267df0965ba4f404dbcdf1fcffcc6bd8587`. The
fixed-arena lane reserves a candidate's copied key, text and location
together. These are all bytes and have the same lifetime. It keeps the
existing candidate initialization, text lengths, terminators, provenance
and publication order. Normal and custom allocator requests still use the
same allocation order and sizes. No public layouts or binary formats change.

The [earlier unconditional prototype](https://github.com/develooper1994/configforge/blob/05eeb277085e3bc129e1cae88cfafe74bfe92a68/evidence/2.2.0/project-wide-pass/arena-strings/README.md)
was rejected because it changed the success boundary of a capped custom
allocator. The first fixed-only refresh also showed possible host-time
regressions. This candidate keeps the packing helper out of line where
the compiler supports that attribute, so the common path does not carry
the helper's body.

## Correctness and arena use

[128 paired fixture cohorts](alloc-result.tsv) matched complete key,
type, value, source, flags, outcome and location transcripts byte for
byte. The capped custom allocator (8,200 bytes per request) passed with
the same 10,256 arena bytes and 12,128 peak requested allocator bytes.

| Case, 2,048 keys | Median savings |
| --- | ---: |
| Fixed arena, INI source | 18,308 B |
| Fixed arena, JSON source | 13,312 B |
| Fixed arena, TOML source | 17,520 B |
| Direct fixed keyspace, short text | 16,384 B |

The smallest supplied buffer for the direct fixture was 393,304 B
before and 376,920 B after. Each build refused one byte less than its
own boundary. This is an arena budget measurement, not process RSS.

Native Release and ASan/UBSan focused suites passed. Local LeakSanitizer
could not run in the sandbox, so the four local instrumented tests used
`ASAN_OPTIONS=detect_leaks=0`; the hosted sanitizer configuration is not
changed. The same four focused tests ran on little-endian ARMv7 and
big-endian PowerPC64 under QEMU; each keyspace executable passed all 349
checks. QEMU times are not performance measurements.

## Timing

Native Linux x86-64, AMD EPYC 9V74, GCC 14.2, CMake Release, one pinned
logical CPU. Changing seeds, randomized run order, 19 pairs per row,
simultaneous A/A controls; [raw CPU and wall pairs](timing-pairs.tsv),
[bootstrap summary](timing-summary.txt). Negative means less time.

| Case | CPU median A/B | CPU median A/A |
| --- | ---: | ---: |
| Fixed, 32 keys | −3.12% | −0.15% |
| Fixed, 2,048 keys | −2.24% | +1.11% |
| Dynamic, 32 keys | +0.79% | +0.44% |
| Dynamic, 2,048 keys | −0.28% | +0.61% |

The two dynamic A/B intervals include zero, and observed differences
are small relative to same-binary variation. The change is proposed for
verified arena savings, not as a general speed claim.

## Reproduce

Use one scratch directory with baseline and candidate builds. Copy
[probe source](probe-c89.txt) to `probe.c`, and save the
[parity](run-parity.py.txt) and [timing](run-timing.py.txt) scripts with
the `.py` suffix. For each build compile the same probe with
`gcc -O2 -std=c89 -pedantic-errors -Wall -Wextra -Werror -DCF_INTERNAL_API=1`,
using its `staged/include`, its `libconfigforge.a`, and `-lm`.
Place the resulting executables in `base/probe` and `new/probe` in
the scratch directory. Run the two scripts with that directory as their
argument. The timing script does not set CPU affinity; pin externally
if desired.
