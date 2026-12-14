# Lanes execution evidence and history pilot

The project already stores ordinary CI measurements on the bench-history
branch; this evidence supplements it, not a second production database.
The preview workflow runs only on the owned evidence branch, read-only,
with Actions artifacts. It does not publish to bench-history or affect
2.1.0. Pinned product f74779ccee4a4ada01e7b74e91ede6dcbad031cb5.

- GCC coverage of the actual swar_ascii_run word-loop increment: 159744
  iterations in both local audits; scalar-only requested SWAR exits 77,
  not accepted as accelerated. 16,512 deterministic correctness checks
  per executable (span lengths, offsets and stop positions). The
  instrumented probe and uninstrumented timing build are separate, use
  the same compile flags and source, and agree on selected table and
  answers; the coverage count does not measure the timing binary and is
  not proof that a ConfigForge parser uses that backend.
- 11 paired, alternating-order samples of a narrowly defined ASCII
  micro-workload. Raw CPU milliseconds are saved, not only fastest or
  averaged values. Same-commit local repeats still changed the scalar
  median by -12.291% and SWAR by +3.933%. Do not treat small changes as
  signal. No claim about SIMD, AArch64, other primitives or end-to-end.
- Validator rejects fallback, missing path proof, missing/nonfinite
  samples, or unlike runner/CPU/OS/compiler/flags/input/probe cohorts.
  Negative controls passed 7/7. Run `bash collect.sh /path/to/configforge out.json`
  with GCC/gcov; and `python3 receipt.py compare older.json newer.json`.
- Separate scratch patch `lanes-check-exit.patch`: legacy benchmark's
  DIFFER path prints an error but exited 0; forced ordinary test mismatch
  returned 0 before and 1 after. Correct ordinary run still succeeded.
  This patch is not applied to the product or to preview checkout.
- Next, after reviewing the preview, extend the existing trusted
  bench-history publisher with a distinct lanes schema and immutable
  run/attempt keys. Publish only validated, pinned first-party runs.
  CI should track requested / built / runnable / selected / observed
  per operation and treat unsupported or fallback as separate series.
  Repeat on matched runner cohorts; retain medians, spread and raw
  samples. Use a shadow trend before enforcing release gates. Later
  measure SSE/AVX and NEON only on actual compatible hardware, and
  validate production parser use and multi-format workloads separately.
