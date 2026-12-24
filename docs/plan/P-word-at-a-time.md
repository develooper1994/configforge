# Word at a time before SIMD

**Superseded in part, 2026-11-19.** The word-at-a-time and SIMD code is
now a library of its own, `lanes` (docs/plan/A-architecture.md, D-101),
whose interface and scalar reference come in 1.8.0 (A-2). P-2 and P-3
are rewritten on it before they open (2.4.0): P-2's primitives become
the library's `swar32` and `swar64` backends rather than
`lib/serialize/src/swar.h`, and P-3's scans are the few functions of
`lib/text/` (D-102). P-1 and the rules below stand.

The Roadmap's "Large files, and SIMD as an option" orders the work:
measure, then a portable word-at-a-time (SWAR) path in C89 for every
target, then SIMD behind `CF_WITH_SIMD`. These three cards are the first
two steps; SIMD is a card of its own, written after P-3 says what SWAR
left on the table. Each card is the loop's unit (`docs/Plan.md`, "The
loop"). **They come after everything else in the plan**: optimization
starts only when every other card is done (the maintainer, 2026-11-17),
so it measures the code as it will stay. **P-1 alone may come
earlier**: it changes only `bench/`, and its instruction-count baseline
then shows what the MISRA work (`docs/Compliance.md`) costs or saves as
it rewrites the sources. P-2 is done (e0c0904); P-3 waits for 2.4.0 (below); the rest waits for that work to end, or
the tuned loops are written twice. A scan whose cost grows faster than
its input is not optimization but a fault, and is fixed when found.

**In waves, each opened by a profile.** Optimization goes in waves,
and every wave starts by profiling again, since the last one moved
where the time is:

1. **Profile every part** (P-1): time per function (`perf` on Linux,
   the Visual Studio profiler or WPA on Windows, `callgrind` for exact
   counts), memory and allocations (`massif` or `heaptrack`), and cache
   misses (`perf stat`), per format and per stage - reading the bytes,
   the lexer, the parser's events, the flattener, the key space, the
   report. What each part does inside is written down before anything
   changes.
2. **Make the code optimizable** (P-3's first step, above).
3. **The compiler, the C library and build options** (P-3's forms a
   and b; LTO and PGO).
4. **Algorithm**: tables, fewer copies and allocations.
5. **Word at a time** (P-2, P-3's form c).
6. **SIMD**, behind `CF_WITH_SIMD`.
7. **Threads**, for documents that can be split.

A wave that finds nothing worth keeping ends with its profile written
down, and the next wave starts from it. Cards for waves 4, 6 and 7 are
written when the wave before them ends.

The rules every card here keeps:

* **The scalar loop stays, and is the reference.** A SWAR routine is
  never the only implementation of a scan: the byte loop it replaces is
  kept beside it, as lanes' scalar table, and the tests run both. The
  MISRA profile builds with `CF_LANES_BACKENDS=scalar`: the `memcpy` word read is
  a finding there (`docs/Compliance.md`, "Where the standards
  disagree"), and a second path is a second thing to show right.
* **C89 only.** Words are `unsigned long` (at least 32 bits; 64 where it
  is), read with `memcpy` from a byte pointer, never through a cast
  pointer: no alignment or strict-aliasing assumption, no
  `__builtin_*`, no `uint64_t`. Endianness never matters: a routine
  finds whether a word holds a byte of interest, then the byte loop
  finds which.
* **No byte past the end is read.** The tail shorter than a word is
  done by the byte loop; a word read never crosses `end`.
* **Nothing is changed without a number.** P-3 touches only the scans
  P-1 shows to cost, and keeps a change only if the benchmark moves.
* **A slow result is not a verdict until the code could be fast.** A
  scan written as a chain of dependent branches cannot be vectorized
  by the compiler, by SWAR or by SIMD, and measuring it that way only
  shows its shape. Before a form is judged, the loop is restated so an
  optimizer can work on it: data and control separated (classify bytes
  first, act on the classes after), no early exit buried in the body,
  the hot state in locals, and the input read as a contiguous span.
  That restatement is a change of its own, measured on its own, and
  kept if it does not slow the scalar build.
* **The compiler and the C library come first.** The baseline is the
  byte loop as the release build compiles it (`-O2`, the generic
  target, as the packages ship), and a scan is first tried in two
  cheaper forms: written so the compiler can vectorize it (checked with
  `-fopt-info-vec` / `-Rpass=loop-vectorize`, not assumed: early-exit
  searches mostly are not), and as a call to the C library's own search
  (`memchr`, `strcspn`), which glibc, musl and the MSVC CRT already
  vectorize. SWAR is kept only where it beats the best of those by the
  margin P-3 sets; SIMD later is held to the same rule against SWAR.
  `-O3` and `-march=native` are measured for the record, never relied
  on: a shipped library cannot assume them.

---

<a id="p-3"></a>
## P-3 - The readers' scans on lanes' four kept operations, kept only where they win

* **id**: P-3
* **goal**: the readers' hottest scans (JSON and TOML strings, YAML's quoted and plain scalars and its key look-ahead, the UTF-8 check, the line end) take their runs of ordinary bytes through the operations P-2 kept a word at a time (`find_byte`, `find_lt`, `ascii_run`), and each change stays only where the readers' own benchmark cell shows it paying, with GCC and with Clang.
* **why**: P-2 (e0c0904) measured lanes' word backend alone: `find_byte`, `find_lt`, `ascii_run` and `count_byte` won by 1.4 to 7 times (`docs/Performance.md:296-328`), but no reader calls lanes yet: the one caller, `cf_text_utf8_valid`, takes the scalar table (`lib/text/src/utf8.c:58-60`). P-1's profile puts four fifths of JSON and TOML in the string scan and three fifths of YAML in the quoted scan and the key test (`docs/Performance.md:237-247`). The Roadmap's "The vector library carried further" (`docs/Roadmap.md:1207-1216`) puts this step before SSE2 and NEON, and D-102 (`docs/plan/A-architecture.md:207-209`) says P-3's scans call lanes.
* **needs**: P-2 (landed, e0c0904); the program's choice of backend, `cf_builder_lanes` (2.4.0, D-101), which no card carries yet; a 2.4.0 card has to add it before this one starts (D-250)
* **size**: large (eight scans, one commit each)
* **version**: 2.4.0
* **status**: done (786c5fdd)
* **decided**:
  * **Where the scans live, and whose table they use (D-250, from D-101 and D-102).** Each candidate's run becomes one function in `lib/text/` that takes the table as its first argument, `const lanes_ops* ops`, and the readers call it: JSON's, TOML's and YAML's scans share these functions wherever their stops agree, so an optimization made once reaches every format (D-102). The table is the program's choice: `cf_builder_lanes` (2.4.0) stores it in the builder, the configuration hands it to each reader's scan state where the state is initialised (`js_scan`, `toml_scan`, `yp`), and a `lib/text/` function with no state is passed it by its caller. With no choice made, it is `lanes_scalar()`. No library code calls `lanes_best()` or detects anything (D-101: "nothing is detected or chosen behind the caller's back"), and no table is cached in a global (D-101: no global mutable state). The candidate list below names the reader lines each run is taken from; the run itself moves to `lib/text/`. With `CF_LANES_BACKENDS=scalar` (the `misra` profile) the only table is the scalar one, and the readers compute the same.
  * **Direct codec calls.** The 2.4.0 prerequisite must also provide a private per-decode entry that accepts the same caller-chosen `const lanes_ops*`. The builder path passes its table there; the existing public `cf_codec_decode` keeps its signature and scalar default. The benchmark adapter and `test_runs`, which do not use a builder, call that private entry explicitly. Pass the table through the reader state and UTF-8 validation; do not use a global or silently fall back when the requested backend is unavailable.
  * **A run, then the old loop for one byte.** Each scan keeps its byte loop as it is. Before each turn of the loop it measures the run of bytes that need nothing but copying (or skipping), takes the run whole (one capacity check, one `memcpy` when there is a destination), and the unchanged loop body then handles the byte that stopped the run. When a span exceeds the remaining destination capacity, use the original scalar handling for that span so the first failure remains on the original byte. Compare capacity-minus-one, capacity, and capacity-plus-one cases as well as short runs. A byte that stops a run only to be taken by the loop as ordinary (a tab, a `#` not after a blank, a backslash in a TOML literal string) is correct, only slower; the bench says whether it costs.
  * **Each stop kind is searched once, never again over the same bytes.** A run ends at the nearest of its stop kinds, each found by one operation: `find_byte(p, n, c)` for one byte, `find_lt(p, n, c)` for every byte below `c`, `ascii_run(p, n)` for the first byte from 0x80. Each kind's result is kept in a local, `const char* next_<kind>`, and searched again only once `p` has passed it (`p > next_<kind>`); the outermost kind is searched to the scan's end, the others to the outermost's result. Convert each returned index to a pointer relative to that search's start; an index equal to the search length denotes its bound. Searching every kind afresh at each turn re-reads the same bytes after each stop and is quadratic on a long line with many stops (a minified JSON of one line, `a:a:a:...` in YAML): a fault (this file's preamble), not a choice.
  * **The candidates, in P-1's order (largest share first), one commit each.** Lines are those of 70ad1c3.
    1. **`lib/serialize/src/json.c:193-247` `js_string`**, JSON only (`!s->json5`). Stops: the quote (outermost), `'\\'`, `find_lt(0x20)` (a control byte and `'\n'`). If the run fits (`m < cap - n` under the existing invariant), copy it with `memcpy(dst + n, s->p, m)` when `dst != NULL`. Otherwise let the unchanged byte loop report the first byte that does not fit; do not call `js_too_long` at the run start. JSON5 stays on the loop: its stops are four single bytes and no control class, which is `find_any`'s. Must improve: `json/strings-plain/4`. Must not regress: `json/strings-escape/4`, `json/mixed/4`, `json/whitespace/4`, `json/numbers-edge/4`.
    2. **`lib/serialize/src/toml.c:247-405` `toml_string`**, the single-line forms only (`!ml`), basic and literal. Stops: the quote (outermost), `'\\'` (basic only), `find_lt(0x20)`, `find_byte(0x7F)`, `ascii_run` (UTF-8 goes through the loop's `cf_text_utf8_decode`, 338-354). Use `toml_put` (218-228) once for the run only when it fits; otherwise use the unchanged byte loop to retain the first failure position. Multi-line strings stay on the loop (line breaks, line continuations, quote runs). Must improve: `toml/strings-plain/4`. Must not regress: `toml/strings-escape/4`, `toml/mixed/4`, `toml/whitespace/4`, `toml/numbers-edge/4`.
    3. **`lib/serialize/src/yamlparse.c:684-746` `yp_quoted`** (its loop; the function ends at 758). Stops: the quote (outermost), `'\\'` (double-quoted only), `find_lt(0x21)` (space, tab, line breaks and controls: the loop's blank, break and printable branches), `find_byte(0x7F)`. Bytes from 0x80 are printable to `yp_printable` (122-124) and so are run bytes. With the existing `k < y->cap` invariant, copy the run only if `m < y->cap - k`; otherwise let the unchanged byte loop report the first byte that does not fit. Do not refuse at the run start. Must improve: `yaml/strings-plain/4` (its strings are double-quoted: `bench/bench.c:1448-1455`). Must not regress: `yaml/strings-escape/4`, `yaml/mixed/4`, `yaml/whitespace/4`, `yaml/numbers-edge/4`.
    4. **`lib/serialize/src/yamlparse.c:972-990` `yp_peek_node`, the quoted branch** (the look-ahead of `yp_is_key`, 1036-1058, which runs at every node). Stops: the quote (outermost), `'\\'` (double only), `find_lt(0x20)` (the line breaks; a tab stops harmlessly). Nothing is copied: the run is skipped. The same cells as 3.
    5. **`lib/serialize/src/yamlparse.c:1014-1026` `yp_peek_node`, the plain branch, block context only** (`y->flow == 0`). Stops: `find_lt(0x20)` (outermost: the line end), `':'`, `'#'`. Skipped, not copied; the trim of trailing blanks at 1027-1029 is unchanged. Flow context stays on the loop (five more stop bytes: `find_any`'s). Must improve: `yaml/mixed/4` (its simple strings are plain: `bench/bench.c:1449`, `2118`). Must not regress: the other `yaml/*/4` cells.
    6. **`lib/serialize/src/yamlparse.c:498-534` `yp_plain_line`, block context only.** Stops: `find_lt(0x21)` (outermost: blanks and the line end, which the loop's blank branch and `yp_plain_stop`, 481-495, judge), `':'`, `find_byte(0x7F)`. The run is copied as in 3. A `'#'` inside a run is content (a comment needs a blank before it, and a blank ends the run). Must improve: `yaml/mixed/4`. Must not regress: the other `yaml/*/4` cells.
    7. **`lib/text/src/utf8.c:58-60` `cf_text_utf8_valid`**, under every text document (`cf_encoding_check` from `cf_codec_decode`, `lib/serialize/src/codec.c:279-290`) and every CBOR text string (`cf_text_is_utf8`, `lib/serialize/src/blob.c:38-40`, `cbor.c:225`). The body becomes a loop: `i += ops->ascii_run(p + i, n - i)`; at a byte from 0x80, `k = cf_text_utf8_decode(p + i, p + n, &cp)` (`utf8.c:15-56`: RFC 3629's rules, as `scalar_utf8_valid`'s: no overlong form, no surrogate, nothing above U+10FFFF, a cut sequence not in the prefix); `k == 0` ends it, else `i += k`. `utf8_valid`'s own word body stays out (P-2: it loses on non-ASCII). The comment at `lib/text/include/configforge/cf_text.h:133` then says "ASCII runs through the supplied table's ascii_run". Must improve: `cbor/strings-plain/4`. Must not regress: every gated cell, and the `strings-utf8` documents of JSON and CBOR (not in the quick scope: measured by hand, step 4d).
    8. **`lib/text/src/space.c:31-36` `cf_text_eol`**, rules `CF_NL_LF` only (`find_byte('\n')`). `CF_NL_ANY` keeps the scalar loop: independent searches for CR and LF can repeatedly cross a line's boundary on documents using only the other terminator. Revisit it only with a single scan that stops at the first of CR or LF, preserving the scalar CRLF boundary and proving linear total work for LF, CRLF, lone CR and mixed input. `CF_NL_TOML` and `CF_NL_JSON5` also stay on the loop (`cf_text_break`'s two- and three-byte forms, 10-29). Callers: INI's comments and values (`lib/serialize/src/ini.c:335`, `375`, `406`), `.properties` (`properties.c:57`), YAML's line end (`yamlparse.c:213`), comments (`space.c:72`, `145`). Must improve: `ini/strings-plain/4`. Must not regress: `ini/mixed/4`, `ini/whitespace/4`, every `yaml/*/4`.
  * **Measured, and the rule that keeps a change.** Instructions, not time: `scripts/bench/run.py --scope quick` counts each 4 MiB cell under callgrind (`scripts/bench/run.py:124-141`), the cells bench-gate gates (`.github/workflows/ci.yml:555-580`; `scripts/bench/gate.py` fails above +10%). A change is kept when its "must improve" cell has at least 5% fewer instructions than the state before it, with GCC and with Clang (Release, `-O2`), and no "must not regress" cell has more than 1% more with either. Otherwise it is reverted (`git revert` of its commit, so the numbers stay in the history). A change that wins with one compiler and loses with the other is reverted. MSVC is judged only by CI staying green: there is no instruction count for it here.
  * **The commit message** of each change carries its table: each named cell, before and after, GCC and Clang, instructions and percent. A revert carries the same table.
  * **Tests.** A new `lib/serialize/tests/test_runs.c`, added to `cf_unit_tests(test_holds test_text_escape test_runs)` (`lib/serialize/tests/CMakeLists.txt:6`), C89, with a capturing `cf_doc_sink` of its own (the `nul_*` sink of `test_text_escape.c:717-760` throws the value away). Pin the unchanged scalar implementation's event stream, values, and exact rejection diagnostics before the candidate is applied; do not compute the oracle from the new scanner. For a byte-class stop exercise every member, not just a representative. For candidates 1 to 6 and 8, a loop puts each stop byte of the scan at every offset 0 to 19 of a run of 0 to 19 ASCII letters (more than two 8-byte words, and both tails), decodes it, and compares against the pinned scalar fixture: the value's text, or the refusal message with its `line:col` (as `read_doc`, `test_text_escape.c:764-787`, reads it). For candidate 7, `cf_text_utf8_valid` against `lanes_scalar()->utf8_valid` over every valid and invalid 1- to 4-byte sequence of `lib/text/tests/test_text.c:66-75` at every offset 0 to 19 of ASCII padding. The YAML cases use the same `#if !CF_YAML_LIBYAML && !CF_YAML_LIBFYAML` guard as `test_text_escape` (`test_text_escape.c:811`); give `test_runs` the same backend-specific target compile definitions, so these built-in cases do not run on libyaml/libfyaml. In one build containing both backends, drive the same oracle with explicit scalar and word (SWAR) tables and compare values and diagnostics. Check that each candidate calls the expected table through a test-only counting wrapper; also check that the unchanged public entry selects scalar. A scalar-only build checks the default and an explicit refusal of an unavailable word backend, not word coverage.
  * **Stays out**: SIMD (the maintainer's `CF_WITH_SIMD` decision, `docs/Roadmap.md:1231-1235`); the word bodies of `find_any` and `utf8_valid`, kept scalar by P-2 (`lib/lanes/src/swar.c:67-72`), and with them every scan of four or more single stop bytes (JSON5 strings, YAML flow plains, `text_block_comment`); caching a set's shape in `lanes_set` (A-2's struct, the maintainer's); `count_byte`, which no reader scan matches (a line count needs the last break's address for `cf_text_track_line`, not a count); YAML's own word scan of comments (`yamlparse.c:126-172`, `yp_word_odd`), already a word at a time: moving it onto lanes removes a duplication rather than winning instructions, and is written down in `docs/Performance.md` for the next card; any change to `lib/lanes/`.
* **files**: `lib/serialize/tests/test_runs.c` (new), `lib/text/src/runs.c` (new: the shared runs, D-250), `lib/serialize/tests/CMakeLists.txt`, `lib/serialize/src/json.c`, `lib/serialize/src/toml.c`, `lib/serialize/src/yamlparse.c`, `lib/text/src/utf8.c`, `lib/text/include/configforge/cf_text.h`, `lib/text/src/space.c`; last: `bench/baseline/instructions.json` (from CI's artifact), `docs/Performance.md`, `CHANGELOG.md`, `docs/Roadmap.md`, `docs/Codemap.md` and `docs/API.md` (generated).
* **steps**:
  1. `git switch work/P-3` (cut from `main` at 70ad1c3 or later).
  2. Write `test_runs.c` for all eight candidates. It passes on the unchanged readers: it pins what they compute now, and is the oracle for every change. Run it in the default build and in `cmake -S . -B build-p3-scalar -DCF_LANES_BACKENDS=scalar`.
  3. Wire `bench/compare/adapters/configforge.cpp`, `cfb_compare` and the benchmark runner to accept and propagate the new explicit `--cf-backend scalar|word` option before collection, using the private per-decode entry; keep rival adapters unchanged. Record the effective backend in each ConfigForge result, verify the dispatch with a separate untimed test, and stop if the word path is not exercised on its designated corpus. Collect separate scalar and word baselines from the same inputs and compare each backend only with its matching baseline. On Linux (WSL if applicable, with the checkout off `/mnt`), configure all build directories from that same checkout and verify the staged source revision and adapter archive for each measured cell. Every runner used for ConfigForge measurements, including `cf_bench` if a recorded cell uses it, must surface the effective backend; do not accept unlabeled default-path results. The baseline, from the unchanged tree, once per compiler: `cf_bench` and `bench/compare` built as bench-gate builds them (`ci.yml:563-571`), the second also with `-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++` into `build-cfb-clang`; then `python3 scripts/bench/run.py --scope quick --build <build-cfb|build-cfb-clang> --cfbench build-bench/bench/cf_bench --cf-backend "$backend" --docs "$HOME/p3-docs" --out "p3-${compiler}-${backend}-0.json"` for each compiler and backend.
  4. Per candidate k, in the order above:
     a. Make the change as decided.
     b. **Check that the oracle detects behavioral changes.** In isolated test-only checks, alter one expected text/event/diagnostic or UTF-8 verdict for each scan category and verify its comparison fails. Restore the oracle before testing the candidate. Never treat deliberate differences as a performance result.
     c. Run `test_runs` with both explicit tables and in the scalar-only build as specified above.
     d. Rebuild the adapter archive in a fresh build directory for this candidate. Run the step-3 command for each compiler and backend into `p3-${compiler}-${backend}-${k}.json` and compare with the last kept state j. Match count-mode 4 MiB ConfigForge cells by `(backend, format, doc)`, requiring the declared backend to match the requested one; reject missing, unexpected or duplicate cells rather than comparing their intersection. For candidate 7, also run the two UTF-8 documents before and after, for each backend and compiler: `valgrind --tool=callgrind --collect-atstart=no --toggle-collect=cfb_cell --callgrind-out-file="$out" "$build/cfb_compare" --lib configforge --cf-backend "$backend" --doc "$doc" --mode count`. Use separately named outputs, confirm the emitted effective backend, and compare the `summary:` instruction counts only within the same backend and input.
     e. Stage the candidate and its tests first, then verify that the index contains the intended files: `SOURCE=index` checks the staged tree. `cmake -DMODE=quick -DEXTRA="conformance;fuzz" -DFUZZ_SECONDS=60 -DSOURCE=index -DJOBS=3 -DWORK=$HOME/cfv -P scripts/verify.cmake`: yaml-test-suite, JSONTestSuite and toml-test against `tests/conformance/floor.txt`, and libFuzzer a minute on each reader.
     f. Commit with its table; or, by the rule, commit and revert. Push after each.
  5. `docs/Performance.md`: a part "The readers on lanes (P-3)" after P-2's, one row a candidate (cell, GCC and Clang before and after, kept or reverted), and the line on `yp_word_odd`. `CHANGELOG.md`: one "Changed" entry under the open version for the kept scans. `docs/Roadmap.md:1207-1216`: P-3 done, SSE2 and NEON next.
  6. `python scripts/work/work.py format`; `cmake -P scripts/generate/codemap.cmake` and `cmake -P scripts/generate/apiref.cmake` on Linux, last; ACCEPT.
  7. After CI is green: bench-gate prints "N% fewer instructions than the baseline" for the cells that moved. Write the baseline from that run's `bench-quick` artifact, `python3 scripts/bench/gate.py --write bench-quick.json`, never from a laptop (`gate.py`'s docstring), and commit it.
* **accept**: ACCEPT-LINUX, with step 4e passing for the last state; ACCEPT-WINDOWS; ACCEPT-CI, bench-gate included; `ctest -R test_runs` exit 0 with scalar and word in the same build and with the scalar-only profile; every recorded performance cell names its effective backend.
* **stop if**: a candidate cannot be made without changing what a reader returns (a `test_runs` case, a conformance case or a fuzzer finding moves): revert it, write the input under notes and go on to the next; no candidate keeps its change: close P-3 with the table in `docs/Performance.md` and no code change, and say there what the SSE2 and NEON card should look at instead; the worker passes ~60 turns: stop at a pushed commit, and the candidates not done become P-3b.
* **notes**:
  * Built otherwise than planned (D-258): the scans are word loops of `lib/text/`, called directly; no `cf_builder_lanes`, no table. Candidates 1 to 6 had been built before under L-33; 7, the UTF-8 check, is a word loop with a sequence's length beside it; 8, the end of a line, stays (`memchr` already for INI, a byte loop for the rare comment). The table is in docs/Performance.md.
  * **Waits for 2.4.0** (organiser, 2026-11-25, from the cold read). The two conflicts it named, D-101's caller choice and D-102's scans in `lib/text/`, were settled for the decisions on 2026-12-13 (D-250, the maintainer's "Önerilerle devam"); the "decided" part above now follows both. What remains of the rewrite is the cold read's other findings below, fixed when the card is carried.
  * **What the cold read found** (two readers who did not write the card; to fix in the 2.4.0 rewrite):
    * P-3 step 4d (measuring each candidate) and step 3, citing ci.yml:563-571 for how bench-gate builds build-cfb: bench/compare/CMakeLists.txt:69-96 configures and builds ConfigForge into build-cfb/configforge only at configure time, and only `if(NOT EXISTS "${cf_bin}/libconfigforge_serialize.a")`. Line 189 imports it as a prebuilt library. CI always starts from a fresh tree, so the cited build works there. On the worker's machine, rebuilding build-cfb (or build-cfb-clang) after a candidate's change leaves the old library in place, so every after-change count would measure the unchanged readers. The step needs a fresh build dir per measurement, or the build-cfb/configforge library removed or rebuilt.
    * P-3 decided "Tests": the guard `#if !CF_YAML_LIBYAML && !CF_YAML_LIBFYAML` cited at test_text_escape.c:811, together with lib/serialize/tests/CMakeLists.txt:6: The two macros are set per target, for test_text_escape only (lib/serialize/tests/CMakeLists.txt:9-14). If test_runs is only added to `cf_unit_tests(...)` at line 6, as the card says, it never sees them. Its guard is then always true, and its YAML cases run against libyaml or libfyaml builds. The card has to add test_runs to those two target_compile_definitions blocks, or the cited guard does not hold for the new file.
    * Candidates 1, 2, 3 and 6: the one-check run copy, citing json.c:225-228 (js_too_long), toml.c:218-228 (toml_put) and yamlparse.c:436-442 (yp_put): The per-byte checks report at the current pointer: js_too_long uses js_fail(s, s->p, ...) (json.c:103-105), toml_put uses toml_fail(s, s->p, ...) (toml.c:221), and yp_put uses yp_fail(y, ...) at y->p. In today's loop that pointer is at the byte that does not fit. If the whole run is checked before s->p or y->p moves, the refusal names the run's first byte instead, so its line:col changes. JSON keys hit this cap in practice: they go into scratch[CF_KEY_MAX] (json.c:48). So 'the same check, for m bytes' does not compute what the reader computes now, and the card's own stop-if rule would fire. test_runs (runs of 0 to 19 bytes, below CF_KEY_MAX) would not catch it.
    * Candidate 3: `yamlparse.c:684-746 yp_quoted (its loop; the function ends at 758)`: The function starts at 684, but its loop is `for (;;)` at 692 to 748. Line 746 is inside the final yp_put block, and 747 (`++y->p;`) and 748 (the loop's closing brace) are left out.
    * Candidate 5: "the trim of trailing blanks at 1027-1029 is unchanged" (yamlparse.c): The plain branch's while loop closes at 1027. The trim `while (q > y->p && yp_blank(q[-1])) --q;` is at 1028-1030.
    * Candidate 7 tests: "every valid and invalid 1- to 4-byte sequence of lib/text/tests/test_text.c:66-75": Lines 66-75 are test_valid's eight checks: empty, ASCII, one 2-byte letter, a cut 2-byte sequence, a surrogate, an overlong 2-byte form, U+10FFFF, and past U+10FFFF. There is no valid 3-byte sequence, no cut 3- or 4-byte sequence and no bad continuation byte. Those cut and bad-continuation cases are the decoder's tests at test_text.c:55-61. 'Every ... 1- to 4-byte sequence' is not what 66-75 holds.
    * Candidate 8 callers: "INI's comments and values (lib/serialize/src/ini.c:335, 375, 406)": Line 335 is a comment (`#` or `;`) and 406 is a value. Line 375 is neither: it skips the rest of the line after a section header (it follows the 'trailing text after a section header' check).
    * "Measured" rule: "`scripts/bench/run.py --scope quick` counts each 4 MiB cell under callgrind (scripts/bench/run.py:124-141)": Lines 124-141 are `instructions()`, which runs callgrind on one document. Choosing the quick scope's 4 MiB count cells (QUICK_DOCS, size 4, mode count) happens in run_cells at 157-174.
    * docs/plan/P-word-at-a-time.md:117 and :122 (steps 3 and 4d) vs bench/compare/CMakeLists.txt:69-95: bench/compare configures and builds ConfigForge into build-cfb/configforge only `if(NOT EXISTS .../libconfigforge_serialize.a)`, at configure time. After a candidate's change, `cmake --build build-cfb --target cfb_compare` (or re-running run.py with --build build-cfb) links the old library, so step 4d measures the unchanged readers, sees no gain, and the rule reverts a change that may win. The card never says how to rebuild between candidates (e.g. `cmake --build build-cfb/configforge --target configforge_serialize`, then cfb_compare, for both build-cfb and build-cfb-clang, or a fresh build dir per state).
    * docs/plan/P-word-at-a-time.md:101-103 (candidates 1, 2, 3: the run copied after one capacity check): js_too_long (json.c:103-105), toml_put/toml_fail (toml.c:218-228) and yp_fail all report the error at s->p / y->p. The per-byte loop fails with p on the first byte that does not fit. A whole-run check made before p moves fails with p at the run's start, so the refusal's line:col changes. JSON and TOML keys are read into scratch[CF_KEY_MAX] / names[CF_KEY_MAX] (json.c:572), so a key longer than CF_KEY_MAX gets there easily. The card does not say whether p moves to the byte that overflows before the failure (to keep the old position) or whether the position may change. test_runs (runs of at most 19 letters), conformance and fuzz never test it, so the change would go in silently, against the card's own 'stop if' (:129).
    * docs/plan/P-word-at-a-time.md:108 (candidate 8, CF_NL_ANY): `find_byte('\n')` first, then '\r' over the bytes before it, is not bounded by the line. On a document whose lines end in a lone CR (valid for CF_NL_ANY: YAML, .properties; N-20 just made lone CR matter in YAML comments), every call scans for '\n' to the end of the document. yp_line_rest (yamlparse.c:213) runs once per value line and properties.c:57 once per line, so this is O(lines x size): the quadratic fault the card itself rules out at :99. 'One call is one line' holds only for LF input. The card needs a bound, for example search '\r' first and '\n' only up to it, or keep CF_NL_ANY on the loop.
    * docs/plan/P-word-at-a-time.md:111 vs lib/serialize/tests/CMakeLists.txt:6-14: The YAML cases are to be guarded by `#if !CF_YAML_LIBYAML && !CF_YAML_LIBFYAML`, but CMakeLists.txt passes CF_YAML_LIBYAML=1 / CF_YAML_LIBFYAML=1 to test_text_escape only (target_compile_definitions at :9-14). The card adds test_runs to cf_unit_tests and nothing else. In a libyaml or libfyaml build the macros are undefined, the guard is true, and the built-in parser's expectations run against libyaml. The card should also add the same two target_compile_definitions for test_runs (CMakeLists.txt is already in its file list).
    * docs/plan/P-word-at-a-time.md:111 ('compares with what the case computes') and :116: The oracle is never chosen. One reading: the test derives each expected value and refusal (message and line:col) from its own model of each reader, per stop byte and format (for example, what TOML says at 0x7F, YAML at a tab inside a quoted run, a key look-ahead that ends on a break). The other: it pins what the unchanged reader returns (step 2's 'pins what they compute now'). The card also does not say whether 'each stop byte' of a class stop (find_lt(0x20), find_lt(0x21)) means all 32 or 33 bytes or one representative. A middle-tier worker has to make these choices.
    * docs/plan/P-word-at-a-time.md:93, :97 vs docs/plan/A-architecture.md:207-209 (D-102): D-102 says P-3's scans become 'the few functions in lib/text/', so that one optimization reaches every format. The card instead puts lanes calls inline in json.c, toml.c and yamlparse.c, with per-reader next_<kind> locals and the table kept in each reader's scan state. Only candidates 7 and 8 live in lib/text. The card cites D-102 as backing it, but this is the layering D-102 decided against. Either the card or the decision has to change, and that is the maintainer's call. Settled: D-250.
    * docs/plan/P-word-at-a-time.md:97 vs docs/plan/A-architecture.md:149-156, 176-180 (D-101): D-101: 'The program asks for one and keeps it ... Nothing is detected or chosen behind the caller's back', and 'In 1.8.0 the readers call text and numeric, which call lanes_scalar() only ... 2.4.0 adds the other backends and the program's choice, cf_builder_lanes'. In the card, the readers and lib/text call lanes_best() themselves, so the library chooses the backend for the program, before the program-choice API D-101 schedules exists. The card only checks D-101 against 'no global mutable state'. It does not say whether this goes ahead of cf_builder_lanes or how it connects to it later (and from SSE2 on, lanes_best() in cf_text_eol would detect once per line). Settled: D-250.
    * docs/plan/P-word-at-a-time.md:123 (step 4e) vs scripts/verify.cmake:5, 21, 278-284: SOURCE=index verifies what is staged, in a copy. Step 4e runs before step 4f's commit, and nothing says to `git add` the change first, so verify checks the last committed state, not candidate k.
    * docs/plan/P-word-at-a-time.md:117-124 (steps 3-4, 'WSL, a copy off /mnt'): The baseline is built from a Linux copy of the tree. The card does not say where the edits are made, or how each candidate's change gets into that copy before 4c-4e (and into the clang and scalar build directories). A worker editing the Windows worktree would bench a stale copy.
    * docs/plan/P-word-at-a-time.md:120 (step 4b, 'make the run one byte longer (m + 1)'): Candidate 7 (`i += ascii_run(...)`) and candidate 8 (one find_byte, no run length m) have no `m`. Candidates 4 and 5 skip a run rather than copy one. The card does not say which deliberate fault proves those four tests can fail.
    * docs/plan/P-word-at-a-time.md:99 ('const char* next_<kind>', 'p > next_<kind>') vs lib/lanes/include/lanes/lanes.h:109-112 and :82-98: The lanes operations take `const unsigned char*` and return an index, or n when nothing is found, not a pointer. The card does not state the conversion (next = p + op((const unsigned char*)p, bound - p, c)). It also does not state that 'not found' becomes the bound, which is why the `p > next_<kind>` re-search rule works for inner kinds bounded by the outermost result. Small, but it is the exact place an off-by-one would make test_runs fail.


### EPYC evidence and integration order (14 December 2026)

This is an update to the existing P-3 plan, not a new card, release
prerequisite, or change to its 2.4.0 dependency. The
[measured scratch build and replay](https://github.com/develooper1994/configforge/tree/582e62c12bc0d4bcf8ca6305f14e6acfd870dc8d/evidence/2.1.0/epyc-codec)
used GCC 14.2 on EPYC 9V74. On two real JSON inputs the 256-bit
prefix scan plus the SWAR ASCII prefix reduced median user CPU by 41%
and 23% (elapsed time by 36% and 20%) versus the same native scalar
baseline. A full-block-only scan regressed the real presets and
escape-heavy inputs, the 512-bit trial did not win, and the small
archive gave no clear gain. These are warm, repeated codec operations
on one host, not cold CLI startup, ARM, or a release build.

1. **Pin the behavior and baseline.** Use the unchanged scalar reader as
   the oracle. Compare stdout, values, and the first refusal, including
   code and location. Cover JSON5 fallback, short and long strings,
   escapes, mixed UTF-8, size/capacity limits, and buffer tails.
2. **Take the least expensive improvement first.** Compare bulk scalar
   span handling with portable SWAR; measure string scanning and UTF-8
   validation separately before combining them. Keep bounds and exact
   diagnostics, avoid re-scanning the same span, and profile whitespace
   separately once strings improve.
3. **Add optional vectors only through the existing architecture.**
   Resolve D-101 caller selection and D-102 text-layer ownership before
   connecting backends. Start with the portable reference retained and
   the 256-bit x86 candidate only where supported; compare native AArch64
   NEON separately. The experiment's `-march=native` build is not a
   portable AVX2 binary. Do not change default SIMD settings, C89/MISRA
   scalar behavior, the SDK ABI, or embedded support.
4. **Accept each change on measured results, not vector width.** Run
   pinned baseline and candidate with GCC and Clang, supported native
   targets, real hold-out inputs, the existing gated cells, and both
   warm parsing and cold CLI runs. Record CPU, elapsed time, peak RAM,
   text/stripped size, and stack impact on constrained targets. Keep
   only repeatable end-to-end gains without a correctness regression
   or an unexplained resource regression. Do not change existing
   thresholds to rescue an experiment. Keep 2.1.0 independent.


Follow-up on the same EPYC: the [one-copy JSON trial](https://github.com/develooper1994/configforge/tree/447420a468b863944275d00ece51306b6ad190c9/evidence/2.1.0/epyc-profile-followup) removed the redundant replay after measuring an already validated unescaped strict string, retaining the same NUL-terminated sink storage. Presets took 18–24% less CPU over the previous optimized baseline in two rounds. Promote this to a portable candidate for the P-3 matrix before spending another SIMD tier; leave the whitespace vector scratch variant out unless representative real files justify it. No speed gain is assumed for other formats. Preserve exact escapes, long string capacity and refusal semantics.


#### Performance delivery order

The backend-selection prerequisite is 2.4.0; D-250 keeps P-3 at 2.7.0.
Use the full matrix to decide which improvements to deliver, not merely
report the experiments. First candidate:
strict JSON's measured one-copy path, with portable correctness and
error parity. Then qualify existing SWAR and the measured 256-bit
JSON prefix independently; ship an ISA backend only after native and
fallback acceptance. Keep the existing one-process argv batch as the
baseline for tiny documents; the bounded native manifest is a candidate,
not a claim that existing batch behavior is new. Report what ships and
on which targets. Do not include the rejected full-block/always-vector
whitespace variants, unsupported platform measurements, or PGO by
association. Keep the 2.1.0 candidate and release gates unchanged;
its existing TOML preparation improvement is already separate.
The [algorithm research and proposed span pipeline](P-processing-research.md)
is a later experimental track, not a 2.4.0 commitment.

#### Build and runtime controls (proposed acceptance contract)

Build-time inclusion, CPU probing, and a caller's choice are independent.
These names describe the proposed interface; they do not claim the
current 2.1.0 build implements it.

| Control | Proposed behavior |
| --- | --- |
| `CF_LANES_BACKENDS=scalar\|c89\|all` | Retain the existing build umbrella: scalar only; scalar and portable SWAR; or all eligible, enabled backends. Restrict SIMD further via the planned `CF_WITH_SIMD` and an explicit backend allowlist. An explicitly requested backend unsupported by the target/compiler is a configure error; auto-discovery may omit it and must report why. |
| `CF_LANES_RUNTIME_DISPATCH=ON\|OFF` | Independent build switch. ON makes caller-opted runtime selection available. OFF omits feature probes, automatic selection and runtime switching from the build; there is no startup scan, environment override, or per-document detection. Preserve any existing public ABI with explicit unavailable responses where necessary, not by silently accepting a request. |
| Fixed mode (dispatch OFF) | Use a build-selected scalar or word-width SWAR baseline for portable artifacts. A fixed SIMD artifact is an explicit, separately labeled target with a declared minimum ISA and OS register-state requirement; never the general-purpose package. Reject incompatible build combinations. |
| Runtime mode (dispatch ON) | Allow a caller to keep the scalar default, request `auto`, or request a named backend when constructing the context. Check both compiled and usable features, including OS support on x86. Explicit unavailable selections fail with a clear error; only `auto` falls back to a safe built backend. Keep one immutable selection per context and no mutable global setting. |

Resolve a backend outside the hot loop. Build SIMD code in separate,
ISA-scoped translation units; prove the generic paths stay runnable on
baseline CPUs and that LTO does not leak wider instructions into them.
Do not equate the widest available vector with the fastest method:
measure the adopted per-operation policy, keeping existing API behavior
until a compatible change is made. CI must distinguish compiled,
available on the executing CPU, and actually exercised. Cover the
scalar-only, SWAR-only, SIMD-with-dispatch, and fixed-target builds;
verify dispatch-OFF binaries contain no active probe path and test
explicit unsupported selection, automatic fallback, and parallel
contexts with different choices. Run native x86-64 and AArch64 tests
for the vectors actually exercised; do not count cross-builds or skipped
backend tests as execution. Keep scalar semantics, C89/MISRA builds,
and existing release acceptance intact.


#### More than JSON, and a separate path for tiny documents

The shared primitives belong below the codecs, but qualification is per
format and per workload. Start with TOML basic/literal strings and
whitespace, built-in YAML quoted/plain scans, INI and Java Properties line
and delimiter scans, JSON5-specific stops, and CBOR text validation and
byte spans. Keep TOML multiline handling, YAML alternate parsers, and
JSON5 on their reference paths until each has its own evidence. XML and
CSV can join where the active build actually has a reader and a measured
scan; document unsupported operations rather than extrapolating.
Preserve output values, encoding and error locations; test comments,
escapes, CRLF and UTF-8 where relevant, and preserve typed CBOR and field
bounds. No change is accepted merely because another format sped up.

Treat many tiny documents as a distinct benchmark: per-file I/O,
allocations, dispatch and process startup can dominate. The
[700-document pilot](https://github.com/develooper1994/configforge/tree/f0c0ebe3c3a59818844f82d792b66517ce6fc342/evidence/2.1.0/small-document-batches)
covered seven formats and verified that the existing one-command batch
beats one process per file (3.63 ms versus 989.57 ms, warm local test).
A Linux regular-file size-hint prototype did not improve the single
batch; do not carry it forward on these numbers. For inventories that
would exceed argv limits, prototype a bounded NUL-delimited manifest mode
inside the existing executable (no helper subprocess in the product).
Keep input order and per-file diagnostics, explicit limits and partial
completion semantics; do not retain document content across records.
Use scalar/portable SWAR for short spans unless target-specific
end-to-end evidence favors SIMD. Measure warm and cold storage, mixed
small files and large single files separately, recording CPU, elapsed,
peak memory and code size. This remains outside 2.1.0.


#### Evidence and performance history

A backend name in a timed row does not prove that a word or vector loop
ran. Require a separate correctness and execution audit for the exact
operation and case, then measure without audit instrumentation.
A backend that was only built, unavailable on the runner, or reached a
scalar fallback must not be plotted as executed SIMD. The
[SWAR ASCII receipt pilot](https://github.com/develooper1994/configforge/tree/a287e5d742577c7c5e9be623cfd547f8cac223c6/evidence/2.1.0/lanes-history-preview)
checks the executed word-loop line and includes a scalar-only negative
control; it does not prove production codec dispatch.

Keep raw paired repeats, distribution, input identity, exact product and
benchmark revisions, compiler and flags, machine/runner cohort, and
requested, available and observed backend status. Compare only like
cohorts and separate cold I/O, warm parsing, and operation-level series.
Store validated records alongside the existing `bench-history`, not in
a second permanent store. The first-party CI writer must verify run and
artifact provenance and append data by run/attempt, never implicitly
replace a baseline. Start with an informational dashboard and validate
runner variance before making a release gate. Treat differing answers
as failure, not an informational speed row (see #257).


#### Multi-stage correctness, performance and resource matrix

None of these stages widens 2.1.0 or changes its existing gates.
A claim about a backend, parser or target requires the matching row;
success on a microbenchmark does not make an untested CLI or platform
green. The current preview proves one SWAR micro-operation, not this
whole matrix.

| Stage | Test or benchmark | Record |
| --- | --- | --- |
| 0. Reproducibility | Pin implementation and harness SHAs, data hashes, build options, toolchain, CPU/OS/runner and target ISA. Separate cold start, cold storage, warm filesystem and warmed in-process loops. | Input bytes, document and item counts, runner class, clock, corpus mix, cache/concurrency settings and protocol version. |
| 1. Correctness and real dispatch | Compare with the scalar oracle and approved format suites. Check decoded values, normalized output where applicable, status, diagnostic code and first error location. Exercise short/tail/unaligned input, split UTF-8, escapes, malformed or truncated input, empty files, large valid documents, memory limits and equivalent forced/default modes. Run positive and unavailable/disabled/fallback controls and concurrent contexts where supported. Audit executed paths in a separate build; do not time instrumentation. | Requested, compiled, runnable, selected and observed path per operation; assertions executed and skip reasons. Built-only is not native execution; an unproved timing is not a backend result. |
| 2. Kernel microbenchmarks | Test scan/copy/UTF-8/numeric kernels at zero, short, near word and vector boundaries, and long lengths. Vary alignment, match position, delimiters, escapes, ASCII versus multilingual text and branch density. Compare scalar bulk processing, SWAR, and permitted SIMD widths. | Time per call/byte, bytes per second, cycles, instructions, branch misses and cache misses if available. Validate outputs outside timed loops; record raw pairs. |
| 3. End-to-end workloads | Measure one tiny and one large document, many tiny mixed documents, realistic batches, and read/check/convert operations. Compare one process, startup-inclusive invocations, native batch/manifest and in-process parsing. Sweep useful sizes and concurrency, hold file ordering and result semantics fixed. Use real hold-outs and multi-format corpora separate from tuning. | Wall and user/system CPU time, documents/s and MiB/s; median and tail latency with sample count, I/O bytes/read calls, process count/syscalls where available. Separate warm and cold results; never infer cold behavior from warm caches. |
| 4. Memory and footprint | Measure allocator counters outside timing, clean single-process lifetime and batch peak, and whether memory remains after each batch; test constrained profiles and stack usage. Inspect code, executable and package sizes with unchanged stripping/link mode. | Allocation count and total bytes, peak live heap/arena, retained bytes, process peak RSS or platform equivalent, peak process-tree memory for subprocess comparisons, stack high-water or compiler frame budget (label which), binary text/data/BSS, stripped and archive bytes. Do not sum per-process peaks or treat RSS and heap as interchangeable. |
| 5. Cross-target, repeat and archive | Run baseline and candidate on the same supported runner with interleaved randomized pairs, fixed warm-up and bounded exemplars. Cover native x86-64 and AArch64 with GCC/Clang and relevant stable compiler profiles, plus supported Windows/embedded fallback where applicable. Reproduce gains on a second independent run and on held-out files. | Keep raw samples and medians/spread; label OS-specific counter protocols, and report unsupported/blocked measurements as unavailable, never zero. Store verified cohorts in existing `bench-history`; do not silently replace baselines. |

**Performance decisions.** Choose metrics, tolerances and resource budgets
before seeing candidate data for each target. Use at least 21 paired runs
for a speed decision with tight noise limits, and more or mark
inconclusive when spread is too high. Report p95 only with enough
observations to support a tail claim (at least 100 in the planned tail
suite), not from the quick check. Restart the process for peak-RSS
measurements; do not use RSS sampled after exit or a Python child's
inherited high-water mark as a codec result. Separate microbenchmarks,
allocator-instrumented runs, and realistic CLI jobs. A resource loss
needs an explicit rationale and target budget; exact correctness and
path verification are mandatory before accepting gains. Preserve
existing benchmark limits and never compensate for a regression by
quietly widening a threshold.

**CI tiers after integration.** PR: bounded correctness, forced backend
and fallback controls, a small multi-format workload and recording
smoke; no flaky wall-clock release block. Nightly: the full paired
kernel/CLI workload, larger files, RAM/peak/size, native x86-64 and
AArch64, history and trend reports. Release candidate: cold and warm
packages on supported targets, full parity and resource acceptance on
one exact product SHA, including portable/no-dispatch and relevant
embedded profiles. Stop heavy runs on budget exhaustion, keep partial
records separately, and attach failures for investigation rather than
treating a skipped benchmark as success. Report trends first; make a new
metric blocking only after repeatability is proved and the project
accepts the gate explicitly.


#### Operation inventory and actual backend status

As of the pre-2.1.0 product candidate, `lanes_built()` returns scalar
and the native-width SWAR table if compiled; CPU feature detection is
not a built SIMD implementation. `lanes_by_isa()` selects only scalar or
the compiled word table. SWAR's retained word implementations are
`find_byte`, `find_lt`, `ascii_run` and `count_byte`; distinguish
table operations that delegate to scalar, including the present
`find_any` and `utf8_valid`. The production text reader uses the
scalar UTF-8 table today. The native EPYC SIMD prototypes and the
hosted SWAR ASCII execution receipt do not establish product vector
dispatch or a native NEON result. The separate build switch for
runtime selection is still proposed.

Use a stable operation ID, its input distribution, semantic oracle,
and an explicit implementation/measurement state. Track a native result,
a cross-build, an unavailable mode, and a scalar fallback separately.
Extend the existing history instead of inventing another permanent
store. Not every row is implemented or scheduled in CI today.

| Tier | Separate operations to track |
| --- | --- |
| Primitive | Byte/set/class search, line break and whitespace runs, escaped/quote delimiters, ASCII prefix, UTF-8 prefix validation, byte counting and digits-to-value (including digits8). Test hit at start/middle/end/miss, every tail and alignment, and sparse/dense matches. |
| Token | Key and plain/escaped/multilingual string scan, unescape and copy, integer and real extraction, comments, BOM and newline tracking. Retain error offsets and numeric behavior. |
| Codec | Format detection, read/transcode, strict check, event decode, value materialization, emit and conversion. Keep format/read/write capabilities separately; test same-format and cross-format only where supported, and count lossy or refused conversions separately. |
| CLI | Cold one-file startup, warm file, ordered tiny batches, manifest candidate, large input, valid/mixed-error batches; separate filesystem/open/read overhead from decoder work. |
| Resolver | Snapshot build and merge, source/key precedence, typed lookup success/miss, bulk lookups, provenance/why, generated reports/schema, and rollback on failure. Separate build cost from query latency and memory retained by a snapshot. |
| Refresh and packaging | Unchanged source check, reload one/all sources, readers during reload, load/unload and cleanup, fixed budget exhaustion, binary text/data/stripped/pkg size, heap/peak RSS/stack. Compare hosted and constrained profiles separately. |

Acceptance toward 2.4.0: retain a smaller improvement when repeatable,
semantically equivalent and within each target's resource budget. The
20% competitor goal is a research target, not a merge threshold or a
reason to skip smaller wins. Check dispatch-off code removal, one
immutable backend selection per context, and native x86-64/AArch64
before enabling a vector in shipped builds. If a vector or optimized
operation cannot meet its semantic and resource conditions, keep scalar
as the verified fallback. Draft #258 is a JSON check optimization,
not proof of SIMD infrastructure. 2.1.0 remains independent.

---

## After P-3: what else is weighed, by the same rule

Every item below is measured against the same baseline (P-1, `-O2`)
and kept only for a number, simplest form first. P-1's profile decides
the order; none is a card until it says where the time goes.

* **Build options, not code.** Auto-vectorization is on at `-O2` from
  GCC 12 with the "very cheap" cost model and in full at `-O3` or
  `-ftree-vectorize`; LTO and PGO. Measured and documented as options a
  packager can turn on (`CF_LTO`, a PGO recipe); the code relies on none
  of them, since a shipped library is built `-O2` for a generic target.
* **Algorithm before instructions.** A 256-entry character-class table
  per lexer (portable C89, one load and one test a byte, often worth
  more than SWAR); fewer copies (a string that needs no unescaping
  pointed to in the input, not copied); fewer allocations (arena sizes
  from the input's length, D-76's rest); for a document of many MiB,
  splitting the work across threads where the format allows it (JSON
  Lines, CBOR sequences), behind `CF_SINGLE_THREADED`'s rule.
* **SIMD, behind `CF_WITH_SIMD` (off).** Intrinsics differ between
  compilers as well as processors (MSVC against GCC and Clang, and what
  each accepts without `-m` flags), so a portable layer is chosen
  rather than written per compiler: SIMDe (C, MIT, header-only; needs
  C99, which D-72 allows for an opt-in layer) is the first candidate,
  a small intrinsics layer in `lib/platform/src/` of our own the second.
  The instruction set is chosen at run time (CPUID on x86, the
  auxiliary vector on Arm), never assumed from the build machine.
  simdjson and Highway are C++ and not usable in the C core; the C++
  wrapper could use them, if a C++ user's numbers ask for it.
* **GPU: a research note, not a card.** Configuration files are KB to
  a few MiB and their parsing branches on every byte; moving them to a
  GPU costs more than it saves. GPU JSON readers exist (RAPIDS cuDF)
  and pay at GiB-sized batches of uniform records. Revisited only if a
  user brings such a load, with the threshold measured: the size at
  which transfer plus GPU parse beats the CPU path.

---

## What keeps a gain

* **A regression gate** (in place: CI `bench-gate`, P-1b, 427ec6a). Once P-1 has a baseline, CI fails a change
  that makes a format's large-document run more than 10% slower.
  Wall time on a shared runner is noise, so the gate counts
  instructions (`callgrind`, or `perf stat -e instructions`), and the
  wall-time numbers stay a report.
* **Speed is not the only number.** Every wave also reports code size
  (`.text` of the library, in the default and the `minimal` builds) and
  peak memory per MiB of input. Tables, unrolled loops and SIMD grow
  the code; on the embedded targets 1.8.0 adds to CI, growth of the
  `minimal` build is a cost, weighed against the gain, not ignored.
* **A reference point (P-1b: the comparison and its page).** P-1's benchmark also runs the same documents
  through the other libraries of the Roadmap's comparison (1.8.0), so
  "faster" means faster than something a user would otherwise pick,
  not only faster than before.
