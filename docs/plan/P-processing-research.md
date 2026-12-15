# Format processing: avoid work before making scans wider

Research note for P-3, 14 December 2026. ConfigForge reference: `f74779cc`.
This is a research decision and experiment order, not a change to parsing
semantics or the 2.1.0 release. The performance baseline is the best
measured one-copy candidate for the targeted JSON workloads, plus the
portable implementation as a correctness and portability reference.

## What transfers from prior work

| Primary source | Mechanism | Fit in ConfigForge |
| --- | --- | --- |
| [Langdale & Lemire, Parsing Gigabytes of JSON per Second](https://arxiv.org/abs/1902.08318) | Identify structural and pseudo-structural positions and check encoding in a first pass; use the positions for grammar and value processing in a second pass. | Try block-local masks, then compare with a full offset index. Charge index allocation, padding/copying, memory traffic, and scalar/ISA fallbacks. Indexing is not full validation. |
| [Keiser & Lemire, On-Demand JSON](https://arxiv.org/abs/2312.17149) and [simdjson's design notes](https://simdjson.org/api/2.0.0/md_doc_ondemand_design.html) | Keep structural navigation, defer materializing unmatched fields or converting values. | Borrow the difference between validating and constructing. Do not substitute selective value access for the `check` contract or silently discard its semantic errors. |
| [Li et al., Mison](https://www.microsoft.com/en-us/research/publication/mison-fast-json-parser-data-analytics/) and [Palkar et al., Sparser](https://people.eecs.berkeley.edu/~matei/papers/2018/vldb_sparser.pdf) | Push field projection/filtering into parsing; raw filtering can reject records early when its contract guarantees no false-negative filtering of matches. | Useful for an explicitly selective query, not general schema validation, conversion or config resolution. Do not import a raw prefilter into `check`. Skip constructing unwanted payloads only if the validation and observable event contract permits it. |
| [RapidJSON SAX](https://rapidjson.org/md_doc_sax.html) and [re2c storable state](https://re2c.org/manual/manual_c.html) | Synchronous event delivery and resumable lexing; in-situ parsing and chunked file reads are distinct modes. | Keep ConfigForge's existing event sink. Explore one resumable cursor per supported grammar, without requiring a writable/padded input or generating a separate parser for every ISA. |
| [Champagne Gareau & Lemire, Parsing Streams of JSON Documents](https://www.jaelgareau.com/en/publication/gareau_lemire-vldb26/paper.pdf) and [RFC 7464](https://www.rfc-editor.org/rfc/rfc7464.html) | Work scheduling at proven document boundaries; delimiter framing is part of the input format. | Bounded single-process batches first. Consider parallel parsing only for independent files or explicitly framed records, with deterministic result ordering and measured RAM; never infer arbitrary boundaries from newlines in general documents. |
| [Lin et al., Parabix](https://www.cs.sfu.ca/~ashriram/papers/2012_HPCA_Parabix.pdf), [YAML 1.2.2](https://yaml.org/spec/1.2.2/), [TOML specification](https://toml.io/en/v1.0.0), and [RFC 8949 (CBOR)](https://www.rfc-editor.org/rfc/rfc8949.html) | Lexical classification sometimes transfers across formats; format state and validation rules do not. | Compare whitespace/literal classifiers and CBOR header/length spans independently. Keep YAML indentation/aliases/block syntax, TOML ordering/table semantics, and binary types in their own readers. For XML, bit streams are a reference, not a replacement for the existing comparator or a reason to drop diagnostics. |

These publications measure different work (projection, materialization,
validation, and differently framed inputs). Their published throughput is
not a ConfigForge baseline. Include file read/decoder setup, all required
copies, selection/validation, and final result emission in end-to-end
measurements.

## Proposed design: a bounded span pipeline with explicit demand

The present `cf_blob_file` loads the file, the common text path in
`cf_codec_decode` checks its encoding before dispatch, and codec readers
emit events to `cf_doc_sink`. The one-copy JSON trial removed a second
string scan without changing the sink representation. Build on that;
do not add a DOM or a second grammar engine.

1. **Keep one semantic reader; separate its delivery mode from validation.**
   An internal span can carry origin/offset, length and whether decoding
   or ownership is required. An opted-in synchronous consumer may borrow
   a validated read-only span only through an explicit lifetime contract.
   Existing NUL-terminated or retained values continue to copy; strings
   with escapes must decode. A validation-only consumer potentially skips
   *construction*, not checking UTF-8, escape legality, numeric range,
   shape, applicable duplicate/key policy, or resource budgets. A
   selective query mode must be explicit. Do not add a public ABI change
   until the existing consumer contracts and diagnostics have been audited.
2. **Compare a bounded block cursor with a whole-document index.** Try
   small windows of structural/escape/whitespace masks and carry lexical
   state forward. For simple inputs use the existing straight-through
   cursor; for heavy inputs compare the block-local variant and a full
   index with its real memory cost. For example, a 4-byte offset per
   candidate costs `4K` bytes for `K` candidates before spare capacity
   or padding; that can exceed the input on dense documents. Bounded
   scratch does not imply bounded total memory for arbitrary token
   lengths, semantic stacks or retained values. Explicitly budget each.
3. **Preserve failure and event precedence.** Combine encoding and
   lexical traversal only if the same first reported error and location
   are demonstrably preserved, including invalid UTF-8 appearing after
   an earlier syntax error under the current precheck. Keep the precheck
   when necessary. Do not retry with irreversible sink callbacks already
   emitted or count them twice. Separate any opt-in diagnostic contract
   change from the performance experiment.
4. **Route by evidence, not vector width.** Start with no ISA dependency
   for the one-copy/scalar baseline. Evaluate parser setup and bounded
   manifest batching for tiny inputs, a block cursor for structurally
   dense workloads, and explicit query projection for selectivity. Compare
   on the same inputs; thresholds are chosen only after held-out mixes,
   native x86-64/AArch64 and constrained fallback measurements.

## First experiments

- Move the already measured strict-JSON one-copy path into the portable
  test matrix. Then compare an internal validate-only sink with no string
  materialization against the existing sink, preserving first rejection
  and recording bytes scanned/copied, converted values, emitted events
  and allocations. Use point-by-point counters in a correctness build,
  not in throughput timing.
- Only then test bounded structural masks versus the best portable and
  host-tuned reader, with early/late invalid inputs and boundary-crossing
  escapes/UTF-8, small mixed-format batches, large pretty/minified JSON,
  YAML/TOML control sets and native CBOR. Report parser-only and
  end-to-end costs separately; use the P-3 multi-stage matrix for RSS,
  live heap, stack, budget failures and package size.
- Do not carry a full index, raw filters, generator dependency or
  concurrent parser into the product merely because it wins one workload.
  Require a distinct proposal and comparable baseline evidence. This
  document does not assign new architectural ideas to a release.


## Second pass: rival source and methods audit

This is a source/methodology comparison, not locally measured rival
throughput. Use the pins already listed in
[`bench/compare/libraries.cmake`](https://github.com/develooper1994/configforge/blob/33b4cd4ebbd8e2ecc3f7935125a5beaca7fa040b/bench/compare/libraries.cmake)
rather than comparing whatever upstream master does today.

| Rival and reference | What actually saves work | What to compare, or not copy |
| --- | --- | --- |
| [yyjson reader API](https://ibireme.github.io/yyjson/doc/doxygen/html/api.html) | Default materializes a document; optional in-situ mode reuses writable padded input for text. The allocator interface lets small documents reuse a pool. | Our pinned adapter uses default flags and walks the DOM, not in-situ. Add an explicitly separate in-situ row charging writable-copy/padding/lifetime and peak memory, plus plain default and reused allocator rows. Borrow the idea of separating input, scratch and retained storage, not the mutable-buffer requirement. Check large integer/range semantics before declaring equivalent results. |
| [simdjson paper §§ 2–3](https://arxiv.org/abs/1902.08318), [On-Demand paper §§ 2–4](https://arxiv.org/html/2312.17149v2) and [performance notes](https://github.com/simdjson/simdjson/blob/master/doc/performance.md) | Vector indexing and parser reuse are distinct gains; selective access saves decoding only when not reading all values. The benchmark can omit allocation. | Our adapter already reuses a parser, uses padded data and visits all values in its On-Demand parse row. Keep fresh/reused, full walk and projection as separate rows. Charge input preparation, *including whether a copy was needed*, and capacity retained after a large file followed by many small ones. Never equate a selective traversal with full ConfigForge validation. |
| [RapidJSON SAX](https://rapidjson.org/md_doc_sax.html) and [sajson bounded allocation](https://github.com/chadaustin/sajson#bounded) | Event delivery avoids a tree for RapidJSON; a fixed caller buffer for sajson contains stack and result tree within that budget. | Compare SAX to the same ConfigForge event contract, not to ConfigForge snapshot build. Use a budget sweep as a separate embedded axis: maximum workload handled correctly at a given budget, time, peak, and explicit exhaustion. No caller buffer should silently grow. |
| [tomlc17 design](https://github.com/cktan/tomlc17/blob/main/DESIGN.md) / [toml++ API](https://marzer.github.io/tomlplusplus/index.html) | tomlc17 uses borrowed token spans, normalizes strings later, separates growable metadata from immutable pooled strings, and isolates large allocations; both competitors build a document tree. | Learn token lifetime separation and a separate large-value lane, not tomlc17's global mutable allocator hook or its current pool thresholds. For ConfigForge distinguish strict validation/events, ordered outputs and resolver snapshots. Our adapter itself grants TOML work storage in strict mode; do not credit an under-provisioned run as equal validation. Use tables/dotted keys, arrays of tables, multi-line strings and repeats, not only scalar keys. |
| [libfyaml event/document API summary](https://github.com/pantoniou/libfyaml/blob/master/README.md), [libyaml input API](https://github.com/yaml/libyaml/blob/master/src/api.c) | An event reader can run without building a document; direct input slices and input callbacks have different ownership and I/O costs. | Pair stream events with stream events; compare tree/alias composition separately. Require identical defined alias, duplicate-key, indentation and diagnostic policies; record unsupported features rather than exclude their cost. Our existing matrix includes libyaml and rapidyaml; a libfyaml event comparator is a candidate, not a claimed existing row. |
| [Mushtak & Lemire, Fast Number Parsing Without Fallback](https://arxiv.org/html/2212.06644) | Removes a fallback case under a stated significand/IEEE conversion domain, not every number-token fallback. | Only optimize if number-heavy profiling puts it on the critical path. Compare the exact integer types, IEEE rounding and range handling, negative zero, long significands, exponents and TOML/JSON5 rules; unsupported code paths must retain the reference conversion. |

### What the papers do and do not establish

- Keiser & Lemire separate coordinate projection and JSON-to-MessagePack
  in their study. The former's timing excludes disk reads; use the
  latter's full-work idea for an equivalents-only conversion comparison,
  not its absolute throughput as a target. Pin our corpus and hash it
  instead of inferring byte counts from an external table.
- In the [Gareau–Lemire stream paper](https://www.jaelgareau.com/en/publication/gareau_lemire-vldb26/paper.pdf)
  the Pison comparison changes materially when a required padded copy is
  charged. Use this as a methodological lesson: disk/preparation, parser,
  and result materialization are separate counters and also measured as
  one full run. Thread count and framing must match.
- ConfigForge's current `Touch` parse digest in
  [`bench/compare/touch.h`](https://github.com/develooper1994/configforge/blob/33b4cd4ebbd8e2ecc3f7935125a5beaca7fa040b/bench/compare/touch.h) is a
  cheap timed workload witness. It gives the same string contribution
  to different same-length strings and only counts booleans in some
  adapters. A stronger **untimed** equivalence pass must compare complete
  typed event or normalized output transcripts. This is not a claim that
  the independent conformance tests are absent. Include a synthetic
  same-length value swap and true/false swap as negative controls;
  neither should pass the new oracle. Keep hashing and diagnostics out
  of the timed run.

### Competitive target and ranked experiments

Proposed research target, not a achieved result or a release gate:
**at least 20% lower median end-to-end CPU time than the fastest
semantically equivalent pinned rival on each of two primary workloads**,
with the paired interval supporting a real improvement in two independent
rounds. Primary workloads: (A) many short independent files or documents;
(B) real mixed strict JSON validation/event delivery. No material
regression in p95 latency, peak RSS, binary/text footprint or correctness
on the agreed target budget. Declare thresholds before tuning, publish
losing rows, and qualify x86 and Arm separately. Full conversion,
TOML/YAML native equivalents and constrained memory are separate rows,
not pooled into a headline. A failure to find an equivalent rival is
labeled incomparable, not a win.

1. **Measure reusable but bounded scratch first.** Reuse metadata across
   small documents, not retained values: preserve zeroization for
   config payloads, cap retained capacity, and compare fresh, reused,
   and one-large-followed-by-many-small cases. Do not reuse a context
   across incompatible policies or share mutable process-wide state.
   Measure process starts, allocations, bytes copied and RSS independently.
2. **Prototype a selective materializer, not a selective validator.**
   Gate the already checked span by consumer demand: validate-and-drop,
   borrow only within the callback, or own by exact-sized copy.
   Count selected fields and copied bytes and maintain a separate
   validated-token count. Compare against the portable one-copy reader
   and rival SAX/default modes first. Schema/projection lookup may cache
   a plan, never previous document bytes or results.
3. **Only then pay for an index or parallelism.** Try block-local masks
   versus full structural offsets when profiling still shows rescans,
   and worker-local arenas only for explicitly framed documents under a
   total memory budget. A smaller speed win with materially lower RAM
   can be retained for a constrained profile but is not an overall
   competitor win.

No measured victory, new dependency, publication, or 2.1.0 change is
claimed by this audit.
