# Y - what the maintainer asked for

Cards from the maintainer's ideas. The finished ones are in [Done.md](Done.md),
their decisions in [Decisions](../Decisions.md), and the research behind them in
`docs/research/`.

<a id="y-89"></a>
## Y-89 - The gaps that are left, before the release

* **id**: Y-89
* **goal**: three more rounds, each on a document where a rival is still ahead, the widest gap first.
* **why**: the maintainer, 2027-01-02: "if there is no feature to add, go on with the performance before the version comes out".
* **needs**: Y-88
* **size**: large
* **version**: 2.18.0
* **status**: open
* **decided**:
  * As Y-88: how the rival does it first, time and instructions with GCC and Clang, old against new on random and broken documents, no document slower beyond the noise.
  * A gap to a reader that does less is named and not chased: msgpack-c takes a text without a look at its UTF-8.
* **files**: `lib/serialize/src/`, `lib/text/src/`, `lib/numeric/src/`.
* **steps**:
  1. Round 1: the fixed work of a small JSON document (`many-tiny`).
  2. Round 2: `numbers-edge` and `mixed` of JSON, numbers of every form on their lines.
  3. Round 3: `nest-deep` of JSON and MessagePack.
* **accept**: the notes have a table for each round, or why nothing was taken.
* **stop if**: a change makes a reader accept or refuse something else than before.
* **docs**: `CHANGELOG.md`.
* **notes**:
  * 2027-01-02, ours to the fastest, GCC and Clang. JSON to simdjson's on-demand reader: `many-tiny` 0.46 and 0.48, `numbers-edge` 0.80 and 0.80, `mixed` 0.91 and 0.85, `keys-prefix` 0.97 and 0.83; to yyjson `nest-deep` 0.94 and 0.83. MessagePack to mpack `nest-deep` 0.92 and 0.84. XML to pugixml `strings-escape` 1.07 and 0.98, `nest-deep` 1.35 and 1.01. TOML, CBOR, BSON and INI have none.
  * `many-tiny`, 48 bytes a document: 1,112 instructions to simdjson's 741, and 3 wrong guesses in callgrind to its 1.6, of which two are the simulation's own (calls that have one target).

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
