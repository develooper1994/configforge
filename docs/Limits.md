# Limits

## What this page is

Every limit below is the build's own, fixed when the library is built: that is the
manual sizing mode, the default, and the only one a build with `CF_FIXED_LIMITS` (the
`minimal` profile) accepts. `cf_builder_sizing` names two more, semi-dynamic (a buffer
grows up to the program's cap) and dynamic (no limit but memory) (D-175). What they let
grow so far (D-176): the key space's keys and the readers' key buffers (JSON, TOML, INI
and YAML), to the cap under semi-dynamic sizing (a cap below `CF_KEY_MAX - 1` leaves the
build's key limit), without one under dynamic sizing, and a value up to the cap; a key
or a value past it is refused with the reason "budget". An error still holds its text
in the build's arrays, so a message that names a long key is cut (M-11b). A TOML key is at most
65535 bytes in any mode. Every other
limit below is the build's in every mode.

What the library does not do and what it will not take, in one place, so
that a limit is learnt here and not from a refusal. Each line is one of
three kinds, and the kind says who keeps it from going stale:

* **Generated**: a number read from the build options or the sources by
  `scripts/generate/limits.cmake` (sections "Build limits", "Fixed
  limits", "The decode budget", the XML row of "The largest document",
  "Platforms" and "C versions"). `gate.limits` regenerates it and fails
  when the page differs.
* **Tested**: a number or rule a test holds, named in a "Held by" cell.
  `unit.test_limits` compares this page with the build; the others are
  tests that already existed. `gate.limits` fails when a test named here
  is not registered.
* **Written**: a sentence about something a build cannot read: a size run
  once on one machine, a rule of design, a feature not built. The gate
  checks only its references (a decision number, a link), never its
  words; each was read against the code or the decision when written.

## Build limits

<!-- limits:2:begin -->

These are the options of "Limits and the stack budget" in the [Building](Build.md#limits-and-the-stack-budget) (D-37). Each is a fixed buffer, so each is stack. The default, the range and the check are read from `cmake/ConfigForgeOptions.cmake`, `lib/port/include/configforge/cf_build_options.h` and `lib/port/include/configforge/cf_port.h`, and the build fails if the three disagree.

| Option | Default | Range | What it bounds |
| ------ | ------: | ----- | -------------- |
| `CF_KEY_MAX` | 256 | 32 to 65535 | longest key, terminator included, so one byte less of text; held by every error, the flattener and the decoders that name the path they are in |
| `CF_MESSAGE_MAX` | 256 | 64 to 65535 | longest error message; every `cf_error` holds one, and a builder call keeps one on its frame |
| `CF_PATH_MAX` | 512 | 64 to 65535 | longest file path; the directory source and the platform layer hold two or three at once |
| `CF_MAX_DEPTH` | 32 | 4 to 1024 | deepest nesting in the configuration layer, counting the document as the first level (see the depth rule below) |
| `CF_STREAM_WINDOW` | 4096 | 256 to 1048576 | bytes a streaming reader looks back and ahead over a `cf_feed`; a value, a key or a line longer is gathered in the sink's workspace (D-173) |
| `CF_STACK_BUDGET` | 2048 | 0 to 1048576 | bytes a library function's stack frame may take; `0` measures without checking |

`CF_KEY_MAX`, `CF_MESSAGE_MAX` and `CF_SOURCE_MAX` size `cf_error`'s inline text store and so belong to a build's ABI (D-45): `cf_build_limit()` says which numbers a library was built with. A text past the store lives in a block the error owns (D-176): `cf_error_set` still cuts at these limits and `cf_error_set_long` does not.

<!-- limits:2:end -->

## Fixed limits

<!-- limits:3:begin -->

These are not build options: each is a constant in the file named, read from it. `CF_PLATFORM_NAME_MAX` is `CF_PATH_MAX` (`cf_platform.h`).

| Name | Value | Read from | What it bounds | Held by |
| ---- | ----: | --------- | -------------- | ------- |
| `CF_SOURCE_MAX` | 64 | `lib/base/include/configforge/cf_error.h` | a source's name in an error; part of the ABI (D-45) | - |
| `CF_MAX_SOURCES` | 32 | `lib/config/include/configforge/cf_explain.h` | the window of `explain`'s summary counters, not a limit (D-230) | - |
| `CF_MAX_OPEN_PREFIXES` | 8 | `lib/config/include/configforge/cf_define.h` | the default of `cf_limit_options.max_open_prefixes` (D-230) | - |
| `CF_EXPAND_MAX` | 1048576 (1 MiB) | `lib/config/include/configforge/cf_define.h` | the bytes one value's `${...}` may expand to (D-77) | - |
| `CF_EXPAND_TOTAL_MAX` | 16777216 (16 MiB) | `lib/config/include/configforge/cf_define.h` | the expansion of a whole configuration | - |
| `CF_DIR_MAX_FILES` | 256 | `lib/config/src/bridge/dir.c` | files in a drop-in directory | `unit.test_dirlimits` |
| `CF_SECRETS_MAX_FILES` | 256 | `lib/config/src/bridge/secrets.c` | files in a secrets directory | `unit.test_dirlimits` |
| `CF_PATTERN_STEPS` | 1000000 | `lib/config/include/configforge/cf_define.h` | the steps one match of a schema's `pattern` may take, by default; `cf_builder_pattern_budget` sets another (D-218) | `unit.test_relation` |
| `RX_COUNT_MAX` | 1000 | `lib/text/src/regex.c` | the count in a pattern's `{m,n}` | `unit.test_regex` |
| `RX_CODE_MAX` | 20000 | `lib/text/src/regex.c` | the instructions one pattern compiles to | `unit.test_regex` |
| `RX_GROUPS_MAX` | 32 | `lib/text/src/regex.c` | groups inside one another, the whole pattern one of them | `unit.test_regex` |
| `YP_KEY_MAX` | 1024 | `lib/serialize/src/yamlparse.c` | an implicit YAML key (spec 7.4.2) | - |
| `XML_INPUT_MAX` | 2147483647 | `lib/serialize/src/xml.c` | the bytes of one XML document (2 GiB less one) | - |

<!-- limits:3:end -->

## The decode budget and the depth limit

<!-- limits:4:begin -->

One document may make at most `CF_DECODE_FACTOR` times its own size, and `CF_DECODE_FLOOR` more, of keys and values, each key charged `CF_DECODE_KEY_COST` for the records that hold it (D-82). Past that the document is refused by name, whatever its format. It is not a build option: it sizes no buffer.

| Name | Value | Read from | Held by |
| ---- | ----: | --------- | ------- |
| `CF_DECODE_FACTOR` | 64 | `lib/config/include/configforge/cf_flatten.h` | `unit.test_budget`, `unit.test_limits` |
| `CF_DECODE_FLOOR` | 1048576 (1 MiB) | `lib/config/include/configforge/cf_flatten.h` | `unit.test_budget`, `unit.test_limits` |
| `CF_DECODE_KEY_COST` | 64 | `lib/config/include/configforge/cf_flatten.h` | `unit.test_budget`, `unit.test_limits` |

So a document of n bytes may make at most 64 x n + 1 MiB (`cf_decode_budget(n)`):

| A document of | May make at most | Arithmetic |
| ------------- | ---------------: | ---------- |
| 1 KiB | 1.06 MiB | 64 x 1024 + 1048576 = 1114112 bytes |
| 1 MiB | 65 MiB | 64 x 1048576 + 1048576 = 68157440 bytes |
| 256 MiB | 16.0 GiB | 64 x 268435456 + 1048576 = 17180917760 bytes |

The budget is the flattener's. A codec used alone, through `cf_codec_decode` and a sink of the program's, is not under it (D-82).

YAML's aliases are bounded on their own, in `yaml.c`, so that a document of aliases of aliases is refused in linear time (D-63):

| Name | Value | Read from | What it bounds |
| ---- | ----: | --------- | -------------- |
| `YAML_ALIAS_FACTOR` | 64 | `lib/serialize/src/yaml.c` | events an alias may replay per event read |
| `YAML_ALIAS_FLOOR` | 4096 | `lib/serialize/src/yaml.c` | events, the floor of that rule |
| `YAML_ALIAS_BYTES_FACTOR` | 64 | `lib/serialize/src/yaml.c` | bytes of scalar text an alias may replay per byte of the document |
| `YAML_ALIAS_BYTES_FLOOR` | 1048576 (1 MiB) | `lib/serialize/src/yaml.c` | bytes, the floor of that rule |

**The depth rule.** The configuration layer counts the document as level one, so `CF_MAX_DEPTH` 32 allows 31 levels of tables and arrays inside it. A contract's JSON Schema nests twice for each segment of a key, so at 32 one whose keys have 15 segments or fewer is read back. `cf_build_limit("depth")` gives the build's limit. See [D-109](decisions/D-109.md) for each codec's nesting limit.

<!-- limits:4:end -->

### An application's document limits

`cf_builder_document_limits(b, depth, bytes)` lets each builder set lower
ceilings before it creates a configuration. For example, a service that
only accepts shallow settings can choose 8 levels (including the root)
and a 256 KiB key/value budget:

```c
if (!cf_builder_document_limits(b, 8, 256u * 1024u)) {
    /* The builder is missing, or the number is past CF_DEPTH_CEILING. */
}
```

The bindings have it as `documentLimits` (C++), `document_limits` (Python, Rust) and
`DocumentLimits` (Go, .NET). A reader without a configuration takes the depth from its
sink, `cf_doc_sink.max_depth`, or from `cf_dom_read_within`; the tool from
`--max-depth <n>` (2.15, D-330). A document that is written has the same number, or
one of its own: `cf_builder_document_write_depth`, `cf_dom_write_within`,
`--max-write-depth <n>`.

**Raising it while running** (2.15, D-331). `CF_MAX_DEPTH` is the default, and the
size of the room that needs no allocation. Each of the numbers above may be larger, up
to `CF_DEPTH_CEILING` (1024); a build with `CF_FIXED_LIMITS` has its own number as the
ceiling. The room for the further levels comes from the sink's `reserve_work` when
reading, and from the tree's or the builder's allocator when writing; a sink without
`reserve_work` is refused.

| | Formats |
| --- | --- |
| Read deeper | JSON, JSON5, JSON Lines, YAML (the library's own reader), TOML (inline values), XML, CBOR, MessagePack, BSON, UBJSON, Smile, Ion, bencode, property lists (XML and binary) |
| Written deeper | JSON, JSON5, JSON Lines, YAML, TOML, XML, CBOR, MessagePack, BSON, UBJSON, Smile |
| Keep the build's number | INI and properties (limited by the key), CSV, the schema formats, the lazy index, the libyaml and libfyaml readers, the editors, the detection of a format by content, a codec of the program's own |

TOML's table headers and dotted keys keep the build's number of parts, so a table
deeper than that is written as an inline value. A path of a configuration or of a TOML
table is still held to `CF_KEY_MAX` bytes.

**The stack.** Some readers call themselves once a level, so a deep document needs
stack; the ceiling is where the neediest still has room in the 1 MiB that a Windows
thread has by default. Measured on x86-64 with GCC, a whole run of `configforge codec`
at 1000 levels, the larger of an optimized and a plain build:

| Format | Reading | Writing, from JSON |
| --- | --- | --- |
| XML | 31 KiB | 202 KiB |
| BSON | 39 KiB | 194 KiB |
| YAML | 265 KiB | 405 KiB |
| MessagePack | 311 KiB | 311 KiB |
| JSON | 546 KiB | 249 KiB |
| CBOR | 600 KiB | 608 KiB |
| TOML, inline values | 826 KiB | its joined names end first |

A thread with less, as the 512 KiB of a second thread on macOS or the few of a
device, asks for fewer levels than the ceiling. Two things are looked at before a
reading goes deeper than the build's number: that the number is no more than the
ceiling, and that the sink lends the room; otherwise nothing is read.

Either argument can be 0 to keep the corresponding default. The byte
ceiling is applied per flattened document, never in place of a smaller
D-82 budget; it is not a limit on total process memory or bytes read. The
depth cannot exceed `CF_DEPTH_CEILING`. These controls do not change the limit for
keys or individual values: use [the sizing modes](#what-this-page-is)
for those, and a caller-owned fixed arena for an actual allocation limit.
Application limits can also tighten a fixed-limits build.

## The largest document

<!-- limits:5:begin -->

The one limit a reader of its own states in a constant:

| Format | What the reader refuses | Read from |
| ------ | ----------------------- | --------- |
| XML | a document of more than 2147483647 bytes (`XML_INPUT_MAX`; it keeps places in 32 bits) | `lib/serialize/src/xml.c` |

<!-- limits:5:end -->

Beside the reader's own limit, what each format was run at, and what a
position can count. These are written, not generated: a size is run once
on one machine and cannot be run on every build.

| Format | In the code | Run at (P-1, 2026-11-20, commit `90b6541`) | A string |
| ------ | ----------- | ------------------------------------------ | -------- |
| INI | no limit of its own: the document's size (`size_t`), and the decode budget when read through the configuration library | 256 MiB | the document's own bound |
| CBOR | the same | 256 MiB | the document's own bound |
| JSON | the same | 256 MiB | the document's own bound; 255 bytes through a sink without `reserve_text` |
| TOML | the same | 256 MiB | the document's own bound |
| YAML | the same, and the alias bounds above | 256 MiB | the document's own bound |
| XML | `CF_XML_INPUT_MAX`, above | not run: `docs/Performance.md` has no XML row | the document's own bound |

"Run at" is the largest size the large-document benchmark of
[Performance](Performance.md#large-documents) ran, on an Intel Core
i7-10750H at 2.6 GHz, Windows 11, MSVC, and none of the readers refused
256 MiB. It says what was run, not what is promised.

"A string" is the longest string one value may hold. Read through the
configuration library, it is the document's own bound. Read through a
sink of a program's own that has no `reserve_text` (the member of
`cf_doc_sink`), the JSON reader's string buffer is `char local[256]`:
255 bytes, and a longer string is refused (a long string needs sink text storage), not cut. It is
not `CF_MESSAGE_MAX`, which bounds an error's message.

A number in a TOML document has any number of digits (D-274). An integer
is refused for its value, past 64 bits, and a real for its range; under
`CF_OVERFLOW_TEXT` such a number is its text. A real of more than 39
characters that has digit separators is copied without them, into the work
storage that the configuration lends; a sink of a program's own that has no
`reserve_work` refuses that one with "needs work storage", and reads every
other. Binary, octal and hexadecimal integers must fit in signed 64 bits.

An XML prefix declaration is one of its element's names. A sink without
`reserve_work` has room for 32 names of the open elements, declarations among
them (D-306).

Every text reader reports a position as a line and a column of
`unsigned int` (`cf_loc`, in `cf_error.h`), so on a document of more
than 4,294,967,295 lines, or a line of that many bytes, a reported
position wraps. The document is read correctly; only the number named in
an error is wrong.

## What a format cannot hold

What each format can hold, and what a conversion from one to another
loses, is a table of its own, kept there and not copied here: see
[What each format holds, and what a conversion loses](Formats.md#what-each-format-holds-and-what-a-conversion-loses).

## Platforms

<!-- limits:7:begin -->

Read from `docs/targets.txt` (A-12); how a target is shown is the heading it is under.

### Tested on CI runners

| Target | Note |
| ------ | ---- |
| x86-64 Linux, glibc | job `gates` |
| x86-64 Linux, musl (Alpine) | job `alpine` |
| arm64 Linux, glibc | job `arm64` |
| x86-64 Windows, MSVC | job `matrix` |
| arm64 macOS, Apple clang | job `matrix` |
| x86-64 Linux, tcc and pcc | job `compilers` |

### Run locally

| Target | Note |
| ------ | ---- |
| wasm32-wasi (Node's WASI) | run by scripts/verify.cmake -DEXTRA=wasm, not by CI |

### Tested under qemu

| Target | Note |
| ------ | ---- |
| armv7 Linux | job `targets` |
| s390x Linux (big-endian) | job `targets` |
| i386 Linux | job `targets` |

### Built, not run

| Target | Note |
| ------ | ---- |
| Cortex-M | job `cortex-m` |

### Not tried

| Target | Note |
| ------ | ---- |
| riscv64 Linux | planned (docs/Roadmap.md) |

<!-- limits:7:end -->

## C versions

<!-- limits:8:begin -->

Every source file is C89 (D-72, D-106) except the files below, each of which says why in a `cf_source_needs_c` call (scanned from `CMakeLists.txt` and `lib/*/CMakeLists.txt`, not from a build, so the page does not change with the options). Where a library is built alone, `lib/<name>/CMakeLists.txt` repeats the call for the same file.

| File | Standard | Why | Only with |
| ---- | -------- | --- | --------- |
| `lib/serialize/src/yaml.c` | C11 | libfyaml's header needs C11 (0.9.x's pre-C11 fallback for atomics does not compile) | `CF_WITH_YAML` |
| `lib/platform/src/posix/posix.c` | C99 | CoreFoundation's headers use long long (SInt64) | `CF_WITH_PREFERENCES` |

<!-- limits:8:end -->

## Threads

The rule is D-14, and it is written in the public header:

```text
Reads are safe concurrently.
Building and releasing are the caller's to synchronise.
```

* A `cf_config` is an immutable snapshot, so any number of threads may
  read one at once without a lock; sharing one is counting, and the
  count is atomic. A change is a new snapshot (`cf_derive`, a reload).
* Building a configuration, and releasing one, are the caller's to
  synchronise.
* `cf_live` holds the current snapshot under one ticket lock, taken for a
  pointer copy. Its rules are in [Safety](Safety.md#the-design-what-cannot-go-wrong-because-nothing-does-it).
* A toolchain without atomic operations builds only `CF_SINGLE_THREADED`,
  which is the build without atomics, and the library says so in its
  installed headers (`cf_has_feature` reports it). The Rust and Python
  bindings refuse such a library.
* What the bindings promise about threads and callbacks is in
  [Safety](Safety.md#the-bindings).

## Not proven, not claimed

**Not proven.** The floating point parser and printer, the codecs'
tokenizers, and `cf_live`'s ticket lock are covered by the sanitizers,
fuzzing and their tests, and none is claimed as proven: see
[Not yet proven](Safety.md#not-yet-proven).

**Not claimed.** The library is not called "MISRA C compliant" until a
qualified tool has run, and never "certified" to ISO 26262, IEC 61508 or
any process standard without an assessor: see
[What may be said, and when](Compliance.md#what-may-be-said-and-when).
What broke other readers is tested here row by row, 81 of them, in
[Known weaknesses](compliance/known-weaknesses.md); a weakness nobody has
reported yet is not in that table.

## Not offered

Features that are not built, with the decision that says so. Each row
was read against its decision when it was written.

| Feature | Why not | Decision |
| ------- | ------- | -------- |
| A network or remote key-value source | deferred, a non-goal until something asks | D-30 |
| A database, a secrets platform, service discovery or a distributed configuration service | non-goals of the project; they may integrate through providers | Design.md, section 64 (no D-number) |
| A schema language of its own | JSON Schema is read (`cf_defset_schema`) and written (`cf_schema_write`) instead | D-64, D-67 |
| Writing comments back into a hand-written file | a writer would lose them; rewriting a document while keeping its comments, ordering and spacing is a separate problem | Design.md, section 39 (no D-number) |
| The Windows Registry's `REG_EXPAND_SZ` expanded | expanding it would be a second environment source with no name in `explain()` | D-30 |
| Value interpolation without a bound, or recursive in provenance | `${...}` exists, but an expansion is bounded by `CF_EXPAND_MAX` and `explain()` stays one level deep | D-10, D-77 |
| A document tree (DOM) and a stream reader in the configuration library | its key space is flat; the serialization library gets a DOM, and a stream is 2.0's | Architecture.md, "What is deliberately not here"; D-61 |
| A target with a 16-bit `int`, no 64-bit integer type, or near and far pointers | out of scope: it would need a different value model and memory model | Design.md, section 47 (no D-number) |
| YAML tags that build objects | only the core schema's tags are read; any other tag is refused by name | D-63 |
