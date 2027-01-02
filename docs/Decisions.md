# ConfigForge — Open Design Decisions

This is the **Phase 0** artifact. No implementation begins until every decision below
has a recorded status.

Each decision here shares one property: **making it late costs a rewrite.** They touch
the snapshot layout, the ABI surface, or the meaning of `explain()`. Ordinary design
questions are not in this document; they belong in the specification and can be
revised freely.

## How to Use This Document

Each entry has a fixed shape:

```text
Question      what has to be decided
Options       the real alternatives, not a list of everything imaginable
Trade-off     what each option costs
Recommendation the position argued for, with reasoning
Status        Open | Decided | Deferred
Consequence   what becomes fixed once it is decided
```

When a decision moves to `Decided`, record the date and the reasoning actually used,
including the reasoning that was rejected. A decision log without rejected reasoning
gets reopened every six months.

---

## Decision Index

| ID | Subject | Blocks | Status |
| -- | ------- | ------ | ------ |
| [D-01](decisions/D-01.md) | Type set and composite support | value model, ABI, mapping | **Decided** |
| [D-02](decisions/D-02.md) | Merge semantics for composites | resolver, snapshot layout | **Decided** |
| [D-03](decisions/D-03.md) | Snapshot ownership and string lifetime | ABI, hot path, watch | **Decided**, closed |
| [D-04](decisions/D-04.md) | Definition representation in C | ABI, builder ergonomics | **Decided**, closed |
| [D-05](decisions/D-05.md) | Validation failure behaviour | resolver, error model | **Decided**, closed |
| [D-06](decisions/D-06.md) | Key naming, case and normalisation | mapping, every source | **Decided**, closed |
| [D-07](decisions/D-07.md) | Allocation and freestanding model | core, all constrained targets | **Decided**, closed |
| [D-08](decisions/D-08.md) | Error model shape | ABI, every API | **Decided**, closed |
| [D-09](decisions/D-09.md) | Zero-config entry point | public API, principles | **Decided**, closed |
| [D-10](decisions/D-10.md) | Value interpolation | resolver, provenance | **Decided** |
| [D-11](decisions/D-11.md) | Unknown-key behaviour | resolver, diagnostics | **Decided**, closed |
| [D-12](decisions/D-12.md) | Profiles as a core concept | policy model, Doctor | Open |
| [D-13](decisions/D-13.md) | Sensitivity and redaction | diagnostics, report artifact | **Decided**, closed |
| [D-14](decisions/D-14.md) | Thread-safety contract | ABI, snapshot | **Decided** |
| [D-15](decisions/D-15.md) | Text encoding boundary | platform providers, ABI | **Decided**, closed |
| [D-16](decisions/D-16.md) | Provenance report schema | Doctor, diagnostics, Report Replay | **Decided** |
| [D-17](decisions/D-17.md) | Reference parser and dependency stance | build, portability | **Decided**, closed |
| [D-18](decisions/D-18.md) | Project name availability | everything public | **Decided** |
| [D-19](decisions/D-19.md) | **Implementation language and standard** | every other decision | **Decided** |
| [D-20](decisions/D-20.md) | Location of the error surface | every read call site | **Decided**, closed |
| [D-21](decisions/D-21.md) | Distribution form | adoption, build | **Decided**, closed |
| [D-22](decisions/D-22.md) | Opportunistic feature substitution policy | portability layer, determinism | **Decided** |
| [D-23](decisions/D-23.md) | Format set and the parser seam | every source, build options | **Decided** |
| [D-24](decisions/D-24.md) | Type inference for typeless sources | resolver, Tier 0 behaviour | **Decided** |
| [D-25](decisions/D-25.md) | Floating-point text conversion algorithm | determinism, M0 size | **Decided** |
| [D-26](decisions/D-26.md) | External dependency policy per format | build, portability | **Decided** |
| [D-27](decisions/D-27.md) | Serialization layer as a separate library | packaging, reuse | **Decided** |
| [D-28](decisions/D-28.md) | Binary serialization: whether, and what shape | freestanding, boot time | **Decided** |
| [D-29](decisions/D-29.md) | Command line portability | every consumer | **Decided** |
| [D-30](decisions/D-30.md) | Which sources exist, and which are deferred | scope | **Decided** |
| [D-31](decisions/D-31.md) | The no-build-system path | distribution, maintenance | **Decided** |
| [D-32](decisions/D-32.md) | The compiler warning standard | every build, every compiler | **Decided** |
| [D-33](decisions/D-33.md) | Per-parameter policy: shape, and what a violation does | resolver, security | **Decided** |
| [D-34](decisions/D-34.md) | What `set()` means on an immutable snapshot | ownership, provenance | **Decided** |
| [D-35](decisions/D-35.md) | Change notification: what the library hands back | threading, contract | **Decided** |
| [D-36](decisions/D-36.md) | Licence | distribution, every user | **Decided** |
| [D-37](decisions/D-37.md) | Limits and the stack budget: whose trade it is | memory, embedded, every builder | **Decided** |
| [D-38](decisions/D-38.md) | Leaving parts out: what a missing part does | size, embedded, every builder | **Decided** |
| [D-39](decisions/D-39.md) | YAML: the subset, and who types a value | formats, provenance | **Decided** |
| [D-40](decisions/D-40.md) | Where the version is written, and the commit a build is from | releases, packaging, provenance | **Decided** |
| [D-41](decisions/D-41.md) | Doctor's rules as a library | Doctor, embedding | **Decided** |
| [D-42](decisions/D-42.md) | Authorization for persistent writes | stores, policy, security | **Decided** |
| [D-43](decisions/D-43.md) | A renamed key | definitions, provenance, Doctor | **Decided** |
| [D-44](decisions/D-44.md) | The Rust binding | bindings, build, safety | **Decided** |
| [D-45](decisions/D-45.md) | Build limits in the ABI | ABI, bindings, 1.0 | **Decided** |
| [D-60](decisions/D-60.md) | Arrays in INI are PHP's `name[]` and `name[i]` | formats, INI | **Decided** |
| [D-61](decisions/D-61.md) | Sizing: limits by build, a file's bytes transient, a stream for 2.0 | memory, readers, embedded | **Decided** |
| [D-62](decisions/D-62.md) | Each reader held to its format's standard, by the standard's suite | formats, TOML, JSON, dependencies | **Decided** |
| [D-63](decisions/D-63.md) | YAML's anchors, aliases and core tags are read | formats, YAML, provenance | **Decided** |
| [D-64](decisions/D-64.md) | Definitions read from a JSON Schema, the reverse of `cf_schema` | definitions, schema | **Decided** |
| [D-65](decisions/D-65.md) | CI and the development environment on Ubuntu 26.04 LTS, together | build, CI, environment | **Decided** |
| [D-66](decisions/D-66.md) | JSON5, and with it JSONC, a mode of the JSON reader | formats, JSON | **Decided** |
| [D-67](decisions/D-67.md) | Doctor reads files against a schema, and writes the schema as C | Doctor, schema, definitions | **Decided** |
| [D-68](decisions/D-68.md) | A format of one's own, registered on the builder | formats, codecs, conformance | **Decided** |
| [D-69](decisions/D-69.md) | A YAML parser of the library's own, on by default | formats, YAML, dependencies | **Decided** |
| [D-70](decisions/D-70.md) | The Rust crate builds with cargo and the cc crate | Rust, build, dependencies | **Decided** |
| [D-71](decisions/D-71.md) | C++98 to C++14 deprecated; C++17 from 2.0 | C++, compatibility | Replaced by D-72 |
| [D-72](decisions/D-72.md) | Every C++ standard from C++98, cumulatively | C++, compatibility | **Decided** |
| [D-73](decisions/D-73.md) | The format from the name, then the content, by several strategies | formats, codecs | **Decided** |
| [D-74](decisions/D-74.md) | One `define`, the type given or inferred | definitions, bindings | **Decided** |
| [D-75](decisions/D-75.md) | Checked at compile time where the language can, at run time always | definitions, C++, Rust | **Decided** |
| [D-76](decisions/D-76.md) | Predict sizes and measure the result | file input, key space | **Decided** |
| [D-77](decisions/D-77.md) | A reference's expansion is bounded, by a constant and not a build limit | interpolation, resolver | **Decided** |
| [D-78](decisions/D-78.md) | A directory that cannot be read whole is an error, optional or not | drop-in, secrets, platform | **Decided** |
| [D-79](decisions/D-79.md) | Response files (`@file`) are opt-in | command line, security | **Decided** |
| [D-80](decisions/D-80.md) | systemd's credentials, a builder of their own | sources, secrets | **Decided** |
| [D-81](decisions/D-81.md) | A reader's name table is seeded a decode | formats, security | **Decided** |
| [D-82](decisions/D-82.md) | What one document may make is bounded, in the flattener | formats, security | **Decided** |
| [D-83](decisions/D-83.md) | A directory others can write to is not read as secrets | secrets, drop-in, platform, security | **Decided** |
| [D-84](decisions/D-84.md) | An undefined key named like a secret is kept as one | secrets, security, reports | **Decided** |
| [D-85](decisions/D-85.md) | A secret's digest, keyed | secrets, security, reports | **Decided** |
| [D-86](decisions/D-86.md) | Doctor's action shows no value unless asked | doctor, security, reports | **Decided** |
| [D-87](decisions/D-87.md) | macOS's user defaults, an optional source over the flattener | sources, platform | **Decided** |
| [D-88](decisions/D-88.md) | What 1.x promises, made smaller: the internal tier fenced | api, abi | **Decided** |
| [D-89](decisions/D-89.md) | The experimental tier | api, abi | **Decided** |
| [D-90](decisions/D-90.md) | The serialization library, a target of its own | serialize, build, abi | **Decided** |
| [D-91](decisions/D-91.md) | CBOR, the JSON model in binary | formats | **Decided** |
| [D-95](decisions/D-95.md) | Code for each binding from a contract | tools, contract, C++, Rust, Python | **Decided** |
| [D-96](decisions/D-96.md) | A contract drafted from a sample | tools, contract | **Decided** |
| [D-97](decisions/D-97.md) | What kind of format a codec is, told to the program | formats | **Decided** |
| [D-99](decisions/D-99.md) | Three programs behind one front door | tools | **Decided** |
| [D-100](decisions/D-100.md) | One directory per component | architecture | **Decided** |
| [D-101](decisions/D-101.md) | The vector library, not ConfigForge's | architecture | **Decided** |
| [D-102](decisions/D-102.md) | One copy of each text and number helper | architecture | **Decided** |
| [D-103](decisions/D-103.md) | Reading what is almost a format | architecture | **Decided** |
| [D-104](decisions/D-104.md) | Work moved to build time, in layers | architecture | **Decided** |
| [D-105](decisions/D-105.md) | Build profiles by name | architecture | **Decided** |
| [D-106](decisions/D-106.md) | A newer C only where a file needs it, and said so | architecture | **Decided** |
| [D-107](decisions/D-107.md) | One refusal, the same in every format | architecture | **Decided** |
| [D-108](decisions/D-108.md) | Every text is UTF-8 inside; another encoding only by name | architecture | **Decided** |
| [D-109](decisions/D-109.md) | What a format can hold, and every pair tested | formats, tests | **Decided** |
| [D-110](decisions/D-110.md) | Generators outside the tree | generators | **Decided** |
| [D-111](decisions/D-111.md) | The comparison with other libraries: one set of flags, the same work, and a history kept on its own branch | benchmark, CI | **Decided** |
| [D-112](decisions/D-112.md) | The MISRA record is plain text of file and count, three kinds, and the gate fails open nowhere | compliance, CI | **Decided** |
| [D-150](decisions/D-150.md) | The serialization sources: one helper once, a printer apart | serialize, layout | **Decided** |
| [D-151](decisions/D-151.md) | The public headers take no backlog; a deviation there is one a user adopts, listed | `include/`, `gate.misra` | **Decided** |
| [D-152](decisions/D-152.md) | The MISRA matrix is generated, and says what no tool sees | `docs/compliance/Matrix.md`, `gate.misramatrix` | **Decided** |
| [D-153](decisions/D-153.md) | The compliance report is the record and the matrix, one file | `scripts/generate/compliance_report.cmake`, `release.yml` | **Decided** |
| [D-154](decisions/D-154.md) | EVA over the float half: a harness a function group, and accepted alarms by reason | `tests/eva`, `.eva-accepted.txt` | **Decided** |
| [D-113](decisions/D-113.md) | A unit on an int definition: `cf_def.unit`, an open `cf_unit`, and the text read in the unit's base | definitions, `cf_numeric.h`, the contract | **Decided** |
| [D-114](decisions/D-114.md) | `configforge diff` reads the contract | diff, definitions | **Decided** |
| [D-115](decisions/D-115.md) | The flags of a changed key | diff, definitions | **Decided** |
| [D-120](decisions/D-120.md) | A profile is a name that adds a file above each base file | configuration, sources | **Decided** |
| [D-121](decisions/D-121.md) | A read that finds no definition, or another type, is recorded and reported | configuration, diagnostics | **Decided** |
| [D-122](decisions/D-122.md) | A migration is a function on the deprecated key's definition, run on each value as it is copied | definitions, migration | **Decided** |
| [D-123](decisions/D-123.md) | A running program answers one request for its report on a descriptor its own loop accepted | diagnostics, platform | **Decided** |
| [D-124](decisions/D-124.md) | A program's files are read from where its platform keeps them, on request | sources, platforms | **Decided** |
| [D-222](decisions/D-222.md) | A unit is an open value: a name, a parser, a formatter and its own options; a program defines its own | `cf_numeric.h`, `cf_def.unit` | **Decided** |
| [D-229](decisions/D-229.md) | Platform report channel and private Doctor pull | `cf_serve_report`, `doctor pull` | **Decided** |
| [D-230](decisions/D-230.md) | Options with defaults are one convention: `size` first, `_init`, NULL the defaults; a fixed limit a public call reaches is an option with its old value as default | public options structs, `gate.options` | **Decided** |
| [D-231](decisions/D-231.md) | The platform is a part: `none` is built and tried; what it cannot give answers `CF_E_CAPABILITY` | platform, build options, CI | **Decided** |
| [D-232](decisions/D-232.md) | Every public function states one failure guarantee; the library never ends the program | public headers, `docs/Guarantees.md`, `gate.guarantees` | **Decided** |
| [D-238](decisions/D-238.md) | Thread, signal and allocation claims beside the guarantee, the weakest by default | public headers, `docs/Guarantees.md`, `gate.guarantees` | **Decided** |
| [D-239](decisions/D-239.md) | The library writes a system error's text from its own table | `lib/platform/src/errno_text.c`, `gate.cert` | **Decided** |
| [D-182](decisions/D-182.md) | The evidence pack lists what is absent | release evidence | **Decided** |
| [D-183](decisions/D-183.md) | Registries by trusted publishing, skipped until set up | release | **Decided** |
| [D-158](decisions/D-158.md) | A QEMU line is recorded with its commit | target matrix, `gate.matrix` | **Decided** |
| [D-234](decisions/D-234.md) | A decision names its tests on one line, and a gate holds the names | traceability | **Decided** |
| [D-159](decisions/D-159.md) | One decision, one file | documents | **Decided** |
| [D-160](decisions/D-160.md) | A page's code is a tested file | documents | **Decided**; built in G-3. |
| [D-164](decisions/D-164.md) | The profile follows the benchmark | benchmark, diagnosis | **Decided** |
| [D-165](decisions/D-165.md) | Benchmark outliers are reported | benchmark, diagnosis | **Decided** |
| [D-166](decisions/D-166.md) | Optimisation ideas are surveyed against source, and each has one verdict | benchmark | **Decided** |
| [D-167](decisions/D-167.md) | Print speed is timed on a tree that already exists | benchmark | **Decided** |
| [D-168](decisions/D-168.md) | A lead line is computed, not written | benchmark | **Decided** |
| [D-169](decisions/D-169.md) | A SIMD backend is measured outside the library first | benchmark | **Decided**; measured in P-13: no backend. |
| [D-46](decisions/D-46.md) | Reading a value without repeating its default | — | **Decided** |
| [D-47](decisions/D-47.md) | One C++ header, whatever the standard | — | **Decided** |
| [D-48](decisions/D-48.md) | Reloading: who decides, and what cannot change live | — | **Decided** |
| [D-49](decisions/D-49.md) | Python reaches the library through ctypes | — | **Decided** |
| [D-50](decisions/D-50.md) | Platforms in tiers, and a verify that is fast enough to run every time | — | **Decided** |
| [D-51](decisions/D-51.md) | How the interface grows in 1.x | — | **Decided** |
| [D-52](decisions/D-52.md) | What is not an error goes to a log the program gives | — | **Decided** |
| [D-53](decisions/D-53.md) | C89 inside, the program's own standard at the interface | — | **Decided** |
| [D-54](decisions/D-54.md) | Create, update, delete: one edit, one transaction | — | **Decided** |
| [D-55](decisions/D-55.md) | WebAssembly as a tier-2 target | — | **Decided** |
| [D-56](decisions/D-56.md) | What 1.x promises, and the check that holds it | — | **Decided** |
| [D-57](decisions/D-57.md) | Written configurations preserve their values | — | **Decided**; the round-trip fixes are recorded in `90968e4` and held by `unit.test_roundtrip`. |
| [D-58](decisions/D-58.md) | Language packages carry the native library | — | **Decided** |
| [D-59](decisions/D-59.md) | The documentation site reads the source documents | — | **Decided** |
| [D-92](decisions/D-92.md) | A codec carries its own data | — | **Decided** |
| [D-93](decisions/D-93.md) | TLV, a codec from a layout | — | **Decided** |
| [D-94](decisions/D-94.md) | Converting between formats | — | **Decided** |
| [D-116](decisions/D-116.md) | Drift can name the source, and take its reports from a list | — | **Decided** |
| [D-117](decisions/D-117.md) | `configforge diff --all`: drift over configuration files | — | **Decided** |
| [D-118](decisions/D-118.md) | Help files are languages of `configforge gen` | — | **Decided** |
| [D-119](decisions/D-119.md) | The sample file and the man page are written from the contract | — | **Decided** |
| [D-127](decisions/D-127.md) | A file is replaced whole or not at all | — | Built: F-1a. Held to: `test_writefile` fails each step. |
| [D-128](decisions/D-128.md) | An override file is a file source that cf_write commits to | — | **Decided** (D-225); built in F-2a. |
| [D-129](decisions/D-129.md) | A document edit is a splice, and it is checked by reading it back | — | Built: the engine, F-3a. |
| [D-130](decisions/D-130.md) | What a wave 6 editor changes, adds and removes | — | Built: the engine's part, F-3a. |
| [D-131](decisions/D-131.md) | A TLV document is edited by its bytes | — | Built: F-3h. |
| [D-134](decisions/D-134.md) | `.properties` is held to Java's `Properties.load(Reader)` (K-1a) | — | **Decided** |
| [D-135](decisions/D-135.md) | Other parsers' weaknesses are rows, each with a test (K-2) | — | Built: K-2b. |
| [D-136](decisions/D-136.md) | A proof names its bound, and stands on the library's own code (K-3) | — | Built: K-3a, K-3b. |
| [D-137](decisions/D-137.md) | What a difference between two readers means (K-4a) | — | **Decided** |
| [D-138](decisions/D-138.md) | A refusal's byte offset (K-6a) | — | **Decided**; built in K-6a. |
| [D-139](decisions/D-139.md) | One list of the formats, and who reads it (K-7a) | — | **Decided**; `cf_format_at` is recorded in the changelog. K-7a acceptance remains open. |
| [D-140](decisions/D-140.md) | The YAML reader's three differences from libyaml, judged by YAML 1.2.2 (K-8) | — | **Decided**; K-8.2 and K-8.3 built, K-8.1 stopped (yaml-test-suite L24T/01). |
| [D-141](decisions/D-141.md) | MessagePack, and what a binary codec after CBOR follows (X-1) | binary formats | **Decided**; built in X-1. |
| [D-142](decisions/D-142.md) | The other self-describing binary formats, one model (X-2) | binary formats | **Decided**; BSON built in X-2, UBJSON in X-3, Smile in X-4, Ion in X-5, Bencode in X-6. |
| [D-143](decisions/D-143.md) | Property lists, binary and XML (X-7) | binary formats | **Decided**; the binary form built in X-7, the XML form in X-8. |
| [D-144](decisions/D-144.md) | HCL: values, not code (X-9) | text formats | **Decided**; built in X-9. |
| [D-145](decisions/D-145.md) | HOCON: the document alone (X-10) | text formats | **Decided**; built in X-10. |
| [D-146](decisions/D-146.md) | KDL: a node is a key (X-11) | text formats | **Decided**; built in X-11. |
| [D-147](decisions/D-147.md) | TLV as it is met: DER, SIMPLE-TLV and KLV by a layout, EMV as BER (X-12) | binary formats | **Decided**; built in X-12, a fixed layout's freedoms in X-13, KLV in X-26. |
| [D-148](decisions/D-148.md) | Formats bound to a schema: Avro's container is read, the others by a schema the program gives (X-14) | binary formats | **Decided**; Avro built in X-14, the interface and Protobuf in X-22 (D-262), Thrift in X-23 (D-264), FlatBuffers in X-24 (D-265), Cap'n Proto in X-25 (D-266). |
| [D-149](decisions/D-149.md) | The codec benchmark: every format has a cell, written by the benchmark itself (X-15, X-16); text handed over in place (X-17) | performance | **Decided**; built in X-15 to X-17. |
| [D-155](decisions/D-155.md) | Lookup is measured on the keys of the document, parse included | benchmark | **Decided** |
| [D-156](decisions/D-156.md) | Other byte orders and word sizes run under qemu-user in one matrix job | — | Built: L-17. |
| [D-157](decisions/D-157.md) | The Cortex-M numbers come from a cross build of the library alone | — | Built: L-18a. |
| [D-162](decisions/D-162.md) | The playground is the library, in the page | documents | **Decided** |
| [D-172](decisions/D-172.md) | The .NET binding is P/Invoke over a shared library per runtime identifier | — | **Decided**; built in M-3. |
| [D-173](decisions/D-173.md) | A stream is a pull feed and a bounded window | serialization interface | **Decided**; the interface and its fallback built in M-5. |
| [D-174](decisions/D-174.md) | A file source reads as a stream when asked, and is never refused for it | file sources | **Decided**; built in M-9. |
| [D-175](decisions/D-175.md) | Sizing is a mode of the builder | — | **Decided**; built in M-10. |
| [D-176](decisions/D-176.md) | Sizing grows what the allocator holds, and `cf_error` owns its text | — | **Decided**; sizing was built in M-11a and error-owned text in M-11b. |
| [D-177](decisions/D-177.md) | Image major 2: a 128-byte header with the build's limits and id | — | **Decided**; built in M-12. |
| [D-178](decisions/D-178.md) | 2.0 breaks once, and says so | — | **Decided**; built in M-13. |
| [D-179](decisions/D-179.md) | A DOM is a read-only node tree built from the events | — | Built: M-14. |
| [D-180](decisions/D-180.md) | Lazy reading indexes the structure and reads a value when it is asked for | — | Built: M-15. |
| [D-181](decisions/D-181.md) | In-situ reading gives the buffer up | — | Built: M-16. |
| [D-184](decisions/D-184.md) | One default digest for each job, named by its prefix | — | Built: M-32. |
| [D-185](decisions/D-185.md) | The program's own digest is a streaming triple with a name | — | Built: M-33. |
| [D-186](decisions/D-186.md) | A write checks that the file is still what it was read from | — | Built: Y-2 (the check; `overrides_write` uses it in F-2a). |
| [D-187](decisions/D-187.md) | A write may take a lock that plugs in: none by default, a kernel lock on a kept file when the program chooses it | — | Built: Y-3 (the lockers), Y-4 (`cf_file_source_options.lock`). |
| [D-188](decisions/D-188.md) | A write waits as long as the program says, and is then refused as busy | — | Built: Y-4. |
| [D-189](decisions/D-189.md) | Windows readers that share delete access: measured, a rename over one still fails | — | **Decided** |
| [D-190](decisions/D-190.md) | Every descriptor the library keeps is close-on-exec | — | **Decided** |
| [D-191](decisions/D-191.md) | A second driver of a cf_live is refused | — | **Decided** |
| [D-192](decisions/D-192.md) | The read path is measured; `cf_live_generation` takes no lock | — | **Decided** |
| [D-193](decisions/D-193.md) | A worker may hold a reader handle that caches a snapshot | — | **Decided**; built in Y-11. |
| [D-194](decisions/D-194.md) | Workers are told of a swap by a function on the driving thread | — | **Decided** |
| [D-195](decisions/D-195.md) | A shared image is a sealed read-only object handed over by the program | — | Built: Y-13-m. |
| [D-196](decisions/D-196.md) | Compression is a component with two interfaces, bounded once | — | Built: Y-15a. |
| [D-197](decisions/D-197.md) | The bound of an unpacking: four options and one formula | — | Built: Y-15a. |
| [D-198](decisions/D-198.md) | gzip is read by our header code over raw inflate | — | Built: Y-16. |
| [D-199](decisions/D-199.md) | zstd is read with a window bound and a loop of frames | — | Built: Y-17. |
| [D-200](decisions/D-200.md) | A compressed file is read through the layer, by name, extension or magic | — | Built: Y-18. |
| [D-201](decisions/D-201.md) | Compressed output is the same for one library and level | — | Built: Y-20. |
| [D-202](decisions/D-202.md) | A built-in inflate, OFF by default, never beside zlib | — | Built: Y-21-m. |
| [D-203](decisions/D-203.md) | xz and lz4 frames are read, each OFF by default; the backdoored liblzma refused | — | Built: Y-22-m. |
| [D-204](decisions/D-204.md) | A zstd dictionary is the descriptor's `data` | — | Built: Y-23-m. |
| [D-205](decisions/D-205.md) | The compiler is `gen build`, and it is deterministic | — | Built: Y-24. |
| [D-206](decisions/D-206.md) | The compiler proves what the contract can be met with | — | Built: Y-25. |
| [D-207](decisions/D-207.md) | An image keeps only what was configured, unless asked | — | Built: Y-26. |
| [D-208](decisions/D-208.md) | Two C targets: plain typed code, and tables with a small reader | — | Built: Y-27. |
| [D-209](decisions/D-209.md) | Every diagnostic, as the one error model, by an option | — | Built: Y-28. |
| [D-210](decisions/D-210.md) | The manifest is a JSON file beside the artifact | — | Built: Y-29. |
| [D-211](decisions/D-211.md) | Relations between keys are a fixed declarative set | — | Built: Y-30-m. |
| [D-212](decisions/D-212.md) | A build file is a configuration read with the tool's own contract | — | Built: Y-32-m. |
| [D-213](decisions/D-213.md) | The manifest may live in the image | — | Built: Y-33. |
| [D-214](decisions/D-214.md) | A predicted report is the contract's program's, and Doctor judges it | — | Built: Y-34. |
| [D-215](decisions/D-215.md) | A predicted report switches off what only a running program can say | — | Built: Y-35. |
| [D-216](decisions/D-216.md) | A sensitive value in a checked file has its own finding | — | **Decided**; built in Y-37. |
| [D-217](decisions/D-217.md) | Defined but never read needs a set of reports | — | Built: Y-38. |
| [D-218](decisions/D-218.md) | A pattern is checked by a bounded engine of our own, OFF by default | — | Built: Y-39-m. |
| [D-219](decisions/D-219.md) | The editor's hover comes from the schema, written with the report's origins | — | Built: Y-40-m. |
| [D-220](decisions/D-220.md) | Parts that compose, options with defaults (the maintainer, 2026-11-26) | — | **Decided**; first built in Y-15a. |
| [D-221](decisions/D-221.md) | Compression, its own component (the maintainer, 2026-11-26) | — | **Decided**; built in part in Y-15a. |
| [D-223](decisions/D-223.md) | One error model | — | **Decided**; approved by the maintainer on 2026-11-26. |
| [D-224](decisions/D-224.md) | The file layer: options, a writer, a replace, and an emit on top | — | Built: F-1a (the layer); F-1b (`cf_emit_file`). |
| [D-226](decisions/D-226.md) | A program edits a document through one call on bytes, and a file through a layer on it | — | Built: F-3j. |
| [D-228](decisions/D-228.md) | Extensions keep the formats standard (the maintainer, 2026-11-26) | — | Built: include/import in Y-42 (D-240); expressions in Y-41-m (D-244). |
| [D-233](decisions/D-233.md) | MC/DC is measured with GCC and held by a floor | — | Built: L-25. |
| [D-235](decisions/D-235.md) | The safety manual is a checked document, and claims nothing it does not cite | — | Built: L-27. |
| [D-236](decisions/D-236.md) | The CERT C matrix is generated, and says what no tool sees | — | Built: L-28. |
| [D-237](decisions/D-237.md) | Out of memory returns `CF_E_MEMORY` on every path, proved by an exhaustive allocation sweep | — | Built: K-9b. |
| [D-240](decisions/D-240.md) | A file includes another in its own syntax: `$include` and `$import`, off by default, under a root and a depth, through a loader that plugs in | — | Built: Y-42. |
| [D-241](decisions/D-241.md) | A number's text is kept on request; defaults unchanged | — | Built: K-10a. |
| [D-242](decisions/D-242.md) | An encoder writes compact text when its caller asks | — | Built: P-11b. |
| [D-243](decisions/D-243.md) | Compact output in every text format that has layout to drop, and `codec convert --compact` | — | Built: P-11c. |
| [D-244](decisions/D-244.md) | Expressions are total and small: concatenation and four operators, bounded by an option | — | Built: Y-41-m. |
| [D-245](decisions/D-245.md) | Applications can choose tighter document limits | Maintainer request | Decided; M-36 acceptance pending. |
| [D-246](decisions/D-246.md) | A read-only SQL query across native configuration sources and databases: `configforge query`, in the tools | — | **Decided** (2026-12-12); the pilot built in Y-43, the portable subset, export and `source()` in Y-44, PostgreSQL in Y-45, the cost measured in Y-46. |
| [D-247](decisions/D-247.md) | Drift over files can say which values break the contract | — | Built: C-12. |
| [D-248](decisions/D-248.md) | A byte order mark in YAML: kept in a quoted scalar, refused in plain, block and comment text, a document boundary before `---` | — | Built: #220. |
| [D-249](decisions/D-249.md) | A candidate records the source that gave it, apart from its rank | — | Built: no card (#222's report finding). |
| [D-250](decisions/D-250.md) | P-3's scans live in `lib/text/` and use the program's table | P-3 | **Decided**; the table is taken back by D-258. |
| [D-251](decisions/D-251.md) | The MISRA backlog cannot grow, and a check holds it | L-35 | Built: the check; the growth since v2.0.0 is L-35. |
| [D-252](decisions/D-252.md) | 2.2.0 promises the eighteen functions that were experimental in 2.1, and the unit table reader takes a sized table under a new name | — | Built: no card (the version that opens 2.2.0). |
| [D-253](decisions/D-253.md) | The CWE table is a page of rows a gate reads | — | Built: L-29. |
| [D-254](decisions/D-254.md) | 2.3.0 promises the sixteen functions that were experimental in 2.2 | — | Built: no card (the version that opens 2.3.0). |
| [D-255](decisions/D-255.md) | 2.4.0 promises the three functions that were experimental in 2.3 | — | Built: no card (the version that opens 2.4.0). |
| [D-256](decisions/D-256.md) | One struct, one call: the program's own type is the contract, in each language's own way | bindings, C++, C | **Decided** |
| [D-257](decisions/D-257.md) | Documents combined and split by their values | configforge-codec | **Decided** |
| [D-258](decisions/D-258.md) | The readers' runs are the library's own, not a table's | P-3 | **Decided**; amends D-250 and D-101. |
| [D-259](decisions/D-259.md) | 2.5.0 promises the four functions that were experimental in 2.4 | — | Built: no card (the version that opens 2.5.0). |
| [D-260](decisions/D-260.md) | A list of changes to one document | configforge-codec | **Decided** |
| [D-261](decisions/D-261.md) | A user's own names for commands | configforge | **Decided** |
| [D-262](decisions/D-262.md) | Protocol Buffers by a descriptor set, through `cf_schema_codec` | binary formats | **Decided**; built in X-22 |
| [D-263](decisions/D-263.md) | The registries' recipes are in the tree, written by one script | release | **Decided** |
| [D-264](decisions/D-264.md) | Thrift by its compiler's JSON, through `cf_schema_codec` | binary formats | **Decided**; built in X-23 |
| [D-265](decisions/D-265.md) | FlatBuffers by its binary schema, through `cf_schema_codec` | binary formats | **Decided**; built in X-24 |
| [D-266](decisions/D-266.md) | Cap'n Proto by its compiled schema, plain and packed, through `cf_schema_codec` | binary formats | **Decided**; built in X-25 |
| [D-267](decisions/D-267.md) | The values that are named, and a copy without what is secret | configforge-codec | **Decided** |
| [D-268](decisions/D-268.md) | A text that is a document, opened where one is named | configforge-codec | **Decided** |
| [D-269](decisions/D-269.md) | A program's own check is a function on the definition, asked last | contract | **Decided** |
| [D-270](decisions/D-270.md) | A member of a table in a list is defined once, with "*" for the index | contract | **Decided** |
| [D-271](decisions/D-271.md) | A source is asked to make names into keys, by one rule | sources | **Decided** |
| [D-272](decisions/D-272.md) | 2.6.0 promises the four functions that were experimental in 2.5, three with the size of an entry | — | Built: no card |
| [D-273](decisions/D-273.md) | The contract of a list's tables is an option of its own, on in every profile | — | Built: [L-36](plan/Done.md) |
| [D-274](decisions/D-274.md) | A TOML number has any number of digits | — | Built: [X-28](plan/Done.md) |
| [D-275](decisions/D-275.md) | The codec tool reads by a schema that is named on the command line | — | Built: [X-27](plan/Done.md) |
| [D-276](decisions/D-276.md) | A list and a rule are entries behind their field | — | Built: [Y-57](plan/Done.md) |
| [D-277](decisions/D-277.md) | A list of structs in C is one entry with a table behind it | — | Built: [Y-58](plan/Done.md) |
| [D-278](decisions/D-278.md) | A list in generated code is the language's own, of values or of structs | — | Built: [Y-59a](plan/Done.md), [Y-59b](plan/Done.md) |
| [D-279](decisions/D-279.md) | An array of tables in plain C is an array of one struct | — | Built: [Y-60](plan/Done.md) |
| [D-280](decisions/D-280.md) | A draft has the members of an array's tables | amends D-96 | Built: [Y-61](plan/Done.md) |
| [D-281](decisions/D-281.md) | Whole libraries are compared by one small program | — | Built: [P-18a](plan/Done.md), [P-18b](plan/Done.md) |
| [D-282](decisions/D-282.md) | Protocol Buffers extensions are read when the program asks for them | — | Built: [X-29](plan/Done.md) |
| [D-283](decisions/D-283.md) | 2.8.0 promises the eight functions that were experimental in 2.7 | — | Built: no card |
| [D-284](decisions/D-284.md) | Doctor holds a report to a contract by CFD012 | — | Built: [Y-62](plan/Done.md) |
| [D-285](decisions/D-285.md) | An environment variable of a chosen name is added to the derived one | completes D-06 | Built: [Y-63](plan/Done.md) |
| [D-286](decisions/D-286.md) | A sixth relation: at most one of several keys | amends D-211 | Built: [Y-64](plan/Done.md) |
| [D-287](decisions/D-287.md) | An include may be absent, and may name each file of a directory | amends D-240 | Built: [Y-65](plan/Done.md) |
| [D-288](decisions/D-288.md) | A text in a contract has a format, by the names of JSON Schema | adds to D-240 | Built: [Y-66](plan/Done.md) |
| [D-289](decisions/D-289.md) | A schema names parts of itself; a step and a list without a value twice | adds to D-64 | Built: [Y-67](plan/Done.md) |
| [D-290](decisions/D-290.md) | A contract for tables whose names the user picks, `server.<name>.host` | adds to D-270 | Built: [Y-68](plan/Done.md) |
| [D-291](decisions/D-291.md) | A map of structs in C is the list's entry with a name in its table | adds to D-277, D-290 | Built: [Y-69](plan/Done.md) |
| [D-292](decisions/D-292.md) | A struct is read under a key, so that one contract serves two | adds to D-256 | Built: [Y-71](plan/Done.md) |
| [D-293](decisions/D-293.md) | One table of a file is a source, and a file is put under a key | adds to D-228 | Built: [Y-72](plan/Done.md) |
| [D-294](decisions/D-294.md) | A path is relative to the file that gives it, where its definition says so | adds to D-228 | Built: [Y-73](plan/Done.md) |
| [D-295](decisions/D-295.md) | Arguments without a dash, counted options and letters in one word are said by the contract | adds to D-29 | Built: [Y-74](plan/Done.md) |
| [D-296](decisions/D-296.md) | A command of a program is a table of keys, and one key names it | adds to D-295 | Built: [Y-75](plan/Done.md) |
| [D-297](decisions/D-297.md) | A struct is written back as an edit, and the library leaves what did not change | adds to D-54, D-256 | Built: [Y-76](plan/Done.md) |
| [D-298](decisions/D-298.md) | A file is looked for up to the project's root, and not above it | adds to D-83, D-124 | Built: [Y-77](plan/Done.md) |
| [D-299](decisions/D-299.md) | A reference may say what stands for a key with no value | adds to D-10, D-228 | Built: [Y-78](plan/Done.md) |
| [D-300](decisions/D-300.md) | A program's function may decode one text in a value | adds to D-10, D-31 | Built: [Y-79](plan/Done.md) |
| [D-301](decisions/D-301.md) | A file's settings for one profile are in the file itself | adds to D-120, D-293 | Built: [Y-80](plan/Done.md) |
| [D-302](decisions/D-302.md) | The value of a key chooses a file | adds to D-2 | Built: [Y-81](plan/Done.md) |
| [D-303](decisions/D-303.md) | A table has a text, and a key may be hidden | adds to D-296 | Built: [Y-82](plan/Done.md) |
| [D-304](decisions/D-304.md) | A null where the contract allows one says nothing | adds to D-289 and D-297 | Built: [Y-83](plan/Done.md) |
| [D-305](decisions/D-305.md) | Relations within each table of a list or a map | adds to D-211, D-289 and D-290 | Built: [Y-84](plan/Done.md) |
| [D-306](decisions/D-306.md) | XML is read by the library itself | changes how D-23 is built | Built |
| [D-307](decisions/D-307.md) | JSON's common cases take the short way | adds to D-26 | Built |
| [D-308](decisions/D-308.md) | More of the XML that programs have, and a writer | amends D-23 | **Decided** |
| [D-309](decisions/D-309.md) | The scans of a text go by vectors where the compiler's target has them | amends D-169 and D-258 | Built |
| [D-310](decisions/D-310.md) | A key may have a prefix, and may be the text beside attributes | amends D-308 | Built |
| [D-311](decisions/D-311.md) | XML's writer declares prefixes | amends D-308 | Built |
| [D-312](decisions/D-312.md) | CSV and TSV are one table of records | adds to D-109 | Built |
| [D-313](decisions/D-313.md) | An HTML page is read for the data it carries | adds to D-308 | Built |
| [D-314](decisions/D-314.md) | The rows of a query in every format that is written | adds to D-246 | Built |
| [D-315](decisions/D-315.md) | A document as a script of SQL, by its nodes | adds to D-314 | Built |
| [D-316](decisions/D-316.md) | A document's lists as related tables | adds to D-315 | Built |
| [D-317](decisions/D-317.md) | A database, or a script of SQL, as a document | adds to D-315, D-316 | Built |
| [D-318](decisions/D-318.md) | Documents and SQL held together, and COPY | adds to D-315, D-317 | Built |
| [D-319](decisions/D-319.md) | What every writer and every binary reader does for each value is shared | adds to D-309 | Built |
| [D-320](decisions/D-320.md) | `UPDATE` changes a document in its own bytes | adds to D-246, D-130 | Built |
| [D-321](decisions/D-321.md) | The files a pattern matches are one table | adds to D-246 | Built |
| [D-322](decisions/D-322.md) | JSON Lines is one table of records | adds to D-312 | Built |
| [D-323](decisions/D-323.md) | `codec check` reads many files on threads of the tool's own | adds to D-73 | Built |
| [D-324](decisions/D-324.md) | A script of SQL for DuckDB | adds to D-315, D-316 | Built |
| [D-325](decisions/D-325.md) | `UPDATE` changes a table of SQLite or PostgreSQL | adds to D-320, amends D-246 | Built |
| [D-326](decisions/D-326.md) | One reader of dates and times, whose value is a text | adds to D-62, amends D-141, D-142, D-143, D-288 | Built |
| [D-327](decisions/D-327.md) | `query` works on texts: `upper`, `lower`, `trim`, `length`, `replace`, `substr`, `\|\|` | amends D-246 | Built |
| [D-328](decisions/D-328.md) | `UPDATE` sets texts made of the row | amends D-320, D-325 | Built |
| [D-329](decisions/D-329.md) | A value named like a secret is shown only when the program says so | extends D-84 | Built |
| [D-330](decisions/D-330.md) | A document's depth is held at run time, for reading and for writing, and from every language | extends D-245 | Built |
| [D-331](decisions/D-331.md) | A document's depth can be raised while the program runs, up to 1024 | replaces part of D-330 | Built |
| [D-332](decisions/D-332.md) | What is not there has a level, and the program may answer for it | — | Built |
| [D-333](decisions/D-333.md) | A broken document is mended only where the fault has one meaning | — | Built |
| [D-334](decisions/D-334.md) | A query built into a program is a function over the reader's events | — | Built |
| [D-335](decisions/D-335.md) | A document is tidied by its white space alone, and only when it reads the same after | — | Built |
| [D-336](decisions/D-336.md) | One large JSON Lines file is checked in pieces, and nothing else is cut | — | Built |
| [D-337](decisions/D-337.md) | A few values are picked in one pass, with no index and no reading past the last | — | Built |
| [D-338](decisions/D-338.md) | A program that reads no place says so, and a binary reader leaves it out | adds to D-149 | Built |
| [D-339](decisions/D-339.md) | A format with a schema is written from a whole document, by `encode_tree` | adds to D-92, D-262 | Built |
| [D-340](decisions/D-340.md) | Avro is written with a schema made of the document | adds to D-148, D-339 | Built |
| [D-341](decisions/D-341.md) | More formats are told by their content | changes D-141 and D-142 on detection; adds to D-73 | Built |
| [D-342](decisions/D-342.md) | The formats of a build in one list, `CF_FORMATS` | adds to D-150 | Built |
| [D-343](decisions/D-343.md) | Every source is a part that a build can leave out | adds to D-38 | Built |
| [D-344](decisions/D-344.md) | The programs are chosen one by one, and a project that takes the library in gets none | adds to D-55 | Built |
| [D-345](decisions/D-345.md) | A program about settings has the SDK's own way to a contract | adds to D-51, D-88 | Built |
| [D-346](decisions/D-346.md) | What both libraries have is compiled once | changes D-90 | Built |

**D-19 is closed.** It was the only decision that changed the shape of all the others,
and closing it settled D-01, D-02 and D-22 with it. The remaining entries can now be
decided independently.
| [D-170](decisions/D-170.md) | Public Scorecard result | Repository evidence | **Decided** |
| [D-171](decisions/D-171.md) | The Go binding is cgo over the amalgamation (M-1) | bindings | **Decided**; built in M-1. Publishing is M-2. |

---

## Closing Phase 0

Phase 0 ends when every entry above reads `Decided` or `Deferred` with a written
reason, and the specification has been updated to match.

At that point the specification is frozen. Any new section afterwards has to be paid
for with code.
