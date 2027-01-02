# Y - what the maintainer asked for

Cards from the maintainer's ideas. The finished ones are in [Done.md](Done.md),
their decisions in [Decisions](../Decisions.md), and the research behind them in
`docs/research/`.

<a id="y-88"></a>
## Y-88 - Rounds of shared code and speed

* **id**: Y-88
* **goal**: at least three rounds, each of which finds code that several formats have a copy of, makes it one, and closes one gap to a rival.
* **why**: the maintainer, 2027-01-01: "look for shared code and for optimizations, several times over; learn from the rivals while optimizing". One loop that serves many formats is made fast once.
* **needs**: Y-85, Y-86
* **size**: large
* **version**: 2.18.0
* **status**: open
* **decided**:
  * A round is: list the copies, by reading the readers and the writers side by side and by the profile; make one of them; measure every format it touches, in time and in instructions, with GCC and Clang; keep it only if no document gets slower beyond the noise.
  * The gap is the largest in the comparison (`scripts/bench/compare.py`), and the first step is to read how the rival does it, with its licence respected.
  * Readers come before writers.
* **files**: `lib/serialize/src/`, `lib/text/src/`, `lib/numeric/src/`.
* **steps**:
  1. Round 1, round 2, round 3: each with its table in the notes and its own commit.
  2. Old and new are held against each other on random and broken documents after each round.
* **accept**: the notes have three tables; no cell of the comparison is slower than in 2.17.0.
* **stop if**: a change makes a reader accept or refuse something else than before.
* **docs**: `CHANGELOG.md`, `docs/Performance.md`.
* **notes**:
  * 2027-01-02, where a rival is ahead at the start (ours to the fastest, GCC and Clang): JSON to simdjson's on-demand reader `many-tiny` 0.38 and 0.44, `whitespace` 0.63 and 0.44, `records` 0.88 and 0.73, the others 0.75 to 1.1; `reals` 0.78 and 0.81 to yyjson; TOML `array-huge` and `numbers-int` 1.4 and 1.6 with GCC but 0.65 and 0.72 with Clang, and `nest-deep` 0.1, to tomlc17; MessagePack strings 0.15 to 0.44 to msgpack-c, which does not check UTF-8. XML, YAML, CBOR, BSON and INI: none.
  * Round 1, the way into every reader. What `cf_codec_decode` and `cf_encoding_check` need only for a sink with levels of its own, or for a refusal, is apart: 1 to 3 % fewer instructions for a document of 48 bytes in JSON, TOML, YAML, INI, XML and CBOR, and a smaller frame. The comparison made our sink and error anew for each document while it kept simdjson's parser: made once, `many-tiny` reads 428 to 529 MiB/s with GCC and 491 to 515 with Clang, and is 0.47 of simdjson.
  * Round 1, tried and not taken: a whole number's digits found and added up in one word, with no branch on how many they are (simdjson's eight digits, for a number of any length). `reals` +10 to 20 %, lists of one digit -9 to -37 %, three digits -15 %: where lengths are regular the loop's end is guessed and the next number is begun before this one is known, and a length that is computed has to be waited for. With the loop for one and two digits nothing was gained. Where a length is not regular, `mixed`, it was +2 to 6 %.
  * Round 2, small YAML documents, which is what a configuration is. Nothing was set up too much; the reader's short way, for entries of one line, was not used for a mapping's first entry, nor for a quoted value, nor for the entry before a comment, an empty line or the end. Now it is, and a key that is a word is known as one without the look at any node. The quoted text is read by the one function that reads them all.

    | document | instructions | GCC, time | Clang, time |
    | --- | --- | --- | --- |
    | `many-tiny` | 1.68x fewer | 1.74x | 1.90x |
    | `strings-plain` | 1.27x | 1.33x | 1.38x |
    | `strings-utf8` | 1.29x | 1.29x | 1.42x |
    | `mixed` | 1.07x | 1.04x | 1.08x |
    | `table-wide` | 0.95x | 1.09x | 0.99x |
    | `nest-deep` | 0.98x | 0.95x (6 of 11 rounds won) | 1.00x |

    Every other YAML document is within 1 %. 240,000 random and broken documents gave the same events, places and errors before and after, under the sanitizers. TOML's small documents spend a quarter of their work in the comparison's own `malloc`; nothing of ours stood out.
  * Round 3, lists of whole numbers. JSON and TOML had a loop each; in front of both now stands one, `cfi_text_numbers`, which holds its place in registers and not in the reader, takes the line feed and the indentation between two numbers, and asks nothing whose answer a processor cannot guess (a sign, a zero that stands alone). What is not plain is left to the loops that were there. Called in front of those loops and not from within them: from within, the reals lost 7 % with Clang.

    | document | GCC, time | Clang, time |
    | --- | --- | --- |
    | JSON `numbers-int` | 1.44x | 1.65x |
    | TOML `numbers-int` | 1.39x | 1.62x |
    | JSON `array-huge` | 1.24x | 1.29x |
    | TOML `array-huge` | 1.22x | 1.27x |
    | JSON `records` | 1.09x | 1.15x |
    | JSON `mixed`, TOML `mixed` | 0.97x, 0.98x | 1.01x, 1.01x |
    | TOML `numbers-edge` | 0.97x | 0.96x |

    The loss of 2 to 4 % in the last two, whose lists are short or of other numbers, is the look that the loop takes at each list. 360,000 random and broken lists gave the same events, places and errors before and after, with a sink that refuses among them, under the sanitizers.
  * The gap of TOML `nest-deep` to tomlc17 in the list above was none: tomlc17 refuses that document, and a refusal is quick.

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
