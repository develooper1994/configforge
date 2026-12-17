# ConfigForge edit commands: combine and split

Status: proposed; these commands are not yet implemented. Keep the existing `configforge codec convert` syntax and behavior. Group file transformations under **Edit** in `configforge help`. Provide flat commands `configforge combine` and `configforge split` as the primary spelling. The help category is not a mandatory command prefix. Keep `configforge codec convert`; an optional flat `configforge convert` can dispatch to the same handler. If grouped spellings such as `configforge edit combine` are exposed, make them built-in aliases, not different implementations. Keep codec diagnostics and discovery (`check`, `detect`, `dump`, `formats`, `pairs`) where they are. Do not change the command layout or serialized output for existing users.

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

## Aliases (follow-up, independent of combine and split)

Supply built-in aliases and optionally user aliases managed with `configforge alias set|list|remove`. A user alias expands to a built-in command and a saved argument vector; invocation arguments follow those saved arguments. Example: `configforge alias set merge-local -- combine base.toml local.json --on-conflict last`, then `configforge merge-local --out app.yaml`. Keep aliases in user configuration only (never load them from a document being processed or from the current repository). Do not replace built-ins, execute shell snippets, or allow aliases to call other aliases in the first version. Do not let an expansion silently override conflicting singleton options.

## Nested data and embedded serializations

A structured value (a mapping or array inside another document) is distinct from text or bytes that themselves encode a document. Ordinary nested mappings are already merged and selected structurally; arrays remain ordered values, with no automatic element-by-element merging. A known embedded document (e.g. `/payload` is JSON text inside a TOML string) stays an opaque string by default. Do not guess that a string is a second format. A later explicit selector such as `--decode /payload=json` can parse that specific value, with the outer path and inner location in diagnostics and limits on decoded size, depth, and number of embedded documents. For an edited embedded document distinguish “write back as encoded text” from “promote to a structured value”; never switch that representation implicitly. A file that concatenates different formats without boundaries is neither case; it needs explicit framing or container metadata and is out of scope. Suggested v1: ship native nesting first; embedded decoding and user-defined aliases are separate follow-ups.

### Recursive embedded decoding: finite work, optional depth ceiling

The hard problem is knowing whether a string is intended as a document, not how many formats are nested. An ordinary string can coincidentally be valid INI, YAML or JSON. In the first embedded-decode iteration accept only explicit format rules, keyed by paths scoped to their containing document. A later version may recognize typed envelopes only when the user opts in. Never repeatedly guess formats from arbitrary strings. A JSON → XML → JSON → INI → YAML chain is possible only when each boundary is explicit and the required readers are available. No change to the default opaque interpretation.

Option names below are illustrative until the CLI contract is set:

- Default: decode and validate the outer document once using its selected codec. Ordinary nested objects and arrays are part of that same document. Do not sniff, scan, or validate scalar content as a possible embedded document; select this non-recursive path once before parsing, without per-value embedded-mode checks in the default hot loop. Depth counts additional document boundaries beyond that outer document, not ordinary tree depth.
- The default embedded depth is **N=0**: the outer document is parsed, no extra document boundaries are crossed. A separate explicit recursive opt-in without a numeric depth uses **N=1**. An explicit positive depth or `auto` also opts in; setting N=0 always remains outer-only. Keep the option names provisional until the CLI is implemented.
- Command visibility: before processing, the new `combine` and `split` emit one status line on stderr with their effective setting, including default mode (e.g. `embedded depth: N=0 (outer document only)`). For recursive mode, include the extra CPU/memory notice in the same line. For `auto`, print `N=auto` and the numeric hard upper bound from the embedded-document budget (each crossed boundary consumes one document slot). After a recursive run report the numeric maximum depth actually reached. No status lines on stdout or per scalar, and no new logging in the existing `codec convert` interface or library. Help and dry-run must explain what the depth counts. On budget/required-path failure give the stopping location and do not publish partial output.
- `--embedded-depth N`: process at most N nested embedded document layers. Beyond that limit leave unopened layers opaque; if the requested path requires crossing the limit, fail clearly instead of producing a misleading output.
- `--embedded-depth auto`: follow explicitly marked boundaries until the chain ends, without an additional user-specified depth limit. This is not unlimited work. Use an iterative worklist, with hard cumulative limits for decoded bytes, work/materialized data and embedded document count. Apply limits during processing; if a budget is reached, report the outer and inner path and fail before publishing output. Stop normally when no explicit boundary remains. Require forward progress if a wrapper or transform can otherwise yield the same fragment repeatedly.
- Keep parsing local and bounded. An embedded format never grants permission to fetch files, resolve external XML entities, or access the network. Preserve the envelope on write-back unless the user explicitly requests promotion to a native nested value.

Test an explicit five-format chain, depth 0/1/N and auto, plain strings that happen to resemble supported formats, invalid inner data, unsupported readers, budget exhaustion and unchanged destinations for failures. Assert zero probes of embedded content in default mode and benchmark default small/large/wide input against the existing outer-only implementation. Assert that every new CLI invocation reports its effective N once before processing, recursive mode reports its observed maximum depth, and machine-readable stdout and legacy convert behavior remain unchanged.

## Common implementation and acceptance

Reuse codec reader/writer dispatch and convert's format capability checks, not the CLI parser or runtime resolver precedence. Implement document operations behind separate callable functions and test them without a subprocess; add CLI integration tests for paths, flags and stdout/stderr. Validate all split destinations and output representations before publication. Stage writes in temporary files; explicitly document that replacing multiple files is not a filesystem-wide atomic transaction. Avoid overwriting existing files without an explicit option. Do not promise comment, whitespace or source-file round trips. These are operations on typed values, not on the bytes of an archive.

1. Add flat dispatch and grouped help without breaking existing convert invocations.
2. Implement combine and exercise same-key equality, all three conflict policies, nested tables, type mismatch, malformed input, unavailable writer, output conversion loss and unchanged destination on failure.
3. Implement split and exercise per-output format, unselected/rest, same-format default, missing and overlapping paths, destination failures, and `split → combine` equality on a representable tree. Use current test suites and check peak memory on large inputs before release.
