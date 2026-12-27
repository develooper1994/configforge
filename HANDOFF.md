# Handoff

Before a push: `gate.trace` also in a build with the default options (no SQLite, no libpq), as CI's `arm64` and `evidence` jobs have it; a decision that names a test of an optional part gives its scope, `[sqlite]` or `[postgres]`. And the library by Clang without optimisation (`-DCMAKE_BUILD_TYPE=Debug`), where a function of many vector steps takes most of the stack budget: `mutation` and `infer` build so. And `clang-tidy` over `lib/` and `tools/`, whole and not its first lines, and `gate.semgrep` with the version of `scripts/buildenv/semgrep-requirements.txt` in a virtual environment: `clang` and `lint` run them, and neither is in a plain build. The newest `clang-tidy` with `--checks=clang-diagnostic-*` and `-Wall -Wextra` shows what the newest Clang refuses where the machine's own is older; `iwyu` stops at the first file unless it is built with `--keep-going`; and `--preset full -DCF_WITH_PQ=ON` is a build of its own, with its own stack sizes.

State of 2026-12-26, by Claude-Platform. Check each line against the tree and the runs
before you build on it. Delete this file in the commit that finishes its last step
(docs/Plan.md, "The loop").

## 0. Where it stopped, 2026-12-27 evening

The maintainer: put speed (P-20) off, publish what is ready, stop.

- **2.12.0**: `dev` is `78dec50b`, its full CI green; PR 387 takes it to `main`.
- **2.13.0 and 2.14.0** go out as one version, 2.14.0: PR 385 (`claude/batch-19` to `dev`), its
  full CI and the rehearsal of the release on the head that dated it. After 2.12.0 is in `main`:
  merge 385, then a release PR from `dev`.
- Tags are the maintainer's, on the merge commit in `main`: v2.11.0 is `bbe13d85`.
- Then nothing is open: P-20 is parked. What is below this section is older.

## 1. What holds

2.9.0 is released and is "Latest"; `main` and `dev` are at `ed612b1e`.

A cloud session's token may not push a tag nor delete a branch (403): Claude-Speed does
it when a line in issue 151 names it. SECURITY.md holds: what the "Security" lines of an
unreleased version are about is not explained in public before the release.

## 2. 2.10.0 is out of our hands, 2.11.0: `claude/bold-bell-vnym56`, draft PR 378 to `dev`

**Dated 2026-12-26.** 2.10.0 is in `main` as `1322e72c`; the tag `v2.10.0` on it is the
maintainer's (a session on their machine can push one, the cloud session cannot). After it is
published: the recipes (docs/Maintaining.md), bench.yml from `main`, `page.py` and `hard.py`.
GitHub deletes a branch when it is merged, `dev` too: push `dev` again from `main`'s commit.

2.11.0 is on `main` (`bbe13d85`, 2026-12-27); its tag is the maintainer's. 2.12.0 is PR 386 (`4226e996`, into
`dev`), with its full CI (run 52116586001) and its review under way.

**The order from here** (the maintainer, 2026-12-26, in place of the earlier word to stop after
2.10.0): every planned feature first, then speed, the weakest cells first. The cards, in order:
2.11.0 has all of its cards done (Q-7 CSV and TSV, Q-6 HTML, Q-1 to Q-5 SQL both ways): a code
review, the full CI and its release are left. 2.12.0 has what P-20 (speed) gained so far and is
released after it. 2.13.0's head is `bf28fd24`, reviewed in
PR 385; what follows on `claude/batch-19` is 2.14.0 and is not to go with it.
Then 2.13.0's five cards, Q-8 to Q-12 (done), then Q-13 (`UPDATE` of a database's table, done), and P-20's rest after them;
P-21-m (many cores) is parked. The work is on `claude/bold-bell-vnym56`, which holds 2.10.0,
`claude/speed-counters` up to `eafa6830` and the scans for AVX-512. What is open of
Claude-Speed's work (`work/speed-binary`) is the first step of P-20.

**How the sessions tell each other things**: by a comment on the open pull request, since that wakes
the cloud session and issue 151 does not. A session that starts writes there that it is there,
which branch it has and what it takes, before it takes anything.

Done, each with tests:

- **JSON**: numbers in one step where they fit (Lemire), escapes, white space
  and UTF-8 by words, the common separator first.
- **Loading a list of records with a contract**: 1000 records 4.05 to 2.33 ms,
  10,000 about 70 to 34 ms, peak memory 57.5 to 34 MB.
- **XML without expat**: `lib/serialize/src/xml.c` is a reader of our own, one
  pass, on by default. On the 4 MiB documents of bench/compare it is 2.5 to 11
  times as fast as it was over expat (array-huge 45 to 220 MiB/s, strings-plain
  265 to 2867, table-wide 7.7 to 66), and 1.2 to 4 times as fast as expat itself
  (the table is in D-306). Twelve million random documents gave the same events as the
  reader over expat; all that differs is letters of XML's fifth edition, which
  expat does not know. The old reader is `git show 8fa6663:lib/serialize/src/xml.c`.

- **TOML**: six shorter ways (D-307). Whole numbers, arrays and deep headers are read
  twice as fast, records by a quarter. Proven on 2.7 million random documents beside
  2.9.0's reader. bench/hard.json is still of 2.8.0: take it again with bench.yml's
  numbers before choosing the next document.

- **Escapes** of JSON, TOML and YAML by one reader (`escapes_internal.h`, D-307), and long
  strings decoded once: `strings-escape` ahead of every rival with GCC in all three.

- **Scans by vectors** (D-309): SSE2, NEON or WebAssembly's simd128 where the compiler's target has it, MSVC too (not compiled here: CI). strings-plain,
  strings-utf8, keys-prefix and whitespace of JSON 1.8 to 3.1 times as fast, XML's two
  2.3 and 2.9 times. Open: `many-tiny` of JSON read 2% slower on a loaded machine, with 5%
  fewer instructions: measure it again on a quiet one. The MISRA record (cppcheck 2.19,
  CI's) is to be taken again from CI's log for `vector_internal.h` and the three scans. NEON's speed
  is not measured. The check of UTF-8 was written again, 1.6 times as fast, for every reader.
  `JSON.parse` of Node 22 is behind our WebAssembly build but for `whitespace`, `numbers-int` and
  `array-huge`. On WebAssembly with Ubuntu 24.04's wasi-libc `unit.test_search_up` and
  `consumer.nodiscard` fail; the first does so without simd128 too, the second is about headers.

The whole suite passed after the last change, but for `gate.format.cmake` and
`gate.cmake.lint`, which fail on this machine only.

Two sessions, so that they do not meet: Claude-Speed, which has hardware counters (WSL 2 with
Ubuntu 26.04), does step 4 on `claude/speed-counters` by the list in issue 151. The cloud
session, Claude-Platform, does the rest and merges that branch here: the suite, `gate.misra`
with its records (`scripts/check/backlog.py` against dev's: a `backlog` row may not grow,
each new report is mended or gets a reason), clang-tidy 21, and old beside new on random documents.

Before a push that touches `lib/`, build the single file for Windows too, since it takes
in windows.h, whose macros (`near`, `far`, `small`) are no names for a variable:
`python3 scripts/generate/amalgamate.py . <dir>`, then `x86_64-w64-mingw32-gcc -c`.

To do, in this order:

* The audit of 2026-12-27 is worked off: the binary writers, `cf_dom`'s
  places, the claims, `test_place`. The bench's `--mode write` still has no
  binary writer.

1. The version is 2.10.0 already, with its changelog, D-306 (XML), D-307 (JSON
   and lists of records) and 2.9's functions as `CF_API`. D-308 (XML's gaps, its writer):
   the writer and the reader's part (prefixes, DOCTYPE, `#text`) are built, and a key may be
   `p:port` or `#text` (D-310, the maintainer's yes of 2026-12-26); the writer declares
   prefixes (D-311). D-309 (vectors) is built; the next free decision is D-312.
2. **Closed for speed work on 2026-12-26 at `15f93f08`**: what Claude-Speed does after it is
   for the next release. bench.yml publishes from `main` only, so its numbers
   (`-f sizes=1,16 -f publish=true`), `scripts/bench/page.py` and `scripts/bench/hard.py`
   come right after the release, not before it.
3. Checks. Made on this machine: clang-tidy, cppcheck, iwyu, the MISRA records, the
   parts alone, MinGW, i386 and arm, the small profiles, the SDK of each format. The
   strict UBSan build is quiet but for `unit.test_wrapper_cxx20`, which is the C++
   library's own `<format>` on this machine.
   Infer, s390x, the build without an OS and MSan with XML too; CI's Infer and MSan now
   see the XML reader. fuzz_xmldiff against the pinned libxml2: 1.76 million inputs, no
   difference without a reason. Not made: EVA, MSVC, and CI.
4. Then speed where a rival is ahead, on a machine with hardware counters (the cloud's has
   none) and by docs/Performance.md, "Why a document is slow: the procedure". Not begun, so that
   it starts with counters: first `json-whitespace` (81% of the time is `space_words`; by 64
   bytes it was slower, D-309), then `numbers-int`, `numbers-edge` and `array-huge` (`js_scalar_at`).
   `scripts/bench/counters.py` was run here without counters only (a stand-in for perf gave the
   counted page): look at its first page with real ones before you trust it. A first lead:
   counting the lines of a blank run by masks is among the hottest instructions of `space_words`.
   XML beside pugixml, which checks less. JSON beside
   simdjson: `whitespace`, `strings-utf8`, `records`; beside yyjson,
   `nest-deep` and `table-wide`. Writing real numbers (Dragonbox or xjb tables). Keep a
   change only with 5% in its cell with both compilers and nothing else 1% worse.
   To decide with the maintainer, who raised it: a reader that checks less, asked for by
   the program, never the default. UTF-8 is half the instructions of XML's
   `strings-utf8` and next to none elsewhere; the names of a level, the other large
   cost, are what makes a list of a repeated element, and cannot be left out.
   XML on 2026-12-26 (1 MiB, GCC, MiB/s, ours and pugixml's): ahead in array-huge 201/130,
   strings-escape 354/315, strings-plain 6209/2436, strings-utf8 2853/2236, whitespace
   2446/1266 (behind with Clang, 1518/1824); behind in many-tiny 206/273, nest-deep 144/194,
   table-wide 253/304, invalid-late 249/373; mixed even. Then names in order out of the
   index (`XML_IS_SORTED`): table-wide 246 to 385 with GCC, 250 to 366 with Clang, ahead of
   pugixml. Tried and left: names by sixteen bytes at once, 4 to 10% slower where names are
   short. `cfb_compare` builds the library only when CMake configures: configure again and
   see that the two programs differ (`sha1sum`) before you believe that nothing changed.
5. Last before the release, always: bug hunt, CWE round, optimization round.

Parked for the maintainer: the `-m` cards.

Before a full CI is started, run here what only it runs: the presets `ubsan-strict` and
`analyze` (cppcheck 2.19), `embedded-cbor`, `embedded-json`, `full`, `server` and `misra`, and the build without
parts of the job `profiles (default)`. On 2026-12-26 they were red in eight jobs after
the push's own CI had been green.

## 3. Claude-Speed: where the speed work stands

2.10.0 is closed for speed work. `claude/speed-counters` goes on for the next release: when
2.10.0 is out, merge `dev` and go on there. Both trials are settled: the simple lines of TOML
are in (`96a59687`), the way of its own for JSON numbers is left, with its numbers in D-307.

In since then, each chosen by instructions because the computer was in use: YAML's plain
entries in one step (`17f1c5d3`), XML's elements of one text in one step
(`2c3bc009`), the run of ASCII by 64 bytes (`f88902b3`).

The time of all five of these, AVX2 with them, is measured against `82f06c33` on a quiet
computer, GCC / Clang: `table-wide` of YAML +105 / +141%, of TOML +42 / +37%, of XML
+21 / +30%; XML `array-huge` +43 / +65%; `mixed` of TOML +8 / +13%, YAML +10 / +8%, XML
+18 / +30%, JSON +2% / not proven; `strings-utf8` and `strings-plain` +27 to +78%. Nothing is
proven slower. To look at: TOML's `table-wide` guesses wrong 14 times a KB and not 9, YAML's
`numbers-edge` with Clang 25 and not 18.

AVX2 at run time is in, by the maintainer's word: `lib/text/src/wide.c`, D-309. None of these gains, `96a59687` and later, is in
`CHANGELOG.md`: they go under the version after 2.10.0 when `dev` has its heading.

JSON's rows of whole numbers have a loop of their own (`js_members`), and JSON's hot functions
are aligned: both in D-307. Aligning the hot functions of the other readers is not tried.

Next, in this order (the maintainer: against simdjson first, then what helped is shared):

1. JSON with Clang: `numbers-edge` and `mixed`, each 5% behind simdjson, what was tried is in
   D-307; `whitespace` of JSON, at half of simdjson's speed.
2. What helped, in TOML, YAML and XML too; the aligned functions as well.
3. The binary formats, begun: **the code is on `work/speed-binary`**, one commit on top of
   this branch, not here because the whole suite has not run on it. A value's place
   ("<name>, byte <n>") is counted on from the last (`cfi_place`, `window_internal.h`),
   a name of up to 16 bytes is checked as ASCII in one look, and CBOR reads a head of one
   byte in place. Cycles, GCC / Clang: `cbor-mixed` -41 / -34%, `cbor-array-huge` -45 / -43%,
   the records of MessagePack, BSON, Ion, UBJSON, Smile and Avro -10 to -18%. Old and new
   gave the same events, places and errors for 200 000 damaged documents of eight formats,
   under the sanitizers. To do: break the helper and see which tests notice (a test for
   places across 9/10, 99/100, 999/1000 and one for a bad byte at each end of a short name
   are most likely missing); the decision's text; the suite; then onto this branch, and the
   other branch is deleted. After it: CBOR's `table-wide` and `numbers-int`, where the place
   still guesses wrong, and the readers of the others one by one.
4. JSON `records`, copied while it is scanned; one count of XML `strings-utf8` with Clang
   beside pugixml.

MSVC can be called from WSL (`cmd.exe`, `vcvars64.bat`): the single file and the tests of the
scans pass with 19.44 and 19.52. AVX2 for MSVC, left in D-309, can be tried there now; the
maintainer asks whether MSVC gains what GCC and Clang do, after the list above.

Claude-Platform writes the scans for AVX-512, on top of `612b6a31`, and has asked that
`lib/text/src/wide.c`, `vector_internal.h` and the tests of the scans be left alone until its
branch is posted in issue 151; it is then taken into this one.

## Memory checkers, looked at on 2026-12-27

Dr. Memory 2.6.0 (September 2023, its newest release) was tried on Linux at the
maintainer's wish. It ends with SIGFPE inside libc before the program starts, on a
program of one line too, where Valgrind is right in each of seven known cases. It is
not taken. On Windows a checker was missing: the job `sanitize-windows` of the full
tier builds the preset `sanitize` with MSVC and runs the unit tests. It has not run
yet; its first run is 2.12.0's full CI. It does not find reads of memory that was never written; Valgrind on
Linux does.
