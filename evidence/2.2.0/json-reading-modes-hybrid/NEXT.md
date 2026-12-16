# Reading modes: reduce each worst case without changing the contract

Status: design and acceptance plan, not a new product mode or merge. Default
ConfigForge reading, public ABI, and existing reload guarantees are unchanged.
Build on the native projection and hybrid evidence beside this file. Reuse
one strict scanner as the correctness source; do not fork the JSON grammar.
The signed-integer pilot is evidence for that workload, not a general win.

| Mode | Worst cost | Preferred mitigation | Irreducible cost or trade-off |
| --- | --- | --- | --- |
| Full tree | Retains everything; allocation and cache pressure | Experiment with an arena and compact indices for nodes; budget by nodes and bytes; borrow immutable spans for unescaped text only where existing ownership permits. Measure small documents separately. | A caller that truly needs random access to the whole tree needs its data or a backing snapshot. |
| Events (SAX-style) | Decodes discarded values and pays per-event overhead | Preserve existing callback order by default. For an explicit selection, move filtering before materialization; benchmark optional event batching only for consumers that support it. | A consumer requesting all events still needs them; do not compare it to a consumer asking for one value. |
| Validating projection | Scans the full document on every new snapshot, may cost more on small or dense selections | Share a selector plan across reads; match short paths cheaply; skip only unused materialization; retain the native reader's precise errors. Test range-based cheap scanning where grammar and release evidence justify it. For one-shot queries, no cache by default. | Full JSON validation still requires examining the entire new document, including a late error. |
| Indexed read | Full first pass, stale identity risk, potential backing buffer retention | Publish offsets only after validation of the exact immutable snapshot. Separate index-build cost and bytes from warm queries. Use numeric typed cache first; test lazy spans only under a retained-memory cap. Never accept a path, mtime or an externally supplied offset table as proof of immutable content. | Cold construction is not free. No arbitrary skip may masquerade as whole-document validation. |
| Hybrid | Cache/reload complexity, stale results, multiple live generations | Keep typed small values in a budgeted index tied to the immutable generation. Validate and publish atomically using the existing snapshot mechanism. No per-query reread of the file. Admit optional text spans only if they beat copying on that workload after charging backing bytes, both generations and invalidation. | No universal winner. One-shot and fast-changing inputs may prefer direct projection; a full tree can be better for wide arbitrary traversal. |

## Implementation order

1. **Selectors and correctness first.** Add a small opt-in experimental adapter
   for strict JSON using the current scanner and event-sink ownership. Start
   with multiple named scalar paths and bounded selector count/length. Include
   missing/wrong type, escaped names, duplicate keys and parent replacement
   under existing format rules, exact numeric behavior, trailing errors and
   UTF-8 precedence. Preserve the unselected error code/reason/offset/line/
   column/message. If skipping allocations removes an avoidable OOM class,
   specify this separately instead of claiming identical OOM outcomes.
2. **Reuse reload ownership, not another watcher.** Serialization reports
   selected values; configuration owns candidate validation, priorities and
   reload. Build one generation-bound index off to the side. A failed reload
   must keep the existing live snapshot available according to the current
   API guarantee. A query explicitly requesting the rejected/new generation
   must fail rather than receive an old value mislabeled as new. Publish new
   index and snapshot together only on success; existing readers retain their
   pinned old generation and may never see a torn mix. Test same-size rewrite,
   failed then successful refresh, checks racing publication on supported
   platforms, allocation failures, and bounded reclamation of retired
   generations. No file-watching changes in this first experiment.
3. **Only then test expensive values and indexing variants.** Compare copying
   small text against retaining an immutable span for large seldom-used text
   or selected subtrees. Measure the cost of hiding an allocation in a kept
   input image. Use explicit ownership and lifetime; never assign a borrowed
   pointer to a discarded buffer. Cap index entries, retained bytes and
   generations. Exceeding an optimization cache budget may fall back to
   selected reading with the same contract, but must not weaken JSON validation
   or silently change the existing resource/error budgets.
4. **Publish evidence before defaults.** These remain separate opt-in behaviors.
   Use the results to recommend one mode, not to silently change what the
   existing API reads or validates. Add format-specific adapters only when
   their validation semantics and workloads support the same benefit.

## Exact reload finding

At dev `225ba1720370e3afa277bb785e75938ae7d2c62e`,
[`live_rebuild_once` and `live_swap`](https://github.com/develooper1994/configforge/blob/225ba1720370e3afa277bb785e75938ae7d2c62e/lib/config/src/core/live.c)
can install a new snapshot with `quiet=CF_TRUE` when values/restarts
are unchanged. The published generation and normal swap notification do
not advance on that path. Equal configuration values do not imply identical
source bytes or metadata. A generation-only/file-digest-only cache key,
or attachment via just the normal swap callback, does not establish ownership.
Attach to the retained immutable snapshot instance and its input identity;
`cf_live_get` already takes an object reference while locked. Treat pending,
approved, rolled back and failed reloads as distinct states. Add a same-generation
quiet-swap test with changed source bytes and retained old readers before
adapting the prototype. Do not use pointer equality after releasing the
owned reference.

## Benchmark and stop rules

- Separate cold load/validation/index creation, initial read bytes,
  first-result latency, warm query latency/bytes, refresh publication and
  teardown. Compare amortized cost as first pass plus the sum of queries plus
  refreshes, with explicit query counts and selection density.
- Log CPU, wall time, throughput, retained and peak RSS during overlap,
  allocation counts/requested bytes, and binary footprint. Record hardware,
  compiler, static/shared and options. Run native x86-64 and ARM64 plus
  normal 32-bit/endian correctness lanes where available; emulation is
  correctness only. Use independent seeds, A/A noise, mixed ordering and
  baseline/current implementation with equal ownership, validation and outputs.
- Cover small/large inputs, escaped/plain/number-heavy, sparse/wide selections,
  one and many queries, stable/frequently reloaded sources, malformed tails,
  and representative external fixtures. No whole-parser or universal speed
  claim from a narrow cohort. Native existing SHA/version is the reference.
- Keep a change only for measured workloads where it reduces cost without
  hiding errors, exhausting memory budgets or breaking existing behavior.
  Failing a hard correctness or ABI gate stops promotion regardless of speed.
  Prefer a simpler path when timing differences sit inside A/A noise.

References in this repository: [component ownership](../../../docs/Components.md)
and [existing reload guarantee](../../../docs/Guarantees.md). For serving a
general configuration query, do not bypass priority, schema/policy validation,
or provenance in the configuration layer.
