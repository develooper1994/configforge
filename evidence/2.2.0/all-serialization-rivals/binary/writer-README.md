# CBOR event-to-bytes comparison

Same pinned ConfigForge/libcbor as the CBOR reader comparison, Linux x86-64 GCC 14.2 Release, one executable. The identical prebuilt ordered key/integer event list feeds each writer; no input decoding, file I/O, or data generation is timed. Both emit an indefinite-length top-level map (ConfigForge's event encoder does not take a member count), definite ASCII keys and shortest integer widths. libcbor uses its native indefinite-map, string-start, unsigned integer, and break encoding primitives. The output buffers are equally sized.

18 byte-exact pairs across 24, 2,048 and 16,000 records and six shuffled seeds per size; 108 randomized first/warm timing observations, A/A same CF executable, equal hashes during timing. The median for large warm writes is **0.357 ms ConfigForge / 0.381 ms CF A/A / 0.130 ms libcbor**. Peak process RSS median 1580 / 1600 / 1590 KiB respectively; no clear memory difference. This is a flat integer/string-key event subset, not a general writer result.

Use the reader README's build commands, changing `rival.c`/`-o rival` to `writer.c`/`-o writer`. Then run `python3 writer_run.py`; raw observations are `writer_runs.csv`.
