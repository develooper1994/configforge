# Four strict-JSON reading modes (opt-in lab)

This runner keeps four independent baselines: `dom` builds a full sample tree,
`sax` consumes decoder events without a tree, `select` validates the entire
document while skipping materialization of unselected strings, and `index`
validates the document and stores a numeric byte range in a private immutable
copy. Every invocation returns the same answer for `server.port`. The
implementation does not change the application's public API or select a
different reader by default. The DOM sink is a bench reference, not a new SDK.

```sh
cmake -S . -B build-json-modes -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_SHARED_LIBS=OFF -DCF_WITH_JSON=ON -DCF_BUILD_JSON_MODE_PILOT=ON \
  -DCF_BUILD_TESTING=ON
cmake --build build-json-modes --config Release --target cf_json_modes
ctest --test-dir build-json-modes -C Release -R '^bench.json_modes.contract$' \
  --output-on-failure
# Run one mode: cf_json_modes dom|sax|select|index INPUT.json
```

The CTest contract suite uses Python 3.8+ and needs no external dependencies.
It checks both the expected result and across-mode parity, including exact
Code/Reason/Offset/Line/Column/Message for invalid input. Numeric values use
ConfigForge's fixed-width conversion even on LLP64. If selected input is absent
or not an integer, index does not create a snapshot. An indexed successful
integer still pays full validation plus the snapshot write; subsequent reads
are timed separately. This is an access-size experiment, not a promise about
physical disk reads. No arbitrary or persisted offsets are accepted.

Publish a single comparison after the hybrid candidates are ready. Use identical
requested values, validation guarantees and ownership. Report setup, positive
and negative queries, refresh, peak/retained memory, and CPU separately. Do not
privilege the mode that pays setup outside the timed phase.

## Opt-in automatic choice

This is a one-time dispatch based on the requested result, not a hybrid.
Use **auto-events** for the existing event stream, **auto-tree** for DOM,
**auto-fields** for strict projection, and **auto-ranges** when validated
ranges are explicitly needed. All successful paths perform complete
validation. The range experiment requires an owned snapshot within its
256 KiB experimental backing allowance; it refuses rather than returning
a different result when that allowance is exceeded. There is no heuristic
based on document length or repeat count, and no change to the encoder.

The native runner retains the four explicit choices. The auto contract
tests compare outputs and diagnostics with those explicit choices.
A tested decision table covers the equivalent fallback to an event sink
if projection is unavailable and refuses non-equivalent fallbacks.
The selector is benchmark-only and OFF by default.

[Combined mode comparison and raw trials](https://github.com/develooper1994/configforge/blob/946fbd50ee71cfcec4ab449a02723a9ce64e49b9/evidence/2.2.0/json-modes-comparison/README.md)
