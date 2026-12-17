# Follow-up: keep the YAML reader out of this refactor

Baseline `20754b5fff5d88edd1705142a22d7f973b1ecdcf` differs from the
previous measurement base only in the ownership ledger. The original
candidate was `0dc4da5eb216a34328bddfd6a3e192bd77076ea2`. We built
Release with XML enabled on native AMD EPYC 9V74 Linux x86-64 using GCC
14.2.0 and the same flags for each variant. No claim of platform-wide
performance follows from this run.

- [Expanded single-document comparison](remeasure.log): six original
  formats plus escaped JSON and anchored YAML, three new seeds, 4,464
  A/A and A/B timings, and 456 exact status/output/error comparisons.
- [First batched run](batch-reader.log) amortized startup. Plain YAML
  consistently used more CPU on the original candidate: +3.11%,
  +5.34%, +5.71%, versus A/A -0.71%, -0.24%, -2.61%. Anchors showed
  no consistent such difference in that round.
- Removed the change to `yaml.c` only. The compiled YAML object is now
  byte-identical to the control (SHA-256 starts `0537b7cef443f66d`);
  linked codec .text remains 187,030 B on all three builds.
- [Fresh four-way isolation](reader-isolation.log), with [raw CPU
  observations](reader-isolation.csv): columns are original candidate vs
  baseline, narrowed candidate vs baseline, A/A. Original plain YAML
  remained slower on three new seeds (+7.21%, +2.85%, +2.26%); narrowed
  results (+2.27%, -1.22%, +7.63%) no longer show the same repeated
  pattern, but one run remains inconclusive and can be revisited before
  merge. Do not generalize isolation to a speed improvement. All 12
  exact batched transcripts matched for each build.
- Narrowed variant passed 10/10 focused checks, including CLI check/dump,
  XML, SDK allocation/fallback boundaries, layering, generated metadata,
  and C90 amalgamation. Independent source review of the original
  candidate found no API/layering or callback behavior blocker; exact
  final platform CI is still required.

The changes now omit YAML entirely. This does not establish which
machine-code layout effect caused its original timing difference. Use
the [expanded](remeasure.py), [batched](batch_yaml.py), and
[isolation](isolate_yaml.py) scripts from the parent of Release builds
`bbase-xml`, `breader`, and `bnarrow`.
