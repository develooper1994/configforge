This branch holds the numbers of the benchmark's comparison with other libraries (D-111).
The `runs/` directory is written only by CI (.github/workflows/bench.yml): one file a run, never edited.
A file is `runs/<year>/<time>-<sha7>-<kind>.json`, the schema is in scripts/bench/run.py, and docs/Performance.md draws it.

Historical, manually collected benchmark evidence is indexed in [manual/README.md](manual/README.md).
