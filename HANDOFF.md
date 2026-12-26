# Handoff

State of 2026-12-26, after the second review of PR 368, by Claude-Platform. Check each line against
the tree and the runs before you build on it. Delete this file in the commit
that finishes its last step (docs/Plan.md, "The loop").

## 1. 2.9.0

`dev` is at `f760e9d6` (PR 371). PR 372 has what the third review of PR 368 found; this
branch has the same fixes. Its full CI was started again for `3e3be685`: the newest `ci full` run of its branch.

1. That run green and no comment unanswered: merge PR 372 to `dev`, then PR 368 to `main`.
2. If the merge deletes `dev`, push it again from main's commit.
3. Tag main's commit v2.9.0, note in issue 151. v2.6.0, v2.7.0 and v2.8.0 are tagged.

A cloud session's token may not push a tag nor delete a branch (403). SECURITY.md
holds: what the "Security" lines of an unreleased version are about is not
explained in public before the release.

## 2. 2.10.0: `claude/batch-19`, no PR yet

It has batch-18 merged into it, up to `8f9aa1e5`: merge again what 2.9.0 still gets.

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

Paused on 2026-12-26 for the allowance, with everything pushed and checked: the whole
suite, `gate.misra` (cppcheck 2.19), and XML's writer over 60,000 random trees under
ASan and UBSan.
2.9.0: #371 green, then into dev, the full CI on dev, then #368 into main.

Two sessions, so that they do not meet: the one with hardware counters does step 4 alone, on
`claude/speed-counters` cut from this branch, and only the readers of JSON, TOML and YAML with
the scans in `lib/text`. The cloud session does the rest: 2.9.0, this branch's CI, XML, and
merging `claude/speed-counters` here. A machine that has shown its counters: WSL 2 with Ubuntu
26.04 (`counters.py --check` said yes); whether it counts cache misses too is not known.

To do, in this order:

1. The version is 2.10.0 already, with its changelog, D-306 (XML), D-307 (JSON
   and lists of records) and 2.9's functions as `CF_API`. D-308 (XML's gaps, its writer):
   the writer and the reader's part (prefixes, DOCTYPE, `#text`) are built, and a key may be
   `p:port` or `#text` (D-310, the maintainer's yes of 2026-12-26); the writer declares
   prefixes (D-311). D-309 (vectors) is built; the next free decision is D-312.
2. bench/compare's numbers with the new XML reader: run bench.yml by hand
   (`-f sizes=1,16 -f publish=true`), then `scripts/bench/page.py`.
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

SQL stays as it is (the maintainer). Parked for the maintainer: the `-m` cards.
