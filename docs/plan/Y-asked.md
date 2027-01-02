# Y - what the maintainer asked for

Cards from the maintainer's ideas. The finished ones are in [Done.md](Done.md),
their decisions in [Decisions](../Decisions.md), and the research behind them in
`docs/research/`.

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

---

<a id="y-90"></a>
## Y-90 - The gains of 2.19.0, gathered

* **id**: Y-90
* **goal**: 2.19.0 reads and writes faster than 2.18.0 by enough that a user updates for it.
* **why**: the maintainer, 2027-01-02: a version without a new feature gathers meaningful gains and changes before it comes out.
* **needs**: Y-89
* **size**: large
* **version**: 2.19.0
* **status**: open
* **decided**:
  * As Y-88 and Y-89: how the rival does it first, time and instructions with GCC and Clang, old against new on random and broken documents, no document slower beyond the noise.
  * The release waits for the measure in docs/Maintaining.md, "Versions": three kinds of document at 1.2 times, or one of every day.
  * What one reader gains is tried in the others before the next round begins.
* **files**: `lib/serialize/src/`, `lib/text/src/`, `lib/numeric/src/`.
* **steps**:
  1. A table of 2.18.0 against the rivals, reading and writing, both compilers: the start that the release is measured from.
  2. Small JSON documents, where simdjson does two thirds of our work.
  3. Writing MessagePack's numbers and small values, where mpack is ahead.
  4. Numbers of JSON with a long exponent or past `int64`, where simdjson is ahead.
  5. Nested documents of MessagePack and XML (mpack, pugixml).
  6. The binary formats that were never set beside a rival, one a round.
* **accept**: the notes have a table for each round, or why nothing was taken, and one of 2.19.0 against 2.18.0 that meets the measure.
* **stop if**: a change makes a reader accept or refuse something else than before.
* **docs**: `CHANGELOG.md`, `docs/Performance.md`.
* **notes**: empty.
