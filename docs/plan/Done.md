# Done

Cards that landed, one line each; the card's full text is in git at the commit before it was archived: `git show <archive commit>^:docs/plan/<file>`. `python scripts/work/index.py --archive` adds the cards that are done.

| id | goal | landed | file |
| -- | ---- | ------ | ---- |
| F-1a | The file layer: `cf_file_options`, `cf_file_writer`, `cf_file_replace`, a file replaced whole or not at all | 7596e78 | F-files.md |
| K-9c | Errors that cannot be ignored: `CF_NODISCARD` on every failure, and its gate | 2c03110 | K-correctness.md |
| K-11a | Options with defaults as one convention: `cf_*_options_init`, the fixed limits as options, and a gate | 7a2af29 | K-correctness.md |
| K-11b | The `none` platform builds and is tried: no feature assumes an operating system | 286f127 | K-correctness.md |
| K-11c | The table of each feature against each platform, checked by a gate | 52d1cc3 | K-correctness.md |
| L-18a | A Cortex-M build of `minimal` in CI, with its stack gate | b05e2a5 | L-tools-2.md |
| L-20 | The index generated from the card files, and `gate.index` | 84d48d9 | L-tools-2.md |
| L-21 | A card opens only when a script says it is ready | 6521a97 | L-tools-2.md |
| L-22 | CI in two tiers: a fast core on every push, the whole suite once a card | 02acbdd | L-tools-2.md |
| L-23 | A release's notes say how each archive was built | 9cdc40e | L-tools-2.md |
| L-24 | The Rust crate published to crates.io at a tag | a0eb1a4 | L-tools-2.md |
| M-18 | OSS-Fuzz: the project files in the repository | 83264b0 | M-maintainer.md |
| Y-2 | `cf_platform_write_file_if`: the replace refused when the file no longer holds the bytes read (F-1c in the research) | 82ddc27 | Y-asked.md |
| Y-3 | `cf_locker`: a lock that plugs in, `cf_lock_none` and a kernel lock on a kept sidecar file, `cf_lock_sidecar` (F-5a in the research) | 3b241ee | Y-asked.md |
| Y-5 | A stable read: a file read twice and compared, up to 3 reads by default (F-5c in the research) | 442f52e | Y-asked.md |
| Y-6 | Windows readers that share delete access, if a measurement shows a rename then succeeds over an open reader (F-5d in the research) | 16b115d | Y-asked.md |
| Y-8 | Close-on-exec and non-inheritable everywhere the library opens a file, with a child that lists its descriptors | 62812e1 | Y-asked.md |
| C-7 | Profiles: `--profile` or `NAME_PROFILE` adds `config.<profile>.<ext>` above the base file | 803a0a5c | C-change-2.md |
| C-8a | A read the contract does not have, noticed: the library records it | d68b49e | C-change-2.md |
| C-8b | Doctor's CFD021: a read of a key the contract does not have, in `doctor lint` | 95011b6a | C-change-2.md |
| C-9 | Values migrated, not only renamed: a function on the old key's definition | 55574ca | C-change-2.md |
| C-10a | A running program asked for its report: the library answers one request on a descriptor | 5d0baa7 | C-change-2.md |
| C-10b | `configforge doctor pull unix:<path>`, and an example that serves from a loop | 6b0728a | C-change-2.md |
| C-11 | A program's files where its platform keeps them: `cf_builder_app_files` | b3182ed1 | C-change-2.md |
| C-12 | Drift against the contract: `configforge diff --all --schema` says which values are out of range and which keys are secret | 22fcd7512542c9481f5cb3935d6c4b539b8b4da1 | C-change-2.md |
| C-9-m | One key split into two: `migrate_from` on the new key's definition | 08776aa58c4d74aac346322538a40406fcd9ae84 | C-change-2.md |
| C-10c-m | The report's channel on Windows: an `AF_UNIX` socket behind the platform's descriptor functions | fd60d2c | C-change-2.md |
| C-10d-m | `configforge doctor pull` reads `http://` and `tcp:` targets, with a timeout and a size as options | 6587728 | C-change-2.md |
| C-49 | A program's own check in the contract | b4379a2c | C-change-2.md |
| C-50 | A contract for a table in a list | 6e12d8d7 | C-change-2.md |
| C-51 | Names that are no keys, folded where a source asks | 2432045a | C-change-2.md |
| C-1a | `configforge diff` over arrays of arrays | 578d6d15 | C-change.md |
| C-1b | `configforge diff --schema`: units compared as values | 9638708 | C-change.md |
| C-2a | Durations and sizes: the unit on an int definition | 5813086 | C-change.md |
| C-2b | Durations and sizes: the schema, the report, `cf_emit` and every reader | b68cf7ba | C-change.md |
| C-3a | `configforge diff --schema` flags the keys out of range and the keys that touch a secret | 9638708 | C-change.md |
| C-3b | The pull request's comment says which keys are out of range and which touch a secret | 3f59c67 | C-change.md |
| C-4a | `doctor drift`: the source of a value, and a list file | cabe0fb3 | C-change.md |
| C-4b | Drift across N configuration files: `configforge diff --all` | 9638708 | C-change.md |
| C-4c | `doctor drift` from Python | 9638708 | C-change.md |
| C-6a | Shell completions from the contract: `configforge gen --lang bash\|zsh\|fish\|powershell` | da02045b | C-change.md |
| C-6b | A man page and a sample file from the contract: `configforge gen --lang man\|sample-toml\|sample-yaml` | 57cbe70f | C-change.md |
| C-40 | Shared outer-document paths and Edit plans | 12923f5f | C-edit.md |
| C-41 | Combine typed documents with explicit conflict policy | 12923f5f | C-edit.md |
| C-42 | Split outer documents by typed path and destination format | 12923f5f | C-edit.md |
| C-43 | Measure Edit round trips without changing release semantics | 12923f5f | C-edit.md |
| C-44 | Patch typed values using a previewable ordered change list | 46fd0446 | C-edit.md |
| C-45 | Save explicit user aliases without a shell | 39b5fa01 | C-edit.md |
| C-46 | Reuse split paths for selecting one document | c5498b96 | C-edit.md |
| C-47 | Reuse patch operations for explicit redaction | c5498b96 | C-edit.md |
| C-48 | Explore explicit embedded documents with bounded depth | c5498b96 | C-edit.md |
| F-1b | `cf_emit_file`: a configuration written to a file whole or not at all (the file layer's third part) | bacd315 | F-files.md |
| F-2a | An override file the library owns: a file source that cf_write can commit to | 1e0d7a5e | F-files.md |
| F-2b | settings.c is the override source's example | 8cbd8de0c720cfd0967aa5e5e5cac562515abc5a | F-files.md |
| F-3a | Wave 6, the core: a change spliced into a document and checked by reading it back | 2137d2c9 | F-files.md |
| F-3b | Wave 6, JSON and JSON5: a value changed, a member added or removed | e86ad517 | F-files.md |
| F-3c | Wave 6, INI and .properties: a value changed, a line added or removed | b28e8331 | F-files.md |
| F-3d | Wave 6, TOML: a value changed, a key removed | 03c96b05 | F-files.md |
| F-3e | Wave 6, TOML: a key added | 03c96b05 | F-files.md |
| F-3f | Wave 6, YAML: a value changed, a key removed | 950aaf71 | F-files.md |
| F-3g | Wave 6, YAML: a key added | 950aaf71 | F-files.md |
| F-3h | Wave 6, TLV: a value changed, an entry added or removed, the bytes a layout skips kept | e7f3d1ac | F-files.md |
| F-3i | Wave 6, `configforge codec get`, `set` and `unset` | 040137e8 | F-files.md |
| F-3j | Wave 6, the document edit as a public interface | b67cfb33 | F-files.md |
| F-4a | The references drawn, first by jq | 608e449 | F-files.md |
| F-4b | `configforge doctor graph`, built only for a want F-4a's filters do not meet | 20d3703 | F-files.md |
| F-6 | The sync a replace needs, by platform: `fdatasync` on Linux, `F_FULLFSYNC` on macOS, kept only if measured | 088ff9948c2f605c150f4687f3ed999fe4086bac | F-files.md |
| F-7 | Many small files: measured first, then the cost per file cut where it shows | a0a9071c | F-files.md |
| F-8 | Export to a new file without overwriting | c79553de | F-files.md |
| F-9 | A managed file made 0600 when it takes a sensitive key | cb1a85a5 | F-files.md |
| G-1a | The tools that read a decision follow the split | 9638708 | G-guides.md |
| G-1b | Decisions.md split into one file a decision | 62023b7 | G-guides.md |
| G-2 | The Roadmap's finished items on a page of their own | ca57c1f | G-guides.md |
| G-3 | "Start here" in C, and the gate that keeps every such page true | d3f5bb598c1b4af7d4859671c1078b5fbf7603bf | G-guides.md |
| G-4 | "Start here" in C++ | 9c39ac6f83879f9ab9bc3ae66c3b2798671aef6d | G-guides.md |
| G-5 | "Start here" in Rust | 9c39ac6f83879f9ab9bc3ae66c3b2798671aef6d | G-guides.md |
| G-6 | "Start here" in Python | 9c39ac6f83879f9ab9bc3ae66c3b2798671aef6d | G-guides.md |
| G-7 | Recipes: reload events as log records, a report in OPA and CUE | 25fef180 | G-guides.md |
| G-8 | A playground on the documentation site | 67630731 | G-guides.md |
| G-9 | A program not written for the library, moved onto it in a fork | 278a9819 | G-guides.md |
| G-10 | The market research's remainder: the rows marked "(unconfirmed)" read on the tools' own pages | 096877e9 | G-guides.md |
| G-11 | A Guide section "Small files", and what the CBOR writer does and does not promise | edf0e700 | G-guides.md |
| K-1a | `.properties` read by Java's own `Properties`, and the two compared | 18acbfc | K-correctness.md |
| K-1b | What the comparison with Java found, fixed | 5a92089 | K-correctness.md |
| K-2a | The other libraries' known weaknesses, searched and counted, as a table | a7c9f436 | K-correctness.md |
| K-2b | `gate.weaknesses`: each row names a test that exists | 603eda5a | K-correctness.md |
| K-2c | The weaknesses of expansion, nesting, lengths and time, as tests | 603eda5a | K-correctness.md |
| K-2d | The weaknesses of truncation, NUL, UTF-8, numbers and duplicates, as tests | 603eda5a | K-correctness.md |
| K-2e | The last rows, the table closed, the Roadmap item done | 603eda5a | K-correctness.md |
| K-3a | The blob's file reader proved up to a bound | 9bc2e6a02cb48288350cb12c7473c0bbf3938c8a | K-correctness.md |
| K-3b | The INI reader proved up to a bound | 04d05275 | K-correctness.md |
| K-4a | One harness for differential fuzzing, and JSON against yyjson | b6ca563 | K-correctness.md |
| K-4b | TOML against tomlc17 | ac193be2d7aca6440df9b3666ad3769d879b6845 | K-correctness.md |
| K-4c | CBOR against tinycbor | 09a43c140276a1ebb29b5e16e0a840446ee4d175 | K-correctness.md |
| K-4d | XML against a second parser | 354a25b87860bf2f08981aea6eb3b104772b29f5 | K-correctness.md |
| K-4e | An array of tables reopened after another table, read | 84192c1e1b9248d5fc9992fd4f203ab4b867336b | K-correctness.md |
| K-5a | TOML's joined path judged as one number | 9638708 | K-correctness.md |
| K-5b | INI's reader limits nesting as the others do | d42f19f | K-correctness.md |
| K-6a | A refusal's byte offset | d7212ea | K-correctness.md |
| K-6b | A refusal's reason shown by the tools | 1ed49bc | K-correctness.md |
| K-7a | One table of formats: the lists that copy it read it | 18acbfc | K-correctness.md |
| K-7b | The ways a format can be read, in its table entry | a57d449e | K-correctness.md |
| K-8 | The YAML reader's three differences from libyaml, fixed to YAML 1.2's text | eb41572 | K-correctness.md |
| K-8b | An anchor whose name holds `?`, alone at the top: the built-in parser and libyaml differ | 9638708 | K-correctness.md |
| K-9a | Three failure guarantees: written in every public function's header comment, listed in a table, and held by `gate.guarantees` | da8f3b9 | K-correctness.md |
| K-9d | Guarantees written for the lower components: base, port, platform, text and serialize | 21a1a1f | K-correctness.md |
| K-9e | Guarantees written for the facade: `configforge.h` | 52c76cc | K-correctness.md |
| K-9f | Guarantees written for sources and the key space: `cf_source.h`, `cf_keyspace.h`, `cf_entry.h`, `cf_iterate.h` | 0ea8118 | K-correctness.md |
| K-9g | Guarantees written for the rest of the configuration library, and the to-do list closed | c898df5 | K-correctness.md |
| K-9b | Allocation faults injected into every load and write path, and what a failure leaves behind checked | 42dc309 | K-correctness.md |
| K-9j | The two checks K-9b left: a builder given its source again, and a candidate added without its text | 78d7f39 | K-correctness.md |
| K-9k | The text of a system error without `strerror`'s shared buffer (CERT CON33-C) | a3bc664 | K-correctness.md |
| K-9h | Thread, signal and allocation lines beside the guarantee, held by `gate.guarantees` | b424389 | K-correctness.md |
| K-9i | Fork, callbacks, durability and inherited descriptors: one table, each row a test | 922a272 | K-correctness.md |
| K-12 | A decimal read on x87 is rounded once, as on every other machine | 4d6d5d761e0c7f96a9c37731a202532bd2026425 | K-correctness.md |
| K-10a | A number's text, kept when the program asks | 603eda5a | K-correctness.md |
| K-10b | Underflow and infinity as options, the defaults as today | 603eda5a | K-correctness.md |
| K-10c-m | Numbers beyond 64 bits or `double`, accepted as text under an option | 603eda5a | K-correctness.md |
| L-12a | The public headers with no record at all | ac2ac71 | L-tools-2.md |
| L-12b | The matrix of every MISRA rule, made from the record | d3520c0 | L-tools-2.md |
| L-12c | The compliance report, attached to each release | 788f4e4 | L-tools-2.md |
| L-13 | verify sees the version CI sees | 59927b4a2ad2afd66767f2079ad0682433460827 | L-tools-2.md |
| L-14a | EVA over the float readers: `cf_text_to_f64` and the bit conversions | 351bf5b | L-tools-2.md |
| L-14b | EVA over the float printer: `cf_gen_digits` and `cf_f64_to_text` | 04d05275 | L-tools-2.md |
| L-15a | The comparison with whole configuration libraries: time to look up | 347a9cd | L-tools-2.md |
| L-15b | libconfig in the comparison | 3f65894 | L-tools-2.md |
| L-16a | The emitter sized from the key space it walks, kept only if it pays | d9dbfdff | L-tools-2.md |
| L-16b | Sequential read advice for a large file, kept only if it pays | 523afa9553ca04c6d07d262255616fc306fb0590 | L-tools-2.md |
| L-16c | Branch hints on the readers' hot paths, kept only where they pay | e03004ac | L-tools-2.md |
| L-17 | Byte order and word size in CI: s390x, i386 and armv7 under qemu-user | c2eecc36 | L-tools-2.md |
| L-18b | The Cortex-M `.text` of each part, in a table and a gate | 163a1a956cfde700efa6e95d46dcba118486fad3 | L-tools-2.md |
| L-19a | A Linux arm64 job | dac30fec | L-tools-2.md |
| L-19b | A qemu line carries its date and commit | cacb5a85c5d58398aefed9c946f13629ffbc1ff9 | L-tools-2.md |
| L-25 | MC/DC measured by GCC's condition coverage, with a floor that only rises | 79296cf | L-tools-2.md |
| L-26a | Each decision names the tests that hold it: the line, the table and `gate.trace` | a05ad95558bc8a184afb2b1ec4a40fdd26f8d47f | L-tools-2.md |
| L-26b | Every decision traced: the to-do list emptied | 612a8e1 | L-tools-2.md |
| L-27 | The safety manual: the assumptions a user's program must hold, each pointing at its evidence | 887ab91 | L-tools-2.md |
| L-28 | The CERT C matrix: every rule, which tool sees it, and the review for the rest | 1d4e24a | L-tools-2.md |
| L-29 | The CWE table: each weakness, what holds it, and `gate.cwe` | 603eda5a | L-tools-2.md |
| L-31 | Inspect and check documents directly from C | 0470a21c | L-tools-2.md |
| L-32 | C library coverage for the tool commands | 04d05275 | L-tools-2.md |
| L-33 | The size that 2.2.0 added, taken back where nobody uses it | 1ba0fb12 | L-tools-2.md |
| L-34 | Build options for the parts a program can do without: document edit, schema, include, live reload | 7beb45f9 | L-tools-2.md |
| L-36 | A build without the contract of a list's tables: `CF_WITH_MEMBERS` | 02d17edf | L-tools-2.md |
| L-11 | Mutation testing with Mull: the score of every component beside coverage, held above a floor | 1cad282 | L-tools.md |
| L-11b | The long mutation runs: the tests too long for a shard, in the background, in pieces, and the mutants of a change on its PR | 7440d95b6bab7d5f553ee15c551e62b5af5622ae | L-tools.md |
| M-1 | Go (cgo): the module over the C library | 0f27e727 | M-maintainer.md |
| M-2 | Go: an example and a CI job | fdc400e4 | M-maintainer.md |
| M-3 | .NET (P/Invoke): the assembly over the C library | dfae03a9211cb81604324b531ba6de16dd828102 | M-maintainer.md |
| M-4 | .NET: an example and a CI job | fdc400e4 | M-maintainer.md |
| M-5 | The stream: one interface for reading in pieces, with a fallback every codec has | cfc44895 | M-maintainer.md |
| M-6 | The stream, native: CBOR and TLV (the length-prefixed formats first) | 637edd8a | M-maintainer.md |
| M-7 | The stream, native: JSON, JSON5 and `.properties` | 0257980d | M-maintainer.md |
| M-8 | The stream, native: INI and TOML (the readers that look back) | 483ce470 | M-maintainer.md |
| M-9 | The stream, native: YAML, and the file source that uses it | aae922e5 | M-maintainer.md |
| M-10 | The dynamic sizing modes: the interface | 9d8cc70 | M-maintainer.md |
| M-11a | Sizing in the readers and the key space | a2eb91e | M-maintainer.md |
| M-11b | `cf_error` owns its text (the 2.0 break) | 08e6470 | M-maintainer.md |
| M-12 | The image header's layout, version 2 | c818cba | M-maintainer.md |
| M-13 | 2.0, once: the list of what breaks, and the gate that holds it | 289121d | M-maintainer.md |
| M-14 | Ways to read: the document tree (DOM), a public type of the serialization library | 3dd1390dd41eda7c27f15b60366eed6a961810f1 | M-maintainer.md |
| M-15 | Ways to read: lazy, a structural index first | d86244e3 | M-maintainer.md |
| M-16 | Ways to read: in-situ strings | b682fe2e0cb044e5367dcabac43d57e7a0140f51 | M-maintainer.md |
| M-17 | Ways to read: the table, and each mode measured | a57d449e | M-maintainer.md |
| M-20 | The evidence pack: the script that assembles it, with a manifest that never claims what is not there | b0319e7b15a7b36ec089abf9363a47b1b6873205 | M-maintainer.md |
| M-21 | The evidence pack in the release | 284b3bffa8dc885cccfbb04f43163445de02f29a | M-maintainer.md |
| M-22 | Publishing by trusted publishing: the release workflow's registry jobs | 044e8a1b | M-maintainer.md |
| M-24 | The clean-machine install, in CI | 044e8a1b | M-maintainer.md |
| M-26 | Wheels for each platform | 044e8a1b | M-maintainer.md |
| M-27 | Recipes in the tree: Meson WrapDB, the Bazel Central Registry, conda-forge | a00454f3 | M-maintainer.md |
| M-28 | Embedded registries: ESP-IDF, PlatformIO, Zephyr | a00454f3 | M-maintainer.md |
| M-31 | The monthly count of downloads, traffic and issues | 186c80b04cbef30c6ce364bdba62637a66356ab5 | M-maintainer.md |
| M-32 | One digest a purpose: SHA-256 as the fingerprint's option | a733f66fb81b0e1ca2fab10e7133e6e77276d096 | M-maintainer.md |
| M-33 | A digest function the program gives | 603eda5a | M-maintainer.md |
| M-34 | A gate built on a SHA-256 fingerprint, in the Guide, with its test | 603eda5a | M-maintainer.md |
| M-35 | A card's id is a link, in Plan.md's index and in the Roadmap | 22a3947 | M-maintainer.md |
| M-36 | Document depth and decode budget as application options | ddc7f658 | M-maintainer.md |
| P-5 | A profile after every weekly benchmark, kept as an artifact and compared | ccddeb235fbc58cfb28b4348ed8316651f9e76ea | P-measured.md |
| P-6 | A cost that should not be there: bytes per instruction across sizes and formats | 69690d2c8d1282bfe0598f16e076ab8e9a9c2de4 | P-measured.md |
| P-7 | Why a real number costs 2000 instructions a byte in JSON and TOML | 7f200b00 | P-measured.md |
| P-8 | CBOR writes a place for every scalar: build it by hand, same bytes | 5769c89 | P-measured.md |
| P-9 | The second profile: the formats and the lines P-1 did not look at | 786c5fdd | P-measured.md |
| P-10 | What the fastest libraries do, as a written survey with its numbers | fb9d5b3 | P-measured.md |
| P-11 | Print speed in the comparison: JSON, four libraries | 0704b49 | P-measured.md |
| P-11b | Compact JSON from the encoder, and ConfigForge's line in the print-speed table | 8c15342 | P-measured.md |
| P-11c | Compact output from every text writer, and `codec convert --compact` | 0deb319 | P-measured.md |
| P-12 | The README leads with the lines ConfigForge wins, made by a script from the numbers | 1f82096 | P-measured.md |
| P-13 | SSE2 and NEON: the measured case, in numbers and a recommendation | 786c5fdd | P-measured.md |
| P-14 | The OpenSSF Scorecard: every finding read, every one the repository can meet met | d5d7a98 | P-measured.md |
| P-16 | Eight digits at a time: a word body for `digits8`, measured in lanes | ee13d740 | P-measured.md |
| P-17 | SIMD behind `CF_WITH_SIMD`: the SSE2 and NEON forms put under lanes, if P-13's numbers allow it | 786c5fdd | P-measured.md |
| P-3 | The readers' scans on lanes' four kept operations, kept only where they win | 786c5fdd | P-word-at-a-time.md |
| X-1 | MessagePack: reader, writer, vectors, fuzz target | 21696c95723979eb1b3addf6948147c51f2a8197 | X-formats.md |
| X-2 | BSON | ef9c9a50 | X-formats.md |
| X-3 | UBJSON | 04ca9d9f | X-formats.md |
| X-4 | Smile | 25c73d75 | X-formats.md |
| X-5 | Amazon Ion (binary): reader, read only | 0af7d821 | X-formats.md |
| X-6 | Bencode, read only | 715dfab8 | X-formats.md |
| X-7 | Property lists, the binary form (bplist00) | fb5e22cc | X-formats.md |
| X-8 | Property lists, the XML form, with a built-in scanner | fb5e22cc | X-formats.md |
| X-9 | HCL (HashiCorp Configuration Language 2), the literal subset | 9fdec6fa | X-formats.md |
| X-10 | HOCON, without substitutions and includes | 2c88dd7a | X-formats.md |
| X-11 | KDL (version 2) | c6d2f9d8 | X-formats.md |
| X-12 | TLV as the standards have it: DER, SIMPLE-TLV, EMV and KLV | 152cf97e4ca22936e32c9c5a33199499eb4c7040 | X-formats.md |
| X-13 | TLV as devices write it: field order, widths, an implied length, a packed head | f45a2a1b | X-formats.md |
| X-14 | Formats bound to a schema: Avro's container, and what the rest waits on | 0916684e | X-formats.md |
| X-15 | The benchmark learns the binary formats: MiB/s for each codec | b7635cbe | X-formats.md |
| X-16 | The benchmark learns the text formats and the read-only ones | b7635cbe | X-formats.md |
| X-17 | Text handed to the sink where it lies | 20f9d746 | X-formats.md |
| X-18 | The helpers each reader writes again: a table, kept true by a gate | 18acbfc | X-formats.md |
| X-19 | The printers apart: one file a format's writer | 603eda5a | X-formats.md |
| X-20 | What repeats, once: the helpers X-18's table says move | 04d05275 | X-formats.md |
| X-21 | Text and binary formats as two groups a build can take apart | 603eda5a | X-formats.md |
| X-22 | `cf_schema_codec`: the interface, and Protobuf through a descriptor set | 9e250cf7 | X-formats.md |
| X-23 | Thrift (binary and compact protocols) through `cf_schema_codec` | c6449811 | X-formats.md |
| X-24 | FlatBuffers by its binary schema (`.bfbs`) through `cf_schema_codec` | 0aa96a21 | X-formats.md |
| X-25 | Cap'n Proto by its compiled schema through `cf_schema_codec` | 0a79c453 | X-formats.md |
| X-26 | KLV by a layout: SMPTE's 16-byte keys and the sets that say how they are written | f521c7fb | X-formats.md |
| Y-1 | The Guide's "At the same time": what is guarded and what is not | f109d10e | Y-asked.md |
| Y-4 | `cf_file_source_options.lock`, `.wait_ms` and `.write_attempts`, `.read_attempts`, `cf_builder_write_wait`: the lock around `overrides_write`, and the store's wait (F-5b in the research) | 47afb4e9 | Y-asked.md |
| Y-7 | "Threads and processes" in the Guide: four recipes, compiled in CI, a `fork` test | 6e29aad3 | Y-asked.md |
| Y-9 | A second `cf_live` driver refused, and D-48's sentence checked | c8499e0a | Y-asked.md |
| Y-10 | `cf_live_get` and `cf_config_free` under threads on the benchmark's page; `cf_live_generation` without the lock | 9638708 | Y-asked.md |
| Y-11 | `cf_live_reader`: a worker's handle that caches a snapshot, its test under ThreadSanitizer, C++ and Rust wrappers | 43ebaf18b543963b9d4f2ff74003c41c3de41af1 | Y-asked.md |
| Y-12 | `swapped` in `cf_live_options`: workers told of a swap | bbf5bd1 | Y-asked.md |
| Y-13-m | A shared image across processes: memfd and seals, `shm_open`, a read-only section, the source | ccff2a2f | Y-asked.md |
| Y-14 | Compressed input by the program's own zlib: the D-103 recipe, a Guide section and an example | 5362869 | Y-asked.md |
| Y-15a | `lib/compress`: the two interfaces `cf_packer` and `cf_unpacker`, their options with the method's own defaults, the one-call `cf_pack` and `cf_unpack`, and a test backend | 3e57a0a3 | Y-asked.md |
| Y-15b | Streaming `cf_unpacker` and `cf_packer`, and `cf_unpack_chain` | 73788751 | Y-asked.md |
| Y-16 | gzip through zlib: CF_WITH_ZLIB | 362551bf | Y-asked.md |
| Y-17 | zstd through libzstd: CF_WITH_ZSTD | c5a2c676 | Y-asked.md |
| Y-18 | The sources read through the layer: flags, extensions, provenance, bindings | b1a7f3f6 | Y-asked.md |
| Y-19 | `configforge codec` through the layer, and a bomb corpus | 519ff530 | Y-asked.md |
| Y-20 | Writing: cf_pack, deterministic gzip and zstd, `convert --compress`, a compressed image | 7d1142fe | Y-asked.md |
| Y-21-m | A built-in inflate for the embedded presets | 15681a6c | Y-asked.md |
| Y-22-m | xz and lz4 frames | cb292483 | Y-asked.md |
| Y-23-m | zstd dictionaries on a source | f0cc5467 | Y-asked.md |
| Y-48 | Compression, measured first: the library's own numbers on this repository's configuration files | cb220d1c | Y-asked.md |
| Y-49 | `configforge codec train`: a zstd dictionary from a directory of files | e04bcaa4 | Y-asked.md |
| Y-24 | `configforge gen build`: sources by rank, a contract, a target, deterministic output | 603eda5a | Y-asked.md |
| Y-25 | The open-key checks: what the compiler can prove about the keys left to run time | 603eda5a | Y-asked.md |
| Y-26 | `CF_IMAGE_CONFIGURED`: an image that holds only what a source configured, and defaults and secrets out unless asked | 603eda5a | Y-asked.md |
| Y-27 | The generated C: `gen build --target c` (plain typed code) and `--target c-baked` (the baked tables) | 04d05275 | Y-asked.md |
| Y-28 | `cf_builder_errors`: every diagnostic with its place, and `gen build --json` and `gen check --all` | 04d05275 | Y-asked.md |
| Y-29 | The manifest: inputs and their digests, the contract's digest, version, profile, open keys, the output's digest | 603eda5a | Y-asked.md |
| Y-30-m | Rules across keys in the contract: a fixed declarative set | 04d05275 | Y-asked.md |
| Y-31 | Guide recipes: CUE, Pkl, Jsonnet, Dhall, Nickel and KCL as front ends | 04d05275 | Y-asked.md |
| Y-32-m | A build file read with the tool's own contract | 603eda5a | Y-asked.md |
| Y-33 | The manifest inside the image (2.2.0, in the header M-12 reserves for it) | 603eda5a | Y-asked.md |
| Y-34 | `gen check --report`: a predicted, value-blind report from files and a contract | 863eb51acc03d8e7703ca9f56a2cd39612d1fc99 | Y-asked.md |
| Y-35 | Doctor on a predicted report: the rules a running program is needed for are off and named; SARIF columns and fingerprints | 5bb80d3773b10a07c4e0906f0cf6218c734f746c | Y-asked.md |
| Y-36 | Recipes: the contract's schema in yaml-language-server and Taplo, conftest over a report with places | 343375a631d8744f238d81cb813d373db14995c7 | Y-asked.md |
| Y-37 | A secret written in a checked file: CFD022 | 4272b1af913762107afb6658fe42667cc19f663f | Y-asked.md |
| Y-38 | Defined but never read, over a set of reports: CFD023 | 9638708 | Y-asked.md |
| Y-39-m | Relations in the contract: `pattern`, beside Y-30-m's `if`/`then` and `dependentRequired` | 87a27c4a | Y-asked.md |
| Y-40-m | The editor's hover: the report's origins through the schema, with no server of ours | ec32606a800a42b8a58265e7530614c7488332ac | Y-asked.md |
| Y-42 | Include and import, in standard syntax: `"$include"` and `"$import"`, a root, a depth, a loader that plugs in (D-228) | 4350203d | Y-asked.md |
| Y-41-m | Simple expressions: `"${= 8000 + 80}"`, total, inside a string | 1928531 | Y-asked.md |
| Y-43 | `configforge query`, the pilot: native YAML, TOML and CBOR documents each joined to a SQLite table (D-246) | 9d5db192e469d76e4360b6c593a29d37af22771a | Y-asked.md |
| Y-44 | `configforge query`, portable replay: `--emit-sql standard`, the binding manifest, `source()` and the edge tests (D-246) | 04d05275 | Y-asked.md |
| Y-45 | `configforge query`, remote proof: a PostgreSQL provider, pushdown on and off, failures as errors (D-246) | 6117ab02 | Y-asked.md |
| Y-46 | `configforge query`, the cost: the native pipeline against a staged-import baseline (D-246) | 9b96ae90 | Y-asked.md |
| Y-51 | Python: `load(Settings)` from a plain dataclass (D-256) | 8c2861cc | Y-asked.md |
| Y-52 | Rust: `load::<Settings>`, nested structs and serde as a feature (D-256) | 7e814baa | Y-asked.md |
| Y-53 | C++: `cf::load<Settings>` and one field list (D-256) | 7e5c05fe | Y-asked.md |
| Y-54 | Go: `Load(&s)` from struct tags (D-256) | a8b24f22 | Y-asked.md |
| Y-55 | .NET: `Load<T>()` and a configuration provider (D-256) | 70e99b63 | Y-asked.md |
| Y-56 | C: a struct filled from one table, `cf_load` (D-256) | 0ad9c69a | Y-asked.md |

## Before 1.9.0

A finished card is removed from the index and from its file; what it
did is kept here, and its text in git (`git log -- docs/plan/<file>`).

* **1.5.0**: H-1, H-3, H-4 and the whole of wave 4 (CBOR; TLV by a
  layout and BER-TLV).
* **H-hardening.md** (1.6.0; H-2 to H-8b; D-75, D-83 to D-86). A
  definition's constant key, default and bounds are checked by the
  compiler, in the C that `doctor gen` writes too (H-2, b9383d1,
  aa9436d, 490ee4f, 38c5a58); Doctor's `--redact-all` is on in the
  action (H-6, 9f3394b, 0b85a24, 9de9ef3; D-86); a directory others can
  write to is not read as secrets (H-5, f37813d, 4f42242, 88c8071;
  D-83); an undefined key named like a secret is kept as one (H-7,
  5dca003, 84bd14a; D-84); a secret's digest is keyed (H-8a, 0b082bf,
  d3094ff; D-85) and Doctor tells keys apart (H-8b, ed37f5f, 23018f7,
  cbe0050).
* **W3-native-sources.md** (1.6.0; W3-F2a to W3-F2d, W3-F3; D-80,
  D-87). `cf_builder_credentials` in C++, Rust and Python, the Guide
  and an example (W3-F3, 470cb8d, 059cdd9, 035ce3a, 71142a0); macOS's
  user defaults as an optional source over the flattener: the platform
  capability (W3-F2a, d3cbbf8, 5bb5967, 221b6ca), the source off macOS
  (W3-F2b, 9ac9540, 6aa4566, 928f71c), the read on macOS in CI (W3-F2c,
  a751ba0..529d84d) and the three languages (W3-F2d, 1ddb2ce, 146c605,
  e4435f0).
* **T-tools-and-serialization.md** (1.7.0; S-1 to S-5, T-1 to T-4;
  D-88 to D-90, D-99; T-5 in 1.8.0, fa6295a). What 1.x promises is
  smaller: the internal tier fenced (S-1, ee3d976, d60a0a7, e4abee8,
  d13fdd8; D-88) and an experimental tier (S-2, 8479c91, b096cc3,
  2acb279; D-89). The serialization library is a target of its own
  (S-3, dc54a27, f02e087, 3540ffd, bae204a; S-4, bbd2a88, 203cffa,
  84df09d, 1de8975; D-90), installed, found and packaged (S-5, 22772d8,
  563517c, ac8023e). Three programs behind `configforge <command>`
  (D-99): the front door (T-1, 94ab557, b7cbb7c, 297130f, 10929ab,
  f87885d), `configforge gen` (T-2, 9ad95d2, 01738ac, 555b855,
  9ee1c41), `configforge codec` (T-3, d8d06c1, da16549, 57f897f) and
  `codec dump` (T-4, 0074c04); T-5 removed Doctor's aliases and the
  name `doctor`.

* **W5-convert-and-gen.md** (1.7.0 and 1.8.0; W5-V1, W5-S1, W5-G1 to
  W5-G4, W5-V2; D-94 to D-96, D-109, D-110). `configforge codec convert`
  and `format`, every value the target cannot hold named, never dropped
  quietly (W5-V1, 26ab6bd); a contract drafted from a sample, `gen
  schema --from` (W5-S1, 0a8de0f); `gen --lang cpp`, `rust` and `python`
  (W5-G1, 071ed40; W5-G2, 54f39fb; W5-G3, 950a099); every ordered pair
  of formats tested against what each can hold (W5-V2, 70bd398); and
  generators outside the tree, `configforge-gen-<lang>` on the PATH
  (W5-G4, adc2a63).
* **L-tools.md** (1.7.0 to 1.9.0; L-1 to L-10, L-3b). The other
  languages' linters as gates: shellcheck, ruff, actionlint, codespell
  (L-1, 7bec7d8); Valgrind, AFL++, gitleaks, osv-scanner and Scorecard
  in CI (L-2, 6442c8f); include-what-you-use and a link check (L-4,
  a87a174); Infer and semgrep with the project's own rules (L-3,
  c2c14f4); one command for the profilers (L-5, 13e9e70); a map of the
  tree and `brief.py`, a brief per card (L-6, 00dd641); CI in 13.9
  minutes instead of 19.2, nothing taken away (L-7, 09fe647); and
  `doctor.api` cheap under MemorySanitizer (L-8, 179c6df); the Scorecard
  findings the project can fix itself (L-9, 3f251f8); and supply-chain
  hardening: every fetch held by `gate.fetches`, read-only workflow
  tokens, vcpkg pinned, dependency review, the SBOM a release file
  (L-10, c4a13af); and Frama-C EVA over `port`, the integer half of
  `numeric` and `base`, every alarm accepted with its reason in
  `.eva-accepted.txt` (L-3b, 4c3ce8c).
* **A-architecture.md** (1.8.0; A-1 to A-13; D-100 to D-108, D-112; the
  design stays in the file). One directory a component (A-1, 824181f) and
  each a project built alone (A-1b, 031d54d); the `lanes` vector library
  (A-2, da0dd49); one UTF-8, hex digit and table hash (A-3, 520baa2);
  another encoding read by name (A-4, e4069b8); bytes that are not UTF-8 refused with place and
  hint (A-5, 98c068e); `configforge codec recode` (A-6, 0b4b97a); the
  escapes in families (A-7, fca866c); whitespace, comments, newlines and
  the place of a refusal (A-8, c3bba84); composed codecs (A-9, a4ea9e1,
  made whole in the next commit); a refusal's place and reason
  (A-10, f1a4fd7); build profiles and the C version per file (A-11,
  b837c23); the README's feature matrix made from the build (A-12,
  23b5d2a); and a page of the project's limits held by `gate.limits`
  (A-13, 622d26b).
* **I-integration.md** (1.8.0; I-1, cb9d8a3; D-109). The thirteen
  findings of the integration check of the 1.8.0 group, fixed together.
* **P-allocators.md** (1.8.0; P-4, ca2f115; D-72). Allocation measured:
  the wipe through `memset` saved 25% of instructions on a 16 MiB load
  and 72% on a tiny document; three growth candidates measured and
  closed. The findings are in git with the file.
* **N-next.md** (1.8.0 and 1.9.0; N-1 to N-17, N-19 and N-20, I-2; D-100; the file keeps only its intro). `configforge diff` of two
  files by value (N-1, 77a11ae), of nested tables (N-5, ad5b840) and of
  scalar arrays (N-8, 7bbd943), with a Git difftool recipe (N-3,
  efb74f1); the musl release archive built twice and compared (N-2,
  6c67353); the YAML codec delivering one root table (N-4, f6c0ba7);
  `cf_usage`, `--help` from the contract (N-6, 83f5c64); a reload that
  names the keys it changed (N-7, 37ea469); cppcheck on both libraries
  (N-9, ec0de1e) and its style class (N-10, 67a451a); and
  `cf_blob_skip_bom` proved with CBMC (N-11, 765de40). In 1.9.0: the
  thirteen 1.8 experimental functions promised (I-2, 7146038; D-89);
  a reason's severity and weakness id (N-13, 2687154); `diff` over
  arrays of tables (N-14, 73c2798); the changed keys of a pull request
  in a comment (N-15, dfc1fed); differential fuzzing of the YAML reader
  against libyaml (N-12, d8a0cfa); Git's `textconv` driver (N-16,
  bbb1a77); `doctor drift`, many reports grouped by value (N-17,
  ca3dd7b); a lone CR ending a YAML comment (N-20, d04740d); and `gate.misra`,
  cppcheck's MISRA addon on the `misra` profile with a record for every
  report (N-19, 24b1c7d; D-112).
* **P-word-at-a-time.md** (1.8.0 and 1.9.0; P-1, P-1b, P-2; P-3 came later;
  D-101). The benchmark measures large documents and says where time
  goes (P-1, 90b6541); the other libraries beside ours, on a page CI
  keeps (P-1b, 427ec6a); and `lanes`' word-at-a-time backend, kept for
  four operations where it wins (P-2, e0c0904).

Left over from those cards, now in `docs/Roadmap.md`: the user
defaults' other scopes (a scope prefix in `domain`); a second
amalgamation of the serialization library (with its own repository).

Not yet cards: the Roadmap's "More formats, and what a format is"
(MessagePack first, then BSON, UBJSON, property lists, HCL, Avro,
Protobuf, TLV as embedded devices write it, a benchmark, a stream);
the cumulative C99 and C23 layers (now D-104's layer for C and D-106, docs/plan/A-architecture.md); wave 6 (every operation on a file's data, written back
in its format), wave 7 (Go and .NET), wave 8 (2.0: the stream reader
and the dynamic sizing modes), proofs with CBMC, `.properties` against
Java's own reader. From the Roadmap's "From a review of the whole,
2026-11-14": a file written whole or not at all (first of wave 6, and
`examples/c/settings.c` moved onto it), an override file the library
owns (after it), a reload that names the keys it changed, the
comparison with other libraries (with the formats' benchmark), and one
program not written for the library moved onto it. From "From reading
the project as a newcomer, 2026-11-14", in this order and ahead of the
new formats: publishing to the registries (by trusted publishing,
set up once on each registry; see "Distribution, as infrastructure"), the
platform's file locations with profiles, misreads noticed, help and
completions from the contract, durations and sizes, big-endian, 32-bit
and bare-metal CI, value migrations, outside trust checks. From "Tools,
distribution and digests, 2026-11-14": distribution and being found (the WebAssembly
playground first); one digest a purpose, SHA-256 for a fingerprint that
decides, and a digest the program gives; a report asked of a running
program; the OpenTelemetry and OPA recipes; a "Start here" page a
language.

Each group's version is in the table in `docs/Maintaining.md`,
"Versions".
| L-35 | The MISRA backlog that grew since v2.0.0, worked down | 03d86984 | L-tools-2.md |
| P-18a | Whole libraries compared: the harness, ConfigForge and libconfig | e596c566 | P-measured.md |
| P-18b | Whole libraries compared: libucl, libConfuse and the page | 9647f550 | P-measured.md |
| X-27 | The codec tool reads by a schema: `--schema` and `--message` | 952caccc | X-formats.md |
| X-28 | TOML numbers of any length | 751ccaa0 | X-formats.md |
| X-29 | Protocol Buffers extensions, when asked | 6b8e85f0 | X-formats.md |
| Y-57 | `cf_field`: a list of values, and the program's own check | a9a17654 | Y-asked.md |
| Y-58 | `cf_field`: a list of structs | fb6ab686 | Y-asked.md |
| Y-59a | `gen --lang cpp`: lists in the generated structs | a1bffaf8 | Y-asked.md |
| Y-59b | `gen --lang rust` and `--lang python`: lists in the generated structs | 54aabb98 | Y-asked.md |
| Y-60 | `gen build --target c`: an array of tables | 3fb818c0 | Y-asked.md |
| Y-61 | `gen schema --from`: an array of tables in the draft | 6ac1c2b5 | Y-asked.md |
| Y-62 | Doctor holds a report to a contract | 1fc2ecdb | Y-asked.md |
| Y-63 | A key read from an environment variable of a chosen name | 9324dc2b | Y-asked.md |
| Y-64 | At most one of several keys | cbc84b72 | Y-asked.md |
| Y-65 | An include that may be absent, and one of several files | ba1c4c92 | Y-asked.md |
| Y-66 | A text in a contract has a format | 653761a7 | Y-asked.md |
| Y-67 | `$ref`, `uniqueItems` and `multipleOf` in a contract | 59dfa4ea | Y-asked.md |
| Y-68 | A contract for tables whose names the user picks | b91b82c3 | Y-asked.md |
| Y-69 | A map of structs in a program's own struct, C and C++ | b99edd8d | Y-asked.md |
| Y-70 | Maps of structs in the other languages, and in what `gen` writes | 1e70ae92 | Y-asked.md |
| Y-71 | A program's struct under a key | 9b551791 | Y-asked.md |
| Y-72 | One table of a file as a source, and a file under a key | 390ac3cc | Y-asked.md |
| Y-73 | A path relative to the file that gives it | e07df984 | Y-asked.md |
| Y-74 | Arguments, counted options and letters in one word | f976068d | Y-asked.md |
| Y-75 | Commands, each with its keys | f55345f2 | Y-asked.md |
| Y-76 | A program's struct written back | 2db746f5 | Y-asked.md |
| Y-77 | A search up to the project's root | 1eb27b63 | Y-asked.md |
| Y-78 | A text for an absent key in a reference | 351cc93f | Y-asked.md |
| Y-79 | One text in a value, decoded by the program | c3a0f89e | Y-asked.md |
| Y-80 | A profile's settings in the file itself | da0751ab | Y-asked.md |
| Y-81 | A file that the value of a key chooses | 552dd32d | Y-asked.md |
| Y-82 | Headings in the usage, texts for commands, hidden keys | c7665bf2 | Y-asked.md |
| Y-83 | A null as absence | 2fbd4274 | Y-asked.md |
| Y-84 | Relations within each table of a list or a map | c9a92e1b | Y-asked.md |
| P-19 | One load, faster than every other library's | 7758d49d | P-measured.md |
| Q-7 | CSV and TSV, read and written | 50fa801f | Q-sql.md |
| Q-6 | The settings inside an HTML page | 0f62fc77 | Q-sql.md |
| Q-1 | A result of `query` in every format that is written | 7e6adfbd | Q-sql.md |
| Q-2 | A document as a script of SQL, by its nodes | 9a2e1721 | Q-sql.md |
| Q-3 | A document as related tables | 2e5d759f | Q-sql.md |
| Q-4 | A database, or a script of SQL, as a document | 88ed6c4c | Q-sql.md |
| Q-5 | Both ways of SQL held together, and COPY | 05313408 | Q-sql.md |
| Q-8 | `UPDATE` of a document, its comments kept | b7b18b58 | Q-data.md |
| Q-9 | Many files as one table | 02f04b61 | Q-data.md |
| Q-10 | JSON Lines | 347de73e | Q-data.md |
| Q-11 | `--jobs` where a command checks many files | a413cbde | Q-data.md |
| Q-12 | `convert --to sql --dialect duckdb` | 79d3f0a4 | Q-data.md |
| Q-13 | `UPDATE` of a table in SQLite and PostgreSQL | bf28fd24 | Q-data.md |
| Q-15 | Texts in `query`: seven functions | 05ff0dc2 | Q-data.md |
| Q-16 | Texts in `UPDATE` | 21d6456a | Q-data.md |
| Q-18-m | `codec repair`: a broken document mended | 14f37935 | Q-data.md |
| Q-14-m | A query as C code: `--emit-c` | 3a2b6423 | Q-data.md |
| Q-17-m | `configforge jq`: a jq program over any format | aecad31e | Q-data.md |
| Q-19-m | `codec format --keep-comments` | 61ef2d59 | Q-data.md |
| P-20 | Where we are weakest first, by code that every format shares | d0e8e504 | P-measured.md |
| P-21-m | One large document on many cores: measured, not built | 7e1f8ea9 | P-measured.md |
| W-1 | A writer of `.properties` | b6c9f231 | W-writers.md |
| W-2 | A writer of KDL | ed6f7adc | W-writers.md |
| W-3 | Writers of HOCON and HCL | 8408695f | W-writers.md |
| W-4 | Writers of property lists, XML and binary | 47c59841 | W-writers.md |
| W-5 | Writers of Bencode and Ion | fd189005 | W-writers.md |
| W-6 | A writer of Protocol Buffers by a descriptor set | bcf19e85 | W-writers.md |
| W-7 | A writer of Thrift by its compiler's JSON | c3421b28 | W-writers.md |
| W-8 | A writer of Avro's container file | 4e59b30f | W-writers.md |
| W-9 | Writers of FlatBuffers and Cap'n Proto by their schemas | 97da5224 | W-writers.md |
| Y-85 | An option for every source, and `CF_SOURCES` | f84c0b71 | Y-asked.md |
| Y-86 | The programs are users of the SDK | 9959c054 | Y-asked.md |
| Y-87 | Configuring and compiling take less time | 1b6216fa | Y-asked.md |
| Y-88 | Rounds of shared code and speed | 668ed074 | Y-asked.md |
| Y-89 | The gaps that are left, before the release | f94a1e34 | Y-asked.md |
