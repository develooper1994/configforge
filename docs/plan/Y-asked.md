# Y - what the maintainer asked for, 2026-11-26

These cards come from the maintainer's five ideas of 2026-11-26
(`docs/Roadmap.md`, "From the maintainer, 2026-11-26"), each researched
first in `docs/research/<topic>.md`: reads and writes at the same time,
guarded by choice (`concurrent-access.md`), threads and processes made
easier (`threads-and-processes.md`), and three more whose cards come
later in this file. Each card is read cold against the tree, by someone
who did not write it, before it opens (docs/Plan.md, "Read again after
the layout changes"). Line numbers are those of the tree at cbff5a9;
a card that finds them moved finds the symbol by name, and a symbol that
is gone is a "stop if". Cards of this group are numbered Y-1 onward; the
decisions of this group are numbered from D-186.

Cards of one topic that touch files F-1a and F-2a (`docs/plan/F-files.md`)
rely on those two cards as they now read, with the amendments of
2026-11-26 written into them (the Windows retry in F-1a, the optimistic
check in F-2a). Neither has landed: a card of this file that names
`cf_platform_write_file` or `overrides_write` names what F-1a and F-2a
decide, and a symbol that is not in the tree when the card opens is that
card's "stop if" only when the card it needs has landed.

Every question a research left open was decided on 2026-11-27 (the
maintainer's standing approval, which leaves nothing undecided or parked):
each card says its choice under "decided", with a "Rejected:" line, and
the date under "Organiser's answers". No card here waits on an answer,
and none is parked.

Decisions of this group: D-186 (a write checks the file is still what it
was read from, Y-2), D-187 (the lock a program asks for, Y-3), D-188
(how long a write waits, and "busy", Y-4), D-189 (a file is read twice
and compared, Y-5), D-190 (every descriptor the library keeps is close-on-exec, Y-8),
D-191 (a second driver of a `cf_live` is refused, Y-9), D-192 (the read path is
measured before it is changed, Y-10), D-193 (a worker's reader handle, Y-11),
D-194 (workers told of a swap, Y-12), D-195 (a shared image, Y-13-m).

Compression (`docs/research/compression.md`), Y-14 to Y-23-m: D-196 and
D-197 (a byte layer under the codecs, its bounds, Y-15), D-198 (gzip, Y-16),
D-199 (zstd, Y-17), D-200 (the sources read through the layer, Y-18), D-201
(writing, deterministic, Y-20), D-202 to D-204 (the built-in inflate,
xz and lz4, zstd dictionaries). The configuration
compiler (`docs/research/config-compiler.md`), Y-24 to Y-33: D-205 to D-210
(Y-24 to Y-29), D-211 (relations across keys, Y-30-m), D-212 (a build file,
Y-32-m), D-213 (the manifest in the image, Y-33). The analysis tool
(`docs/research/analysis-tool.md`), Y-34 to Y-40-m: D-214 and D-215 (a
predicted report and Doctor on it, Y-34 and Y-35), D-216 and D-217
(CFD022, CFD023), D-218 and D-219 (`pattern` in the contract, the language
server's hover through the schema). The analysis tool builds on C-8a and C-8b
(`docs/plan/C-change-2.md`), which it does not repeat.

---

## Approved by the maintainer, 2026-11-26 (relayed from a side session: "I approve")

These two decisions replace Y-15's open questions 1, 4 and 5 (all
decided; every other open question of this file was decided on 2026-11-27). **Y-15 to Y-20,
and Y-21-m to Y-23-m where they touch it, follow D-221** (done: Y-15 is split into
Y-15a and Y-15b as point 7 says, and each of Y-15a to Y-20 carries this
answer under "Organiser's answers"). Both are copied into
`docs/Decisions.md` by the first card that lands under them.

* **D-220 - Parts that compose, options with defaults.** Every later
  design is made of atomic parts, each simple and usable alone, that
  compose into something rich. A limit is an option with a default
  value, never a fixed number ("in a system's design I always prefer an
  option and a default value to a hard limit", the maintainer). A layer
  is made only when a second real user of it exists: no empty layers.
  The platform is one of those parts (the maintainer, 2026-11-26: "Platform
  bir parçadır; OS'suz ortamda olmayan özellik derlenmez ve tabloda
  yazar"): no feature assumes an operating system; a feature the target
  platform cannot provide (files, locks, sync, threads, `cf_live`, clock,
  environment, `malloc`) is either reached through the platform part or
  not compiled at all for that platform (the `none` platform), so its use
  is a link error, never a run-time surprise, or `CF_E_CAPABILITY` where
  the call must exist; the documents carry one table of each feature
  against each platform. The groups L (embedded targets) and every later
  card follow it; `--target c` (Y-27) is the answer offered where there
  is no operating system.
* **D-221 - Compression, its own component.**
  1. `lib/compress` (D-100): bytes in, bytes out; it knows nothing of
     serialization, codecs or configuration, and is usable alone.
  2. Two interfaces, `cf_packer` and `cf_unpacker` (not one struct with
     a NULL half): a method that only decompresses gives a `cf_unpacker`
     only. A method is a value filling the interface (`cf_gzip_packer`,
     `cf_zstd_unpacker`, or the program's own); adding one fills a struct
     and touches no other file. One-call entry points:
     `cf_pack(const cf_packer*, const cf_pack_options*, in, out)` and
     `cf_unpack(const cf_unpacker*, const cf_unpack_options*, in, out)`.
  3. Streaming interfaces (open, read or write, finish, close), so that
     they chain: file, unpacker, codec reader, without the whole document
     in memory; `cf_pack` and `cf_unpack` are the one-call shortcuts.
     `cf_unpack_chain(...)` composes unpackers and is itself a
     `cf_unpacker`.
  4. No fixed limits: `cf_unpack_options` and `cf_pack_options`
     (`max_ratio`, `max_size`, `min_floor`, `level`, `window`, ...).
     NULL options take the defaults; 0 means unlimited, chosen
     explicitly; the bomb guard is on by default. The defaults are the
     method's own: each `cf_packer` and `cf_unpacker` carries its default
     options (a ZPAQ-like method may default to far more memory and window
     than gzip); the caller's options override them field by field.
  5. Configuration binds through one call, e.g.
     `cf_builder_unpacker(b, &cf_zstd_unpacker)`; `lib/compress` knows
     nothing of it. Detection by magic or extension (`cf_unpack_detect`
     over an optional registry) is optional; a program may name the
     method.
  6. The backends (zlib, zstd) are build options, OFF by default; the
     core stays without dependencies.
  6b. (2026-11-26, the maintainer: "compression was only an add-on; it must be
     optional") `lib/compress` itself is an optional component, OFF by
     default: not built or linked unless enabled, and nothing of it enters
     the core otherwise.
  7. Y-15 splits in two: Y-15a, the two interfaces, the options with the
     method's defaults, the one-call shortcuts and a test backend; Y-15b,
     streaming and the chain. Both stay 1.10.0.

<a id="y-50-m"></a>
## Y-50-m - OpenZL as an optional backend, `CF_WITH_OPENZL` (parked)

* **id**: Y-50-m
* **goal**: with `-DCF_WITH_OPENZL=ON` a program can pack and unpack a large binary payload that has a layout (a TLV file, an image of numbers) with OpenZL through the same `cf_packer` and `cf_unpacker` interfaces as gzip and zstd.
* **why**: `docs/research/compression.md` section 8.1 and section 8.5 item 7: format-aware compression for large binary payloads, behind an OFF option, "revisit when it tags a 1.0 or states a format guarantee, and when a user has such data. No card now".
* **needs**: Y-15a
* **size**: medium
* **version**: 2.4.0
* **status**: parked: when asked
* **decided**:
  * Not before a user has such data and OpenZL has a stable release or a written format guarantee (the research's condition). Never the format of a file the library promises to keep readable. OFF by default and in every profile.
  * Shape, when the card opens: a backend in `lib/compress/src/` wired as Y-16 wires `CF_WITH_ZLIB` and Y-17 `CF_WITH_ZSTD`, with a fuzz target and a floor on the library's version.
  * **TO DECIDE (maintainer)**: when to open it; whether OpenZL is told the layout from a `cf_tlv_layout` or reads a payload it is given trained.
* **files**: none now; known so far: `lib/compress/src/` (a new file), `lib/compress/CMakeLists.txt`, `cmake/ConfigForgeOptions.cmake`, `docs/Dependencies.md`.
* **steps**: written when the card opens.
* **accept**: written when the card opens.
* **stop if**: OpenZL has no release a distribution carries and no format guarantee (leave it parked).
* **docs**: `CHANGELOG.md`, `docs/Dependencies.md`, `docs/Decisions.md`.
* **notes**: empty.

---

## D-228 - Extensions keep the formats standard (the maintainer, 2026-11-26)

Approved in a side session ("I approve"). Copied into `docs/Decisions.md` by Y-42, the first card that lands under it. Cards: Y-42 (include and import), Y-41-m (simple expressions, off by default). Next free id after them: Y-43.

1. The syntax always stays valid TOML, JSON or YAML: other tools read our files without an error.
2. Each extension is enabled by an option of each source, `cf_file_source_options.extensions` (`include`, `import`, `ref`, `expr`), and `--extensions` in `gen build`. `${key}` stays on by default (as today); `include` and `import` are off by default (a file that makes the library read other files is a choice of security).
3. A double extension, `app.cfx.toml`, turns the extensions on for that file while editors still see `.toml`; no new extensions such as `.tomlx`.

## The query across sources (2026-12-11, `docs/research/query.md`)

D-246 (decided 2026-12-12, confirmed by the maintainer 2026-12-19 when Y-43 landed) decides the design of
`docs/research/query.md`: a read-only SQL query across native
serialization and database sources, in the tools, with no new dependency
of the core and no part in the 2.1.0 release gate. Its four prospective
work slices are the four cards below, in the research's order. The
condition "D-246 is agreed" is the first item of each card's "stop if".
The Python and Rust bindings get no card now; they follow Y-44.
