# Roadmap

The state of the work, kept true in the same commit as the work - so that
whoever picks this up next, on whichever machine, knows what is next,
what is known to be wrong, and what has been thought of and not built.

Each item says **why** it matters and **what done looks like**, and
carries a mark for how far it has come. "At a glance" is the whole list
in one table; the sections after it are the detail.

The Roadmap says what is wanted and why; the order of the work and its
cards are in `docs/Plan.md` (its index is generated) and
`docs/plan/Layout.md` (stage 0, then each module). A card that lands
marks its Roadmap item here.

## Status

### Marks

Every item carries one mark, which moves one way as the work does:

| Mark | Stage | Means |
| :--: | ----- | ----- |
| ⬜ | idea | thought of; not chosen yet |
| 🟦 | chosen | accepted as work, or decided (a D-number), nothing built |
| 🟨 | under way | partly in the tree; the item says what is left |
| 🟩 | done | on `main`, verified at tier 1, CI green |
| ✅ | released | in a published version (the CHANGELOG names it) |

A released item leaves this page:
the CHANGELOG names it, and [Features](Features.md) says what a user can do
with it, if it is something a user sees.

### The serialization library, and a repository of its own

It is a library target of this repository, with its symbols, its install and its
version macros (S-3 to S-5, D-90). What is left:

* **A repository of its own** once that library has users of its own,
  or at 2.0, whichever is first ([M-37-m](plan/M-maintainer.md#m-37-m), parked). A second amalgamation of the
  serialization library alone comes with it (S-4 left it out: a second
  distribution form to gate, for a library nobody asked for alone).

Doctor stays here as a package of its own (it already ships as its own
binary and depends only on the report's schema), and so do the Rust and
Python bindings, tested with the C they wrap. The platform layer, the
sources and diag are not split: without the core they mean nothing.

## Release follow-up

1.0.0 was published with three known round-trip defects, before the
agreed work was complete. Their corrections are in the unreleased
CHANGELOG section: long JSON/TOML values, literal references on emit,
and refusing a value/container key collision (D-57). The existing
1.0.0 archives still have those defects.

The report follow-up also found that sensitive defaults appeared in
blind reports' definition metadata, and an unsupported report mode
could expose values under a `blind` label. The unreleased fixes cover
both whole reports and single-key JSON. Reports made with an affected
build must not be assumed value-blind merely because of their label.
The existing 0.2.0, 0.3.0, 0.4.1 and 1.0.0 release notes now warn
about this; their tags and archives have not been replaced.

A deferred item remains open. Passing the release matrix does not
complete an unimplemented feature, and publishing a version does not
complete this roadmap. No further release is planned until the agreed
work and its validation are complete.

### Left of the plans of 2026-11-05 to 2026-11-07

Their items are done and are in the CHANGELOG; the plans are in git (`git log --
docs/Roadmap.md`). Not built, and not chosen:

* ⬜ GNOME's settings (gsettings) as a source, where the platform is at hand to test.
* ⬜ The other scopes of macOS's user defaults (this host, any user, a managed
  profile), each a source at its own rank (D-87, option c).
* ⬜ C++20 modules (`import configforge;`).

## Ideas

New ideas go here until they are accepted.

### Found by porting tinyproxy (2026-12-24)

The fixes are in 2.4.0 (G-9's notes). What is left are ideas:

### From a review of the whole, 2026-11-14

Read against the code: the secret digest, `--redact-all`, a mistyped
secret and a writable secrets directory are cards already (H-8a, H-6,
H-7, H-5); generated code from one contract is wave 5; editing a file
in its own format is wave 6; the reload events already carry the
generation and both fingerprints (`cf_log_event`, 1.1). SipHash-2-4
under a key, as H-8a has it, is a keyed pseudorandom function, which is
what a digest that cannot be tested against guesses needs; an HMAC over
SHA-256 would add a hash to the library for no gain here. What was new:

* 🟨 **Used by a program not written for it.** Every example here was
  written for the library. One small open-source daemon whose
  configuration code is replaced by this library, in a fork, shows what
  the guide does not: what is awkward, what is missing, how much code
  goes. Done when the change is published with what it found, and each
  finding is a fix or an idea here. tinyproxy is ported and what it found is
  below and in 2.4.0 (G-9); publishing it is [G-9-m](plan/G-guides.md#g-9-m).
* A format is added for what it brings: each card in "More formats"
  says which of the categories (D-97) it fills that no codec here fills
  yet, or which programs keep their configuration in it, and what it
  costs - its lines, its fuzz target, its suite. The order inside each
  group follows from that.

Weighed and left: automatic migration of old files beyond what
`replaced_by` already does on read is wave 6's work once a file can be
written back in its format, and a value policy per profile ("no debug
log in production") is a jq expression over a full report today
(Doctor.md, 7a).

### From reading the project as a newcomer, 2026-11-14

Measured on that day: no package registry carries the library
(crates.io, PyPI, vcpkg and ConanCenter all answer "not found", though
`packaging/` holds the recipes), each 1.5.0 archive was downloaded
once, and 345 functions are exported under the 1.x promise, five minor
releases in nine days. Nothing below is a format; most of it is what a
first user meets. In the order proposed:

* 🟨 **Published where programs get their libraries.** The crate on
  crates.io, the wheel (with its shared library) on PyPI, the vcpkg and
  ConanCenter recipes submitted upstream, a Homebrew tap; each from the
  release workflow, after the GitHub release. The jobs, a wheel for
  each platform and the Homebrew formula are in the tree (D-183); each
  registry is set up once by the maintainer. Done when `cargo add configforge`,
  `pip install configforge` and `vcpkg install configforge` work on a
  clean machine, and CI installs each in a job of its own. Go and .NET
  (wave 7) wait for this.
* 🟨 **Byte order, word size and a bare-metal target in CI.** (The jobs
  are in CI; that they are required is [L-17-m](plan/L-tools.md#l-17-m).) CI ran
  x86-64 and arm64, both little endian: the swaps in CBOR, TLV and the
  image (always little endian, ImageFormat.md) never run on a host that
  needs them, and nothing 32-bit runs. Jobs under qemu-user for s390x
  (big endian) and i386 or armv7 (32 bit), running the suite (job
  `targets`, L-17, D-156); and an
  `arm-none-eabi` build of the `minimal` preset for a Cortex-M, with
  the size of each `CF_WITH_*` part from that build in the README's
  table. Done when the three jobs are green and required.
* 🟨 **Trust that can be checked from outside.** The OpenSSF Scorecard
  workflow is done (L-2; its badge shows after its first run on `main`),
  and so is the job that builds the Linux musl archive twice and
  compares the bytes (N-2). The OpenSSF Best Practices badge is not.
  Done when the badges are in the README.

### Tools, distribution and digests, 2026-11-14

* 🟨 **Distribution, as infrastructure.** (The workflows, the wheels, the recipes and their CI are in the tree, D-183 and D-263; the accounts and the submissions are the maintainer's.) Publishing from the release
  workflow by trusted publishing (OIDC: PyPI and crates.io accept it,
  so no token is kept in the repository), wheels for each platform;
  recipes submitted to vcpkg, ConanCenter, Meson's WrapDB, the Bazel
  Central Registry and conda-forge, a Homebrew tap; for embedded
  targets the ESP-IDF Component Registry, PlatformIO's registry and a
  Zephyr module; the GitHub Action in a repository of its own with
  `action.yml` at its root, as the Marketplace requires. Discussions
  open; downloads, traffic and issues counted once a month into
  Maintaining.md. Done when each channel installs a release on a clean
  machine in CI.
* 🟨 **Being found.** (The playground is done, G-8; the rest is [G-12-m](plan/G-guides.md#g-12-m).) A playground on the documentation site: the
  library built to WebAssembly, a few files and a contract pasted in,
  `explain()` and the provenance shown, nothing installed (G-8). An honest
  comparison page (libconfig, inih, toml++, figment, .NET's
  `GetDebugView`); a short terminal recording; two articles - "why is
  the production value what it is" and a C89 YAML reader that passes
  all of yaml-test-suite; then the C, C++, Rust and embedded
  communities and the curated lists (the page, the recording, the articles
  and the posts: [G-12-m](plan/G-guides.md#g-12-m), parked). Written in the project's voice, as
  every document here. Done when the playground is live and the
  articles are published.

### Critical-system standards, and large files (asked 2026-11-16; not yet cards)

* 🟨 **Critical-system standards, checked by machine** (cards N-9 and N-10 for
  the first step, cppcheck on the libraries with every class, none left: done;
  N-19: `gate.misra` runs the MISRA addon over the `misra` profile's sources
  and every one of the 6,337 reports is recorded, in
  `docs/compliance/deviations.txt`, as a deviation, a tool error or a backlog
  line a later card lowers; L-12a: no backlog in a public header (D-151);
  L-12b: the matrix of every rule, `docs/compliance/Matrix.md` (D-152);
  L-12c: the compliance report attached to each release (D-153)). MISRA C first,
  then SEI CERT C's rules no tool sees, a CWE table (L-29), and MISRA C++:2023
  for the wrapper ([L-30-m](plan/L-tools.md#l-30-m), parked); each rule's status in a matrix, each deviation in a
  record, and a gate (`gate.misra`, cppcheck's MISRA addon on a `misra`
  profile build) that fails a violation with no record. Standards
  disagree (MISRA's no-heap and single-exit rules against CERT's
  practice; MISRA's no-stdio against reading files), so each conflict is
  decided once, and the standards left out are named with why
  (`docs/Compliance.md`). Nothing is called "certified" until a
  qualified tool has run. Done when the gate is in CI and the
  compliance report is attached to a release. Belongs with 1.9.0's
  "outside trust checks". Found on 2026-11-16: the library's own
  sources have never run through cppcheck (the `configforge` target is
  made before `configforge_setup_cppcheck()`; only tests and tools are
  checked), and a first run on the serialization sources reports
  `uninitvar` and `variableScope`; turning it on for both libraries, and
  answering what it finds, is this item's first step.
* 🟨 **Large files, and SIMD as an option** (cards P-1, P-2, P-3 for the
  measurement and SWAR; SIMD a card after them). Configuration is small, but
  a format library is also handed documents of megabytes (data in CBOR,
  MessagePack, JSON exports). First measure: 1.8.0's benchmark gains
  documents of 1, 16 and 256 MiB and says where time goes. Then, if the
  scanning (UTF-8 validation, whitespace and escape search) is where it
  goes: a portable word-at-a-time (SWAR) path in C89, for every target;
  and after it, SIMD behind a build option (`CF_WITH_SIMD`, off by
  default), for the targets that have it (SSE2/AVX2, NEON) and not
  required of the rest. The scalar path stays the reference: every
  vector path is tested against it on the same inputs, and the fuzzers
  run both. Not before the measurement says so. Measured (P-1): the
  benchmark reads documents of 1, 16 and 256 MiB and `docs/Performance.md`
  has the baseline. P-4 measured allocation on Linux and Windows. Faster
  arena wiping cut a 16 MiB JSON builder load from 1.16 s to 1.04 s on
  Linux. All three sizing trials exceeded the memory limit for acceptance.
  [Allocation measurements](Performance.md#allocation)

### Suggestions of 2026-11-17 (not yet cards)

* 🟨 **Infrastructure behind abstractions.** Decided on 2026-11-19,
  every layer at once, in `docs/plan/A-architecture.md` (D-100 to
  D-108: the components under `lib/`, the vector library, one copy of
  each text helper, composed codecs, the build-time layers, profiles,
  the C version per file, one refusal model, every text UTF-8 inside);
  built from 1.8.0 (A-1b, A-7, A-8, A-9 and A-10 done). As first
  written: Every capability the
  readers lean on - the byte scans, number parsing, memory, the
  processor's features - is reached through an internal interface with
  a scalar reference behind it, never called directly from a format.
  A format asks "find the next of these bytes" or "parse this number";
  which implementation answers is the layer's business. This is what
  lets one optimization serve every format, a backend be swapped or
  turned off at build time, and the MISRA profile keep only the scalar
  forms. It is the shape the items below build on, and the sources'
  new layout (above) is where it starts.
* 🟨 **The aim: beat the others at everything, and say where it does.**
  The benchmark (P-1, and 1.8.0's comparison) runs the same documents
  through yyjson, simdjson and RapidJSON for JSON, and through each
  format's best-known C or C++ reader for the others (to be listed:
  libyaml and rapidyaml, toml++ and tomlc17 (tomlc99's successor;
  tomlc99 calls itself obsolete), tinycbor and libcbor,
  inih, expat and pugixml). Each measure is its own line - parse speed,
  print speed, memory, code size - per format and size. Winning every
  line may not be possible; the README leads with the lines it wins,
  and the page shows all of them, losses included, with the machine and
  compiler. Built (P-1b), first round: 11 libraries in 6 formats; the
  README's lead lines wait for the first weekly run. Print speed: JSON,
  three libraries (P-11, D-167); ConfigForge's own line waits for a
  compact JSON encoder. Whole libraries (D-281): a lookup is the fastest of
  the four, and so is one load since P-19 (2.9.0): 14.0 µs against libconfig's
  15.6 with GCC, 13.9 against 14.1 with Clang. Behind still: the peak memory, about
  80 KiB above libconfig's with TOML alone, and the size of the code.
* 🟨 **A SWAR and SIMD backend, in C89/C99, possibly a library of its
  own** (the `lanes` library, A-2, da0dd49, with a scalar form and a SWAR backend, P-2, e0c0904; the SIMD tiers and run-time dispatch remain). The gap, as checked on 2026-11-19 against the libraries'
  own pages: every piece exists somewhere, the whole does not.
  Highway (C++17), xsimd (C++17), EVE (C++20), libsimdpp (C++14) and
  qlibs/swar (C++20, SWAR only) are C++. SIMDe (C99) maps one
  instruction set's intrinsics onto another and chooses at build time.
  nsimd (MIT) comes closest: C89 where it can, C99 otherwise, one
  portable vocabulary over SSE2 to AVX-512, NEON and SVE, and a scalar
  target - but its extension is chosen when it is built, and it has no
  SWAR tier. VOLK (LGPL-3.0) and Simd Library (MIT, a C API over C++)
  dispatch at run time over scalar bases, for radio and image kernels.
  simdutf has a C11 API for text only; cpu_features (C99) only
  detects. Among those checked, none combines a C89 SWAR tier, a
  scalar reference per operation, C99 SIMD tiers and automatic
  run-time dispatch behind one C API for byte-oriented operations
  (find any of a set, run length, eight digits to a number). "Among
  those checked": the search was not exhaustive, and nsimd's activity
  is unconfirmed. Its shape:
  * **Operations, not instructions.** Each operation (find a byte of a
    set, a run below a value, a byte-class mask, eight digits to a
    number, compare, count) has a scalar form (the reference), a SWAR
    form in C89 (32- and 64-bit words) and SIMD forms in C99.
  * **Lanes.** A register is a vector of lanes whose width the caller
    picks: a 512-bit register as 64 bytes, 32 16-bit, 16 32-bit or 8
    64-bit integers; SWAR does the same within a word. The operations
    are written per lane width, so a number parser and a byte scanner
    share one vocabulary.
  * **Detection, at build time and at run time.** The build knows the
    architecture (x86, x86-64, Arm, AArch64), the endianness and what
    the compiler can emit; the run finds what the processor has (CPUID
    and XGETBV on x86, the auxiliary vector or the system's query on
    Arm). Endianness matters only where a mask is turned back into a
    byte's index; that step has a form per byte order, tested on a
    big-endian target (s390x or PowerPC under QEMU in CI).
  * **Choice in two stages.** First manual: the program names the
    backend (the build option, or a call at start-up), on the
    assumption that the programmer knows the target. Then automatic:
    the best the processor has, falling back in order - AVX-512, AVX2,
    SSE4.2, SSE2 on x86; SVE, NEON on Arm - then SWAR, then scalar.
  * **Every part on or off at build time.** `CF_WITH_SIMD`,
    `CF_WITH_SWAR`, and one option per instruction set and per lane
    width, so an embedded build carries only what its target runs, and
    the MISRA profile carries the scalar forms alone.
  * **Tested against the scalar form**, every operation, every backend
    the CI machine has, with the fuzzers comparing them.
  * **Inspiration**: SIMDe (portable intrinsics in C), xsimd and
    Highway (one source for many instruction sets; Highway's run-time
    dispatch), qlibs/swar (the SWAR vocabulary).
  It grows out of P-2's `swar.h` rather than ahead of it: built inside
  ConfigForge first, split into its own repository only if a second
  project wants it (the shared-tools rule: upstream only what is
  repeated).
* 🟨 **A live optimization and benchmark page.** `docs/Performance.md`
  (P-1 opens it) becomes a page CI keeps current: every push to main
  runs the benchmark, appends its numbers to a history kept on a branch
  of its own or in the Pages site, and the page draws each format's
  line over time against the other libraries, with the commit of each
  point and the machine. A change that moves a line shows on it the day
  it lands; the instruction-count gate (P cards, "What keeps a gain")
  stays what fails a build, the page is what shows the trend. Each
  optimization tried, kept or reverted, is listed on it with its
  numbers, so the page is also the log of what was learned. Built
  (P-1b), first round: 11 libraries in 6 formats; the README's lead lines
  wait for the first weekly run.
* 🟨 **Benchmarks fair, and without mercy.** Fair: every library is
  built with the same compiler and flags, at its own recommended
  settings, from a named version; each is asked for the same work (a
  library that validates is not set against one that does not, or both
  are run both ways); the documents, the scripts and the raw numbers
  are published so anyone can run them; the machine and its state
  (frequency scaling off, pinned cores) are recorded. Without mercy:
  the documents are chosen to hurt - all-escape strings, numbers at
  every edge, nesting to the limit, one huge array, many tiny files,
  invalid input that fails late, 256 MiB and beyond, a cold cache and
  a warm one, one thread and every thread; memory and code size are
  counted, not only speed; and a case ConfigForge loses is kept on the
  page, not dropped. Built (P-1b), first round: 11 libraries in 6
  formats; the README's lead lines wait for the first weekly run.
* ⬜ **Arm supported well, added as devices can be reached.** Today CI
  runs arm64 as macOS (`macos-latest`) and as Linux (the `arm64` job, the suite and the sanitizer preset), and the entry above adds armv7 and a
  Cortex-M build under qemu. The aim: AArch64 and 32-bit Arm (Cortex-A
  and Cortex-M) as first-class targets - NEON in the SIMD backend, SVE
  where present, unaligned access and alignment faults handled (the
  `memcpy` rule), big-endian Arm considered, and the `minimal` build's
  size per Cortex-M class in the README. Because not every device or a
  working qemu is always at hand, the support is listed per target with
  how it was shown: **tested on hardware** (named board, date),
  **tested under qemu**, **built only**, **not tried**. A target moves
  up the list as a device or an emulator run becomes available, and a
  test run on hardware or under QEMU is recorded with its date and the
  commit it ran (L-19b, D-158). Built-only
  targets are still built in CI so they do not rot. Its per-target list is
  `docs/targets.txt`.
* 🟨 **Differential fuzzing against the other readers** (card N-12, d8a0cfa: YAML against libyaml, a nightly exploratory target; card K-4a: JSON against yyjson, the `diffs` job, with the rule file and line buffer the targets share in `tests/fuzz/diff_known.c`; card K-4b: TOML against tomlc17; card K-4c: CBOR against tinycbor; card K-4d: XML (well-formedness) against libxml2's SAX2 parser; other formats remain). The same input
  goes to ConfigForge and to another library's reader for the format
  (yyjson or RapidJSON for JSON, libyaml for YAML, toml++ for TOML,
  expat for XML, tinycbor for CBOR). Where one accepts and the other
  refuses, or both accept with different values, there is either a bug
  or a confusion an attacker can use (two programs reading one file
  differently). Each such case found is a test here, with the decision
  of which reading is right and why. Built on the fuzz targets that
  exist, in a CI job of its own, since it links the other libraries.
* ⬜ **OSS-Fuzz.** ClusterFuzzLite runs on every change (`cflite`);
  OSS-Fuzz would fuzz the project continuously on Google's machines,
  report crashes privately, and give a public, checkable "fuzzed by
  OSS-Fuzz", a claim the README can make. An application to the
  project, with the existing fuzz targets and their build script.

### For the people who change configuration (side discussion, 2026-11-19; not yet cards)

Most of the people a configuration library touches do not write code:
they change configuration, and the incidents they live with start
there. ConfigForge is to be a **lens over the stores they already use**
(git, files, Consul, etcd), not a store of its own: a configuration
server would turn a C library into a service to run, against the
critical-system aim, and the field of stores is crowded (Consul, etcd,
AWS AppConfig, Spring Cloud Config; the name "Vault" is HashiCorp's).
The lens is meaning: a diff of values rather than of text, provenance,
the contract's checks, secrets kept out. Four first steps, each mostly
from parts that exist:

* 🟨 **Drift across many hosts.** What exists: `doctor diff` compares
  two environments, origin drift is CFD002, and `doctor drift` (N-17,
  1.9.0) reads two to 1024 reports, one a host, and says for each key the
  hosts do not all agree on which reports hold which value, the odd ones
  first; a secret is never shown, and the exit status says whether the set
  is the same. C-4a adds `--by-source` to compare
  source kinds and `--files-from` to read a list of reports.
  `configforge diff --all` (C-4b) does the same
  over N configuration files; ~~the Python binding~~
  (C-4c) is done, and with `--schema` it says
  which files hold a value the contract refuses and whether the key is
  secret (C-12, D-247).
* 🟨 **Market research before the next step.** Done on 2026-11-19 in
  [Market.md](Market.md): fields 1 (a diff that knows the contract) with
  3 (pull requests) and 5 (embedded configuration checked at build time)
  look open; structural diff and Kubernetes policy are crowded, so the
  project adds the contract and provenance to dyff, conftest and gitleaks
  rather than competing with them. Done on 2026-12-12 (G-10): every row
  read on the tool's own repository or vendor page, and confdiff's licence
  and features read in its repository; the two studies read in their
  papers; 3 marks remain unconfirmed, each with its reason. The question, as asked:
  who already sells what to these people, and where nobody does: configuration languages (Cue,
  KCL, Pkl), policy (OPA and conftest), diff tools (dyff, graphtage,
  difftastic), stores (Consul, AppConfig), and GitOps (Argo, Flux).
  Candidates for a field with no rival, to test against that list:
  a diff that knows the contract (units, ranges, secrets) and says why
  a value is what it is; and configuration for embedded firmware,
  checked at build time with its provenance.

### Considered, and decided against for now: a GitHub wiki

The documents live in `docs/`, are reviewed with the code, checked by
the gates (`gate.apiref`, the wording check) and published by the docs
workflow to GitHub Pages. A wiki is a second repository outside all of
that, and would drift from the code it describes. Questions go to
Discussions (Q&A).

### Considered, and decided against for now: TOON

TOON, Token-Oriented Object Notation (github.com/toon-format/toon, spec
v4.4, MIT), was weighed on 2026-11-06. Its own description answers it:
a compact encoding of the JSON data model, produced by programs from
JSON, suited to uniform arrays of objects and advised against for
deeply nested data, which is what configuration is. The reference is
TypeScript, there is no C implementation, and the spec calls itself an
idea in progress. As a configuration source it would be a reader to
keep for files nobody writes by hand; anyone who wants a report in it
can convert the report's JSON with the TOON CLI already.

Revisit if configuration files in TOON appear in the wild.

### Considered, and decided against for now: a jq-like query language

jq's lesson is one data model and small tools that compose over it. The
provenance report is already that model - JSON, with a published schema
- so jq itself answers questions about a configuration today, with no
code here; Doctor.md, section 7a, has the recipes, each run against a
real report. Writing a second query language inside the library would
be a parser to maintain for a question jq already answers, and a reason
to read *two* documents to use one tool. Keys are flat dotted paths, so
`upstream.1.host` already is the path syntax a selector would offer.

Keep jq for existing provenance reports. The
[query design proposal](research/query.md) asks a broader question: use
standard SQL to read native documents and databases in one query, without
a JSON export or a second query language in the core. It is research,
not a release card or a replacement for the Doctor recipes.

### Next after 1.8.0 (2026-11-24)

* **A literal block scalar whose last line ends the input, "to decide"**
  (card K-8, its first part, stopped): clip at the
  end of input keeps no line feed since PR #50, as the card decided and as libyaml
  reads it, but yaml-test-suite's L24T/01 (`foo: |\n  x\n   `) is
  `"x\n \n"`, so `yaml-values` is 109/110, below its floor. Which reading
  the library follows goes to the maintainer. The other two differences
  (a block scalar's header at its key's column, a property glued to a flow
  indicator) keep their refusals with messages that say why (the card's other two
  parts, D-140). A lone CR inside a comment, once listed here, is closed by N-20:
  the comment skip ends it at LF or CR, and rows hold that.

After the features above (the maintainer, 2026-11-24):

* 🟨 **Profiling after every benchmark, and the optimisations it points to.**
  A benchmark says how fast; a profile says where the time goes. Each
  weekly benchmark keeps a callgrind profile on the same documents
  (P-5), and a change is made only where the
  profile shows the cost and kept only if the benchmark shows the win (as
  P-4 found the wipe, not the allocator, was 70% of a small load). The
  profile is also read for the library's own faults: a cost that should
  not be there is a bug before it is an optimisation. The comparison reports
  size and per-byte outliers (P-6).
* 🟨 **The OpenSSF Scorecard score raised** (low priority). The weekly
  [Scorecard review](Scorecard.md) records each published check, the release
  workflow change and the settings that remain with the maintainer (P-14).

### 2.11.0: the settings inside an HTML page (accepted by the maintainer, 2026-12-26; built, D-313)

A page is not a configuration: `<p>a <b>b</b></p>` is mixed content, which has no
key (D-23), so reading HTML as XML is read would refuse nearly every page. What a
page does carry is data for a program, and that is what is read:

* the JSON of `<script type="application/json">`, by the JSON reader;
* `<meta name="..." content="...">`, each value a text.

`.html` and `.htm` are one format, and it is read only. Nothing is fetched and no
script is run. The rest of the page is passed over, and only as much of HTML's
syntax is known as it takes to pass it safely: comments, quoted attributes, and
the elements whose content is text (`script`, `style`, `textarea`, `title`). A
tree of the page, HTML5's error recovery and writing are not part of it.

Speed is measured against a reader of HTML (lexbor, gumbo) that is asked
for the same two things.

### 2.11.0: tables as CSV and TSV (asked for by the maintainer, 2026-12-26; built, D-312)

Two formats of one reader and one writer, for documents that are a table. A field of
nothing is a key that is absent, `""` is the empty text, and every value is a text, so
that a file comes back as it was. Fast by the vector scans there are.

### 2.11.0 and 2.12.0: between SQL and the documents (accepted by the maintainer, 2026-12-26; done)

SQL is a bridge and not one more document format: a document is a tree, SQL is
tables. `configforge query` (D-246) stays read-only, and no part of this writes to a
database.

**2.11.0, a result as a document.** `query --format` takes every format that is
written, not only `table`, `json` and `csv`, straight from the rows. A format with no
list at its top (TOML, XML) needs a name for it. A value that the format cannot hold,
such as NULL in TOML, is an error that names its row and column.

**A document as SQL (in 2.11.0 too, since 2026-12-26).** `convert --to sql` writes a script of `CREATE TABLE`
and `INSERT` in one transaction, for `--dialect sqlite` or `postgres`; the reader of
it runs it, the tool does not. Two shapes:

* *records*: a list of tables is a table, one row an element;
* *nodes*: the `(path, type, value, present)` of `query`, which any document has and
  which gives the same document back.

Column types come from every value of the column; a column of mixed types is an error. Names and values are always quoted by
the dialect's rule. `COPY` for PostgreSQL is a later step, for speed.

**How tables that are related, or not, stand in a document:**

| In SQL | In a document |
| --- | --- |
| tables with nothing between them | one key each at the top, each a list of records |
| one to one | a table inside the record |
| one to many, the many owned by the one | a list inside the record; in SQL a child table with the parent's key and the place in the list |
| many to many, or a row that several share | each table its own list, and the key's value where it is referred to |

From SQL the flat form is the default: each table a list, a foreign key the plain
value it is. It loses nothing and holds cycles. Nesting is asked for by name, and only
for rows that one parent owns; a shared row is never written twice. From a document,
what is nested becomes a child table by itself, but a plain value that refers to
another list is a foreign key only where the user says so: nothing in the document
does. A record's key is the one the contract or the user names, else one is made and
is marked as made.

**Both ways** (the maintainer, 2026-12-26). `query --document` is the way back: whole
tables as one document, from SQLite, PostgreSQL or a script. A script that `convert`
wrote gives the same document again; what a shape cannot carry back is refused, not
changed. A `.sql` file is read by SQLite itself in memory, only to make tables and
fill them, so no SQL engine is written here and the dialect is SQLite's.

### 2.13.0: documents as a database (accepted by the maintainer, 2026-12-27)

SQL stays the language, over every format that is read: `UPDATE` with the comments kept, many
files as one table, JSON Lines, `--jobs`, a DuckDB script: Q-8 to Q-12, which are built. In 2.14.0
`UPDATE` reaches a table of SQLite and PostgreSQL too: Q-13, built. In 2.15.0 it works on texts, in `UPDATE` too: Q-15 and Q-16, built.

## Open decisions

None.
