# Handoff

State of 2026-12-25, about 20:15 UTC, by Claude-Platform. Check each line against
the tree and the runs before you build on it. Delete this file in the commit
that finishes its last step (docs/Plan.md, "The loop").

## 1. 2.9.0: `claude/batch-18`, PR 367 to `dev`

Everything for it is in the branch, at `2b1f133d`. Do not push to the branch while its
full run goes: a push cancels it.

- Full CI: run 51838777525. Rehearsal: run 51838780064. Neither had ended when
  this was written.
- The run before it (51831619551, on `e8ac5852`) had eleven red jobs: matrix
  (windows-latest), msan (1), analyze, wasm, none, sizes, iwyu and the profiles
  default, embedded-json and embedded-cbor there, and eva in its own run. Each
  has a fix in the four commits after `e8ac5852`. Seen locally: the none build,
  the four small profiles, default, MSan, iwyu, cppcheck and the whole suite.
  Not seen anywhere yet: the MSVC analyzer (tools/gen/contract.c), wasm and EVA
  (three entries added to .eva-accepted.txt).
- `diffs` of the old run had not ended; it is allowed to fail.

When both runs are green:

1. Date the heading in CHANGELOG.md; in docs/Features.md turn `(**2.9**)` into
   `(2.9)` and put its first paragraph right.
2. Land on `dev` by fast-forward or through the PR; then `main` through a PR,
   and only when `mergeable_state` is `clean` or `unstable`.
3. The merge to `main` deletes `dev`: push it again from main's commit.
4. Tag (below), note in issue 151, then remove the merged `claude/batch-*`.

Tags that do not exist yet, as far as last seen (v2.5.0 was the newest):

| Tag | Commit |
| --- | ------ |
| v2.6.0 | 29eac5afdcc0b8c3f55e215716d5ac3aa15ddcf5 |
| v2.7.0 | 605227838610fc67148698ec28667ae709cb7fc5 |
| v2.8.0 | 8fa666339480a32f99cba89334ccc9cefc064f55 |

This session's token may not push a tag nor delete a branch (403). SECURITY.md
holds: what the "Security" lines of an unreleased version are about is not
explained in public before the release.

## 2. 2.10.0: `claude/batch-19`, no PR yet

It has batch-18 merged into it. Its version is still 2.9.0's.

Done, each with tests:

- **JSON**: numbers in one step where they fit (Lemire), escapes, white space
  and UTF-8 by words, the common separator first.
- **Loading a list of records with a contract**: 1000 records 4.05 to 2.33 ms,
  10,000 about 70 to 34 ms, peak memory 57.5 to 34 MB.
- **XML without expat**: `lib/serialize/src/xml.c` is a reader of our own, one
  pass, on by default. On the 4 MiB documents of bench/compare it is 2.5 to 11
  times as fast as it was over expat (array-huge 45 to 220 MiB/s, strings-plain
  265 to 2867, table-wide 7.7 to 66). Its rival was not run beside it with the
  new code yet. Twelve million random documents gave the same events as the
  reader over expat; all that differs is letters of XML's fifth edition, which
  expat does not know. The old reader is `git show 8fa6663:lib/serialize/src/xml.c`.

The whole suite passed before the last merge, but for `gate.format.cmake` and
`gate.cmake.lint`, which fail on this machine only.

To do, in this order:

1. The whole suite again after the merge.
2. Version: `cmake -DTO=2.10.0 -P scripts/release/version.cmake`, once 2.9.0 is
   on `main`; then D-89 for 2.9's experimental functions.
3. Pages: decision D-306 (the code names it already) and its card, a change of
   D-23's "As built", CHANGELOG lines for the three above, docs/Performance.md
   and scripts/bench/page.py, bench/compare/settings.json and
   adapters/expat.cpp, which still say that our XML is expat. Name whose ideas
   they are: Lemire and fast_float, simdjson, yyjson, Vognsen.
4. Checks not made on the new code: minimal's 1024-byte frames for `xml_decode`
   (1744 bytes with the default limits; XML is off in the small profiles), MISRA
   records, clang-tidy, iwyu, Infer, EVA, 32-bit and big-endian targets, the
   MSVC build, fuzz_xmldiff against libxml2, GCC and clang both for speed.
5. Then speed where a rival is ahead: TOML (nest-deep 41 MiB/s, table-wide 54,
   array-huge 92), JSON table-wide and escapes against yyjson, writing real
   numbers (Dragonbox or xjb tables). Keep a change only with 5% in its cell with
   both compilers and nothing else 1% worse. `bench/hard.json` and
   `scripts/bench/hard.py` hold the documents that resist.
6. Last before the release, always: bug hunt, CWE round, optimization round.

SQL stays as it is (the maintainer). Parked for the maintainer: the `-m` cards.
