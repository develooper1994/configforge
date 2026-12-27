# Memory and thread safety

Memory and thread errors are the ones found late and fixed at great
cost. Rust rules most of them out when the program is compiled; a C
library has to rule them out another way. This page says what
ConfigForge guarantees, what holds each guarantee up - a design rule, a
gate, a sanitizer, a proof - and what is not yet proven, so that the
claim is never larger than the evidence.

## The design: what cannot go wrong because nothing does it

| Rule | So that | Held by |
| ---- | ------- | ------- |
| **A snapshot never changes.** Every read is of an immutable `cf_config`; a change is a new one (`cf_derive`, a reload). | Readers on any thread need no lock, and no read can see half of a write. | D-14; `test_threads`, `test_live` under ThreadSanitizer |
| **Sharing is counting.** A snapshot is freed when its last holder lets it go; the count is the only thing two threads write. | No use after free across threads, no double free. | `cf_ref_*` on the platform's atomics; ThreadSanitizer |
| **One lock, held for a pointer copy.** `cf_live`'s ticket lock guards the current snapshot and its counters; nothing that allocates or can fail runs under it. | No deadlock (one lock), no livelock (tickets are served in order), no priority inversion worth the name. | `test_live`'s thread test; the lock was a livelocking counter until TinyCC showed it (CHANGELOG) |
| **No atomics, no threads.** A toolchain without atomic operations builds only `CF_SINGLE_THREADED`, and says so in its installed headers. | A build that cannot keep the promise does not make it. | `cf_port.h`'s `#error`; the bindings refuse such a library |
| **Memory comes from arenas.** A configuration owns one; its parts are freed together, never one by one. | No double free, no leak of a part, no dangling pointer between parts of one snapshot. | the allocator interface (D-03); Valgrind; AddressSanitizer |
| **No string borrowed past the call that took it.** Names, paths, prefixes and every string in a definition are copied when handed over; the rest is read only by `create`. | A caller's buffer freed early is never read. | `test_lifetime`, which frees each before `create`, under AddressSanitizer |
| **Bounded buffers, measured first.** Every text a function writes is measure-or-write (`cap` honoured, length returned); the library imports no unbounded copy, no `sprintf` family, no `strtok`, no locale-dependent conversion. | No overflow of a caller's buffer, and a file read the same way on every system. | `gate.symbols`, which reads the built library's imports; `docs/Conventions.md` |
| **Bounded documents.** A document can make at most 64 times its size and 1 MiB of keys and values, whatever its format. | A small file cannot exhaust memory by expanding into a multiple of itself. | D-82; `test_budget` |
| **A secret is read only from a directory nobody else can change.** A secrets or credentials directory, or a file in it, that a user other than its owner and root can write to is refused on POSIX unless `CF_ANY_WRITER` accepts it. | A value's explanation names the file's real author. | D-83; `test_trusted` |
| **A secret is never shown, nor the value of an undefined key a typo away from a secret's name.** Such a key is kept as that secret: its value is hidden in a blind report, `explain()`, a diff, a refusal's reason and Doctor's output, and the fingerprint takes its digest, unkeyed unless the program gives a key (D-85). | A mistyped secret's name is the commonest way a secret is written where nothing knows it is one. | D-84, D-85; `test_secretlike`, `test_marker`, `test_digestkey` |
| **Bounded stacks.** No library function's frame exceeds 2048 bytes, at every optimisation level the presets build. | A deep call chain on a small thread stack is still safe. | `-Wstack-usage`, `scripts/check/stack.cmake`, the `portable` and `minimal` presets |
| **No global mutable state.** | Two configurations, two threads, two libraries in one process never interfere. | `gate.symbols` (no writable globals) |
| **Sized structs.** A struct crossing the boundary carries its size, and the library reads and writes only as far as it reaches. | A program and a library of different 1.x releases never overrun each other. | D-51; `CF_STATIC_ASSERT`; the larger-struct checks of `test_live`, `test_report` and Doctor's `test_api` |
| **Thread, signal and allocation claims sit beside each guarantee, the weakest by default.** `Thread: safe`, `Signal: safe` and `Alloc: none` are written only where proved, and a `Signal: safe` or `Alloc: none` is held against the compiler's call data: no allocator, no call through a pointer, and for a signal handler no stdio and no lock. | A handler, an interrupt or a real-time loop knows which calls it may make. | D-238; `docs/Guarantees.md`, "Thread, signal and allocation claims", and its table; `gate.guarantees` |
| **What holds across a process is one table, each row a test.** After `fork` the child may read a `cf_config` built before it (`cf_live_*` there is outside the contract); a callback must return, and the bindings catch before C; `cf_file_replace` syncs, renames, then syncs the directory where it can; no descriptor is inherited by `exec`. | A program that forks, throws or loses power knows what is left. | `docs/Guarantees.md`, "What holds across a process"; `test_fork`, `test_wrapper_callback`, `test_writefile`, `test_cloexec` |

## The tools: what finds what the design missed

| Tool | Finds | Runs |
| ---- | ----- | ---- |
| AddressSanitizer and UndefinedBehaviorSanitizer (bounds included) | out-of-bounds reads and writes, use after free, signed overflow, misaligned access, invalid shifts | the `sanitize` preset, every commit (tier 1) |
| ThreadSanitizer | data races | `verify -DEXTRA=tsan` (tier 2) |
| Valgrind memcheck | reads of memory never written, leaks, on the uninstrumented build that ships | `verify -DEXTRA=valgrind` (tier 2) |
| libFuzzer | inputs no test thought of, against every reader | `verify -DEXTRA=fuzz` (tier 2) |
| GCC `-fanalyzer`, cppcheck, clang-tidy | paths a test never takes | the `analyze` preset (tier 1), `EXTRA=tidy` |
| The compilers' full warning set, as errors | conversions that lose bits, shadowing, missing prototypes | every build |

The fuzzers fail a reader that spends more than four times D-82's bound
on an input, so a document that costs a multiple of itself is found as a
crash is (H-4).

`fuzz_yamldiff` (N-12) feeds the same bytes to the YAML codec read through the
built-in parser and through libyaml, and aborts on a difference that
`tests/fuzz/yamldiff.known` does not document; build it where libyaml is
installed and run it by hand from the build's `tests/fuzz` (`./fuzz_yamldiff
corpus_yamldiff -max_len=8192 -seed_inputs=seed_yaml,seed_yaml_utf8,seed_yamldiff`
after `./fuzz_seeds`). It runs nightly in the `yamldiff` CI job, which may fail
without failing a push, and is not a ctest test.

`fuzz_jsondiff` (K-4a) does the same for JSON: the same bytes, a root that is
not an object wrapped as `{"v": ...}`, go to ConfigForge's JSON reader and to
yyjson read strictly, each side's values are compared as lines (dotted key,
kind, text), and a difference that `tests/fuzz/jsondiff.known` does not
document aborts. Both targets read their rule file through
`tests/fuzz/diff_known.c`. yyjson is the commit `bench/compare/libraries.cmake`
pins: fetch it with `cmake -DLIBS=<dir> -P scripts/bench/fetch.cmake`, configure
the `fuzz` preset with `-DCF_DIFF_LIBS=<dir>` (without it the target is not
built), and run it from the build's `tests/fuzz` (`./fuzz_jsondiff
corpus_jsondiff -max_len=8192
-seed_inputs=seed_json,seed_json_space,seed_json_utf8,seed_jsondiff` after
`./fuzz_seeds`). It runs nightly, ten minutes, in the `diffs` CI job, which may
fail without failing a push; only its seed is a ctest test
(`fuzz.jsondiff.seed`).

`fuzz_tomldiff` (K-4b) does the same for TOML against tomlc17 (one C file, the
commit `bench/compare/libraries.cmake` pins, in the same `-DCF_DIFF_LIBS=<dir>`):
each side's tables and arrays and values are lines, a date, a time and a
date-time are printed alike from their fields, a table has no order (the lines
are sorted), and a difference that `tests/fuzz/tomldiff.known` does not document
aborts. Run it from the build's `tests/fuzz` (`./fuzz_tomldiff corpus_tomldiff
-max_len=8192 -seed_inputs=seed_toml,seed_toml_space,seed_toml_utf8,seed_tomldiff,seed_tomldiff_min,seed_tomldiff_leap,seed_tomldiff_compose,seed_tomldiff_cr`
after `./fuzz_seeds`); it runs ten minutes in the `diffs` job after
`fuzz_cbordiff`, and its seed is the ctest test `fuzz.tomldiff.seed`.

`fuzz_cbordiff` (K-4c) does the same for CBOR against tinycbor: the bytes are
wrapped as the conformance suite wraps a vector (`A1 61 76` before them),
tinycbor validates them strictly first (valid UTF-8, no byte after the item) and
is then walked, and a difference that `tests/fuzz/cbordiff.known` does not
document aborts. A byte string, a tag, a simple value other than true, false and
null, and a map key that is not text have no kind in the model (D-91), and a
document that reaches one is not compared. It is built the same way (tinycbor
is in the directory `scripts/bench/fetch.cmake` fills) and run from the build's
`tests/fuzz` (`./fuzz_cbordiff corpus_cbordiff -max_len=8192
-seed_inputs=seed_cbor,seed_cbordiff` after `./fuzz_seeds`); the `diffs` job
runs it ten minutes after `fuzz_jsondiff`, and only its seed is a ctest test
(`fuzz.cbordiff.seed`).

`fuzz_xmldiff` (K-4d) compares well-formedness only: the same bytes go to
ConfigForge's XML reader and to libxml2's SAX2 parser (`XML_PARSE_NONET`,
`XML_PARSE_NO_XXE`, no DTD loading, no entity substitution), each answers
accept or refuse, and a difference that `tests/fuzz/xmldiff.known` does not
document aborts. Most rules are what the reader refuses by name (D-23, D-308:
a DOCTYPE with an internal subset, mixed content, ...). libxml2 is the commit
`bench/compare/libraries.cmake` pins, optional and off by default: fetch it
with `cmake -DLIBS=<dir> -DFUZZ=ON -P scripts/bench/fetch.cmake`, configure
the `fuzz` preset with `-DCF_WITH_XML=ON -DCF_DIFF_LIBS=<dir>`, and run it from
the build's `tests/fuzz` (`./fuzz_xmldiff corpus_xmldiff -max_len=8192
-seed_inputs=seed_xml,seed_xmldiff,seed_xmldiff_prolog`). It runs in the
`diffs` job; its seed and the case a documented class
(`tests/fuzz/xmldiff_cases/`) are ctest tests (`fuzz.xmldiff.*`).

## Hardening: what the build adds to what ships

The library and Doctor are built with `-fstack-protector-strong`,
`-fstack-clash-protection`, `-fcf-protection=full` and, where the
optimiser runs, `_FORTIFY_SOURCE=3`; linked with full RELRO
(`-z relro -z now`); and on Windows with `/guard:cf`. Each flag is asked
of the compiler first, so a toolchain without one builds without it.
`CF_HARDEN=OFF` turns it off for a build that must not have it.

## The bindings

* **Rust**: `Config`, `LiveReader` are `Send + Sync` because the library's
  snapshots are immutable and counted atomically; the crate refuses a
  single-threaded library at the first call. A text read is a `&str`
  borrowed from its `Config`, so the compiler holds the lifetime. A panic
  in a build, check or log closure is stopped before it reaches C.
* **Python**: ctypes releases the GIL on every call, so Python threads do
  reach the library at once; the package refuses a single-threaded
  library at import. An exception in a build function is a failed build,
  reported with the exception as its cause.
* **C++**: a throw in a `cf::Live` build or check is caught before it
  reaches C.

## Proven, for every input up to a bound

Sanitizers and fuzzing find errors on the paths they run; they do not
show there are none on the rest. For the code every untrusted byte goes
through, there is a proof instead: CBMC, a bounded model checker,
considers every input up to a length at once and shows that none makes
the function read or write outside its buffers, dereference a bad
pointer, overflow a signed integer, divide by zero or shift out of
range - with every loop unwound far enough that no execution is left
out (`tests/proofs`, `verify -DEXTRA=proofs`, tier 2).

| Function | For every | Shown |
| -------- | --------- | ----- |
| `cf_text_to_i64`, `cf_text_to_u64` - every integer any reader parses | input of up to 22 bytes, every byte any value | no access outside the input; the consumed length is within it |
| `cf_i64_to_text`, `cf_u64_to_text` | int64 and uint64, every capacity up to the worst case and past it | nothing written past `cap`; what is written is terminated; 0 exactly when it does not fit |
| `cf_infer_scalar` - every untyped value of every file | input of up to 12 bytes | no access outside the input; one of the four kinds |
| `cf_fmt` - every error message and `explain()` line | capacity, string of up to 6 bytes, slice of it, int64 | nothing written past `cap`; terminated; the length the whole text needs |
| `cf_blob_skip_bom` - every text reader's first read | blob of up to 4 bytes, every byte any value | no access outside the blob; 0 or 3, 3 exactly for EF BB BF, never more than the length |
| `cf_blob_file` - every file any reader opens | file of up to 8 bytes, a reported size from -1 to 24 bytes, any short read | no access outside the buffers; the blob is NUL-terminated; false only with a named code |
| `cf_codec_ini.decode` - every INI file | document of up to 6 bytes, every byte any value, a sink that takes or refuses each call | no access outside the document; the names and values the sink sees lie in it or in the reader's buffers; no call after a refusal; a refusal has a code, a reason and a message |

A proof that cannot fail proves nothing: with an off-by-one put into
`cf_text_to_u64`'s loop, or into where the INI reader's document or a line
of it ends, CBMC names the line and the read past the input. The INI proof
takes about ten minutes and 7 GB, the others together half a minute.

## Proven, for every value: Frama-C EVA

CBMC's proofs hold up to a length. Frama-C's EVA, an abstract
interpreter, holds without one: it runs a harness over every value an
argument can take at once and reports each place where a run could read
or write outside an object, overflow, divide by zero, shift out of range
or read memory never written (`tests/eva`, `verify -DEXTRA=eva`, the
`eva` CI job weekly and on pushes to what it covers; Frama-C 33.0, from
`scripts/buildenv/setup.sh` with `FRAMAC=1`).

| Harness | Covers |
| ------- | ------ |
| `eva_port.c` | every export of `lib/port/port.c` and its inline helpers |
| `eva_numeric.c` | `cf_text_to_i64`, `cf_text_to_u64`, `cf_infer_scalar` (the integer half of `lib/numeric`) |
| `eva_numeric_float.c` | `cf_text_to_f64` over every text of up to 64 bytes, `cf_f64_from_bits`, `cf_f64_from_f16_bits`, `cf_f64_from_f32_bits` over every pattern (the float readers of `lib/numeric`) |
| `eva_numeric_print.c` | `cf_f64_to_text` and `cf_gen_digits` over every finite double at every capacity from 0 to 40 (a 40-byte buffer), and NaN and infinity: the result never exceeds the capacity (the float printer of `lib/numeric`) |
| `eva_base.c` | `lib/base`'s keys, errors and values |
| `eva_alloc.c` | the growing arena |
| `eva_arena_fixed.c` | the arena over a caller's fixed buffer, at every alignment |

An alarm is not a fault until it is shown to be one, and EVA's are often
its own imprecision. `scripts/check/eva.cmake` runs every harness from
scratch and fails on an alarm that `.eva-accepted.txt` does not list, and
on an entry there that no alarm matches; each entry (a file, a function,
an alarm kind) follows its reason. Today 51 are accepted: two on Frama-C's
own contract for `__atomic_load_n` (`port.c`), thirteen in the float
readers (D-154: the big integer's limbs, whose count EVA does not tie to
the limbs written; the exponent's digits, whose range EVA loses through
`cf_is_digit`; `ldexp` reaching the infinity that `cf_text_to_f64`
refuses; and the bit conversions' non-finite results, which they return
by design), six in the float printer (D-154: the digits' count and the decimal exponent, whose range EVA loses in the loops and in `frexp`'s and `ldexp`'s libc contracts, and the digits written before the count is raised; the subnormal branch's `ldexp(v, 1074)` is cut by a contract stated in double arithmetic, so EVA does not analyse the lines after it), two on `cf_wipe`'s memset through a volatile pointer (kept so
the compiler cannot drop the wipe), and the rest in the arena: `cf_arena_free` reading
each block's next before releasing it, `cf_arena_fixed` aligning the
caller's buffer through an integer that EVA does not link back to the
pointer (every access after it inherits the alarm), and `cf_block`'s
`data[1]`. That last is the struct hack: C89 has no flexible array member,
and indexing past a one-element array is outside the letter of the
standard, though every compiler the library supports gives it the meaning
it is used for. It is kept on purpose.
`test_fixed_unaligned` (`lib/base/tests/test_alloc.c`) runs the fixed
arena at offsets 1 to 15 under the sanitizers, where EVA cannot follow the
alignment.

The float-text harness covers lengths 0 through 64; the printer's harness splits on the buffer capacity (`//@ split cap;`) so that EVA can state `n <= cap`. Longer inputs are
exercised by tests and fuzzing rather than by this EVA harness. A green
EVA run means the observed alarms match the reviewed list; it does not
prove the properties behind accepted alarms. D-154 calls for a separate
witness for imprecision, so the reason beside an alarm is not itself
proof that the case was exercised by a sanitizer or by CBMC.

## Memory that runs out

Every load and write path is swept with an allocator that refuses the 1st,
2nd, ... nth allocation in turn (`tests/support/cf_oom.h`, D-237). Each case
checks the failure is `CF_E_MEMORY` with a message, that nothing is left
outstanding (the allocator's live count, and LeakSanitizer in the `sanitize`
preset), and, for a function whose guarantee is `strong`, that the state is as
it was. `gate.oom` refuses a public load or write function that has no case and
no excuse (`lib/config/tests/oom_paths.txt`). The codecs are swept over their
decode into an arena the sink lends its workspace from; the builder over a
document, a file, a directory and a `.env` file; derive, the edit, the image,
the live open, reload and commit, the watcher and the file writer. What the
sweep does not do is fail an operating system call: a full disk or a refused
`open` is a different card.

## Includes

`"$include"` and `"$import"` (D-228, D-240) make the library open other files, so
they are off until a source asks for them (`cf_file_source_options.extensions`, or a
name with the double extension, `app.cfx.toml`); with them off the member is refused
as any key the key rules refuse, and nothing is opened. When they are on:

* The file loader stays under a root: the including file's own directory unless the
  program names another. The check is of the path **as written**, joined to the
  including file's directory and collapsed lexically (`.` and `..`): an absolute
  path, a drive, a UNC path, a scheme and a `..` that leaves the root are refused.
  **Symbolic links are not resolved**: a link inside the root that points out of it
  is followed, and that is the operator's choice, since no platform call that
  resolves one is made.
* A document nests at most `max_depth` deep (16 by default; 0 is unlimited, chosen
  explicitly, and still no more than 256 documents, since a chain is recursion), and
  a cycle is refused by the chain of resolved names, whatever the depth.
* Everything one document includes counts against its decode budget (D-82): a file
  that includes a big file many times is refused by the budget, not by running out
  of memory. Each include costs 128 bytes besides, an empty document's
  too, so that ten includes of a file of ten, and so on, end there as well; and the
  included documents have together at most 16 times the budget in bytes.
* A `*` in a file's name (D-287) lists one directory below the root, and each file it
  takes is held to all of the above. The `*` of one source take at most 4,096 files
  together, so that files which each include a directory do not multiply. What fits is
  what somebody put there: let nobody but the program's operator write to it.
* An error names the including file, the line of the member and the reference as
  written; an included file's text is never quoted, so a sensitive key's value does
  not enter a message.
* A loader a program plugs in (`cf_include_loader`) replaces the file loader and its
  checks: what it serves is the program's responsibility.

## A script of SQL

`configforge query --document --source sql:<file>` gives the script to SQLite, in
a database in memory that is gone afterwards. SQLite asks an authorizer for
each thing that a statement does, and it lets a script make tables and
indexes, insert literal rows and open and close a transaction. The functions
`replace`, `char` and `unistr` are let through, since the scripts of
`convert` and of SQLite's shell write a line's end with them, and so is
`PRAGMA foreign_keys`, which such a script begins with. No statement can open
a file, load an extension, read what another table holds, or make a view, a
trigger or a virtual table; each is exit 2 with its line. The script's bytes,
the rows, SQLite's heap and the time are bounded, and the target
`fuzz_script` gives it any bytes. `fuzz_sql_both` holds that a document made into
a script and read back is the same document (D-318).

## Serving a report

`cf_serve_report` (D-123) answers one `GET /report` on a connected socket the
program's own loop accepted, and the answer is always the value-blind report:
a request for the full one is refused, because a socket may be reached by
whoever its path lets. Who may connect is the program's to decide (a socket
path in a directory only its operator can enter is the control; the library
adds none). Each wait is bounded by a timeout, 2 s by default, so a peer that
sends half a request holds the caller for that long and no longer. The library
holds nothing between calls: no thread, no listener, no state, and the
descriptor stays open and the program's. The report is built, written, wiped
and released before the call returns.

On Windows 10 and later the socket is an `AF_UNIX` one, the same wire as on
POSIX (C-10c-m). The program has called `WSAStartup`; the library never does,
since that is process state the program owns. Windows cannot read a socket's
blocking mode back, so the call leaves the mode alone, and its waits are
bounded anyway: the read waits with `WSAPoll`, and each send is bounded by
`SO_SNDTIMEO`, set for the call and restored after it (a non-blocking
socket's sends wait in `WSAPoll`). No I/O is left pending. The socket has
the overlapped attribute, which `socket()`, `accept()` and `WSASocket` with
`WSA_FLAG_OVERLAPPED` give it: on one made without it, `SO_SNDTIMEO` does
not take effect and a blocking send may wait past the timeout. After a
timeout Winsock calls the socket's state indeterminate: the call returns
false, and the program closes the socket.

## Not yet proven

The float-text parser beyond the EVA harness's 64-byte bound, the
printer's subnormal branch (EVA cuts it, above), the tokenizers
of the codecs other than INI, and `cf_live`'s ticket lock (that it excludes, and
always admits). Each is
covered by the sanitizers, fuzzing and its tests, and none is claimed as
proven until its harness is in `tests/proofs`.
