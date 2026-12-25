# Done, not yet released

Items of the Roadmap marked 🟩: on `main` and verified, not in a published version. Each keeps the heading it had; the Roadmap's row in "At a glance" links here.

## More formats, and what a format is (asked 2026-11-13; not yet cards)

* 🟩 **What a format is, told to the program** (D-97; the bindings
  left). Each codec says, as
  flags a program can read and ask by ("the binary ones that need no
  schema"): text or binary, self-describing or bound to a schema, typed
  or not, readable as a stream or only whole, written or only read. The
  table in Formats.md is generated from the same flags, so the page and
  the code cannot differ.
* 🟩 **Binary formats that describe themselves**, each a reader, its
  standard's vectors and a fuzz target, as CBOR has: MessagePack
  ([X-1](plan/X-formats.md#x-1), D-141), BSON, UBJSON, Smile, Amazon Ion
  and Bencode ([X-2](plan/X-formats.md#x-2) to [X-6](plan/X-formats.md#x-6), D-142). Ion and Bencode are
  read only.
* 🟩 **TLV as it is met, not only as the standards have it** (D-147): DER,
  SIMPLE-TLV and EMV ([X-12](plan/X-formats.md#x-12)), what embedded devices do
  to save a byte ([X-13](plan/X-formats.md#x-13)), and SMPTE's KLV
  ([X-26](plan/X-formats.md#x-26)).
* 🟩 **Formats bound to a schema**: Avro (a container file carries its
  schema as JSON; [X-14](plan/X-formats.md#x-14), D-148), and by a schema
  that the program holds Protobuf ([X-22](plan/X-formats.md#x-22), D-262),
  Thrift ([X-23](plan/X-formats.md#x-23), D-264), FlatBuffers
  ([X-24](plan/X-formats.md#x-24), D-265) and Cap'n Proto
  ([X-25](plan/X-formats.md#x-25), D-266).

## Document Edit commands

* 🟩 **Only some values, and a copy to give away**: `configforge select` and
  `configforge redact` ([C-46](plan/C-edit.md#c-46),
  [C-47](plan/C-edit.md#c-47), D-267).
* 🟩 **A document in a text**, opened where it is named: `--decode`,
  `--promote` and `--embedded-depth` ([C-48](plan/C-edit.md#c-48), D-268). With
  it the [design](research/codec-edit-commands.md) is built.

## The contract

* **A program's own check in the contract** ([C-49](plan/C-change-2.md#c-49), D-269). A
  function on a definition, asked where the range is, whose refusal has the key
  and the place; Python's `Check` and Rust's `Def::check` are it.
* **A contract for a table in a list** ([C-50](plan/C-change-2.md#c-50), D-270).
  `upstream.*.host` is defined once and holds in every element: its type, range,
  default, whether it is required, and which members there may be.
* **Names that are no keys** ([C-51](plan/C-change-2.md#c-51), D-271). A file of
  another program with `Label` and `creation date` is read when its source asks
  for it, by one rule; two names that are one key are refused with both places.

## Ideas

<a id="sizes-predicted-then-checked-2026-11-06-068e065-dea83f0"></a>
### 🟩 Sizes predicted, then checked (2026-11-06; 068e065, dea83f0)

Reading a file starts with a 4 KB buffer and doubles it, copying each
time: a 1 MB file is copied about nine times and peaks near twice its
size, in the transient arena (D-61). The operating system knows the
size already (`fstat`, `GetFileSizeEx`), so the first buffer can be the
size it says. It is a prediction, not a fact - a pipe, a file growing as
it is read, a `/proc` file that says 0 - so the reading loop stays as it
is and only its first capacity changes: a wrong guess costs what today
costs, a right one a single allocation and no copy. The same holds one
step on: the number of keys guessed from the bytes (a line a key, about)
to size the key space and the definitions' index once rather than as
they grow. Done when `bench/` shows the peak and the time for 1 KB to
10 MB files before and after, on Linux and Windows, the numbers go in
Maintaining.md's "Measured" whichever way they come out, and a file
whose size changes while it is read is still read whole.

## From the security pass of 2026-11-11

* 🟩 **A marker-secret gate.** One test drives a marker secret through
  every refusal path and every output and fails if the marker appears.
  Built for the library: `test_marker`, 46 scenarios, strict and with
  fallback, from eight kinds of source, over the error, `explain()`,
  the blind report, the schema, diffs, the fingerprint, log events,
  `cf_live` and store edits; both refusal leaks of the pass fail it
  when put back. What it taught: the marker must sit inside the
  reference (`${MARK`), not before it, or the wording that leaks is
  never reached. Doctor is held to it by `doctor.marker`: every
  command in every format over a pair of full reports that hold the
  marker in each state. An undefined key named like a secret is kept
  as one (D-84).
* 🟩 **A per-decode output budget** (D-82, `test_budget`), in bytes and keys, enforced in the
  flattener so that every codec inherits one bound instead of each
  reader keeping its own. Done when a hostile document of each format
  hits the same named limit.
* 🟩 **A fuzz check comparing arena bytes with input size** (in every libFuzzer harness and `test_fuzz`: four times D-82's bound), so that a
  document which costs a multiple of its size fails the fuzzer and does
  not wait to be found by hand.
* 🟩 **Keying the secret digest.** The library keys it (D-85); Doctor tells
  digests of different keys apart (CFD020). The digest was an unsalted FNV-1a, and
  over a PIN it can be brute-forced offline from a blind report or a
  fingerprint. Done when a digest cannot be tested against guesses
  without a key, and the report schema and `doctor diff` still compare.
* 🟩 **A trusted-directory check**, like sudo's, for drop-in and secrets
  directories: refuse one a user other than its owner or root can write
  to. Done when it is on by default for secrets and opt-in for drop-ins,
  with the decision in Decisions.md: on for secrets and credentials,
  `CF_TRUSTED_DIR` for drop-ins (D-83).
* 🟩 **Doctor `--redact-all`**, on by default in the action, so that a
  report's values are shown to no pull request unless asked for. Done
  when the action's default shows no value and a flag restores it: on in
  the action; `show-values` restores the values (D-86).

## From a review of the whole, 2026-11-14

* 🟩 **A reload names the keys it changed** (card N-7, done). A swap's `"reload"` event
  says the generation and the fingerprints, not which keys moved; a
  program gets those today only by keeping the old snapshot and calling
  `cf_diff`. One `"key-changed"` event a key at debug level, with the
  key and the winning source and never the value, from the diff the swap
  can make, so that a log pipeline can tell what a reload did. Done when
  `test_marker` holds a secret through it and the events are in
  `cf_log.h`'s list.
* 🟩 **The references drawn.** ([F-4a](plan/F-files.md#f-4a)) A key's value may come from others
  (`${...}`), and a renamed key from its old name; `doctor graph` would
  write those edges, and each key's sources, as Graphviz or Mermaid from
  a report, so that a cycle or a long chain is seen rather than read.
  After wave 5, and only if a report's JSON through jq proves not to be
  enough (as with the query language below).
  Closed by [F-4a](plan/F-files.md#f-4a)'s jq filters (docs/Doctor.md 7a): a long chain and
  each key's sources are drawn; a cycle is refused before a report
  exists, so its refusal names it ([F-4b](plan/F-files.md#f-4b), 2026-12-10).

## From reading the project as a newcomer, 2026-11-14

* 🟩 **What the 1.x promise covers, made smaller** (cards S-1, S-2): internals fenced and an experimental tier (D-88, D-89). Functions marked
  INTERNAL sit in eight installed headers (`cf_ks_*` among them),
  exported for Doctor and the tests; a program can call them and will
  break in a minor release. Move them behind a macro a program does not
  define (`CF_INTERNAL_API`, set by Doctor's and the tests' builds) or
  into headers that are not installed; and add an experimental tier,
  `CF_EXPERIMENTAL`, for a new function's first release, outside the
  promise and marked so in `docs/API.md` and `gate.abi`. Done when
  `gate.abi` holds only the promised symbols and a consumer test that
  calls an internal one fails to compile.
* 🟩 **A program's files where its platform keeps them.** (D-124, [C-11](plan/C-change-2.md#c-11)) Design.md
  promised that `cf_app` would read the user's and the system's files
  from the platform's places; D-09 closed `cf_app` without them, so every
  program writes the XDG, `%APPDATA%` and `~/Library/Application
  Support` code itself - the repeated code this library exists to
  remove. `cf_builder_app_files(b, "myapp", "toml")`: the system file
  and its `conf.d` at `CF_RANK_SYS_FILE` (`$XDG_CONFIG_DIRS` or
  `/etc`, `%PROGRAMDATA%`, `/Library/Application Support`), the user's
  at `CF_RANK_USER_FILE` (`$XDG_CONFIG_HOME`, `%APPDATA%`,
  `~/Library/Application Support`); a missing file is no error, and
  `explain()` names each path it looked at. Opt-in: `cf_app` stays as
  D-09 has it. Done when the three platforms' paths are tested with a
  fixed environment and `layers.c` uses it.
* 🟩 **Profiles.** (D-120, [C-7](plan/C-change-2.md#c-7)) `--profile`, or `NAME_PROFILE`, adds
  `config.<profile>.<ext>` above the base file at each of the places
  above, as .NET's `appsettings.Production.json` and Spring's profiles
  do; the report's `profile` is then the library's, not only Doctor's.
  With the item above.
* 🟩 **A read of a key the contract does not have, noticed.** (D-121, [C-8a](plan/C-change-2.md#c-8a) and [C-8b](plan/C-change-2.md#c-8b))
  `cf_get_int(cfg, "server.prot", 8080)` returns 8080 without a word,
  and so does reading a text key as an int, contract or not; C++ and
  Rust catch both with typed keys, C does not. Opt-in, beside
  `cf_builder_track_reads`: a read that finds no definition, or the
  wrong type, is recorded - not logged, since a read takes no lock and
  may be on any thread - and `cf_misreads()` and the report list them,
  and Doctor's CFD021 reports them (CFD020 is H-8b's). Done when both mistakes in a test
  program reach `doctor lint`.
* 🟩 **Help, completions and a sample file from the contract**. The
  library supplies `--help` through `cf_usage` (N-6), held to the contract
  by tier 1's help test. `configforge gen` writes Bash, Zsh, Fish and
  PowerShell completions ([C-6a](plan/C-change.md#c-6a)), a man page and
  TOML and YAML samples ([C-6b](plan/C-change.md#c-6b), D-119). INI,
  `.properties`, dotenv and JSON5 samples wait.
* 🟩 **Durations and sizes.** An integer definition can use the built-in
  `duration` or `size` unit. JSON Schema declares it with `x-unit`.
  Readers accept text such as `"1h30m"` and `"512MiB"`, and store the
  value as milliseconds or bytes. `cf_emit` writes the integer. The
  report includes the definition's unit, and `explain()` shows the
  original text. The [Guide](Guide.md#durations-and-sizes) lists the
  abbreviations. TOML dates and YAML timestamps remain candidates if
  requested.
* 🟩 **Values migrated, not only renamed** (D-122, [C-9](plan/C-change-2.md#c-9)). `replaced_by` moves a value
  to a new name; nothing converts it (`timeout_s` to `timeout_ms`) or
  splits one key into two. A function on the definition, run on the old
  key's winning value, its result offered at the same rank, the
  provenance saying "from timeout_s, converted". Done when
  `migration.c` shows a unit change and `explain()` names the old key.
  Splitting one key in two is left to the maintainer (docs/plan/C-change-2.md, [C-9](plan/C-change-2.md#c-9)).

## Tools, distribution and digests, 2026-11-14

* 🟩 **Doctor does one job; the other two get tools of their own** (three programs behind `configforge`; Doctor's aliases go in 1.8.0 (T-5))
  (cards T-1, T-2, T-3; T-5 drops the aliases in 1.8.0).
  Doctor gathers three kinds of command, and wave 5 would add more:
  reading reports (explain, dump, diff, history, blame, lint, parity,
  emit), which is what it is for; the contract and generated code
  (`check --schema`, `gen`, and the planned `schema --from`,
  `gen --lang`); and formats (`formats`, the planned `convert`). Three
  programs, each beside the library it serves, behind one front door
  as git has it: `configforge <command>` runs `configforge-<command>`,
  so `configforge doctor explain` (as Doctor.md already writes it),
  `configforge gen`, `configforge convert`. Done when Doctor holds only
  the report commands, the others answer under their own names, and the
  GitHub Action and the docs use the new names; the old Doctor commands
  stay one minor release as aliases that say where they went.
* 🟩 **The serialization library's own tool** (formats, detect, check, dump and convert, D-94; cards T-3, T-4,
  W5-V1). Once that library is a
  target of its own: convert a document from one format to another as
  a stream of the codecs' events - nesting and arrays kept, no key space
  and no contract on the way - and say what the target cannot hold;
  pretty-print, check that a file is well formed, tell the format from
  the bytes, and dump a binary one (CBOR, TLV, the image) with each
  value's byte offset. Distinct from exporting a configuration (its
  layers merged, typed by its contract, written by `cf_emit`), which
  stays with ConfigForge. Done when every built-in codec converts to
  every other that can hold the document, held by the conformance
  suites' documents round-tripped through each.
* 🟩 **A running program asked for its report.** (D-123,
  [C-10a](plan/C-change-2.md#c-10a) and [C-10b](plan/C-change-2.md#c-10b)) Spring Boot's
  `/actuator/env`, kept within the library's rule that it owns no
  thread: a function that answers one request on a descriptor the
  program's own loop accepted, with the value-blind report, and
  `configforge doctor pull unix:/run/myapp.sock`. Done when an example
  serves it from `cf_watcher`'s kind of loop and Doctor reads it.

## Suggestions of 2026-11-17 (not yet cards)

* 🟩 **verify sees the version CI sees.** A staged `verify` copy carries
  its base commit ID before pending changes are committed, and
  `gen.version.id` requires it. A plain directory copy can still report
  no Git ID ([L-13](plan/L-tools-2.md#l-13)).
* 🟩 **The release built twice, compared byte for byte** (card N-2, the Linux musl archive). Provenance
  attestations say where an archive came from; a reproducible build
  says it is what the source makes. The release workflow builds the
  Linux archive twice in clean trees and fails if they differ.
* 🟩 **`configforge gen --lang <lang>`, open to more languages** (D-95, D-110). Today
  `gen` writes one contract, in C (`tools/gen/contract.c`). Each
  language becomes a generator behind one interface (its name, its file
  extension, and a function from the contract's model to text), held in
  a table. The languages shipped with the project (C first; C++, Rust
  and Python next, as the bindings have them) are entries of that same
  table, not a special path, so adding one is adding an entry and its
  test. A generator outside the tree is found the same way: a program
  named `configforge-gen-<lang>` on the PATH, handed the model as JSON
  on its input, the way `git` and `cargo` find their subcommands. A
  `--lang` with no built-in entry and no program fails with the list of
  what is there; `--lang` absent keeps today's C. Placed (2026-11-19):
  the table is W5-G1's, the outside generators W5-G4 after W5-G3.
* 🟩 **Tests that convert between every pair of formats** (D-109). For each
  document of the conformance suites and the fuzz corpora: read it in
  format A, write it in B, read it back, write it in A, and require the
  model to be the same, or the refusal to name what B cannot hold (a
  NaN in JSON, a mixed-type array in TOML, a key order XML keeps and
  INI loses). Every ordered pair, not only a few; a fuzz target that
  takes a random document through a random chain of formats; the
  values at their edges (the largest integers, reals that do not
  round-trip in fewer digits, empty keys, deep nesting, every Unicode
  plane, a NUL inside a string). What one format loses is written down
  per pair, in a table the test checks.
* 🟩 **A page of the project's limits.** `docs/Limits.md`; `gate.limits`, `unit.test_limits`. What the
  library does not do and what it will not take, in one place, so a
  user learns it before they depend on it. The build limits
  (`CF_KEY_MAX`, `CF_PATH_MAX` and the rest, today in the README's
  "Limits and the stack budget"), the decode budget (D-82) and depth
  limit, the largest document each format reads and why, what each
  format cannot hold and what a conversion loses (the pair table
  above), the platforms tested and those only built, the C versions,
  thread rules, what is not proven (Safety.md), what is not claimed
  (Compliance.md), and the features not offered (a schema language, a
  network source, writing comments back) with the D-number that
  decided each. Each number on the page is read from the build options
  or a test, and a test checks the page against them, so it cannot
  drift.
* 🟩 **Small embedded systems: everything optional, a minimal build
  that stays minimal** (card A-11, D-157, L-18a and [L-18b](plan/L-tools-2.md#l-18b)). CI checks
  both Cortex-M4 code size and stack use. The library will gain many features (the modes
  above, SWAR and SIMD, gen's languages, every format); each one is a
  `CF_WITH_*` option, and none is required by the core. The `minimal`
  preset (today: codecs only, short limits, a 1 KiB stack budget,
  unreached code dropped) stays the floor, and CI holds it to numbers:
  its `.text` and largest stack frame on a Cortex-M build are gated,
  so a new feature that leaks into it fails. Beyond `minimal`, presets
  by need (`embedded-json`, `embedded-cbor`: one format, DOM or SAX,
  fixed arena, no heap, no stdio). The README reports each part's
  measured savings on x86-64 and Cortex-M4; the parts can overlap.
* 🟩 **Profiles: features turned on and off by name** (card A-11, D-105). The options
  grow (`CF_WITH_*` for each format, mode, backend and source), and a
  user should not have to learn forty switches to get a sensible build.
  A profile is a named set of options, chosen with one setting
  (`-DCF_PROFILE=embedded-json`, or a CMake preset of the same name):
  `full` (everything that builds on the host), `default`, `minimal`,
  `embedded-json`, `embedded-cbor`, `misra` (Compliance.md),
  `server` (every format, SIMD with run-time dispatch, threads). A
  profile is a file in `cmake/profiles/`, one option a line, so a user
  can copy one and keep their own beside their project
  (`-DCF_PROFILE_FILE=...`). Any option set by hand after the profile
  wins over it, and the configure step prints the profile, every option
  that differs from it, and the resulting size estimate from the
  README's table. The chosen profile is written into
  `cf_build_options.h` and the build id, so a report says which build
  produced it. Each shipped profile is built in CI.
* 🟩 **The C version raised only where it must be, and said so** (card A-11, D-106). C89
  stays the floor for the core: code already written in C89 is not
  rewritten for a newer standard unless it has to be. Where a part
  needs more - a dependency's header (libfyaml needs C11 today, the
  macOS user defaults C99), SIMD intrinsics and run-time dispatch (C99
  at least), `_Atomic` or threads - that part alone is compiled at the
  higher version, through one CMake helper
  (`cf_source_needs_c(<file> 99 REASON "...")`), never by raising the
  whole target. The helper prints a configure-time warning naming the
  file, the version and the reason (dependency, optimization,
  platform), records it in the build id, and adds it to a list a gate
  checks: a source compiled above C89 that is not on the list, or a
  list entry whose reason is empty, fails. A profile that must stay C89
  (`minimal`, `misra`) refuses any part on the list, by name, at
  configure time. `docs/Limits.md` shows the list.
* 🟩 **The YAML reader: no second document table** (N-4, [K-5a](plan/K-correctness.md#k-5a), [K-5b](plan/K-correctness.md#k-5b)).
  YAML delivers one root table to the sink. TOML bounds the joined header
  and dotted key path; INI bounds section nesting. The readers and
  `cf_format_limits` agree on those limits (D-109).
* 🟩 **One diagnostic model across formats** (cards A-10, N-13, [K-6a](plan/K-correctness.md#k-6a), [K-6b](plan/K-correctness.md#k-6b): place, reason, severity and weakness, shown by the tools). Each reader reports a
  refusal its own way today, as far as the formats differ; a single
  diagnostic record (code, severity, byte offset, line and column, the
  format's own detail, and the CWE or known-weakness id when the
  refusal is a defence) used by every reader, the report and Doctor,
  so a test of "the same bad input refused the same way in every
  format" can be written, and a user filters by code rather than by
  message text. To check first how far the readers already share one.
  The byte offset is built ([K-6a](plan/K-correctness.md#k-6a), D-138: `cf_error.offset`, experimental in 2.0); the tools show it with [K-6b](plan/K-correctness.md#k-6b).
* 🟩 **A feature matrix generated from the build** (card A-12; `gate.matrix`). The README's
  tables of options, sizes, profiles and per-target status (Arm entry
  above) are produced by a script from the CMake options, the profile
  files and CI's results, and a gate fails when the committed tables
  differ from what the script makes, so the documentation of what can
  be turned off never falls behind the options themselves.
* 🟩 **Documents kept short.** `docs/Decisions.md` is over 4,300 lines:
  its index stays where it is, and each decision's text moves to
  `docs/decisions/D-NN.md`, linked from the index, so a reader opens
  one decision rather than scrolls past ninety. The Roadmap's finished
  items move to a page of their own, the Roadmap keeping what is left.
  [G-1a](plan/G-guides.md#g-1a): the tools follow; [G-1b](plan/G-guides.md#g-1b): the split ([G-1b](plan/G-guides.md#g-1b) done); [G-2](plan/G-guides.md#g-2): the finished items ([G-2](plan/G-guides.md#g-2) done).

## For the people who change configuration (side discussion, 2026-11-19; not yet cards)

* 🟩 **`configforge diff a.yaml b.json`: two files, any formats, compared
  by value.** What exists: `configforge doctor diff` compares two
  *reports* (a program's resolved configuration, `cf_report`).
  **Flat slice built (N-1):** `configforge diff` compares two plain
  scalar mappings across readable formats, ignoring key order and
  scalar spelling. It lists changed keys without values or digests.
  Nested tables, named by their whole path, were built in N-5. The first
  array slice compares named arrays of scalars (card N-8), and N-14
  compares arrays of tables element by element. [C-1a](plan/C-change.md#c-1a)
  compares arrays of arrays at one level.
  With a contract (`--schema`, cards [C-1b](plan/C-change.md#c-1b), [C-3a](plan/C-change.md#c-3a)) units are compared as values (`30s` is `30000ms`,
  durations and sizes) and a line says whether the new value is out of range and whether the key is a secret,
  which plain semantic diffs (dyff, graphtage) do not do.
* 🟩 **Git shows configuration changes by value** (card N-3: the difftool recipe). N-3 adds a
  [repository-local Git difftool recipe](Tools.md#git-difftool-for-json)
  for modified flat JSON mappings. It lists changed keys without values.
  The `textconv` driver for `git diff` and `git log -p` is built (card N-16:
  `configforge codec textconv`; values shown, unsorted, a refused file shown
  as it is). What is left: sorted output, and contract-aware redaction.
* 🟩 **A pull request that changes configuration, reviewed without a
  report** (card N-15, dfc1fed). What exists: `actions/doctor` with `base` and
  `comment: true` diffs the base branch's report against the head's and
  keeps one comment on the pull request up to date; with `config:` it
  also diffs each matching file's base and head versions by the command
  above and keeps a second comment that lists the changed keys per file
  (N-15, 1.9.0; keys only, never a value). With `schema:` (card [C-3b](plan/C-change.md#c-3b)) the
  keys are checked against the contract in the repository, and the comment
  says which are out of range and which touch a secret.

## From the maintainer, 2026-11-26 (not yet cards)

* 🟩 **An analysis tool for configuration files.** `gen check --report`
  builds a predicted report from the contract and the supplied files;
  Doctor lints it without assuming what a running program read. The same
  tool reports contract violations, overrides and checked-file candidates
  for sensitive settings without showing their values. Observed reports
  record reads and misreads; Doctor drift finds definitions no supplied
  report read. The Guide also includes editor schema and Conftest recipes.
  See [Y-34 through Y-38](plan/Y-asked.md#y-34).
