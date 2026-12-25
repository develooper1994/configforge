# X - more formats, and what a format is

The group for `docs/Roadmap.md` lines 156-225 ("More formats, and what a
format is", asked 2026-11-13) and lines 1013-1037 (the serialization
sources, laid out by what they share). Every card here adds a codec to the
library `lib/serialize/` the way CBOR was added (D-91,
`lib/serialize/src/cbor.c`) or measures what that library does with them.
The first card, X-1, spells out every file a new binary codec touches; the
later codec cards say "as X-1" and name only what differs. Each card is
read cold against the tree before it opens (docs/Plan.md, "Read again
after the layout changes"); line numbers are those of `main` at b507f16 (checked 2026-11-26).

Versions (docs/Maintaining.md:99-114): X-1 to X-17 belong to **2.1.0**
("more formats"): their CHANGELOG heading is `## 2.1.0 — unreleased` (the
first of them creates it above `## 1.9.0 — unreleased`, `CHANGELOG.md:6`).
X-18 to X-21 belong to **1.8.0**'s theme ("the serialization sources laid
out by what they share"); 1.8.0 is released (`CHANGELOG.md:76`), so their
entries go under `## 1.9.0 — unreleased` and each card says so.

Order: X-18 to X-21 do not wait for X-1 to X-17 and should land first
(Roadmap: "before MISRA and before the P cards: moving the code after
they have touched it is moving it twice"). Once X-19 has landed, a new
codec's writer is `<fmt>_emit.c` and its reader `<fmt>.c` (D-150), and
X-1's file list reads that way; a codec that landed before X-19 is split
by X-19.

Decisions D-141 to D-150 are allotted: D-141 MessagePack and the pattern
every binary codec after it follows; D-142 the other self-describing binary
formats (BSON, UBJSON, Smile, Ion, Bencode: each card appends its own
paragraph to D-142 with a "Built:" line); D-143 property lists; D-144 HCL;
D-145 HOCON; D-146 KDL; D-147 TLV as it is met; D-148 formats bound to a
schema; D-149 the codec benchmark and text handed over in place; D-150 the
serialization sources' layout.

Not here: "whole or as a stream" (`docs/Roadmap.md:181-`) is the 2.0 stream
reader, the maintainer's.

Common to the codec cards (so a card need not say it again):

* Every new codec is an option of the build, on by default, with no
  dependency (`docs/Roadmap.md:185-187`: every format is an option of the
  build): `CF_WITH_<NAME>`, in the list `CF_FEATURES`
  (`cmake/ConfigForgeOptions.cmake:112-130`).
* Every text a codec reads is checked UTF-8 by `cf_text_is_utf8`
  (`lib/text/include/configforge/cf_text.h`; D-108) and refused by name
  when it is not. A byte string is refused by name as in CBOR (D-91): a
  configuration has no type for bytes.
* Every refusal goes through `cf_error_set` then `cf_error_place`, one
  reason from `CF_REASON_*` (D-107), as `cbor_fail` does (`cbor.c:91-96`);
  the place is `<file>, byte <n>` (D-91, "Places").
* A length, a count and a depth are checked against the bytes left and
  `CF_MAX_DEPTH` before anything is read or reserved (D-91, D-82), so a
  count of four billion costs nothing.
* Text a binary format stores whole is handed to the sink where it lies in
  the document, not copied: `cf_value_text(&v, (const char*)p, n)` with `p`
  into `in->p` (as `cbor_definite` does, `cbor.c:214-230`).
* The codec is read and written unless its card says why not. The writer is
  a `cf_encoder` over `cf_sink` (`cbor.c:925-945`), never deterministic, and
  a literal `${` stays literal (D-91): the encoder doubles each `${` in a
  text it writes, with `CF_CODEC_BINARY` set and `cf_encoder_head` first in
  its state (`cbor.c:711-715`).

---
