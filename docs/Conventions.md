# Conventions

The house style. Most of these were paid for: the reason is given where
the reason is a mistake that was made.

## How this document stays true

A document of rules decays. It accumulates entries nobody re-reads,
contradictions nobody notices, and eventually a rule that was right once
and is wrong now. The mitigation is not discipline, which is the thing
that failed in the first place.

> **A rule the build can check should be a gate, not a sentence.**

So when something is learned here, the first question is whether it can
be enforced rather than written. Only what genuinely cannot be checked
stays as prose, and prose rules carry the incident that produced them —
so a later reader can judge whether the rule still applies instead of
obeying it because it is written down.

Rules below marked **[gate]** are enforced by the build; the sentence is
a pointer, not the authority. The rest are judgement, and judgement
should be re-examined.

A gate also has to be told when its measurement stops being valid. The
mutable-global check reads object sections, and AddressSanitizer moves
`const` data into `.data` to instrument it — so the check is skipped
under the sanitiser rather than left to fire on correct code. **A gate
that fires on correct code teaches people to ignore it**, which costs
more than not having it.

## Language

C89 is the baseline and `-std=c89 -pedantic -Werror` is the gate. Where
a toolchain offers more, the portability layer uses it — for
**capability and performance, never for behaviour**. Two code paths that
are never compared become two behaviours, which is why
`CF_FORCE_PORTABLE` runs the whole suite with every upgrade disabled and
compares the output byte for byte.

Consequences worth remembering because the compiler will remind you
anyway: declarations at the top of a block, no `//`, no designated
initializers, no trailing comma in an enum, no `long long` without
detection, no `snprintf`.

## Naming

```text
cf_        public functions and types
CF_        public macros and enumerators
CF_INTERNAL_API   the fence: a declaration only the library's own build, Doctor and the tests see
cfi_       internal symbols with external linkage
static     everything else
```

**[gate]** A C library has no namespaces, so the prefix rule *is* the
namespace and `gate.symbols` enforces it: a leaked unprefixed symbol breaks somebody
else's build and is found by whoever links it, not whoever wrote it.

**[gate]** **Give file-local statics a file-specific prefix.** `js_quote` in the
JSON codec, `report_quote` in the report writer. Two `static` functions
with the same name in different files compile fine until the
amalgamation puts them in one translation unit — which is exactly how
`put_value` was found, and why `gate.amalgamation` now catches the next
one.

## Memory

**One arena per configuration.** Allocation is a pointer bump, release
is one call, and there is no per-object bookkeeping anywhere. Snapshots
are immutable and are freed whole, which is what an arena is for.

```text
cf_arena_new     grows by taking blocks from an allocator
cf_arena_fixed   works inside a caller's buffer and fails cleanly
```

Rules:

* **[gate]** Every allocation goes through `cf_allocator`. Nothing calls
  `malloc` outside `alloc.c`, and `gate.symbols` reads the built
  objects to make sure.
* **Text handed to the key space is copied**, so a caller's buffer need
  only survive the call. Text read from a binary image is **borrowed**,
  so the image must outlive the configuration — which is the point on a
  target where the image is a `const char[]` in flash.
* A source that needs real state gets it from the arena and tells the
  caller how much with `cf_source_*_state_size()`. **Never make the
  caller guess the size**: a 256-byte guess was refused by
  `cf_source_image_mem`, and the uninitialised `cf_source` that followed
  crashed.
* **[gate]** **No global mutable state.** `gate.symbols` fails on any
  symbol in `.data` or `.bss`. The test is the section rather than
  `nm`'s letter: under PIE a `const` struct holding pointers lands in
  `.data.rel.ro` and `nm` calls it `d`, so a gate reading the letter
  would fail on correct code and teach everyone to ignore it. A static
  pool inside a source file is global mutable state: not reentrant, not thread-safe, and a direct
  breach of the architectural principle. Simple sources keep state in an
  inline union inside `cf_source`; `ext` is owned, `ref` is borrowed and
  read-only.
* Alignment is checked, never assumed. A caller's `char[]` is usually
  not aligned, and placing a struct at an unaligned address is undefined
  on every target that cares.

## Errors

**One error site.** Everything that can go wrong is detected while the
configuration is being built and reported there. Once a `cf_config`
exists, reading is infallible for any key with a default or a
definition. The alternative — a status on every read — costs three lines
of ceremony per parameter and is why typed configuration libraries feel
heavy.

```c
cf_bool cf_error_set(cf_error* e, cf_code code, const char* key,
                     const char* source, const char* fmt, ...);
```

* Returns `CF_FALSE`, so a call site reads `return cf_error_set(...)`.
* Safe with a NULL error, so no call site needs a guard.
* The struct is caller-supplied and fixed-size: not a thread-local
  last-error, because global error state contradicts a stated principle;
  not an allocation, because the failure path has to work in the
  fixed-capacity profile, which is where allocation fails. The texts live
  in the struct (D-176); only `cf_error_set_long` and `cf_error_copy` may
  take a block for a text past it, and a build with `CF_FIXED_LIMITS`
  never does. A `cf_error` is never copied by value: use `cf_error_copy`.
* A message names **the value, the bound and the place to fix it**.
  `server.port: 99999 is outside 1..65535` with `set at: argv[1]` is the
  standard to hold to.

Sources that can fail in one way return a boolean. A source that can
fail in a dozen — a file — keeps a `cf_error` and exposes it through
`cf_source_*_error()`, because replacing a parse error at
`app.toml:14:3` with "could not be read" throws away the line number the
reader needs.

## Project-wide idioms

**Measure or write.** Every renderer takes `(buf, cap)` and returns the
length it *would* have written, so a caller sizes a buffer by rendering
once into nothing. `cf_fmt`, `cf_sink`, `cf_explain`, `cf_inspect`,
`cf_report`, `cf_image_write` all behave this way. Truncation always
terminates and still reports the full length — an early return that
stops counting reports a length short by everything after the first
overflow, which is a bug that was shipped once here.

**`cf_fmt` is small on purpose.** `%s %c %d %i %u %zu %x %%` plus `%I`
(`cf_i64`), `%U` (`cf_u64`) and `%S` (pointer and length). **No width,
no precision, no flags.** Reaching for `%08x` produced a digest that was
the literal format string in every provenance report, and the test only
checked the prefix. If output needs alignment, build it. `%lu` is not
among them either: M-5's read window wrote its size with `%lu`, as a
`printf` would, and its refusal came out with no message at all; the
test that looks for the window's size in it found that. A `size_t` is
`%zu`.

**The `.def` X-macro lists.** Enum plus names in one place, because an
enum beside a hand-written switch drifts and the drift is silent. Used
for value types, error codes and candidate outcomes; **not** used for
the codec registry or the source list, where `#if` guards and non-flat
structure would make it less readable rather than more.

**One rank per source.** A candidate holds its source's rank, not the
source, and `explain()`, `cf_inspect` and the report name a candidate's
source by looking that rank up. Code that adds several sources gives
each a rank of its own, the later one lower when it should win
(`cf_builder_app_files`, `gen check`). `gen check` gave every file
`CF_RANK_USER_FILE`, and its report named the second file's winning
value after the first file while `at` pointed at the second.

## Forbidden

Every locale-sensitive C library function, on every toolchain, at every
standard level:

| Instead of | Use | Because |
| ---------- | --- | ------- |
| `strtod`, `printf("%f")` | `cf_text_to_f64`, `cf_f64_to_text` | the locale's decimal separator |
| `tolower`, `toupper` | `cf_to_lower`, `cf_to_upper` | in a Turkish locale `toupper('i')` is `'İ'` |
| `strcoll` | `cf_cmp_bytes` | ordering must be reproducible |
| `isspace`, `isdigit` | `cf_is_space`, `cf_is_digit` | locale-dependent above ASCII |
| `sprintf` | `cf_fmt` | unbounded at any standard level |

`gate.symbols` checks the built library's undefined symbols against this
list, which works everywhere and does not need a generated locale.

Also absent by rule: variable-length arrays **[gate: `-Wvla`]**,
`complex`, `tgmath.h`, allocation on a failure path, and `#ifdef` on a
compiler or standard macro outside `cf_port.h` and `port.c`
**[gate: `gate.semgrep`]**.

## Tests

No framework. A test is a C89 (or C++) program returning non-zero on
failure, with the helpers of `tests/support/cf_test.h`, written once and
included by every test program - never redefined in one:

```c
#include "cf_test.h"   /* tests/doctor: "../support/cf_test.h" */

check(cond, "what was expected");
check_text(got, "want", "what");
has(text, "needle", "what");     lacks(text, "secret", "what");
spill("file.toml", "a = 1\n");   /* write a fixture */
...
return cf_test_done();           /* the summary, and the exit status */
```

A check counts and goes on, so one run lists every failure. ctest runs
each program and reads its status; a framework (Unity, greatest) would
add a second runner and stop a test at its first failure, and give
nothing the suite lacks. A helper only one program needs stays in that
program; one a second program needs moves into `cf_test.h`: no code
is repeated that need not be.

**What a good test here looks like:**

* It asserts behaviour, not implementation. `cf_ks_digest` equal across
  two insertion orders, not "the array is sorted".
* Its `what` string says what was expected, so a failure reads as a
  sentence.
* A comment gives the reason when the reason is a decision. "Not
  booleans here. See D-24." earns its line; "check the port" does not.
* **A weak assertion is worse than none.** Checking that a digest starts
  with `fnv1a:` passed for many commits while every digest was the
  literal `%08x%08x`. Assert the shape *and* that it distinguishes.
* **[gate]** Buffers over a kilobyte are `static`. The stack budget
  applies to tests too, and it has caught three of them. In the library
  the budget is the builder's (`CF_STACK_BUDGET`, D-37), so a buffer is
  sized by a limit (`CF_KEY_MAX`, `CF_PATH_MAX`, ...) and never by a
  bare number: a builder who lowers the limit gets the smaller frame.
  Several names of one path share one key-sized buffer rather than one
  each - the whole path has to fit in a key anyway.
* **[gate]** Test data that is a string literal must be a mutable array
  when it is handed to an API taking `char* const*`, because
  `-Wwrite-strings` is on and because the API matches `argv` so that callers never cast.

**A test that cannot tell whether it tested anything is worse than no
test.** Three allocation sweeps at different block sizes reported
identical numbers, because the arena clamps anything under a kilobyte
and all three had silently become the default. The sweep now asserts
that the runs disagreed with each other.

**`memcpy` never takes NULL, even for zero bytes.** C says a NULL
pointer passed to `memcpy` is undefined behaviour whatever the count, and
UBSan's `nonnull-attribute` check stops on it. M-5's `test_stream` copied
an event's name with `memcpy(dst, name, n)`, and an array's element has
no name: NULL and 0. The gcc build passed; the sanitize and arm64 jobs did
not. A copy of something that may be absent returns first when there is
nothing to copy.

**Fuzz what reads untrusted bytes.** `test_fuzz` takes a valid document,
corrupts it, and requires the parser to return — success or error, never
a crash and never a read past the end. It is deterministic: the seed is
the bug report, and the generator is written out rather than taken from
`rand()`, which differs between implementations and is reproducible on
no two machines. It found a real out-of-bounds read in the image reader
on its first run.

A fuzzer earns its place under the sanitiser, where a read one byte past
the end is a report instead of a pass.

**A negative test must check that the build succeeded.** Disabling a
rule by deleting its call makes the function unused, `-Werror` rejects
that, the build fails, and the *stale binary* runs — so five rules in a
row appeared to be untested when what was actually broken was the
experiment. Disable a rule by returning early from it, after its
declarations, and assert the build before believing the result.

**Size a text buffer from what is written into it.** `test_msgpack`'s
depth test wrote 9 characters a level (`"81 a1 61 "`) into a buffer sized
6 a level; it passed in every build without the address sanitizer,
because the overflow landed in the next static array, and CI's
`sanitize` job found it (X-1). Count the characters of the pattern in the
size expression and say so in a comment beside it.

**Negative tests for gates.** A gate is proved by breaking the thing it
protects and watching it fail, then restoring. Do this once per gate and
say so.

**A test splits its own lines; it does not `sscanf` into a buffer.**
`sscanf(line, "%15s", mode)` ends `mode`, but MSVC `/analyze` cannot see
that and reports C6054 (the string might not be zero-terminated), which
the analyze build treats as an error (M-14, `test_dom.c`). A small loop
that copies a word, checks the room left by subtraction and writes the
end itself keeps every write in view of the analyser.

**A test asks for POSIX, never for GNU.** A test that needs `fork`,
`waitpid` or `mmap` defines `_POSIX_C_SOURCE 200112L` (and
`_DEFAULT_SOURCE` for `syscall`), as `test_fork.c` and `posix.c` do.
`_GNU_SOURCE` also turns on glibc's C23 names, and glibc 2.43 makes
`strstr` a `_Generic` macro there; `-pedantic` in C89 then refused
`has()` inside `cf_test.h` on the ubuntu-26.04 runners while the local
glibc 2.39 built it clean (Y-13-m, `test_share.c`). A GNU-only call,
such as `memfd_create`, goes through `syscall` instead.

**A compiled-out function still answers through its out-parameters.**
A stub that only casts an out-parameter to void leaves it untouched, and
clang-tidy's readability-non-const-parameter then asks for a const
pointer, which would change the declaration the real function needs
(Y-13-m, `cf_platform_share_create` without CF_WITH_IMAGE_SHARE). The
stub writes the empty answer instead (`*handle = -1`, `*base = NULL`,
`*n = 0`), so a refusal never leaves the caller reading stale values.
Run the CF_CLANG_TIDY build with the option at its default, too: the
stub is only compiled when the option is off.

**A script's tests run on Windows too.** `check.mutation` runs in the
Windows matrix even though Mull runs only on Linux. `os.killpg` and
`signal.SIGKILL` are POSIX only: #208's first push called them
unguarded and the Windows job failed. Guard a POSIX call with
`hasattr`, and skip a test of POSIX-only behaviour with its reason.

## Working practice

Two rules earned during this work:

**Batch what verifies together.** Combine operations that are
independent and whose outcome one check can attribute. Keep them
separate when one can mask another's failure. End every batch with a
verification whose output names the part that failed — a list of gate
names, not `100% passed`.

**Undo narrowly.** `git checkout -- <directory>` reverted a whole
directory to fix two files and silently took a turn's worth of other
work with it. Revert files, not directories.

**Verify with `cmake -P scripts/verify.cmake`, not by hand.** Chaining the steps
manually got a failing tree committed once: `ctest | grep passed`
matched the word inside "98% tests passed" and the commit went through.
A checkpoint of a broken tree is worse than no checkpoint. The script exits non-zero on the first failure and prints that step's
output, so the failure is attributable without re-running anything.

It is written in CMake rather than in a shell on purpose. A shell script
covers half the platforms this library claims, and the other half would
need a batch file kept in step with it — which is the duplication the
hand-written Makefile was deleted to avoid. CMake is already required to
build, so the driver adds nothing.

**Read a pull request's base just before merging it.** When a pull
request's base branch is deleted, GitHub moves the request to the
repository's default branch. #352 merged `dev` into `main` and deleted
`dev`; #353, opened against `dev`, then had `main` as its base, and was
merged there after the v2.4.0 tag because only its mergeable state was
read. Read `base.ref` in the same call as the merge's other checks.

**Zero a struct whole, not field by field.** Adding two fields to
`cf_defset` and initialising one of them segfaulted every caller that
built one on the stack. Field-by-field initialisation is correct exactly
until someone adds a field, and the compiler says nothing.

**Use the exit code, never the output.** Two commits here went in on a
broken tree because the verification was piped to `grep`, and `grep`
succeeds when it *finds* the word "FAILED". The only correct shape is

```sh
cmake -P scripts/verify.cmake > /dev/null 2>&1 && git commit ...
```

Reading the log is for diagnosing a failure, not for deciding whether
there was one.

**Read the failure, not the summary.** `ctest | grep 'Failed'` missed a
`SEGFAULT` line for one run, because the word ctest prints for a crash
is not the word it prints for a failed assertion. `scripts/verify.cmake`
shows the step's whole output for this reason.

**A compiled library ships facts about itself, not defaults.** The
`CF_WITH_*` options change the shape of the public headers —
`CF_WITH_REAL` decides whether `cf_value`'s union holds a double — so a
consumer who disagrees has a different `sizeof` and a corruption that
surfaces somewhere else. The source tree's `cf_build_options.h` holds
defaults behind `#ifndef`; the installed one states this build's values
unconditionally. `gate.install` compiles a consumer with a plain `-I`,
which is the path where nothing hands the definitions over and where
the defaults used to win.

**A function that can fail does not return `void`.** `cf_ks_resolve`
allocated a scratch array, set the key count to zero when it could not,
and returned nothing. A caller out of arena got a configuration with no
keys and no way to find out — on the freestanding profile, a device that
boots with every value at its default and nothing to say why. That is
worse than not booting.

Audit the `void` functions whenever one gains an allocation. There is no
gate for this yet because the check is "can this fail", which the build
cannot see.

**A static archive hides a missing definition.** A function declared in
a header, called from one file and defined nowhere links fine into
`libconfigforge.a` and stays hidden until something pulls that object
in. The amalgamation is one translation unit, so `gate.amalgamation`
finds it on the next run — which is a second reason that gate is worth
its second of build time.

**Patch the formatted text.** The build files are rewritten by
`cmake-format`, so a search-and-replace written against the shape a file
had before the formatter touched it silently matches nothing. Two edits
were lost that way. Assert that the patch target was found.

**A script run as `bash <file>` ignores its `#!` options.**
`scripts/fuzz/build_harnesses.sh` began `#!/bin/bash -eu`, and both
builders ran it as `exec bash <file>`, so neither `-e` nor `-u` was ever
on: a failed configure was followed by the copy loop and a zero exit, and
OSS-Fuzz's coverage, AFL++ and honggfuzz builds reported nothing of
their own. Put `set -eu` in the body of a script that another script runs.

**Gather files with a glob, not `ls | grep`.** A seed list built with
`ls -d ... | grep -v /` failed `gate.shellcheck` (SC2010) on every CI job,
because the machine it was written on had no shellcheck to run first. In a
bash script collect matches into an array with a `for` over the glob and
an `[ -f ]` test, and run `ctest -R gate.shellcheck` where shellcheck is.

**A fuzzing build links the engine it is given, not libFuzzer.**
The harnesses were compiled and linked with `-fsanitize=fuzzer` and every
target with `-fsanitize=fuzzer-no-link`, which is right for libFuzzer
and wrong for OSS-Fuzz's other builds: AFL++'s and honggfuzz's drivers
bring their own `main`, and the coverage build has no runtime for the
`__sanitizer_cov_*` hooks. Take the engine from `$LIB_FUZZING_ENGINE`
(`CF_FUZZ_ENGINE`) and leave the instrumentation to the builder's flags.

**A member added to an options struct grows every frame that copies it.**
F-7 added one `cf_bool` to `cf_file_options`, and `file_core`, which held
a copy, went 16 bytes over the minimal build's 1 KB stack budget under
CI's GCC 15, though GCC 13 here kept it under. Read the few members a
function needs in a small `CF_NOINLINE` helper instead of copying the
struct into a frame the budget watches, and build the `minimal` preset
before pushing a change to an options struct.

**Commit each verified unit.** Not each file and not each day: each
thing that is true on its own. Stage it and run
`cmake -DSOURCE=index -P scripts/verify.cmake` first, always: that
verifies exactly what the commit will contain, not the working tree
around it.

**A length describes text only when the text is there.**
`configforge query` copied `sqlite3_column_bytes` bytes from the text
`sqlite3_column_text` returned, and from `""` when that text was NULL.
SQLite returns NULL for a value that is not NULL only when it ran out of
memory, and then the length still counts bytes nobody holds: the copy
read past a one-byte string. clang-tidy's analyser found it. Take the
length as zero without the text, and a missing text for a value that is
not NULL as out of memory.

**Format with the clang-format that CI pins.** CI installs
`clang-format==22.1.8` from pip and fails `gate.format.c` on any
difference. A distribution's clang-format 18 wraps some long lines
differently, so a tree it formatted passed locally and failed in CI
twice on the M-32 relay. Install the pinned version
(`pip install clang-format==22.1.8`) and check `clang-format --version`
before formatting.

**Write text straight into the caller's buffer.** M-32's digest text
was built in a 72-byte local and copied out with `memcpy`; MSVC's
`/analyze` (the Windows `analyze build`) read that as a read past what
had been written (C6385) and failed the build, which no Linux compiler
warns about. A loop that writes each character into the caller's
buffer, bounded by its room, says the same and passes both.

**A document written back keeps its own texts.** F-2a's card wrote an
overrides file through `cf_emit`'s walk, which doubles each `${` because
it writes a resolved configuration's values. The overrides file's key
space holds the document's own texts, not resolved ones, so a reference
in the file would have come back as text: `"${log.level}"` written as
`"$${log.level}"`. The test that writes a file holding a reference found
it. A text read from a document is written as it was read, and a value a
program supplies is escaped once, where it enters.

**Flags of two enums are joined as `unsigned`.** F-2a's test passed
`CF_OPTIONAL | CF_ENCODING_UTF16LE`, two members of different anonymous
enums. GCC and Clang accept it; MSVC warns (C5287, "operands are different
enum types"), and `/WX` made it an error on the Windows build. The
library already casts each operand (`(unsigned)CF_ENCODING_UTF16LE`); a
test does the same.

**A binding's test expects what the library says.** The .NET binding's
first range test expected the refusal to name the memory source that held
70000. The library names the key and leaves the source empty for a
validation refusal, and the Python binding reads the same. A binding's test
copies the library's answer from a binding that already reads it, so the
test checks the binding, not a guess about the library.

**A new enumerator goes last.** Y-15a's card placed its two refusal
reasons after `CF_REASON_BUDGET`, which was last when the card was written;
by the time it was built, eight reasons followed it, and an insertion there
would have changed the value of each of them in every compiled program.
A card that names a place in a list of values is read against the list as
it is now: a reason, a code or a type is appended (D-196).

**A size baseline carries its README table.** `docs/sizes.txt` feeds
the profile sizes in `README.md` (`gate.matrix`). A baseline refreshed
from a CI run without `cmake -P scripts/generate/matrix.cmake` after it
turned every full-tier job red on #220. Refresh both in one commit.

**A generated page is read before it is committed.** G-10 wrote
`docs/Market.md` from a script of replacements, and one replacement was
a plain string where the others were f-strings: the page held the link
`({GH}kako-jun/diffx)`, which only CI's `links` job found, since lychee is
not installed here. Search the written page for the template's own
markers (`grep -n "{" page.md`) before the commit.
**Read what a consumer reads in its own source.** Y-40-m's card said both
editors' servers show `markdownDescription`; Taplo's hover handler
(`crates/taplo-lsp/src/handlers/hover.rs`) reads `x-taplo.docs.main` or
`description`, never `markdownDescription`, so a TOML file would have shown
none of the report's origins. When an output is for another program, find the
line of that program that reads it, and name it in the decision (D-219).

**Compare a text-mode file by its lines.** Y-40-m's test compared
`gen schema`'s output byte for byte with a golden file; `gen schema` writes
with `fopen(path, "w")`, so on Windows its lines end in CRLF and the test
failed there while it passed on Linux. A file written in text mode is
compared with `compare_files --ignore-eol`, as `examples/recipes` does; a
file written whole in binary (`cf_file_replace`) is compared byte for byte.

**Merge on the full tier, not the quick one.** #245 and #222 landed in
dev after their pull requests' quick-tier CI only; the next full run
found their MISRA sites uncounted and `gen_hover` over the full and
server profiles' 2048-byte stack budget. A pull request that changes C
gets a full-tier run (`workflow_dispatch`, `tier=full`) on its last
head before it merges.
