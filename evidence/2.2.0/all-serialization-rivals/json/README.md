# Strict JSON and JSON5 common-subset rival benchmark

ConfigForge standalone static serialization at `fa61db90a2570d1f5e19fc2675ccdb3b9fd55313`, RapidJSON at `297637bc0a0f00dc504dbc1a47ebdaa577f8ae19`. Linux x86-64 AMD EPYC 9V74, GCC/G++ 14.2, Release -O3. All same executable, same input bytes and full document parse. RapidJSON uses strict UTF-8 validation in both modes. For JSON5 add comments and trailing commas to a subset that RapidJSON explicitly enables: not a full JSON5 claim, and no timing of relaxed features not common to both. Only flat objects with string values, including an escaped-Unicode case. This does not rank nested values, alternative number implementations, writers or general JSON5 source compatibility.

Four matched output contracts: visit all pairs (SAX), build retained flat object then visit all pairs (ConfigForge owned rows vs RapidJSON native DOM), parse and emit one requested field (common filter), parse/build/sort shared owned index then look up one result. No specialized cfg/rival native index API or repeated-lookup timing. For each format: 36 documents over 3 sizes, 2 styles, 6 seeds; 288 exact byte outputs, 8 late invalid refusals and 4 duplicate preservation checks. All timed rows verify output digest. 864 timing observations per format include same-binary A/A, first versus warmed timing, randomized order, CPU, wall and VmHWM. Each file read happens before the timed parse; first parse is not OS cold cache. Median large escaped warm CPU ms / peak RSS KiB (CF vs RapidJSON):

| Format | SAX | DOM | Select | Index + one |
|--|--|--|--|--|
| JSON CPU | 6.013 / 2.807 | 7.729 / 3.745 | 5.361 / 1.772 | 9.156 / 5.751 |
| JSON RSS | 3138 / 3024 | 4864 / 5356 | 3118 / 3024 | 5442 / 5294 |
| JSON5 subset CPU | 5.738 / 3.021 | 6.891 / 3.617 | 4.739 / 2.021 | 8.586 / 5.812 |
| JSON5 subset RSS | 3168 / 3022 | 4904 / 5356 | 3118 / 3024 | 5436 / 5294 |

## Reproduce
Use exact ConfigForge checkout as `cf`, exact RapidJSON checkout as `rj`.

```sh
cmake -S cf/lib/serialize -B cb -G Ninja -DCMAKE_BUILD_TYPE=Release -DCF_YAML_BACKEND=builtin
cmake --build cb --target configforge_serialize
inc=$(find cf/lib -type d -name include -printf '-I%p ')
g++ -O3 -std=gnu++20 $inc -Icb/generated -Irj/include rival.cpp cb/libconfigforge_serialize.a -lm -o rival-aligned
FORMAT=json python3 run.py
FORMAT=json5 python3 run.py
```

## Native JSON5 DOM: yyjson

A separate cohort compares the same retained-object-and-visit mode with [yyjson 0.13.0](https://github.com/ibireme/yyjson/tree/6447536015f3d600f3d65323b10976103b337ca7), using its native `YYJSON_READ_JSON5` flag. Every timed document contains bare keys, single-quoted strings, a block comment and trailing comma; escaped cases include tab, Unicode and quoted punctuation. Only flat string mappings; no claim covering the whole grammar, especially non-string types or nested structures. This is not the RapidJSON compatibility cohort. All 72 expected transcripts exact, plus two late-invalid rejections and two duplicate-order checks. 216 timed samples including same-binary CF A/A and first/warm. Same speed/memory method.

| Large warm DOM | CF CPU ms | CF A/A CPU ms | yyjson CPU ms | CF peak KiB | yyjson peak KiB |
|--|--:|--:|--:|--:|--:|
| Plain strings | 6.098 | 6.324 | 1.813 | 3804 | 3608 |
| Escaped strings | 8.149 | 8.178 | 2.070 | 4050 | 3954 |

Native event/field/index counterparts not timed here. The native DOM benchmark includes full decode, retained mapping ownership, normalized input-order visit and cleanup. Reproduce using the previously built ConfigForge archive and exact yyjson checkout in `yy`:

```sh
inc=$(find cf/lib -type d -name include -printf '-I%p ')
gcc -O3 -std=c11 -Iyy/src -c yy/src/yyjson.c -o yyjson.o
g++ -O3 -std=gnu++20 $inc -Icb/generated -Iyy/src json5-native.cpp yyjson.o cb/libconfigforge_serialize.a -lm -o json5-native
python3 json5-native.py
```
