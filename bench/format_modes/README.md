# Non-JSON format modes (opt-in C89 pilot)

This is a standalone comparison against ConfigForge's actual
`cf_codec_decode` and existing native encoders. It does not change the library
ABI, configuration resolver, package, format capabilities or any default.
The input remains a whole blob; SAX here means events, not incremental file I/O.

## Run it

```sh
cmake -S bench/format_modes -B build/format-modes -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCF_WITH_XML=ON -DCF_YAML_BACKEND=builtin
cmake --build build/format-modes
ctest --test-dir build/format-modes -V
build/format-modes/cf_format_modes toml select example.toml target
python3 bench/format_modes/measure.py build/format-modes/cf_format_modes rows.csv --pairs 11
```

CMake 3.12+, C compiler, optional Python 3 for CTest; Expat development files
are required for XML. The measurement script uses Linux `wait4` and Python
3.9+. The local timing results below are Linux-only. The draft CI runs the
standalone correctness tests (not timings) in Release on Linux x86-64,
Linux ARM64, macOS and Windows. XML is enabled on both Linux targets only;
all four jobs use the builtin YAML backend and exercise the optional CBOR
comparison. Use a disposable file; the tool is not installed and its
transcript is not a supported data format.

| Request | Mode | Contract |
|---|---|---|
| Consume all events | `sax` / `auto-events` | Forwards native events with no result tree; a failed input can already have emitted a prefix. |
| Own the whole tree | `dom` / `auto-tree` | Owns values, names, locations and subtree boundaries; replays in input event order after success. |
| Read named values once | `select` / `auto-field` | Retains only matching scalar events, commits result after full validation. |
| Use an owned occurrence index | `index` / `auto-occurrences` | Builds a position index over the owned tree; duplicate occurrences keep input order. Not an index into source bytes. |
| Compare lookup costs | `sax-find` / `dom-find` | Same selected output, via immediate notification or a full-tree scan. |
| Encode with a native writer | `encode` / `dom-encode` | Document events feed the native writer directly or through the owned tree. The completed bytes are returned only on success. |

The key argument is an exact scalar **event name** across all levels, not
JSONPath, embedding of a source path, or configuration resolution. CLI
`auto-*` chooses one implementation up front from the requested result. It
does not inspect the document or silently weaken validation. The lab leaves
reader workspace enabled in all modes. A parser may convert ignored values
anyway. The work, strings, result arena and event buffer have explicit
separate lab caps; the counters below do not measure the library's native
allocation footprint as a whole.

### Format-specific contracts

- **TOML:** Default native codec, retaining definition checks and table-array
  ordering. Replay does not move an array-table around a later table. Config
  include/reload semantics are outside this codec comparison.
- **YAML:** Anchors can be located outside the selected subset; selection follows
  the native decoder after alias resolution. The CMake run used the builtin
  backend. The native writer can quote a string on re-encoding; we compare its
  direct and tree output byte-for-byte, not its preservation of lexical style.
- **XML:** Native encoding detection remains in charge (UTF-16 included), and
  the native sibling classification still runs. XML output is unsupported;
  raw byte slicing would bypass encoding and tree semantics.
- **INI:** Keeps global array-run validation, exact text and section semantics.
  A late invalid array run cannot be hidden by an earlier selected field.
- **Properties:** Uses native logical-line, continuation and escape handling.
  Literal names stay literal. Its existing codec is read-only.
- **JSON5:** Uses its actual relaxed grammar and normal encoder capability;
  the strict JSON pilot is a separate comparison.
- **CBOR:** Native length, chunk, UTF-8 and trailing checks remain. The test
  includes indefinite strings and a valid field followed by invalid data in
  an unselected field. Do not index a chunked string as one contiguous span.
- **TLV:** Runs two fixed layouts with identical tags and both endiannesses,
  plus a big-endian override within the little-endian layout. Layout and type
  checks stay active even when the value is not returned. Native write is
  unavailable. BER and other layouts are not covered by this first pilot.

These are the non-JSON built-in codecs plus a caller-defined TLV layout. CSV,
MessagePack and BSON do not have native codec entries in this revision.
SQLite, dotenv and the ConfigForge image have different APIs and are not
codec-mode results.

## Local results

Base: ConfigForge `225ba1720370e3afa277bb785e75938ae7d2c62e`. Linux x86-64,
AMD EPYC 9V74, GCC 14.2, CMake Release, standalone static serializer, builtin
YAML, Expat 2.9.0. Full matrix: 867 runs (including exact mode outputs and
native error code/reason/offset/line/column), then the same 867 under ASan /
UBSan with LeakSanitizer unavailable in this environment. Reduced feature
build: 811 runs (no XML, emit, or real). Writers were compared on representative
supported inputs; types and values, not lexical flags/locations, were checked
on re-decoding native output.

[Raw results](results-linux-x86-64.csv): eight cohorts, about 512 KiB each, a
single target field, generated independently each round; one warmup, eleven
shuffled trials per cohort and mode, including a second identical selected mode
(A/A). These are fresh process timings, not warm in-process parsing times.
Median CPU in milliseconds; result storage is event slots + owned arena +
index offsets in KiB, excluding the same native workspace and input.

| Codec | DOM+find | SAX+find | Select | Index | Select A/A | DOM result | Select result | Index result |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| cbor | 1.64 | 1.50 | 1.43 | 1.77 | 1.43 | 522.8 | 6.8 | 522.8 |
| ini | 1.87 | 1.58 | 1.56 | 1.93 | 1.57 | 1068.0 | 6.8 | 1068.0 |
| json5 | 2.85 | 2.49 | 2.67 | 2.88 | 2.60 | 1068.0 | 6.8 | 1068.0 |
| properties | 2.52 | 1.98 | 1.99 | 2.39 | 1.94 | 764.0 | 6.8 | 764.0 |
| tlv-be | 1.64 | 1.19 | 1.14 | 1.52 | 1.16 | 1068.0 | 6.8 | 1068.0 |
| toml | 3.96 | 3.35 | 3.48 | 3.85 | 3.36 | 1068.0 | 6.8 | 1068.0 |
| xml | 3.56 | 3.41 | 3.26 | 3.75 | 3.21 | 1068.0 | 6.8 | 1068.0 |
| yaml | 3.19 | 2.86 | 2.64 | 2.98 | 2.67 | 1068.0 | 6.8 | 1068.0 |

**Decision:** For one field, avoid the full materialization, but do not claim
a universal speed win over filtered SAX; the timing differences are often near
A/A noise. The recorded peak RSS is dominated by the launch environment at
this size and does not support a process-memory claim. The directly counted
extra result storage shows the benefit of not retaining irrelevant nodes.
Indexing is not justified for one lookup; repeated indexed queries require
their own steady-state benchmark including build cost. No default changes.

## TLV specialization: one inline result, with ordered fallback

The opt-in `tlv-slot` consumer keeps the first matching non-text event in a
typed inline slot. The selection name is the caller's stable string; the
event's transient location text is copied, not borrowed. A matching text
value, oversized location or second occurrence uses the existing owned
event vector and replays in the original order. Results are not released
until the unchanged decoder has validated the full capture. Text scratch,
native schema and length validation, endian conversions, and error locations
are unchanged; this is not a skip-decode or zero-copy file path.

```sh
build/format-modes/cf_format_modes tlv-be tlv-slot example.tlv target
python3 bench/format_modes/tlv_slots.py build/format-modes/cf_format_modes \
  --seed 706124 --pairs 23 --csv tlv-706124.csv
```

The CTest contract covers 552 paired inputs, including both byte orders,
zero/max integers, per-tag byte order, repeated matches, text fallback,
missing fields and late bool, length, unknown-tag and embedded-NUL errors.
Successful transcripts match byte-for-byte including type, position and
order; invalid input emits no selected prefix and diagnostics match.
Release also passed the existing 867 runs with Expat enabled. A separate
ASan/UBSan run uses a 4 KiB stack-frame allowance only for instrumentation
(2 KiB default unchanged), with LeakSanitizer disabled.

Two independent seeds on Linux x86-64, AMD EPYC 9V74, GCC 14.2, Release;
23 randomized triples per row and seed. Medians are CPU ms (lower is
better). The two select lanes are identical A/A. All lanes run the same
executable, whole-input validation, and exact output. Each timed launch is
a fresh process with warm filesystem cache. Inputs vary by repetition.
Raw [1,104 observations](tlv-slot-linux-x86-64.csv) also include wall,
peak RSS and separately counted storage. A same-library, same-flags relink
of the previous runner puts ELF text at 239,214 → 240,302 bytes; data
and BSS are unchanged. This is the benchmark executable only.

| Endian | Cohort | 706124 select | A/A | slot | 737785 select | A/A | slot |
|---|---|---:|---:|---:|---:|---:|---:|
| little | tiny | 0.686 | 0.663 | 0.671 | 0.685 | 0.657 | 0.674 |
| little | many | 2.798 | 2.489 | 2.193 | 2.494 | 2.323 | 2.111 |
| little | large-text | 1.351 | 1.373 | 1.438 | 1.258 | 1.286 | 1.236 |
| little | dupes | 2.406 | 2.334 | 2.006 | 2.476 | 2.442 | 2.166 |
| big | tiny | 0.678 | 0.686 | 0.669 | 0.721 | 0.714 | 0.751 |
| big | many | 2.274 | 2.327 | 2.168 | 2.394 | 2.420 | 2.187 |
| big | large-text | 1.224 | 1.176 | 1.148 | 1.142 | 1.192 | 1.160 |
| big | dupes | 2.426 | 2.320 | 2.152 | 2.388 | 2.392 | 2.225 |

With one result, the measured result arena plus event storage is
6,912 → 104 bytes; this does not count process RSS or parser working memory.
With 16 occurrences, fallback increases result storage to 7,016 bytes.
Many small irrelevant records are faster in these samples; tiny documents
and large text blocks are not a consistent speed case. The duplicate lane
does not save result storage. Keep this benchmark-only and explicitly
selected. No change to library ABI, packages, normal modes or defaults.

## CBOR specialization: validate unused indefinite text without joining it

In the static standalone pilot, `cbor-chunks` holds back only unselected
indefinite-length **values**. It runs the same native chunk pass (length,
shape, independent UTF-8 in each chunk, and break), then omits the second
walk, temporary concatenation and unused event. Map keys and selected
values still materialize normally. Tags, the full-document end check,
and the 8 MiB input cap remain in place. If the value needs storage beyond
the agreed sink budget, the ordinary path emits its diagnostic. Allocation
failure for a scratch buffer that is no longer needed is not equivalent
to the baseline failing an allocation; this hook stays private to the pilot.

```sh
cmake -S bench/format_modes -B build/cbor-modes -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCF_WITH_XML=ON -DCF_FORMAT_CBOR_PROJECTION_PILOT=ON
cmake --build build/cbor-modes
ctest --test-dir build/cbor-modes --output-on-failure
python3 bench/format_modes/cbor_chunks.py build/cbor-modes/cf_format_modes --csv cbor.csv
```

837 exact candidate/reference pairs include selected and unselected values,
indefinite keys, repeated fields, tags, per-chunk UTF-8 (including partial
sequences across chunks), bad lengths, trailing bytes, and enforced scratch
budget parity at 255/256/257 bytes. Output includes source positions; failures
include exact error code, reason, offsets and diagnostic text. The other
867 codec executions and 552 TLV pairs are exercised separately.

CPU medians in ms on Linux x86-64, AMD EPYC 9V74, GCC 14.2 Release.
Each seed uses 23 randomized triples, fresh processes and warm filesystem.
Both select columns run identical code; the candidate returns identical
results. [552 raw observations](cbor-chunks-linux-x86-64.csv) record CPU,
wall, RSS and the separately counted text scratch capacity.

| Cohort | Seed 832561 select | A/A | candidate | Seed 57417 select | A/A | candidate |
|---|---:|---:|---:|---:|---:|---:|
| Unselected chunked value | 5.800 | 5.602 | 3.446 | 5.699 | 5.756 | 3.335 |
| Selected chunked value | 6.028 | 6.262 | 6.040 | 6.090 | 5.923 | 6.126 |
| Unselected definite text | 3.201 | 3.294 | 3.414 | 3.341 | 3.164 | 3.378 |
| Tiny chunked value | 0.965 | 0.917 | 0.928 | 0.904 | 0.950 | 0.982 |

For the roughly 570 KiB unselected chunked input, CPU fell about 41%
and this value used no text scratch instead of roughly 570 KiB. This does
not imply that the source was not read or that whole-process RAM fell by
that amount. Selected, definite and tiny inputs have no repeatable win;
remain benchmark-only. Normal compilation omits the hook, and neither
the library API nor its defaults are changed. The x86-64 pilot's ELF
text is 760 bytes larger with this compile option enabled; data and BSS
are unchanged. ASan/UBSan passed all three suites with the same
instrumentation-only stack allowance and LeakSanitizer limitation as above.

Future mode ideas must not bypass YAML aliases/anchors, XML
sibling/encoding checks or TOML ordered-table rules.
