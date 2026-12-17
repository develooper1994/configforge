# ConfigForge edit commands: combine and split

Status: proposed; these commands are not yet implemented. Keep the existing `configforge codec convert` syntax and behavior. Add an `edit` command group for file transformations, with `edit convert` as an alias to the same implementation. Keep codec diagnostics and discovery (`check`, `detect`, `dump`, `formats`, `pairs`) where they are. Do not change the command layout or serialized output for existing users.

## Combine

```sh
configforge edit combine base.toml local.json --out app.yaml --on-conflict error
configforge edit combine base.toml local.json --out app.yaml --on-conflict last
```

Decode each input with the existing format detection and readers. The explicit `--to` selects the output format; otherwise infer it from the output path, not from the first input. Deep-merge mappings by key. At the same path, equal **typed** values coalesce without warning (including recursively equal mappings and equal ordered arrays). Do not confuse a numeric value with a string containing the same digits. Compare arrays as whole ordered values; do not concatenate by default. A mapping/scalar mismatch also conflicts.

- `error` (default): report each conflicting path and the source files/locations, and leave the output untouched. Do not include actual values in diagnostics by default.
- `first`: the first value in command-line order wins at conflicts.
- `last`: the last value in command-line order wins at conflicts.
- Report the selected policy and resolution paths on `--dry-run`. No interactive prompt: behavior stays reproducible in scripts. A later per-path rule can override the global policy if real workflows need it.

Keep deterministic key order (first introduction determines position, replacement does not move the key). Reuse codec output capability and loss checking from convert; writing an unrepresentable value is an error, not a successful partial merge.

## Split

```sh
configforge edit split app.yaml --part /server=server.toml --part /logging=logging.json --rest rest.yaml --dry-run
```

Repeat `--part` for explicit paths; select and preserve the entire subtree. Resolve output format per part: explicit per-part format, then known output extension, then input format when there is no extension. Unknown extensions are errors unless explicitly overridden. Preserve the selected key within its output by default so a later combine can rebuild the same value tree; do not silently unwrap it. Missing paths, overlapping selections, duplicate output destinations and input/output path collisions fail in the initial version. Unselected data must go to `--rest` or cause a failure; deliberate discarding can be introduced separately. No glob, splitting by line, or query language in the first version.

## Common implementation and acceptance

Reuse codec reader/writer dispatch and convert's format capability checks, not the CLI parser or runtime resolver precedence. Implement document operations behind separate callable functions and test them without a subprocess; add CLI integration tests for paths, flags and stdout/stderr. Validate all split destinations and output representations before publication. Stage writes in temporary files; explicitly document that replacing multiple files is not a filesystem-wide atomic transaction. Avoid overwriting existing files without an explicit option. Do not promise comment, whitespace or source-file round trips. These are operations on typed values, not on the bytes of an archive.

1. Add dispatch and alias without breaking existing convert invocations.
2. Implement combine and exercise same-key equality, all three conflict policies, nested tables, type mismatch, malformed input, unavailable writer, output conversion loss and unchanged destination on failure.
3. Implement split and exercise per-output format, unselected/rest, same-format default, missing and overlapping paths, destination failures, and `split → combine` equality on a representable tree. Use current test suites and check peak memory on large inputs before release.
