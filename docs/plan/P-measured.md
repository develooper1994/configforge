# P - optimisation from measurement

What is left of this group: the repository settings that the OpenSSF Scorecard
waits on, and one load faster than every other library's. Any change to a
reader follows the rules of [P-word-at-a-time.md](P-word-at-a-time.md) and the
rule of [Performance](../Performance.md). The other cards are in
[Done.md](Done.md).

<a id="p-15-m"></a>
## P-15-m - The repository settings the Scorecard waits on (the maintainer's)

* **id**: P-15-m
* **goal**: the four Scorecard checks that no file can raise are met by the settings below.
* **why**: Scorecard's `Branch-Protection`, `Code-Review`, `CII-Best-Practices` and `Maintained` read GitHub's settings, an account, and the project's history. docs/Plan.md, "Waits on the maintainer", names these (repository settings: a ruleset on `main`).
* **needs**: P-14 (its table names the scores)
* **size**: small (the maintainer's, by hand; no agent card)
* **status**: parked: not now
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** P-14's baseline is current and the maintainer has chosen which
    changes are compatible with the current release rules. The solo-maintainer review
    constraint stays explicit.
  * **Prepare in the repository.** Compare read-only settings where available to
    actual promotion behaviour. Prepare one recommendation at a time, with the
    expected Scorecard effect and how to reverse it. Do not change settings, add
    bypasses or reclassify findings.
  * **Record to close.** Record the next Scorecard result for each change and verify
    normal promotion still works. Record unavailable checks separately; activity-
    based scores are observations, not settings.
* **version**: 2.4.0
* **decided**:
  * **Parked: the loop skips it** (docs/Plan.md, "Waits on the maintainer"). P-14 stands alone.
  * **The settings**, from the Roadmap's "Repository settings" and Scorecard's checks: (1) a ruleset on `main`: require a pull request with one approving review, require the checks of `ci.yml` to pass (`gates`, `portable`, `matrix`, `shared`, `components`, `bench-gate`: the job names are `grep -n "^  [a-z-]*:$" .github/workflows/ci.yml`), require signed commits, no force pushes, no deletions; (2) two-factor authentication on the account; (3) the OpenSSF Best Practices badge: an account at bestpractices.dev, the project's form filled to the passing level, the badge added to README.md; (4) `Maintained` rises with age and activity and is not a setting. Pushing documents straight to `main` (CLAUDE.md, "Habits") needs the ruleset to list the maintainer as a bypass actor.
  * **Whether to do it** is the maintainer's: the loop's cards rely on direct pushes to `main` for documents and on the maintainer's bypass for code that passed CI (CLAUDE.md "Habits"). A required review by a second person is not possible on a one-person project: the ruleset can require the pull request and the checks without a review count, which raises `Branch-Protection` but leaves `Code-Review` low.
* **files**: none in the repository except `README.md` (the badge) and `docs/Scorecard.md` (the status column).
* **steps**: the maintainer's, in the repository's settings and at bestpractices.dev; then `python3 scripts/work/scorecard.py` and the status column of `docs/Scorecard.md` updated by hand.
* **accept**: the Scorecard's next weekly run shows the check raised.
* **stop if**: not applicable (a setting).
* **docs**: `docs/Scorecard.md`; `docs/Roadmap.md`: "The OpenSSF Scorecard score raised" gets 🟩; the Roadmap's "Trust that can be checked from outside": the Best Practices badge in README.md.

---

---

<a id="p-20"></a>
## P-20 - Where we are weakest first, by code that every format shares

* **id**: P-20
* **goal**: the cells of `bench/compare` where a rival is ahead are taken in the order of how far it is ahead, and each gain goes into a part that all the readers use.
* **why**: the maintainer's, 2026-12-26: the features first, then speed; the weak points first; *"the more lines are shared, the more formats an optimization serves"*; ideas and code of rivals may be taken and fitted in.
* **needs**: nothing
* **size**: large
* **version**: 2.16.0
* **status**: open
* **decided**:
  * The list, of 2026-12-27, one reading of 1 MiB counted by callgrind (GCC; `--mode count`, which reads once: the `speed` mode chooses its rounds by the clock, so its counts do not compare). Instructions of ours for one of the rival's, where it does less: JSON `many-tiny` 1.8 (simdjson) and 1.3 (yyjson), `whitespace` 1.8 (simdjson), `strings-escape` 1.7 (simdjson) and 1.35 (yyjson), `mixed` 1.3 and `array-huge` 1.2 (yyjson); XML `nest-deep` 1.8, `mixed` 1.3 and `strings-escape` 1.1 (pugixml); JSON `numbers-edge` 1.13 and `records` 1.07. simdjson is its `ondemand` reader; by its `dom` one `many-tiny` is 1.46. Not behind, against what stood here: YAML `aliases` is an attack that we expand to its bound and refuse, and the others do not expand; tomlc17 refuses `nest-deep`.
  * A gain is judged by two measures side by side, the maintainer's, 2026-12-27: the work (instructions, simulated wrong guesses and misses) and the time (medians, rounds won in turn). It is one when they agree; where they do not, the reason is looked for first. Valgrind has no AVX-512: on a processor that has it the work counted is of the AVX2 path and the time is of the wider one. A writer is measured as a reader is, against the last release and with the same bench program: a change of the bench makes old numbers useless. An auditor who did not write the code goes over a group of gains before its release.
  * In this order: `many-tiny` and what every reader does once a document; the readers' `strings-escape`; XML `nest-deep` (`xml_look` reads the document ahead a second time); JSON `whitespace`; the writers' calls for one value (their misses are the benchmark's own replay, not ours); a rival for each binary format; and a compiler taught by a run (PGO), which is a chapter of `docs/Performance.md` and no change of code.
  * The binary-reader work landed with tests in `242860c1` and was extended in `4b0ccea1`. Use current `dev` for measurements and as the base of each performance PR.
  * Before a reader gets a loop of its own, it is looked for in the others: the place of a value, short names, runs of digits, separators and line ends, the names of a level. One that three readers have is moved to a shared file first, in a commit that changes no speed by more than 1%, and made fast there.
  * How the rival does it is read before ours is changed; the idea's source is named in the decision, and code is taken only by Plan.md's rule of licences.
  * The rules of [P-word-at-a-time.md](P-word-at-a-time.md) hold, with 5% in its cell by both compilers and nothing else more than 1% worse.
* **files**: `lib/serialize/src`, `lib/text/src`, `bench/compare`; touched last: `docs/Performance.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. The table of every cell and its best rival, taken again; the order from it, in the notes.
  2. The rivals of the binary formats.
  3. Take the remaining cells from the current `dev` baseline, one gain a commit.
  4. ACCEPT; the documents.
* **accept**: ACCEPT; for each cell still behind, the notes say by how much, what was tried and what the counters show.
* **stop if**: a gain needs a decision of the design changed.
* **docs**: `docs/Performance.md`; `CHANGELOG.md` "Changed"; the decision of each reader.
* **notes**: Step 1 again, 2026-12-31, on 2.16.0's features (GCC, 1 MiB, `--mode count`, the program's start taken off; instructions a byte, ours for one of the rival's): `many-tiny` 58.5, 1.86 simdjson, 1.40 yyjson; `whitespace` 5.4, 1.80 simdjson; XML `nest-deep` 133, 1.77 pugixml; `strings-escape` 24.3, 1.39 simdjson, 1.09 yyjson; `mixed` 38.0, 1.28 yyjson, 1.01 simdjson; XML `mixed` 75.2, 1.26 pugixml; `array-huge` 131, 1.17 yyjson and 0.86 simdjson; `numbers-edge` 41.7, 1.13 simdjson; XML `strings-escape` 48.5, 1.09 pugixml; `records` 10.3, 1.06 simdjson; `table-wide` 22.7, 0.75 simdjson. Where it goes: XML `nest-deep` 47% in `xml_decode` and 24% in `xml_look`; `many-tiny` in no one place (js_object 15%, js_scalar_at 13%, js_between_more 7%). XML `nest-deep` first, for it is in two functions. The editors (`docedit.c`) read a document again for each change: 18,000 changes of 260 KB took 59 s (Q-8). Values that are only replaced could go from the last to the first with one reading and one check at the end. The writers first, 2026-12-27, for all of them write through `cf_sink_write`, which went a byte at a time with a test for room at each. Now a copy of two halves without a call (`sink_internal.h`), the scan of the readers (`cf_text_plain`) for what is escaped, numbers and indents straight into the buffer. Old to new, 4 MiB, GCC, MiB/s: `records` 493 to 1470 JSON, 116 to 880 YAML, 140 to 1130 TOML; `strings-plain` 710 to 11400 JSON, 108 to 8000 YAML; `strings-escape` 234 to 371 JSON; `table-wide` 411 to 633 JSON, 280 to 396 XML. Still at their old speed: YAML `strings-escape`, TOML and INI `array-huge` (3 to 5% under it then; ahead since). Then the binary-reader changes, with tests: CBOR `array-huge` 57 to 95 with GCC and 47 to 94 with Clang, `mixed` 263 to 415 and 220 to 359, `table-wide` 393 to 536 and 287 to 436, records of the others 1.06 to 1.23 times. One cell lost: CBOR `keys-prefix` with GCC, 5393 to 4850 (fewer instructions, and Clang gains there). The table of cells again, 2026-12-27, with a rival's refusal no longer taken for its speed: no reader of TOML, YAML, INI or CBOR is ahead by time (rapidyaml does 1.07 times less work in YAML `nest-deep`) (tomlc17 refuses `nest-deep`, `array-huge`, `numbers-int` and `records`; inih refuses `records`; `aliases` is no speed row, since no rival expands one); pugixml is ahead in XML `nest-deep` (0.82); simdjson in nine JSON cells, `many-tiny` 0.27 and `whitespace` 0.40 the worst, the others 0.78 to 0.97. JSON's line feed and indentation before a first member or a close are stepped over where they are met: `many-tiny` 320 to 352 with GCC, 374 to 423 with Clang. Tried for `whitespace` and left: AVX2 for the runs of blanks, which are 250 to 500 bytes, too short to pay for the question (TOML, YAML and INI lost 5 to 13%). The writers beside yyjson's: ahead in texts, behind in `numbers-edge` (143 to 984), `numbers-int` (165 to 645), `nest-deep`, `mixed` and `array-huge` (3.4 to 4.6 times). Then, GCC, before and after, beside yyjson: `records` 1458, 1879 (1750), `mixed` 334, 557 (763), `table-wide` 579, 923 (1333), `keys-prefix` 5184, 7715 (3380), `numbers-edge` 148, 429 (987), `numbers-int` 220, 357 (691), `array-huge` 167, 196 (446), `nest-deep` 190, 215 (633). The bench's own list of events was part of what it measured and is smaller now. The other writers, GCC, before and after: XML `strings-plain` 247, 5047, `strings-utf8` 497, 2416, `keys-prefix` 1591, 3462; YAML `strings-utf8` 260, 1461, `keys-prefix` 914, 2810, `table-wide` 197, 488, `mixed` 207, 304; TOML `keys-prefix` 974, 1536, `table-wide` 263, 398. Whole numbers again, medians of 15, GCC and Clang: a digit that stands alone by itself and the sign without a question, `array-huge` 244 to 318 and 246 to 325, `numbers-int` 387 to 461 and 388 to 480, `records` 1978 to 2056 and 1947 to 2061; `mixed` and `table-wide` lose 2% of what they had gained, and are 1.7 times what 2.11.0 has. A name of eight bytes at most is looked at and written with its quotes in one step, instructions under callgrind, GCC and Clang: `table-wide` 6% fewer, `nest-deep` 4%, `mixed` 3 and 2%, and up to 2% more in arrays of numbers with Clang (the times of a busy machine had said 1.04 to 1.5 times: a time alone does not decide here, the instructions and the simulated wrong guesses are read first); the same for values cost `strings-escape` 7%, so they go as before. Tried in the readers and left: the least integer told without reading its text twice, in four places; `numbers-edge` gains 5 to 25% in JSON and TOML, but each place moves the loop of lists, whose `array-huge` then loses 12 to 16% with one compiler or the other, and no document holds that number often. The first four digits of a number singly and the rest by eights lost 10% in short ones. TOML `nest-deep` (55) writes the whole path for each value and is the slowest left. What is left is a call through a pointer for each value, where yyjson walks its own tree. 20,000 random documents in 13 formats and 8 sizes of buffer gave the bytes of the old writers. CSV, measured 2026-12-26 on a busy machine with one thread, MiB/s, our events and our tree beside Polars 2.2.0, which makes columns of text (so neither is the same work): records 561 and 61 to 489, quotes in every field 262 and 84 to 304, long texts 1277 and 422 to 1149, 20 columns of small numbers 300 and 27 to 221. Two weak cells: quoted fields, and the tree of a list of many small tables, which every format shares. csv-parser, libcsv, rapidcsv and 1000 columns are not measured yet. SQL both ways, measured the same day (docs/Performance.md, "Documents and SQL"): `sqlite3 -json` is 3 times as fast as `query --document` and DuckDB loads 1.8 times as fast as `convert` with `sqlite3`. callgrind: the node of 176 bytes is set to zero by the arena and again by `cv_new`; `cf_sink_json_string` goes a byte at a time (15%), `cf_sink_puts` with a `strlen` for each mark (12%), a lock of SQLite for each column (4%; `SQLITE_OPEN_NOMUTEX`), and a real is written with the tests of `sq_real`. The writer of strings is shared by every program that writes JSON: it comes first. Then each document's own cost, 2026-12-27: UTF-8 of 16 to 64 bytes is checked by four loads that lie over each other, without a loop to guess the end of. Work and time agree with both compilers: `many-tiny` 1.09 and 1.10 times (JSON), 1.15 and 1.21 (INI), 1.14 and 1.08 (TOML), 1.08 and 1.10 (CBOR), 1.08 (XML), a third fewer wrong guesses in JSON. The comparison looked our reader up by its name for each document, while the others keep their parser: it does so once now, which is 7% of the instructions of `many-tiny` and no gain of ours. A run of escapes (`escapes_internal.h`, JSON, TOML and YAML) asks once whether four bytes have room before either end, not three times an escape; digits by a table of 56 bytes, as simdjson has one of its own, and the character written without a call, which alone were 3% with GCC and nothing with Clang. `strings-escape`, work and time: JSON 1.24 and 1.13 with GCC, 1.20 and 1.06 with Clang; TOML 1.21 and 1.05, 1.08 and 1.03; YAML 1.06 and 1.01, 1.02 and 0.99. simdjson does 1.4 times less there still. The auditor, 2026-12-27, on `7c00ea6b..a06eb256`: no byte and no value differs, but three writers had lost and no line said so, for only the cells that were being worked on had been measured. XML of short or much escaped texts (0.78 to 0.95): the scan by blocks was begun again for each few bytes; now a short text goes byte by byte, and the bytes behind a stop, 16 and twice as many each time a scan was short. YAML of short texts with Clang (0.92): three calls for each; now one loop. Reals of a few digits with GCC (18.1 to 23.6 ns): the fifteen digits were written out with their zeros and the zeros then taken off one by one; now one division takes eight off, 17.4 ns, and 19.6 to 15.5 with Clang. Of the 41 cells of eleven documents and four writers that can be written, none is now under 2.11.0 with either compiler; XML `strings-escape` read from XML is level with Clang. The rivals of the binary formats, 2026-12-27: mpack, msgpack-c and libbson are in `bench/compare`, and `cf_bench --emit-docs` makes each document that CBOR has for MessagePack and BSON too; the gate counts `records` of them. BSON is level with or ahead of libbson in each. MessagePack was 1.3 to 2.9 times behind mpack in small values. What it cost was the place of each value, `<name>, byte <n>`, counted on a digit at a time: now eight digits are added as one word (`cfi_place_at`, `window_internal.h`), which CBOR and every reader over `binscan.c` have too; and a number in MessagePack is read and handed over where its list or map is walked (`mp_near`). Still behind mpack by time, GCC and Clang: `array-huge` 0.79 and 0.71, `numbers-edge` 0.68 and 0.63, `nest-deep` 0.82 and 0.91; mpack gives no place to a value and takes a depth of 100. Tried and dropped: only integers of one byte in the walk, 2% behind elsewhere; the number read in `mp_item` too, 8 to 14% behind in `nest-deep`.

---

<a id="p-21-m"></a>
## P-21-m - One large document on many cores

* **id**: P-21-m
* **goal**: a document of hundreds of MiB is read by several cores, each of them by the vector scans there are, with the events in the order one core gives.
* **why**: the maintainer's, 2026-12-26: many cores, and vectors on each, planned if it will help, and parked for now.
* **needs**: P-20
* **size**: large
* **version**: 2.16.0
* **status**: open
* **decided**:
  * Measured first (step 1): below 64 MiB one core is done before the threads are up.
  * Where it helps, in this order. Lines that stand alone (CSV and TSV without a line end in quotes, one JSON value a line): cut at a line end. CSV with quotes: each piece is scanned for both states, inside and outside quotes, and the right one is known when the piece before it ends. A list of records in JSON: a first pass by vectors finds the quotes and the depth, in pieces, and the list is cut at its commas. YAML, TOML and XML: not at all, since a line's meaning hangs on those before it.
  * Many files before one large one (the maintainer, 2026-12-27): files have borders that are certain, so a job is a file and nothing has to be guessed or read twice. `codec check --jobs <n>` is built so (Q-11, D-323): 3.8 times as fast on 4 cores. `gen check`'s files are the layers of one configuration and not independent.
  * The library starts no thread. The program lends them, by a callback that runs `n` jobs, so C89, small devices and the caller's own pool stay as they are; without it all is on one thread. Memory is taken from the caller before the jobs start.
  * The first error by place is the one reported, whichever thread met one first.
* **files**: `lib/serialize/src/json.c`, `lib/serialize/src/csv.c`; `bench/compare`; `docs/Performance.md`.
* **steps**:
  1. The three measurements, before any code of the library: the speed of memory beside one core's, the share of the time in the caller's events, and the cost of a split. The table for 1, 2 and 4 cores in the notes. The card stops here when it shows less than ACCEPT asks.
  2. The callback that lends the threads, and JSON Lines cut at line ends, with the test that the events are those of one core.
  3. CSV and TSV; then the list of records in JSON.
  4. The documents; ACCEPT.
* **accept**: twice the speed on 4 cores for `records` of 256 MiB, or the card is closed with its numbers.
* **stop if**: the measurements above show less than that.
* **docs**: `docs/Performance.md`.
* **notes**: empty.
