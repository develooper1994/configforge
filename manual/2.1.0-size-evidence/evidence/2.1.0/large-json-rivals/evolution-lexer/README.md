# Strict trivia and ready-value candidates: paired evolutionary trial

This is an isolated single-thread x86-64 EPYC investigation for future
ConfigForge work, not a product, PR, dev/main, ConfigForge 2.1.0 or
gating change. Read the [durable method ledger](METHOD-LEDGER.md)
and the [preceding shared-decimal reference](../shared-lexical/README.md).
GCC/G++ 16.2, same Haswell comparison flags on numeric/JSON units.
Rivals newest checked published tags simdjson v5.4.1, yyjson 0.13.0
and RapidJSON v1.1.0, with the exact pinned hashes in the prior recipe.
General UTF-8 AVX2 lanes are off in every ConfigForge binary here.

## What was borrowed and what was measured

[yyjson commit 64475360](https://github.com/ibireme/yyjson/blob/6447536015f3d600f3d65323b10976103b337ca7/src/yyjson.c#L6315-L6321)
chooses minified or formatted dispatch by early whitespace and runs a
tight already-classified-token state flow. Its [character-class rules](https://github.com/ibireme/yyjson/blob/6447536015f3d600f3d65323b10976103b337ca7/src/yyjson.c#L752)
also isolate common byte classes. ConfigForge doesn't need its DOM to
apply the underlying idea. In the current source an array separator
already leaves a value after any trivia, then js_value calls the general
whitespace routine again; that routine also supports optional comment
and non-JSON dialect behavior. Location bookkeeping goes through a byte
column helper even for the most common token. We changed only these
boundaries, independently, while retaining the same shared number code.

- ready: reuse the already-normalized cursor after json array dispatch.
- strictspace: local RFC 8259 space/tab/CR/LF behavior; LF updates line
  tracking, CR alone does not. JSON5 still uses its original shared
  comments/trivia scanner. Mirrors existing error precedence.
- combined: both.
- localcolumn: combined plus the existing exact byte-column arithmetic
  inlined at the successful value location, not a removed location.
- selective: use a layout hint akin to the upstream idea (two whitespace
  bytes after the opening object; minimum 4096 input bytes) before
  choosing the combined path. The hint appears only in this prototype;
  all other input continues down the original route. An intentionally
  deceptive first line is an explicit negative control, not omitted.

No numeric, rounding, validation, callback or sink work is dropped.
Published upstream throughput claims from upstream are not substituted for
local measurements or used as a reason to change the public contract.

In separate wrapped **untimed** control binaries, the same 208000-value
short held-out file triggered 624006 generic whitespace calls in the
reference and 416006 in ready (208000 repeated calls removed). The
strict and combined variants issued 0 generic whitespace calls on that
strict file. The inline-column variant issued 0 external location-column
calls on the valid input instead of 208001. This establishes changed
work; performance is the independent timed result, not counters alone.

## Correctness gate and scoreboard

24160 status/typed event/error receipts matched the reference across all
six variants (including selective; 96 long documents explicitly exercise
the admission threshold). Corpus mixes nesting, escaped text, integers
near limits, short/long reals, CR/LF/CRLF, truncation, offsets, BOM and
JSON5 comments. Six focused upstream tests passed for both strictspace
and combined, including JSON5, TOML, reason, codec edge/check/convert.
The checked binary64 memory lane audits ordered exact bits on the first
fresh file of each shape and checks counts plus bit checksum every timed
file; all experiments reuse the same strict value sink. Some stable
RapidJSON mixed/long typed receipts disagree and are explicitly
ineligible; status-only CLI data is never promoted into exact rankings.

Two independently seeded runs each have 9 paired files per shape.
Same bytes in each pair, randomized reader order, a new file next round.
Both refer to actual binaries frozen before the input generation.
CLI CPU includes reading each file and process startup. The checked
memory case includes UTF-8 and parsing plus comparable binary64 value
delivery, while raw/encoding probes are measured separately.
Vendor menu/webapp files remain byte-for-byte unchanged; small
absolute CLI times are particularly noisy. Fresh nonnumeric-heavy
structured objects are an additional acceptance-workload panel, not
comparable typed-rival claims.

The advisory paired scorecard uses median candidate/reference CPU ratio
and an exploratory percentile bootstrap interval. Nine pairs are
too few for a release gate and there are multiple candidates; the
interval labels signal where to measure next, not formal acceptance.
An uncertainty band does not grant permission to regress.

| Compared to shared | First paired CPU change | Independent paired CPU change |
|---|---:|---:|
| Combined, large compact short numbers | -9.49% | -6.05% |
| Combined, large pretty short numbers | **-12.50%** | **-11.52%** |
| Combined, mixed numbers | -7.55% | ~0.02% slower |
| Combined, long numbers | -6.19% | -0.88% (inconclusive) |
| Combined, small files | +3.18% | +0.30% (inconclusive/noise) |

The most defensible winner is **combined only as the retained candidate
for the tested large formatted-number lane**, not a general production
default. In the same lane it did reduce the separate checked memory
median, from 9.475 to 8.048 ms and 9.874 to 8.235 ms, but current
simdjson/yyjson are faster there. The prior shared reference remains
for the general/mixed/long routes until a no-regression wider result.
The local-column and ready-only ablations did not prove a broader win;
strictspace alone is a useful reference for future controls. There
was no stripped-file size change for any variant in this build
(305224 B each); reported text/read-only size varies separately.

## Reproduction

Recreate parent shared lexical sources from their exact preceding
recipe and run lexer-variants.py and selective-layout.py before
building. Base compiler, compile definitions and library match the
previous study. build-lexer.py / build-selective.py link the alternative
JSON translation units and the same number object into the codec and
checked-memory harness; build-shared-rivals.sh compiles pinned readers.
Use lexer-diff.py and selective-diff.py for exhaustive differential
receipt execution, lexer-e2e.py twice for the two independently seeded
primary panels, structured-check.py for its secondary full-file cases,
selective-e2e.py for the additional routing test, count-lexer.py for
untimed steering calls, and compare-pairs.py for the advisory scorecard.
Input/receipt hashes, frozen binary IDs and raw CPU/memory pairs are
under this evidence directory. No CI or promotion is performed.

## The routing challenger did not survive

A separate third seed on the layout-selected variant got **12.23%**
paired CPU savings on formatted numbers, but its compact large-number
lane used **7.75% more CPU**, the mixed lane **6.04% more**, and small
files **7.65% more** than shared. Simply dispatching back to the
familiar fallback still has a branch/optimizer-layout cost; detecting
the right-looking prefix is not sufficient. We do not infer where
all those cycles went, and we do not promote the selector.

The combined nonselective candidate also won the formatted lane in
this third run (13.06% paired median CPU reduction), but its general
mixed/long and process-startup timing is not established across all
panels with a supported no-regression claim. Keep the successful
formatted route **as a research candidate**; preserve shared as
reference, not replace either by the selector. Explore a clean
once-per-document specialization or a bounded cursor separately
only if the next profile shows sufficient residual structural work
to justify its footprint and semantics.
