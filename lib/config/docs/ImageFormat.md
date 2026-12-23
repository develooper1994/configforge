# ConfigForge Binary Image, version 2

The artifact behind decision D-28. Not a document format: an image of a
resolved key space, laid out so that loading it is validation followed
by pointer arithmetic.

## Why it exists

A configuration file is kilobytes and is read once, so neither size nor
parsing speed is the problem a binary format solves here. The one thing
it does that no text format can is **load without parsing and without
allocating**.

That is what a target with no filesystem, no heap and a boot-time budget
needs, and it is the artifact the freestanding profile was missing:
build-time configuration was described as a source and had nothing to
be.

## Layout

Every offset is from the start of the image and is a multiple of 8.
Every multi-byte field is little endian.

```text
0                   header        128 bytes (major 1: 64)
header.index_off    key index     count * 16 bytes
header.value_off    values        count * 16 bytes
header.chain_off    chain         optional, see below
header.string_off   strings       one blob, NUL-terminated entries
```

### Header

```text
off  size  field
  0     4  magic          'C' 'F' 'G' 'B'
  4     2  major          refuse on a mismatch
  6     2  minor          accept a higher one; fields only grow
  8     4  flags          CF_IMAGE_PROVENANCE
 12     4  count          number of keys
 16     4  index_off
 20     4  value_off
 24     4  string_off
 28     4  string_len
 32     4  chain_off      0 when there is no chain
 36     4  chain_count
 40     8  digest         the determinism digest of the key space
 48     4  total          the image size, so truncation is detectable
 52    12  reserved       zero
```

### Header, major 2

Bytes 0-51 are the major 1 header, with `major` 2 and `minor` 0, or 1 when
the image carries a manifest (D-213); the
header grows to 128 bytes and `index_off` is never below 128.

```text
off  size  field
 52    12  reserved       zero
 64     2  key_max        the build's CF_KEY_MAX
 66     2  source_max     CF_SOURCE_MAX
 68     2  message_max    CF_MESSAGE_MAX
 70     2  max_depth      CF_MAX_DEPTH
 72    32  build_id       at most 31 bytes of cf_build_id(), NUL, NUL padded
104     4  manifest_off   where the manifest starts, a multiple of 8; zero without one
108     4  manifest_len   its bytes, which end at `total`; zero without one
112    16  reserved       zero
```

Offsets stay 32-bit. A reader ignores every reserved byte and every
field of a higher minor, so an image that carries a manifest opens in a
2.0 or 2.1 reader. A manifest outside the image, or inside its header, is
refused. An image whose `key_max` exceeds the reader's `CF_KEY_MAX` is
refused ("image was made with longer keys (its limit N, this build's M)").

### The manifest

What `configforge gen build --manifest-in-image` adds: the JSON of D-210, or
any text a caller of `cf_image_write_with` gives, after the strings, with no
NUL. `cf_image_manifest` points at it.

The manifest says the SHA-256 of the image it came with, and that image
cannot hold its own digest. So `output.sha256` is that of the same image
without the manifest: take the bytes before `manifest_off`, write `minor` 0,
`total` as `manifest_off`, and zero in `manifest_off` and `manifest_len`; the
SHA-256 of the result is the one in the manifest.

### Loading major 1

A major 1 image (a 64-byte header, `reserved` at 52-63) loads unchanged:
`cf_image` has `build_id` NULL and the limits zero. `cf_image_write` with
`CF_IMAGE_V1` writes one; the determinism digest is the same in both.

### Key index

Sorted, so lookup is a binary search straight out of the bytes.

```text
 0  4  key_off      into the string blob
 4  4  key_len
 8  4  value_index
12  4  chain_off    index of the first candidate, or 0xFFFFFFFF
```

### Value

Tag and payload, which is where the TLV idea belongs: inside a value,
not as a container around the file.

```text
 0  1  type         cf_type
 1  3  pad          zero
 4  4  text_len     text only
 8  8  payload      int64, double bits, or the text offset
```

## Decisions the format encodes

**Little endian, always.** An image that records its producer's byte
order and refuses the other one only loads on the machine that wrote it,
which defeats the purpose of having an artifact at all. A big-endian
host pays one conversion pass and gets identical semantics. The
determinism digest would mean nothing otherwise.

**Alignment is checked, not assumed.** The loader verifies the base
pointer and the declared offsets. An unaligned buffer is refused rather
than dereferenced, because the alternative is undefined behaviour on
every target that cares and silence on the ones that do not.

**Strings are NUL-terminated as well as length-carrying**, matching the
in-memory model, so the convenience accessor stays free and an embedded
NUL is caught when the image is written rather than much later. A reader refuses a
string that does not end in one.

**Every entry has its own strings, and candidates follow the keys' order.** The
writer stores a text twice when two keys hold it. `cf_image_verify` and a load
refuse an image whose keys and texts add up to more than the string blob, or
whose candidates go back: reading it would cost more than its length.

**A compressed image is an image inside.** The header, the sections and
the digest are those of the uncompressed bytes; the format has no
compression of its own. A program packs the buffer `cf_image_write` filled
with `cf_pack`, and an image file source unpacks it (D-200, D-201). An image
used in place, from flash, is not compressed.

**The digest travels with the image and is verified on load.** It costs
one pass and it catches a partial write and a corrupted flash page, which
otherwise produce a configuration that looks fine. `cf_image_load`, and so a
source made of an image, does it; `cf_image_open` reads no key and does not,
so a program that reads the image in place calls `cf_image_verify` once. The
digest is over the text of each value, and the shortest text of a real may
differ between two builds of the library: an image that holds a real and has
another build's id is loaded without the comparison. It is a check against
accidents, not a signature. (2.2; until then the digest was only stored, #338.)

**Every number in an image is a claim, not a fact.** The reader validates
each region against the image's own length before dereferencing
anything, and the value index in every entry against the entry count.

The first version validated the header's regions and not the per-entry
index, and a mutation fuzzer found it on its first run: a corrupt index
pointed anywhere. This is the one reader in the library that
dereferences offsets taken from its input, so it is the one that has to
treat its input as hostile.

Bounds are written as subtraction — `len <= limit - off` — rather than
addition, because two 32-bit values and a one can wrap where `size_t` is
32 bits, and a wrapped bound passes every check it was meant to fail.

**Provenance is optional and it is the interesting half.** A
resolved-only image is what a boot path wants. An image carrying the
chain is what lets a device with no filesystem still answer why a value
is what it is, which is the whole premise of this library arriving
somewhere it otherwise could not. Loaded as a source, each value takes
its location from the winning candidate in its chain - `release.ini:2:1`
rather than `image` - and a key's candidates run from its `chain_off`
to the next key's.
