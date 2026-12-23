# Reuse a rebuilt snapshot's digest after a rollback

Baseline: `e554a6ef9bc19d32c631a40ffc0e44f85e09b4c1`.
Candidate: baseline plus only [reuse-next-digest.patch](../reuse-next-digest.patch).
The shared reload code digests the same newly built snapshot against the rejected
snapshot and, when different, against the current snapshot. Each digest walks
the selected keys and values. Reuse only this local intermediate result;
do not substitute the separate public fingerprint or cache across callbacks.

## Native validation

AMD EPYC 9V74 x86-64, Debian GCC 14.2.0, CMake 4.5.1 Release. Both trees
passed `unit.test_live`. The independent executable used public API calls and
expected generations, poll results and applied values, and both builds
produced identical aggregate digests in all 144 seed/format/size pairs.
A separate link-wrap build counted the digest calls on eight INI cycles:
untouched file 0→0, touched with the rejected values 2→2 per poll,
new values after rollback 4→3 per poll. The wrapper was not used in timed
runs. A stubbed JS control-flow check exercised 3,072 parameter combinations
with identical modeled observable results and operation traces; this is
supplementary evidence, not an integration test.

Native paired medians for CPU time on the **changed poll after rollback**,
only for 4,096 generated keys plus the mode key. Lower is better:

| Format | Pilot (12 seeds) | Holdout (12 seeds) |
| --- | ---: | ---: |
| INI | −24.88% | −12.74% |
| JSON | −11.53% | −8.02% |
| TOML | −3.66% | −9.89% |

Each variant averaged seven complete independent cycles per seed. Paired
variant order alternates by seed; fixture replacement is outside the timed
poll, and the timed poll includes loading the file. The untouched control
uses very short timings and varies widely. The rewritten same-values control
also varies (median −14.03% to +4.30% for these large groups), despite no
structural call saving, so these are exploratory medians, not a precise
causal effect size. After normalizing against that control within each
pair, the large-group medians still favor the candidate (−4.18% to −20.85%);
this does not remove all environmental variation. Small (24 generated keys)
cases vary widely, and INI is slower in both unadjusted small cohorts.
No platform-wide claim or production promotion on this evidence alone.

## Reproduce

Build baseline and patched Release libraries. For directory layout
`ROOT/{base,new}/build`, compile [probe.c](probe.c) for each:

```sh
for v in base new; do
  b="$ROOT/$v/build"
  gcc -O2 -std=c89 -pedantic-errors -Wall -Wextra -Werror \
    -I"$b/staged/include" probe.c "$b/libconfigforge.a" -lm -o "$ROOT/$v/probe"
  (cd "$b" && ctest -R 'unit.test_live$' --output-on-failure)
done
python3 pair.py "$ROOT" pairs.json 7
```

[pairs.tsv](pairs.tsv) is the recorded measurement. CPU counters are from
C `clock()` in microseconds on this platform and are summed across the
seven repetitions. For counts, compile separately with `-DCOUNT` and
`-Wl,--wrap=cf_digest`. Provide `a`, `b`, `b2`, `c` in a disposable
directory with INI records `mode = safe`, `mode = blocked`,
`mode = blocked` plus a comment, and `mode = applied`; run `count live.ini 8`.

Lesson: count removed work first and retain a workload that exercises the
same path without that work. Separate rare post-rollback savings from normal
polls. Before promotion, repeat on a quieter runner and verify additional
targets without masking regressions in small configurations.
