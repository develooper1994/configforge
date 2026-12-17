# YAML native event writer comparison

This is the encode companion to the [YAML read modes](../../yaml-mode-rivals/README.md). Exact same ConfigForge builtin, LibYAML and libfyaml source pins, GCC 14.2 x86-64 AMD EPYC 9V74 Linux Release. Full ordered flat string mappings (24, 2,048 and 16,000 entries), independently seeded, shuffled, plain / escaped values. From the same already-owned key/value inputs, send native writer events and write to equal-capacity bounded memory sinks. No parsing, tree construction, data generation or file I/O in the timer. Snapshot buys identical result task, not a native tree serializer comparison. Configuration styles match block maps and string values, no width wrapping; semantic equivalence is established by decoding each writer's result through all three readers.

324 exact cross-reader roundtrips, 288 shuffled timing observations with ConfigForge A/A, first vs warm, CPU and wall per output, VmHWM and bytes. Large escaped warm CPU (ms): **7.587 / 7.780 / 6.334 / 48.482** (ConfigForge / A/A / LibYAML / libfyaml). Peak RSS **4,520 / 4,514 / 4,572 / 12,246 KiB**. The median output is 1,087,725 bytes for all three writers; byte count alone is not a byte-identity claim. Not a nested, alias, tag or general YAML throughput claim.

Follow the linked reader setup to build `rival-aligned`. Put `yaml_write.c` and `run_write.py` beside it and add the directory containing the reader's `rival.c` as an include directory. With equivalent relative paths to the prior setup:

```sh
inc=$(find cf/lib -type d -name include -printf '-I%p ')
gcc -O3 -Wall -Wextra -Werror -std=c11 $inc -Icb/generated -Ifyd/include -Ily/include \
  -I/path/to/yaml-mode-rivals yaml_write.c cb/libconfigforge_serialize.a \
  fyd/lib/libfyaml.a ly/lib/libyaml.a -pthread -lm -o yaml-write
python3 run_write.py
```

`yaml-write.csv` contains all measured rows.
