# ConfigForge edit commands: combine and split

Status: `combine` and `split` are built (2.4.0, [D-257](../decisions/D-257.md)), and `patch` and the aliases (2.5.0, [D-260](../decisions/D-260.md), [D-261](../decisions/D-261.md)); `select`, `redact` ([D-267](../decisions/D-267.md)) and documents in texts ([D-268](../decisions/D-268.md)) follow in 2.6.0. Where this page and a decision differ, the decision is what was built. Keep the existing `configforge codec convert` syntax and behavior. Group file transformations under **Edit** in `configforge help`. Provide flat commands `configforge combine` and `configforge split` as the primary spelling. The help category is not a mandatory command prefix. Keep `configforge codec convert`; an optional flat `configforge convert` can dispatch to the same handler. If grouped spellings such as `configforge edit combine` are exposed, make them built-in aliases, not different implementations. Keep codec diagnostics and discovery (`check`, `detect`, `dump`, `formats`, `pairs`) where they are. Do not change the command layout or serialized output for existing users.

## Scope and proposed release sequence

The [implementation cards](../plan/C-edit.md) and [generated project index](../Plan.md) track these units. This is a release plan, not a release date or an existing milestone change. The existing [version table](../Maintaining.md#versions) assigns file-write foundations to 2.2.0, Go/.NET and distribution work to 2.3.0, and measured performance to 2.4.0. Keep these commitments. If an optional Edit slice is not ready at a cutoff, move the slice rather than holding an established release.

| Target | Includes | When to proceed |
| --- | --- | --- |
| **2.2.0** | Keep the existing release scope unchanged. No Edit implementation is required for this release. | Prepare this design independently. Start the optional implementation only after the tag. |
| **2.3.0 candidate** | First build the shared path and preview layer (C-40). Then the first public Edit slice: flat `combine` and `split`, help grouped under Edit, one shared `--dry-run`. Keep `codec convert` and optionally add flat `convert` using the same handler. Existing diagnostic commands stay put. Outer document only: effective embedded depth N=0, shown once on stderr by the new commands. No recursive flags, user aliases, auto mode or embedded detection. | Land combine first, then split; publish only after mixed-format, portability, no-partial-write and round-trip checks. If late, move the whole optional slice to the next feature release. |
| **2.4.0** | Preserve the existing performance scope. Profile Edit if it has shipped: throughput, peak memory and staging I/O on small/many and large files. No extra semantics are needed to ship this release. | After the CLI behavior settles, measure real end-to-end paths and confirm the baseline conversion does not regress. |
| **2.5.0 target** | `patch` first (set/remove/move), followed by non-shell user alias management. `select` can be a profile of split/projection and `redact` a profile of patch; add separate commands only if use warrants. | After stable path semantics and preview behavior; keep each change independently testable. |
| **2.6.0 or later, conditional** | Explicit embedded decoding shared by convert/combine/split, if a real workflow shows a need. Show effective N with every new Edit invocation, warn once on recursive opt-in, report actual depth and resource limits. Optional auto-depth still follows only marked boundaries. | Start with one real example and one embedded boundary; validate preserved envelopes, explicit promotion, bounded traversal and no extra scanning in the outer-only path before considering deeper chains. Not a release blocker. |

### Visible work, no hidden operations

For the first public slice, show the effective policy once on stderr (`embedded depth: N=0 (outer document only)`). This is just a status line, not a probe. No per-value detection. `--dry-run` reports chosen paths, conflicts and winners, target formats, destinations and remaining fields, without writing files or printing raw values by default. Keep normal data output on stdout. In the library there is no implicit CLI logging. The existing `codec convert` interface remains unchanged. A path inside a text value, such as `/payload/port` when `payload` contains JSON text, fails explicitly in the first public slice.

## Combine

```sh
configforge combine base.toml local.json --out app.yaml --on-conflict error
configforge combine base.toml local.json --out app.yaml --on-conflict last
```

Decode each input with the existing format detection and readers. The explicit `--to` selects the output format; otherwise infer it from the output path, not from the first input. Deep-merge mappings by key. At the same path, equal **typed** values coalesce without warning (including recursively equal mappings and equal ordered arrays). Do not confuse a numeric value with a string containing the same digits. Compare arrays as whole ordered values; do not concatenate by default. A mapping/scalar mismatch also conflicts.

- `error` (default): report each conflicting path and the source files/locations, and leave the output untouched. Do not include actual values in diagnostics by default.
- `first`: the first value in command-line order wins at conflicts.
- `last`: the last value in command-line order wins at conflicts.
- Report the selected policy and resolution paths on `--dry-run`. No interactive prompt: behavior stays reproducible in scripts. A later per-path rule can override the global policy if real workflows need it.

Keep deterministic key order (first introduction determines position, replacement does not move the key). Reuse codec output capability and loss checking from convert; writing an unrepresentable value is an error, not a successful partial merge.

## Split

```sh
configforge split app.yaml --part /server=server.toml --part /logging=logging.json --rest rest.yaml --dry-run
```

Repeat `--part` for explicit paths; select and preserve the entire subtree. Resolve output format per part: explicit per-part format, then known output extension, then input format when there is no extension. Unknown extensions are errors unless explicitly overridden. Preserve the selected key within its output by default so a later combine can rebuild the same value tree; do not silently unwrap it. Missing paths, overlapping selections, duplicate output destinations and input/output path collisions fail in the initial version. Unselected data must go to `--rest` or cause a failure; deliberate discarding can be introduced separately. No glob, splitting by line, or query language in the first version.

## Configuration sources are not document formats

The first Edit slice reads and writes explicit files through the codec layer. A codec that only reads, such as XML or Properties in the current guide, can be an input if enabled, not an output. An explicit file transformation is not the same as writing back whichever source won in a resolved configuration.

The core [sources and precedence](../Guide.md#4-sources-and-precedence) can read a configured set of sources including files, CLI, environment, memory, SQLite, registry and preferences. The supplied persistent write target through `cf_write` and `cf_edit` is SQLite, when enabled and explicitly granted. The source vtable allows a custom backend to implement writes; this is support for extension, not a guarantee that every reader can write. Process input, compiled defaults, externally managed credentials, or replayed snapshots must not be turned into writable targets by an Edit command.

For a later source-aware adapter, keep the same plan/preview contract but distinguish **read a named source**, **resolve effective values across sources**, and **apply to one explicitly named writable target**. Never infer a write target from the winning provider. Use the source's write capability, an explicit grant and the configuration contract/policy before attempting a write. Preview shows the target, its affected keys and whether higher-precedence sources still shadow them. First adapter to consider: the existing SQLite writer via `cf_edit`; a dedicated override file is another explicit destination. Do not promise atomic edits across backends. Preserve direct document transformations as a separate mode and keep source-aware writeback out of the first public slice.

## Aliases (follow-up, independent of combine and split)

Supply built-in aliases and optionally user aliases managed with `configforge alias set|list|remove`. A user alias expands to a built-in command and a saved argument vector; invocation arguments follow those saved arguments. Example: `configforge alias set merge-local -- combine base.toml local.json --on-conflict last`, then `configforge merge-local --out app.yaml`. Keep aliases in user configuration only (never load them from a document being processed or from the current repository). Do not replace built-ins, execute shell snippets, or allow aliases to call other aliases in the first version. Do not let an expansion silently override conflicting singleton options.

## Nested data and embedded serializations

A structured value (a mapping or array inside another document) is distinct from text or bytes that themselves encode a document. Ordinary nested mappings are already merged and selected structurally; arrays remain ordered values, with no automatic element-by-element merging. A known embedded document (e.g. `/payload` is JSON text inside a TOML string) stays an opaque string by default. Do not guess that a string is a second format. A later explicit selector such as `--decode /payload=json` can parse that specific value, with the outer path and inner location in diagnostics and limits on decoded size, depth, and number of embedded documents. For an edited embedded document distinguish “write back as encoded text” from “promote to a structured value”; never switch that representation implicitly. A file that concatenates different formats without boundaries is neither case; it needs explicit framing or container metadata and is out of scope. Suggested v1: ship native nesting first; embedded decoding and user-defined aliases are separate follow-ups.

### Recursive embedded decoding: finite work, optional depth ceiling

The hard problem is knowing whether a string is intended as a document, not how many formats are nested. An ordinary string can coincidentally be valid INI, YAML or JSON. In the first embedded-decode iteration accept only explicit format rules, keyed by paths scoped to their containing document. A later version may recognize typed envelopes only when the user opts in. Never repeatedly guess formats from arbitrary strings. A JSON → XML → JSON → INI → YAML chain is possible only when each boundary is explicit and the required readers are available. No change to the default opaque interpretation.

These options are illustrative for the conditional follow-on only, and are not accepted in the first public Edit slice:

- Default: decode and validate the outer document once using its selected codec. Ordinary nested objects and arrays are part of that same document. Do not sniff, scan, or validate scalar content as a possible embedded document; select this non-recursive path once before parsing, without per-value embedded-mode checks in the default hot loop. Depth counts additional document boundaries beyond that outer document, not ordinary tree depth.
- The default embedded depth is **N=0**: the outer document is parsed, no extra document boundaries are crossed. A separate explicit recursive opt-in without a numeric depth uses **N=1**. An explicit positive depth or `auto` also opts in; setting N=0 always remains outer-only. Keep the option names provisional until the CLI is implemented.
- Command visibility: before processing, the new `combine` and `split` emit one status line on stderr with their effective setting, including default mode (e.g. `embedded depth: N=0 (outer document only)`). For recursive mode, include the extra CPU/memory notice in the same line. For `auto`, print `N=auto` and the numeric hard upper bound from the embedded-document budget (each crossed boundary consumes one document slot). After a recursive run report the numeric maximum depth actually reached. No status lines on stdout or per scalar, and no new logging in the existing `codec convert` interface or library. Help and dry-run must explain what the depth counts. On budget/required-path failure give the stopping location and do not publish partial output.
- `--embedded-depth N`: process at most N nested embedded document layers. Beyond that limit leave unopened layers opaque; if the requested path requires crossing the limit, fail clearly instead of producing a misleading output.
- `--embedded-depth auto`: follow explicitly marked boundaries until the chain ends, without an additional user-specified depth limit. This is not unlimited work. Use an iterative worklist, with hard cumulative limits for decoded bytes, work/materialized data and embedded document count. Apply limits during processing; if a budget is reached, report the outer and inner path and fail before publishing output. Stop normally when no explicit boundary remains. Require forward progress if a wrapper or transform can otherwise yield the same fragment repeatedly.
- Keep parsing local and bounded. An embedded format never grants permission to fetch files, resolve external XML entities, or access the network. Preserve the envelope on write-back unless the user explicitly requests promotion to a native nested value.

Test an explicit five-format chain, depth 0/1/N and auto, plain strings that happen to resemble supported formats, invalid inner data, unsupported readers, budget exhaustion and unchanged destinations for failures. Assert zero probes of embedded content in default mode and benchmark default small/large/wide input against the existing outer-only implementation. Assert that every new CLI invocation reports its effective N once before processing, recursive mode reports its observed maximum depth, and machine-readable stdout and legacy convert behavior remain unchanged.

## Deferred notes: semantic equality and conversions

These are design and test notes; do not change existing conversion behavior or add codec dialects from this section alone.

- Keep source conflicts separate from target representability. An explicit source precedence such as `--on-conflict last` never grants permission to drop or coerce values on output. For new Edit output, reject loss by default and leave the destination untouched; preserve the legacy `codec convert` contract and its `--strict` option.
- Null, absent key, empty text, empty array and empty mapping are distinct. A portable output format does not have to express every value supported by the internal model. In particular, TOML has no native null; an INI text value containing `null` must not silently become a typed null. Stringifying or omitting is a different operation, opt-in only, and should identify the affected path. Do not add a nonstandard syntax to an existing named codec. A distinct opt-in dialect would need a demonstrated use case, an explicit name, and reader/writer compatibility tests.
- Define typed equality for combine independently from textual equality: keep string, integer, real and boolean distinctions; decide exactness for large integers/floats rather than silently rounding. Treat date/time, timezone, non-finite values, binary payloads and special tags as format-specific cases with documented loss rules. Use target-codec capability checks and actual preflight where representability depends on the value.
- Treat a literal dotted key and a nested path as different unless the source format explicitly defines that mapping. Do not silently case-fold. Distinguish duplicate keys inside one input, governed by that codec, from conflicts between different input documents.
- Preserve array order; do not implicitly append, flatten, or deduplicate array members. Separate parsed values from comments, quoting style, key order and formatting; value equality does not promise byte equality. YAML aliases/tags and XML attributes and ordered content are not generic unordered maps.
- When an explicit conversion policy is eventually added, preview the paths and transformations before writing; use non-sensitive diagnostics. Test null/absence/empty distinctions, numeric precision and boundary values, keys with literal dots, ordering and duplicate behavior, unsupported structures and a byte-identical destination on refusal.

## Follow-on Edit operations

- **Patch**: a typed list of ordered set/remove/move operations on explicit paths; evaluate all operations and output representability before replacing the destination. On an invalid operation, expose its index and path and leave the destination unchanged. No implicit execution or shell expansion. The preview shares path/conflict/format reporting with combine/split and avoids printing sensitive values by default. Do not promise byte-for-byte comment preservation; distinguish value editing from layout-preserving edits already planned in Wave 6.
- **Select**: reuse the split path engine to keep chosen paths in one output. Do not introduce a query language or hidden recursive selection. Initially this need not be a distinct command.
- **Redact**: reuse patch to omit or replace explicitly selected values in a new copy. Do not silently infer secret fields, overwrite the source, or print the removed values in preview and errors. Treat a requested redaction path that does not exist as an error, not as successful sanitization. Separate command only if workflows warrant it.

### Future embedded operations share one policy

- **Convert** changes the outer format by default. Opt-in may validate an embedded value, re-encode it as text, or promote it into an ordinary mapping/array; these are distinct choices.
- **Combine** compares raw typed values by default, including embedded text. With explicit per-path decode, compare typed inner contents; whitespace-only differences are not conflicts if the format treats them as insignificant. Apply the same conflict policy to real differences. When output envelopes differ, request an explicit target representation instead of guessing.
- **Split** moves an entire embedded text value without decoding it. To extract an inner path, require the explicit boundary and format. Preview says which envelope is opened, where the selected value goes, and what remains. Retain unopened text verbatim as a value, subject to the target format's representability.

## Common implementation and acceptance

Reuse codec reader/writer dispatch and convert's format capability checks, not the CLI parser or runtime resolver precedence. Implement document operations behind separate callable functions and test them without a subprocess; add CLI integration tests for paths, flags and stdout/stderr. Validate all split destinations and output representations before publication. Stage writes in temporary files; explicitly document that replacing multiple files is not a filesystem-wide atomic transaction. Avoid overwriting existing files without an explicit option. Do not promise comment, whitespace or source-file round trips. These are operations on typed values, not on the bytes of an archive.

1. Add flat dispatch, grouped help and shared outer-only preview without breaking existing convert invocations.
2. Implement combine and exercise same-key equality, all three conflict policies, nested tables, type mismatch, malformed input, unavailable writer, output conversion loss and unchanged destination on failure.
3. Implement split and exercise per-output format, unselected/rest, same-format default, missing and overlapping paths, destination failures, and `split → combine` equality on a representable tree. Use current test suites and check peak memory on large inputs before release.
