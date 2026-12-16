# ConfigForge optimization loop: one measurement contract, separate grammars

## Reset the workflow

The previous candidate-specific probes established useful results, but
a new parser candidate should not require a new driver, CSV, parity
checker, or release decision protocol. Reuse the existing codec interface,
the fixed-arena probes and the competitor benchmark where they fit. Do
not unify readers merely because their control flow looks similar.

1. **Choose one repeated cost.** Read the exact current dev and past
   rejected experiments. Identify the same bytes being moved, allocated,
   hashed, scanned or counted more than once and name the consumer and
   lifetime. Measure copies, capacity or visits before changing code.
2. **Separate shared mechanism from format rules.** Cross-format fixtures,
   process setup, output/diagnostic parity, fixed-arena accounting and
   result format are shared. Key rules, nesting, lexical errors,
   locations, binary endianness and expansion budgets stay format-specific.
   Only extract production helpers when two real call sites have the same
   semantics and cost model and the change wins without extra hot-path work.
3. **One candidate, one reference.** Pin before/after SHAs, compiler flags
   and target. Use identical seed/corpus for a pair, rotate ordering and
   use an independent holdout. Separate exact trace checks from timed
   no-output runs. Record first-process latency separately from warm CPU,
   and separate working-area bytes, process peak RSS, binary size and
   simulated vs hardware cache counters. Missing data is not zero.
4. **Keep only a demonstrated win.** Before production, pass format
   conformance, bounded-storage/sink tests and exact outputs/diagnostics.
   Check controls (small files, no triggering feature, unrelated codecs),
   preserve explicit endian/ABI semantics, then test affected 32-bit and
   big-endian cases and native target performance. When noise or a
   regression swamps the benefit, leave it in evidence, not dev.
5. **Record, review, repeat.** Save commands, seeds, environment, raw
   metrics, limitations and rejected variants. Merge only the exact
   reviewed head after required CI checks; no release/main changes in
   this loop. Choose the next independent cost. Keep historical results
   immutable. For CI initial adoption, run correctness only; benchmark
   comparisons are advisory on noisy hosts, not an auto-fail speed gate.

## Pilot layout and reproducibility

This builds on the TOML and YAML fixed-arena evidence, using the same
public `cf_doc_sink` callbacks and parser entry point for JSON, TOML and
YAML instead of separate one-off test drivers. Codec selection happens
before timing; no production scan or parser implementation changed.

Use three siblings under a parent named in the command:

- `old`: `ee13d7401ac5a294f229d7aca3fd62add13aeaca`, pre-#278/#279.
- `middle`: `40ad5c217251aca543c806502434610170dc1399`, only #278.
- `git`: `e554a6ef9bc19d32c631a40ffc0e44f85e09b4c1`, #278 and #279.

For each source directory `D` compile the same probe (use this dir as
`E`), record compiler and target and do not change flags between sides:

```sh
cmake -G Ninja -S "$D" -B "$D/build" -DCMAKE_BUILD_TYPE=Release \
  -DCF_WITH_CXX=OFF -DCF_BUILD_TESTING=OFF -DCF_BUILD_EXAMPLES=OFF \
  -DCF_YAML_BACKEND=builtin
cmake --build "$D/build" --target configforge_serialize
cc -O2 -std=c89 -pedantic-errors -Wall -Wextra -Wconversion -Werror \
  -I"$D/build/staged/include" "$E/probe.c" \
  "$D/build/libconfigforge_serialize.a" -lm -o "$D/shared-probe"
```

Then:

```sh
(cd "$E" && python3 -O -m unittest -v test_compare)
taskset -c 2 python3 -O "$E/compare.py" /path/to/parent /path/to/results --count 12
taskset -c 2 python3 -O "$E/compare.py" /path/to/parent /path/to/holdout --seed 27731 --count 12
# For a new A/B candidate, name any two sibling builds:
python3 -O "$E/compare.py" /path/to/parent /path/to/new --pair baseline candidate --format yaml
```

The runner compares complete typed event transcripts and error code,
reason, byte offset, line, column and message for paired builds within
each format; known-invalid specimens must reject. Arena used is reported
independently; a smaller arena does not itself make an event incorrect.
The historical mode checks the specific expected #278/#279 allocation
behaviors. A/B mode lets future candidates reduce or increase measured
arena use without automatically labeling that a correctness failure.
The checker self-tests changed event output, altered error location and
that the parity gate is active under `python -O`.

Measurement mode uses two warmups and a no-output event-counting sink.
CPU is around the decoder only; input I/O, arena creation/clearing and
diagnostic output are not timed. Working-area bytes are actual fixed
arena usage, not process RSS. A budget probe independently checks the
old implementation rejects while both newer builds preserve the same
event stream. CPU medians compare adjacent exact revisions with identical
inputs. This pilot does not replace the competitor benchmark or certify
real cache misses, all formats/backends, binary size or peak RSS.

## Next iterations

- Profile the shared loader path (decode events → flatten → key
  index/value storage) and count real string/byte copies, rehashes and
  retained growth blocks by lifetime. Pick the largest removable item
  demonstrated in at least two formats; keep byte/position contracts.
- Add INI, then CBOR/TLV with explicit byte-order fixtures. Reuse the same
  runner; extend fixture definitions rather than cloning the harness.
  Keep YAML anchor/cache evidence and TOML order tests as history.
- Add a many-small-documents lane with per-document scratch lifetimes and
  bounded reuse. Only introduce shared scratch storage after ruling out
  retained pointers or caller concurrency differences. Keep timing outside
  a correctness-only CI lane until there is runner stability.

## First completed turn

AMD EPYC 9V74 x86-64 cloud VM, GCC 14.2, Python 3.12, CMake Release libraries
and probe `-O2`, CPU pinned to logical index 2. Two independent 12-seed
cohorts (711 and 27731), 10 fixture cases per seed, 240 three-way parity
comparisons (720 exact traces; each comparison matches both candidates
against the same reference), including ordinary failures. Also ran
generic A/B mode on YAML and parity-gate self-tests under `python -O`.

- **TOML #278:** the interleaved table fixture's fixed arena usage was
  6,478,568 → 6,216,680 B (−261,888 B). At the measured in-between
  budget (6,347,624 B), the older revision refused; the two newer revisions
  both returned the exact reference trace. The no-plan control did not
  change working-area use. CPU win was not the acceptance criterion.
- **YAML #279:** the large repeated case used **5.84%** and **4.72%** less
  median paired warm CPU vs the immediately preceding revision. Its arena
  use did not change. These are example-specific numbers, not a claim
  about all YAML or actual hardware cache misses.
- **JSON control:** current vs old small-case CPU medians straddled zero
  (−0.57% / +1.23%). Intermediate step medians differed by about +3% to
  +4% although those commits did not change the JSON source and the probe's
  major JSON function addresses were identical. Keep the full controls
  visible; do not attribute this variation to a code change based on
  these samples alone.

`results/` and `holdout/` contain raw paired readings and the budget
checks. No production changes in this branch.
