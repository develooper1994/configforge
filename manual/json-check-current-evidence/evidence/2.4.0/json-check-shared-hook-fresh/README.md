# Shared JSON projection: current codec-check measurements

Results for the exact [#258](https://github.com/develooper1994/configforge/pull/258)
checkout `c95af2dba4f9eef75a8bef887bf93727e0f33df6`. OFF and ON are
identical source/Release configuration except
`CF_CODEC_VALIDATION_ONLY_EXPERIMENT`. The separate JSON modes flag is OFF
for both binaries. GCC 14.2, Linux x86-64, Intel Xeon Platinum 8573C;
single logical CPU affinity, warm filesystem, fresh process per trial.

```sh
for mode in off on; do
  cmake -S . -B "$mode" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCF_CODEC_VALIDATION_ONLY_EXPERIMENT="$mode"
  cmake --build "$mode" --target configforge_codec codec_pairs
  ctest --test-dir "$mode" -R '^codec\.' --output-on-failure
done
cc -O2 bench/json-check-pilot/measure.c -o measure
python3 /path/to/measure-shared-hook.py off/tools/bin/configforge-codec \
  on/tools/bin/configforge-codec measure /tmp/trials.csv
```

Both local builds passed 11/11 codec checks and 361 exact status/stdout/stderr
pairs, including ignored bad escapes and UTF-8 precedence. Native
[CI](https://github.com/develooper1994/configforge/actions/runs/49923035908)
actually enabled the option and ran `codec.check` on Linux x86-64, Linux
ARM64, macOS and Windows; performance here is Linux x86-64 only.

230 seeded inputs, 23 shuffled triples per cohort and seed, 690
[observations](trials.csv). Each timed fixture has equal outputs on
both builds; A/A repeats the same OFF executable. CPU medians in ms:

| Cohort | 538291 OFF | A/A | ON | 1139342 OFF | A/A | ON |
|---|---:|---:|---:|---:|---:|---:|
| plain | 2.564 | 3.267 | 2.547 | 2.895 | 2.840 | 2.702 |
| escaped | 39.537 | 36.188 | 18.225 | 39.692 | 35.868 | 18.037 |
| mixed | 4.700 | 4.105 | 3.960 | 4.447 | 4.302 | 3.983 |
| numbers | 3.480 | 3.356 | 3.559 | 2.992 | 2.816 | 2.933 |
| tiny | 1.152 | 1.410 | 1.240 | 1.093 | 1.115 | 1.037 |

For escaped strings, both samples show about 54% less CPU despite visible
A/A variation, and median peak RSS is 3,328 → 2,560 KiB using the native
`wait4` launcher. Plain and mixed also show lower peak RSS in these
samples, but their CPU result is not compelling against A/A variability.
Numbers and small-file batches show no reliable CPU or RSS win. Do not
generalize to full parsing, decoding, conversion or all platforms.

ELF text 239,504 → 239,920 B, data/BSS unchanged. This remains a
planned 2.4 P-3 experiment, not a default or merge recommendation.
No timing or CI result is transferred to a different source revision.

```text
e2973511be7e3ec2f2f728c75b498d219d3aee5baf71807c575ddb05ec0f769c  off/tools/bin/configforge-codec
437941c35371b60288df258df56141ed900fdd72525e10122f2d3470203d4024  on/tools/bin/configforge-codec
```
