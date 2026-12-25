# P - the vector library carried further, and optimisation from measurement

What this group is for: the Roadmap's "Profiling after every benchmark",
"Where optimization learns from", "Beat the others at everything", the live
page, "Benchmarks fair, and without mercy", the SWAR and SIMD backend's
remainder, and the OpenSSF Scorecard. Every card here follows the rules of
`docs/plan/P-word-at-a-time.md` lines 1-86 (the scalar loop stays the
reference; C89; no byte past the end; nothing changed without a number; a
slow result is not a verdict until the code could be fast; the compiler and
the C library come first). P-3, in that file, waits for 2.4.0 and is not
rewritten here; P-4 is done. Each card here is read cold against the tree
before it opens (docs/Plan.md, "Read again after the layout changes").

Versions (docs/Maintaining.md lines 99-114): cards that change only `bench/`,
`scripts/`, workflows or documents are 1.9.0 (the open version: the
benchmark's own tooling, which P-1 says may come early). Cards that change a
reader, or that measure a backend, are 2.4.0 ("speed"; "last, so it measures
the code as it will stay"). A 2.4.0 card adds the heading
`## 2.4.0 — unreleased` to `CHANGELOG.md` above `## 1.9.0 — unreleased` if it
is not there yet.

Decision numbers D-164 to D-170 are used by the cards below, once each.
D-164 P-5, D-165 P-6, D-166 P-10, D-167 P-11, D-168 P-12, D-169 P-13,
D-170 P-14.

Left out on purpose, with the reason:

* **Print speed for YAML, TOML and CBOR, and parsing in parallel, and in-situ
  and lazy reading.** P-11 makes the `write` mode for JSON; the others are
  cards written from what P-11 finds (docs/Performance.md, "Not measured in
  this round"); parallel and in-situ reading belong to 2.0.0's ways to read.
* **The Roadmap's "A live optimization and benchmark page" and "Benchmarks
  fair, and without mercy"** are built (P-1b: `.github/workflows/bench.yml`,
  `scripts/bench/page.py`, the fifteen documents of docs/Performance.md,
  "The documents", the cold run at 256 MiB, `bench.touch` and `bench.probes`).
  What is left of them is P-11 (print), P-12 (the lead lines) and P-5 (the
  profile beside the numbers).
* **The Scorecard's repository settings** (branch protection, required
  reviews, signed commits, the Best Practices badge): P-15-m.

---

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

<a id="p-18a"></a>
## P-18a - Whole libraries compared: the harness, ConfigForge and libconfig

* **id**: P-18a
* **goal**: the weekly comparison measures the same small program written with ConfigForge and with libconfig: a layered, typed and checked configuration loaded into a struct and read, in time, peak memory and size.
* **why**: `bench/compare/` measures readers of documents; nobody picks a configuration library by that alone, and what the layers, the contract and the provenance cost is said nowhere (docs/Roadmap.md, "Measured against the libraries a program would otherwise use").
* **needs**: nothing
* **size**: medium
* **version**: 2.8.0
* **status**: done (e596c566)
* **decided**:
  * D-281, for P-18a and P-18b. The readers' half of the Roadmap's item (inih, libconfig, cJSON, toml++, libyaml: parse, lookup, memory, size) is done in `bench/compare/` and is not made again.
  * **One task, one program for each library**, `bench/compare/whole/whole_<library>.c`, in C, all with the `main` of `whole.c`. The task: 24 keys in four sections (8 integers with a range, 4 booleans, 4 reals, 8 texts), each with a default; then a file that sets 16 of them; then the environment, which sets 4; then the command line, which sets 2; the result in one `struct whole_settings`. The list of keys is one X-macro file, `whole_keys.def`, that every program includes.
  * Each library reads the file in the syntax its users write: TOML for ConfigForge, its own for libconfig. The files are in `bench/compare/whole/`, about 1 KiB each, with the same values.
  * **What a library does not do, its program does by hand**, in `whole_layers.c`: defaults by assignment, the environment by `getenv`, the command line by a loop, a range by a comparison. That code counts as the program's: it is in its time and its size, since a user has to have it. A table on the page says for each library which of defaults, environment, command line, types, ranges, the refusal of an unknown key, and the place of a wrong value it has by itself. ConfigForge's program is `cf_app_builder`, `cf_builder_file` and a table of `cf_field`.
  * The programs are held to one another before anything is measured: `--print` writes the struct in one form and must be the same text for all; with `port = 70000` in the file each exits 3.
  * Measured, each the median of 9 runs with `load` repeated until 200 ms have gone:
    * `load_us`: one load, file read included, from nothing to the struct and all freed;
    * `lookup_ns`: one typed lookup by its key's text in the loaded configuration, over the 24 keys in turn. The struct's own member costs nothing in any of them and is not timed;
    * `peak_kib`: the growth of the peak over the start of the program, in a process that loads once, by the way `run.py` has for the readers;
    * `bytes_added`: the stripped file less that of `whole_empty.c`, linked as `bench/compare/size/CMakeLists.txt` links.
  * `run.py --scope full` runs them and adds to the result one key, `whole`: a list of `{"lib", "load_us", "lookup_ns", "peak_kib", "bytes_added"}`. `"schema"` stays 1, since a reader of the old results does not look at it. `--lookup-only` and `--scope quick` do not run them. `validate` of `page.py` refuses a row without its five members, with a number that is not finite and 0 or more, or with a library that `settings.json` does not have.
  * Built by `cfb_library` and `cfb_flags`, so under the same flags for all. libconfig is the pin there is (`LIB_libconfig_COMMIT`), LGPL-2.1-or-later: fetched, measured, never shipped.
  * The numbers are published whichever way they come out. There is no floor and no gate on them: a shared runner's times are not one.
  * The shipped library does not change. If something in it is slow here, that is a card of its own.
  * Taken from the way that `bench/compare/` has (D-111), and from miloyip's nativejson-benchmark, which holds the libraries to the same work before it times them. No code is copied.
  * Rejected: C++ and Go libraries (toml++ with a hand-made layer is this library's readers again; Viper is another language's process); a file of megabytes (a configuration is not one, and the readers' tables have it); a score of all four numbers.
* **files**: `bench/compare/whole/` (new: `CMakeLists.txt`, `whole.h`, `whole.c`, `whole_keys.def`, `whole_layers.c`, `whole_empty.c`, `whole_configforge.c`, `whole_libconfig.c`, `whole.toml`, `whole.cfg`, `check.cmake`), `bench/compare/CMakeLists.txt`, `bench/compare/settings.json`, `scripts/bench/run.py`, `scripts/bench/page.py`, `scripts/bench/test_page.py`; last `docs/Performance.md`, `docs/decisions/D-281.md`, `CHANGELOG.md`.
* **steps**:
  1. The test: `whole.same`, by `check.cmake`, which runs every program there is with the same environment and arguments and compares `--print`; with a value out of its range; with a file that is not there; with a syntax error. Only ConfigForge's is there without `CF_BENCH_LIBS`, and is compared with a file `whole.expected`.
  2. See it fail; the harness and the two programs. Both are read once by someone who did not write them, against the library's own manual: a rival is used as its documentation says.
  3. `run.py`: the rows. `page.py`: `validate`, with a good and three bad results in `scripts/bench/test_page.py`.
  4. Run the full scope at 1 MiB here, twice; the two medians of `load_us` differ by less than 10 %, else raise the repetitions.
  5. The bench workflow needs no new step: its full run writes the key. Dispatch it on the branch once and read the artifact.
  6. The page: "Whole libraries", what is measured and the table of what each does by itself, with these first numbers and their machine; `page.py --write`; `git add -A`.
* **accept**: `whole.same`, `gate.perfpage`, the smoke job of the comparison in CI; ACCEPT-LINUX and ACCEPT-CI.
* **stop if**: libconfig's program needs more than its public functions, or the full run gets longer by more than five minutes.
* **docs**: `docs/decisions/D-281.md` and its row; `CHANGELOG.md` "### Added"; `docs/Performance.md` ("Against the other libraries"); `docs/Roadmap.md` (the item stays open until P-18b).

---

<a id="p-18b"></a>
## P-18b - Whole libraries compared: libucl, libConfuse and the page

* **id**: P-18b
* **goal**: libucl and libConfuse are in the comparison of P-18a, and its table is written by CI and not by hand.
* **why**: they are the C libraries nearest to this one: libucl has a schema and merges by priority, libConfuse has a table of typed options with defaults and checks.
* **needs**: the card before it, the harness, landed (named in words, so that `ready.py` can pass before it is)
* **size**: medium
* **version**: 2.8.0
* **status**: done (9647f550)
* **decided**:
  * D-281. After P-18a, whose harness it fills.
  * The pins, in `bench/compare/libraries.cmake`, as the others are, each checked again with `git ls-remote --tags` on the day:
    * `libucl`: https://github.com/vstakhov/libucl, tag `0.9.4`, commit `058286f4f85e2a66130e8bdaddf402d9c78d259c`, 2026-02-17, BSD-2-Clause;
    * `libconfuse`: https://github.com/libconfuse/libconfuse, tag `v3.4`, commit `45b0d08f83190ed20511cfd612e195e6e2d17377`, 2026-08-16, ISC.
  * libucl: `src/ucl_util.c`, `ucl_parser.c`, `ucl_emitter.c`, `ucl_emitter_streamline.c`, `ucl_emitter_utils.c`, `ucl_hash.c`, `ucl_schema.c`, `ucl_msgpack.c` and `ucl_sexp.c`, with `include`, `src`, `uthash` and `klib`, and no `config.h`, which its own header allows. Its program uses `ucl_parser_add_file_priority` for the file, objects of a higher priority for the environment and the command line, and `ucl_object_validate` with a JSON Schema for the types and ranges.
  * libConfuse: `src/confuse.c` and `src/lexer.l`, with the definitions its `configure` would make given in `libs/libconfuse.cmake` (`PACKAGE_VERSION`, `PACKAGE_STRING`, `HAVE_STRINGS_H`, `HAVE_UNISTD_H`, `HAVE_SYS_STAT_H` and what the compiler still asks for). The lexer is not in its git tree as C, so `flex -Pcfg_yy` makes it at the build: `find_program(... flex)`, and without it the configure stops with `bench/compare: libconfuse needs flex`. Its program is a table of `CFG_*` options with defaults and `cfg_set_validate_func` for the ranges.
  * ISC is not a licence that code may be taken from here; nothing is taken, it is fetched and measured.
  * They are in the whole comparison alone, not among the readers: neither reads a format that another row has in the same syntax. `CFB_LIB_NAMES` has them, so `fetch.cmake` and the workflow's cache take them without a change.
  * The page: `history_block` (`scripts/bench/page.py:493`) writes the section "Whole libraries" from the latest full run, after the lookup table: Library, Load (µs), Lookup (ns), Peak (KiB), Code added (KiB), ConfigForge's row marked, the rest by name. A run without the key `whole` has no section. The hand-written table of P-18a goes away; the one of what each does by itself is in the static block, from a new member `does` of each library in `settings.json`.
  * No line over time: four rows a week are a table.
  * Rejected: libconfig++ and Boost.PropertyTree (C++, and the first is the C library again); GKeyFile (a whole runtime with it); inih (no types, defaults or layers: the program would be all by hand).
* **files**: `bench/compare/libraries.cmake`, `bench/compare/libs/libucl.cmake`, `bench/compare/libs/libconfuse.cmake`, `bench/compare/whole/whole_libucl.c`, `bench/compare/whole/whole_libconfuse.c`, `bench/compare/whole/whole.ucl`, `bench/compare/whole/whole.confuse`, `bench/compare/whole/CMakeLists.txt`, `bench/compare/settings.json`, `scripts/bench/page.py`, `scripts/bench/test_page.py`, `.github/workflows/bench.yml` and `.github/workflows/ci.yml` (`flex` among what apt installs, where the libraries are built); last `docs/Performance.md`, `CHANGELOG.md`.
* **steps**:
  1. The pins and `scripts/bench/fetch.cmake`; the two `.cmake` files; both build without a warning of ours, by GCC and Clang, with the flags of the comparison and no others.
  2. The two programs; `whole.same` with all four, seen failing before each.
  3. The section in `page.py`, with a result in `scripts/bench/test_page.py` that has it and one that has not; `gate.perfpage`.
  4. Dispatch the workflow on the branch; read the artifact and the page made of it. Where ConfigForge is behind, the page says so in the sentence above the table, as the readers' does.
  5. `git add -A`.
* **accept**: `whole.same`, `gate.perfpage`, `gate.actionlint`; ACCEPT-LINUX and ACCEPT-CI; a dispatched run of the bench workflow that ends green with four rows.
* **stop if**: a library needs a change to its sources to build.
* **docs**: `CHANGELOG.md` "### Added"; `docs/Performance.md`; `docs/Dependencies.md` (a row each, beside yyjson's); `docs/Roadmap.md` ("Measured against the libraries a program would otherwise use" gets 🟩).

---

<a id="p-19"></a>
## P-19 - One load, faster than every other library's

* **id**: P-19
* **goal**: `whole_configforge` (D-281) loads its 24 settings in less time than libconfig, libConfuse and libucl, and its peak is not above theirs with TOML alone.
* **why**: the first numbers of the whole comparison: a load took 23 µs, and libconfig's 15 and libConfuse's 21. The lookup is the fastest. The maintainer asked to be ahead of the others, and of the version before, in nearly everything and with proof, and in speed first.
* **needs**: nothing
* **size**: large
* **version**: 2.9.0
* **status**: open
* **decided**:
  * Measured by `whole_<library> --time` and by callgrind on a loop of loads, 292,278 instructions at the start against libconfig's 179,169, and by `strace -c`: 13 system calls a load, against 7.
  * After the features of its version: the maintainer wants the plan done before what makes it faster. X-29 is before it.
  * What the first look showed, a load each: the environment is gone through twice, and each variable is copied and checked as a key before its prefix is (400 calls for 200 variables; 55,000 instructions); a key's definition is 1,800 instructions, 24 times; a field's reading 1,300, by three searches for one key; the document's 656 bytes 46,000; `stat` three times, `fstat` twice, `lseek` twice, `fcntl` and a last empty `read` for one file. callgrind counts the wiping of an arena by the byte, which it is not. A quarter-second loop: 20 µs in the program and 2.5 in the system.
  * The order: the system calls of opening a file; memory that is cleared or taken larger than it is used; a key that is hashed, checked or searched for more than once; the environment.
  * What the load promises stays: where a value came from, the contract, what a file may be (a link that is swapped, a file that is not regular), strong guarantees, and frames of 2048 bytes. A check is not dropped for speed; it is done once.
  * The rule of docs/Performance.md for a change: 5 % in its cell with both compilers, and nothing else above 1 % worse.
* **files**: `lib/config/src/`, `lib/base/src/`, `lib/platform/src/`, `lib/text/src/`; last `docs/Performance.md` ("What was tried"), `CHANGELOG.md`.
* **steps**:
  1. The profile by function and by line; the list of what is done twice.
  2. One change at a time, with the count before and after; the ones that do not pay are reverted and written down.
  3. The 18 documents of the reader's comparison and the lookup, unchanged or better.
* **accept**: `load_us` of `configforge` under that of each other library, in the same run, with GCC and with Clang; ACCEPT-LINUX and ACCEPT-CI.
* **stop if**: the next change would break a promise above.
* **docs**: `docs/Performance.md`; `CHANGELOG.md` "### Changed"; `docs/Roadmap.md` ("The aim").
