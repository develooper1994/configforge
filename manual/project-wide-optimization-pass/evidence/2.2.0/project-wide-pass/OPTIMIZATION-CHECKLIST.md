# Optimization checklist for every project area

A decision aid, not a list of forbidden techniques. Try a different
algorithm, data layout, specialized kernel, compiler option or pipeline
when it is justified. Keep exact behavior by default; an intentionally
lossy mode is a different contract, explicitly opt-in and separately
measured. Missing evidence is not a pass.

## 1. Find the actual cost

- [ ] Start at the real entry point and name the workload that matters.
      Walk acquisition and parsing, normalization, shared storage and
      lookup, policy/merge, reload, diagnostics/tools and platform I/O
      before deciding where to spend the next turn.
- [ ] Separate repeated scans/copies/hashes/lookups/allocations from
      required validation, zeroing secrets, ownership, callbacks, and
      platform observations. Count the work by phase and find the owner
      and lifetime of the data. Repeated-looking code is not automatically
      doing redundant work.
- [ ] Explain how the alternative saves work before picking SIMD/SWAR,
      threading, layout changes or allocator tuning. Prefer removing
      work when possible; optimize what remains when warranted. Inspect
      the emitted assembly where a compiler might already remove it.

## 2. Hold the workload and contract constant

- [ ] Pin code, compiler/version and flags, profile, ISA, dependency
      versions, OS, hardware and input seeds. Use the strongest relevant
      competitor modes on the same work. Do not tune for known test bytes;
      include independently generated inputs and real examples.
- [ ] Compare exact values/types, event order, errors and positions;
      retain precedence, provenance, redaction, resource limits and clean
      failure. Include empty, single, boundary, malformed and partial
      outputs, duplicate/overwrite cases and no-trigger controls.
- [ ] Preserve public ABI, byte order and alignment. Test 32/64-bit and
      little/big-endian where they matter; validate feature dispatch and
      fallback. Emulation is for correctness, not native speed. A packed
      layout, unproven cast, dropped check or changed precision is not
      a free speedup.
- [ ] Reuse fixtures, runners and result accounting across formats and
      modules. Share production code only when the two callers really
      have the same contract, not merely similar syntax.

## 3. Make the measurement disprovable

- [ ] Change one thing at a time. Interleave A/B with matched inputs;
      separate cold/startup and warm trials, report median and spread,
      repeat with holdout seeds and include unchanged control workloads.
- [ ] Measure CPU and elapsed time separately, memory/peak RSS and
      fixed-arena usage separately, allocation/copy counts, stack, and
      linked file size versus code-section size. Add network/disk
      metrics where relevant. Document what was not measured.
- [ ] If hardware counters are available, examine instructions, L1
      instruction/data and last-level cache misses separately. Report a
      model such as Cachegrind as simulated, not hardware. A smaller
      binary or fewer comparisons do not guarantee fewer misses.
- [ ] Check large, small/many, ordinary and adversarial-but-bounded
      correctness inputs. Verify the portable fallback and each affected
      build target; no silently skipped check counted as passing.

## 4. Keep only the demonstrated win

- [ ] Set the decision criteria before reading numbers. Accept a useful
      gain that reproduces and does not silently trade off correctness
      or an important workload. Small wins may matter; reported noise
      is not a win. Explain target-specific tradeoffs rather than
      pretending performance is universal.
- [ ] Save the mechanism, proof/invariants, raw data, commands, failed
      approaches, open uncertainty and an explicit keep/reject decision.
      Reuse past lessons, not the exact optimization uncritically.
- [ ] Re-run a focused regression suite and normal CI on the exact proposed
      head. Keep a portable reference, and don't promote an experiment
      while an affected gate is unknown or failing.

## Cases that taught the checklist

- **Shared resolver:** reuse the inactive sort buffer to remember group
  starts, not re-read candidate keys. The instrumented trial removed
  40,959 comparisons at identical arena bytes. Apply the principle to
  any sort/group pipeline; don't assume the same buffer lives elsewhere.
- **Live reload and reporting:** immutable snapshot digest **4→3** in a
  real rollback-then-change test. JSON diff source selection **two actual
  lookup loops→one**, with redaction tested. Cache the pure result, not
  a policy decision or a filesystem observation.
- **YAML:** reuse an immutable byte subtotal but retain each cumulative
  budget check and reset on redefinition. The larger repeated fixture
  won; it doesn't imply no-alias workloads are faster.
- **TOML:** repeated records **12→8 B** saved roughly 256 KiB at an actual
  fixed limit and fit where the old build refused. Numeric/byte-order
  rules remained separate.
- **JSON scanner layout:** code shrank, final stripped file didn't, and
  early speed gains didn't reproduce. Keep a negative experiment; don't
  promote it or assume reduced size proves a speed or cache gain.
- **Calibrate against the same executable:** run interleaved A/A beside A/B
  on the exact path. Small INI reload's first slowdown did not reproduce
  with this control. Removing a duplicate source lookup in diff reduced
  actual machine-code walks, but no reliable report speedup showed up.
  Use this control before choosing a data-type-specific path or attributing
  a timing difference to cache behavior.
- **Co-allocation:** strings with a shared lifetime can stop paying separate
  alignment, but total bytes are not the whole allocator contract. Test a
  maximum single-request cap as well as peak and remaining bytes. In the
  [arena trial](arena-strings/README.md), an unconditional combined request
  failed where the old smaller requests succeeded. Fixed-arena specialization
  preserved that caller behavior and kept the measured memory savings.
