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
