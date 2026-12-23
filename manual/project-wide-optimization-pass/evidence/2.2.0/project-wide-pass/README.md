# ConfigForge-wide optimization: core, reload and diagnostics

Exact baseline `e554a6ef9bc19d32c631a40ffc0e44f85e09b4c1`. Three isolated
hypotheses, collected as evidence, not merged production changes. The
same rules apply across the project: remove verified repeated work,
retain observables and limits, use equal paired workloads and held-out
seeds, and record controls and losses. Do not constrain the technique
in advance; do constrain what may change in the result.

## Shared core: remember sorted key-group starts

The resolver first compares adjacent keys to count unique entries, then
reads keys again to group candidates. Remember each group start in the
**already allocated, inactive merge-sort pointer buffer**, preserving
the active sorted order and entry allocation count. The second walk
compares unique occurrence pointers, not full keys. It keeps the
original winner/shadowed sequence and provenance, and no public struct,
serialized format, or allocation path changes. TOML's independent
source-order sort does not request this spare buffer.

Instrumented GCC link-time wrapper for `cf_cmp_bytes` around the resolver:
8,192 keys × four candidates, base **454,176** versus candidate
**413,217** calls, removing **40,959** comparisons. Both used exactly
5,767,168 bytes from the arena in that run. Sorting calls are included;
the count difference equals the removed grouping pass's
`n + distinct - 1`. Load paths still build and validate the same data.

Native AMD EPYC 9V74 x86-64, GCC 14.2, hardened CMake Release libraries,
C89 probe compiled with `-O2`. Twelve seeds starting at 1088 and a
separate twelve starting at 8620; variant execution order swapped on
alternating seed. Matched **192 case pairs** (168 accepted, 24 rejects)
including selected values, candidate chains, source rank/origin,
locations and invalid JSON diagnostics. Values were written with varied
key order and duplicate layers; the syntax was independently authored
as JSON, TOML and YAML. The direct lane times only resolution after
preparing keys; full-build lane times file loading via the builder and
includes I/O. Negative means less CPU.

| Workload | Median pilot | Median holdout |
| --- | ---: | ---: |
| Shared resolver, unique short keys | −16.15% | −13.68% |
| Shared resolver, four-layer short keys | −9.21% | −4.14% |
| Shared resolver, four-layer long shared prefixes | −7.50% | −10.20% |
| Shared resolver, tiny workload | −17.72% | −17.41% |
| Full file build, JSON | −3.81% | −4.00% |
| Full file build, TOML | −1.49% | −3.76% |
| Full file build, YAML | −3.00% | −3.37% |

Full-build pair variation is wide, so do not generalize these medians to
all inputs. Exact working-arena equality was verified for direct
resolver cases. The full-build field is a placeholder 0 (not measured).
No hardware-counter claim: Cachegrind 3.24.0 simulated the **whole**
direct-probe process (key formation, allocation, resolution, teardown)
on the above 8,192×4 short-prefix case. 32 KiB/8-way I1 and D1, 8 MiB/16-way
LL, 64-byte lines: D1 read misses **4,541,005 → 4,263,580** (−6.1%); LL
read misses 1,659 → 1,660. These are model counts, not the processor's.
Cross-ABI and broad regression validation remain pending before promotion.

## Live reload and reporting: independent narrow candidates

- `lib/config/src/core/live.c` `live_rebuild_once`: after a rollback, the
  incoming immutable config was digested once against the rejected
  snapshot and again against the running config if different. Store its
  digest locally; do not change compared snapshots, order of frees or
  collision semantics. In the existing probation test (INI file used
  only as a fixture), instrumenting just the final changed poll with a
  native `--wrap=cf_digest` showed **4 → 3** calls with the same result.
  No overall reload speed claim. The two scans in `live_keep` allocate
  exact space before filling and are not automatically redundant.
- `lib/config/src/diag/diff.c` `diff_json_origin`: resolve a rank to its
  source name once, reuse its pointer to write and size the same JSON
  string. GCC disassembly for the exact local build shows **two loop bodies
  → one**. Do not remove the distinct sensitivity/redaction lookups or
  change the removed-vs-new source choice. No diagnostic speed claim.
- Combined native focused `unit.test_keyspace`, `unit.test_live` and
  `unit.test_diff` passed. Test and review each independently before PR.

## Whole-project follow-through

- **Allocation and lifetimes:** count allocated capacity by generation,
  copies and final live bytes in file load, flattening and builder arenas.
  Arena zeroing protects secrets and is not redundant. Before pooling
  mutable scratch, prove caller lifetimes, failures and concurrency.
- **Reload and policy:** distinguish pure repeated traversals from user
  callbacks and filesystem observations; no removal of repeated callbacks
  or stamps without verifying the contract and race semantics.
- **Reporting/tools and platform:** compare same output, error, redaction,
  package content and portability. CLI diff grouping is an independent
  engine; it must validate duplicate groups before output even if later
  group re-walk can be removed. Next add builder/scanning on embedded,
  source acquisition/read/copy counts and tool startup/peak RSS controls.
- **Measure and select:** shared runner for parser correctness/arena, a
  shared core lane here, and integration fixtures for each area. Keep
  format-specific and platform-specific limits. No production edits
  until exact tests and stable gain justify them; record rejected options.

## Reproduce

Build default ConfigForge CMake Release at baseline and with just
`reuse-group-starts.patch` in siblings `base` and `git`. Compile the
same `core_probe.c` against each staged include tree and its
`libconfigforge.a` with
`gcc -O2 -std=c89 -pedantic-errors -Wall -Wextra -Wconversion -Werror -DCF_INTERNAL_API=1`
and `-lm`, as `core-probe`. Run `core_pair.py PARENT 1088` and repeat
with `8620`. To count calls, compile the probe with `-DCOUNT_COMPARISONS`
and link `-Wl,--wrap=cf_cmp_bytes`, then run
`resolve 8192 4 cache.longcommonprefix 1991 0`. To repeat the model,
run Cachegrind with cache simulation on that same case with three timed
rounds (last argument 3). Sim summary columns are Ir, I1mr, ILmr, Dr,
D1mr, DLmr, Dw, D1mw, DLmw.

For the reload call count, patch a copy of checked-in `test_live.c`
with `live-probe-instrumentation.patch`, compile with each staged tree
and tests/support, link the matching archive with `-Wl,--wrap=cf_digest`,
and run from a disposable directory. Diff tool evidence is the compiled
`diff_json_origin` from `objdump -d --disassemble=diff_json_origin` on
the library's diff.c object.
