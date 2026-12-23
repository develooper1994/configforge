# ConfigForge performance evolution ledger

Purpose: avoid repeating experiments or claiming a win on a different
contract. This is a research decision record on the existing evidence
branch, **not** a product default, CI rule, 2.1.0 release requirement or
commit that promotes a candidate. Keep one reference per genuinely
different workload and preserve the exact source, compiler, rival
release, build flags, corpus digests and observable result.

## Selection rule

1. Find the actual costly stage and read the exact current upstream code
   of the rival that won that stage. Form a falsifiable hypothesis;
   adapt ideas rather than copy third-party implementations.
2. Make one narrow variant and explicitly name its parent/reference.
   Runtime admission must depend on real work shape available in the
   program, never on a fixture name, seed, machine-specific cheat or a
   previously timed result hidden in code.
3. Correctness is non-negotiable in this lane: numeric bits and signed
   zero, type, input consumption, source positions, event order and
   error precedence. Any mismatch disqualifies the affected receipt
   before timing. An explicitly opted-in approximation belongs in
   its own separately labeled trade-off, not this ranking.
4. Freeze all binaries. Use same verified current stable compiler and
   rival versions, runtime backends and core budget. Use a fixed
   reproducible panel for long-term comparison *and* fresh seeded
   paired holdout cohorts for decisions. Within a pair every reader
   receives the same file; between pairs and holdouts inputs differ.
5. Compare paired ratios and uncertainty, not unrelated medians or a
   best-of-N sample. Observe end-to-end CPU, wall, peak RSS and
   stripped binary size separately. If controls indicate a credible
   slowdown in a supported winning lane, keep the old route there.
   If variance prevents ruling out a material drop, mark inconclusive
   and retain the reference; collect a stronger panel rather than
   loosen gates. If a route improves only one shape, promotion needs
   a selective policy proven on representative mixed inputs and its
   full overhead measured. Exploratory scorecards are diagnostic;
   labels are **not** permission to regress or cross-platform claims.
6. Escalate to a new algorithm when measured remaining cost does not
   shrink under isolated tuning, or when a source-backed alternative
   removes a pass or a data structure rather than speeding small
   instructions. Keep the current exact path alongside it and prove
   output equivalence and memory bounds on independent cases before
   replacing anything. Architecture experiments may start small and
   read-only even while existing-path tuning still pays.

## Earlier survivors and losses

| Idea | Status and why | Immutable evidence to resume from |
|---|---|---|
| Do not materialize discardable string values in an explicit strict check | Candidate wins in large, string-heavy validation; do not equate validation-only work to materializing typed output | [Draft #258](https://github.com/develooper1994/configforge/pull/258) |
| Native AVX2 ASCII prefix validation and SWAR primitives | Experiment won some large ASCII spans; tiny and dense UTF-8 do not inherit this result. Real backend activation and portable/ARM proof remain required | [Large JSON baseline](https://github.com/develooper1994/configforge/blob/556545733540552c2bc8177ce8c7c2ee4816f19c/evidence/2.1.0/large-json-rivals/README.md) and [lanes #259](https://github.com/develooper1994/configforge/pull/259) |
| Cached decimal powers and deferred exact fallback | Survives as a separate exact-number candidate. Compact/wide storage trade-off is workload-specific. Original width-bound mistake was corrected; do not rank superseded numbers as current | [Corrected lexical-number experiments](../number-micro/README.md) |
| Pair arithmetic, digit-pair LUT, 4-byte SWAR | No general promotion. Pair arithmetic narrowly helped the tiny kernel; the LUT and SWAR4 lost on typical short numbers. Do not repeat simply with another seed | [Digit-pair and initial one-pass results](../pair-fusion/README.md) |
| Speculative eager short-real pass, and seven-token cooldown | Eager one-pass helped homogeneous short numeric JSON, but long misses meant duplicate scanning. Cooldown didn't give robust fallback; retain results, not a default | [Exact fused experiment](../pair-fusion/README.md) |
| Single shared JSON lexical state with exact decimal facts | Current reference candidate for mixed/long: two independent CPU panels gained ~22–23% mixed and ~16–19% long, short CLI inconclusive. Buffered checks beat simdjson on those subsets, yyjson still wins | [Shared lexical winner baseline](../shared-lexical/README.md) |
| Add SWAR8 to that shared state | Long gain may be useful selectively; mixed and short regressed. Don't use as the universal successor | [Paired SWAR8 ablation](../shared-lexical/README.md) |

## Current experiment: rival-inspired control-flow specialization

The fastest remaining relevant comparator, yyjson 0.13.0, uses a
[dedicated minified/pretty dispatch and character classification](https://github.com/ibireme/yyjson/blob/0.13.0/src/yyjson.c)
around its iterative array-state control flow. Compare similar
principles without adopting its DOM representation or dropping
ConfigForge's typed events and diagnostics. The narrow baseline is
the shared exact numeric lexer above. Current candidates share its
number code verbatim and alter whitespace/container/location
dispatch only. See the current [experiment and raw data](README.md).

Skipping an already-completed whitespace normalization, specializing
strict JSON's four whitespace characters while keeping the JSON5
path, and optionally inlining the byte column calculation isolate
different costs. If these do not leave enough end-to-end headroom,
the next *algorithmic* experiment is a bounded structural token
cursor: one read-only cursor hands off already classified separator/
value positions in event order, keeping exact offsets and validation
precedence. This borrows the separation of token discovery from event
delivery, not a DOM/tape dependency. Measure the extra index/queue
memory versus time and keep streaming fallback. Threading is still
design-only, not part of this experiment.

| Latest idea | Disposition after the new experiments |
|---|---|
| Skip the second trivia check and specialize strict JSON whitespace | Keep the combined probe for formatted JSON as an evidence-backed challenger, with +11.52–13.06% CPU savings in three fresh runs. Leave shared as default research reference in unproven shapes. |
| Extra inlined column computation, strictspace-only, ready-only | Keep in the record as ablations. They do not replace the tested-formatted combined candidate and do not establish a universal speed floor. |
| Early layout hint chooses the new route | Rejected as a default: selected pretty parsing gained, but fallback compact-large/mixed cost increased in a separate paired cohort. Do not repeat the same hint with new seeds hoping it wins. If retrying selection, change the mechanism (e.g. whole-function specialization) and remeasure all lanes. |

## Bounded array cursor follow-up

[The scoped array-cursor challenger](../array-cursor/README.md) passes
24,304 exact receipts with no extra scan or index. Against shared,
large formatted buffered parsing saves 20.73%/20.99%; against combined,
the two medians save 5.85%/5.65% with one exploratory band still
crossing parity. Mixed CLI against combined ranges from -6.67% to
+8.73%, and process RSS is +156 KiB vs combined despite no extra
allocation in the cursor. Keep the tested combined/scalar references.
This is not a universal successor or an overall rival win. Don't
repeat this same branch/state rewrite just to find a favorable seed.

## Scalar decimal loop unfolding

[Independent 4/8-digit trial](../unroll-digits/README.md): the isolated
digit loop won by about 18–19% versus the scalar cursor control only
within particular run widths. It did not establish an end-to-end
successor in either full-document panel. The simple delimiter control
also cannot replace the current reference (buffered long loses).
Retain the tested shared/combined/array-cursor references for their
specific lanes. No product change; no repeat of this same split
without a different mechanism.

## Profile-first exponent/cursor combination

[Optimized stage samples and factorial comparison](../numeric-stage-fusion/README.md).
Short shared reads spent 43–48% of sampled positions in mantissa,
grammar and exponent, ~12–13% in exact conversion. A bounded single-pass
exponent fused with the structural cursor gave medium-case CPU
medians ~6% below cursor alone in two fresh panels, but intervals
cross parity; formatted CPU went +0.77/+4.05%. Exponent alone did
not establish a win, 26,140 exact receipts matched. Preserve earlier
winners and reject the fusion as a general default. Avoid reiterating
the same arithmetic; a new architecture must show less real scanning
or data movement while retaining all exact diagnostics and events.

## Bounded mantissa cursor and number-type split

[Exact split and fresh previous-candidate holdout](../mantissa-cursor/README.md).
One local prefix cursor across integer/fraction digits, still 19
digits and exact fallback. 30,255 matched receipts. Short, unexponented
decimals in array+mantissa save 6.79% / 5.36% CPU vs array-only, and
4.76% in the fresh holdout (8.12% vs the previous exponent combination).
Treat as scoped only; signed integer and scientific groups did not
establish a general gain. 11 format/radix capability checks pass;
no added syntax and no radix throughput claim. Retain prior defaults
and do not average incompatible numeric categories.

## First/warm controls, integer exit and fused TOML radix

[First/warm controls and exact receipts](../first-warm-radix/README.md).
The early19 candidate reduces warmed signed wide-int CPU about 6.5%
and 9.8% versus array+mantissa in two panels; tiny integers and general
decimal/scientific paths retain their references. Fused radix (not
shift-only) archives a 27–32% warmed binary/hex win and ~17–20% in the
octal medians on these arrays. Original and fused paths still share a
binary-digit capacity limit (39 accepted, 40 rejected despite fitting
i64). Fix this separately rather than adding outright rejection to
benchmark wins or changing old semantics silently. No defaults changed.

## Mixed JSON/TOML composition and full-width TOML correctness

[Single-process mixed evidence and capacity controls](../mixed-format-composition/README.md):
retained array + mantissa JSON and full-width fused TOML are the
safecap challenger. Separate additional 10+ digit JSON early exit
did not establish an incremental win once combined. Third panel
safecap ~24% lower CPU on radix-heavy input and ~18% lower on mixed;
common controls +3.33% median, uncertain. Stripped harness length
and paired peak RSS unchanged. No default replaced. Confirmed exact
TOML 63-bit binary decoding in the scratch candidate; retain the
capacity fix as separate release work, not a benchmark trick.
