# Small INI reload: A/B and identical-binary A/A

Follow-up to [the original native pilot](README.md). Same exact baseline
`e554a6ef9bc19d32c631a40ffc0e44f85e09b4c1` and same single
[reload candidate patch](../reuse-next-digest.patch), rebuilt on GCC 14.2,
AMD EPYC 9V74. Process affinity was fixed to CPU 0 as exposed by the
environment. This is 24 generated INI keys plus one mode key after a
rollback; it is not a result for every workload.

Sixteen fresh, paired seeds; eight subprocesses per seed, 31 validated
reload cycles each. A/B (old vs new) and A/A (old executable vs itself) were
interleaved in counterbalanced ABBA-style blocks. The untouched and rewritten
rejected values are separate control polls. Result codes, generations and
changed value were validated by the probe; aggregate output digest matched
across all eight subprocesses per seed.

| Changed poll | Paired median | Additional evidence |
| --- | ---: | --- |
| A/B (new vs old) | +0.47% CPU | 7/16 candidate wins; bootstrap median interval −11.33% to +12.64% |
| A/A (same old executable) | +1.99% CPU | median absolute paired difference 21.91% |
| Rewritten rejected-value A/B control | −1.57% CPU | no reduction in digest calls on this path |

The interval is the 2.5th–97.5th percentile of 4,000 resamples of seed
pairs, not a population guarantee. Positive means more CPU. The previous
two small-INI cohorts' +8.31% and +7.13% apparent slowdowns do not reproduce
as a reliable regression. That does not prove identical performance:
this environment could hide a smaller change. **No format-specific or
size-specific branch is justified by these measurements.** Larger
matched controls are separate ongoing work, not reported here.

Reproduction: build both probes per [the original note](README.md),
then `python3 abba.py "$ROOT" new-results.tsv 16`. The first completed
cohort is preserved as [small-ini-abba.tsv](small-ini-abba.tsv); run
`python3 summarize-abba.py small-ini-abba.tsv` to reproduce the summary.
A/B probe SHA-256 in this run:
`913b8dd6d5a4092d32c42e4c2ae2fcb5872cd30bf9ad1780a014928c4d8f8483`
and `c9e81b956b34872340c962a0ea552ccdeb3dc37084b21ea2b25de2ac76dcd365`.
