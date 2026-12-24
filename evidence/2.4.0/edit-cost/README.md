# What combine and split cost beside convert (C-43)

`samples.json` holds every sample of the table in
[docs/Performance.md](../../../docs/Performance.md#combine-and-split), its
machine and its seed; made by

```sh
python3 scripts/bench/edit_cost.py --bin <release build>/tools/bin --runs 25 --json samples.json
```

GCC 13.3.0, Release, the default options. Each command's output is read back
and compared with the document it must be before a figure is taken; the runs of
a round are shuffled, and `convert` is there twice as the control. No
temporary file is made besides the one each output is replaced through, which
is as large as that output.
