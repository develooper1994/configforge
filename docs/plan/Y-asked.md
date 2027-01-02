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
  * Round 1. The whole state of a text reader was cleared by the library's memset before every document; its members are set one by one now. GCC, best of rounds in turn: JSON `many-tiny` 1.08 to 1.12 times as fast, INI 1.06 to 1.09, TOML 1.02; Clang, which did that already, the same. YAML and XML do not use it: what they measure between the two builds, up to 4 % with the same machine code, is where the code lies.
  * Round 1, tried and not taken: a string's first 32 bytes in one look with no question of how long it is (`many-tiny` 3 % more with the first and `records` 3 % less); the step over one line feed in place and not in a call (3 % more instructions, no time); the state copied from a constant (slower than the memset).
  * What is left of the gap is not the way in. 21,907 documents that are all the same: 68 ns to simdjson's 57 and yyjson's 63. With strings of 15 to 40 bytes: 80 ns to simdjson's 37 and yyjson's 80. simdjson finds the ends of strings 64 bytes at a time before it reads, and so guesses no length; that is another reader, and not one for this version.
  * Round 2. `numbers-edge` repeats one list of numbers, which a processor learns by heart, so lists of 30,000 random numbers of one kind were measured, in ns a number, ours, simdjson and yyjson, GCC: 19 digits 28, 30, 30; 17 digits and a point 36, 35, 38; with an exponent 48, 32, 43; short with an exponent 20, 21, 22; whole numbers from 2^63 to 2^64 87, 24, 22. The last were read a second and a third time, as text. Now they are made of the digits once read, and the least i64 is too: 2.2 to 2.3 times as fast with GCC and 2.7 with Clang, a mix of all kinds 1.2 times, `numbers-edge` 6 % fewer instructions. The functions that read every other number are the same machine code as before, and what `reals` measures between the two builds, 9 % less to 1 % more, is where the code lies.
  * Round 2, tried and not taken: a minus that is added and not asked for. Callgrind counts 211 wrong guesses a KB down to 153, and lists of 19 digits with random signs are 1.2 to 1.3 times as fast, but short numbers with no sign measured up to 10 % slower with GCC, as the digits wait for the sign, and most lists have none. The same of the exponent's letter and sign: slower. A real times 1 or -1 in place of a question: a third slower where there are subnormals, which a processor multiplies by a slow way.
  * What is left: numbers with an exponent, 1.5 times simdjson's.
  * Round 3. JSON `nest-deep`, objects 31 levels deep, was slower than yyjson's with fewer instructions. Each level was a call, and a processor of this kind knows where the last sixteen calls return to: the returns past those are guessed wrong, which callgrind does not count. yyjson has no recursion. An object that is a member of an object is now read in the loop of the outer one, for its name is the sink's once it is begun and nothing else is kept of a level:

    | `nest-deep` | before | now | yyjson |
    | --- | --- | --- | --- |
    | GCC, MiB/s | 273 | 320 | 290 |
    | Clang, MiB/s | 255 | 320 | 296 |

    The others are within 3 % either way, which is what the layout does.
  * Round 3, not taken: the same of MessagePack, 0.92 to 0.95 of mpack on `nest-deep`. A container there has to be counted to its end, so a loop needs a place for every level, which a small device's stack would pay for and 5 to 8 % of a document 31 levels deep does not.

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
