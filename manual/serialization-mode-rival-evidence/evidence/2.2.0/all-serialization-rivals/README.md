# ConfigForge serialization: mode-for-mode rival matrix

Snapshot: ConfigForge `fa61db90a2570d1f5e19fc2675ccdb3b9fd55313` (#292), Linux x86-64 AMD EPYC 9V74, Release GCC/G++ 14.2. The project contains eight named codecs at this snapshot, plus caller-described TLV. This is a report for **all nine families**, with explicit no-result cells, not a claim that every library implements every mode. No production changes.

| Format | Rival / exact setup | Full event visit | Full owned tree and visit | One field after full validation | Build sorted index + one lookup | Event encoder |
|---|---|---|---|---|---|---|
| JSON | [RapidJSON, pinned revision](json/README.md) | measured | measured | measured, common consumer | measured, common consumer | [measured, both bounded](json/writer-bounded.md) |
| JSON5 | [RapidJSON common grammar; yyjson 0.13.0 broader native JSON5 DOM](json/README.md) | common grammar only | both comparisons | common grammar only | common grammar only | same strict JSON emitter as JSON; not counted twice |
| YAML | [LibYAML 0.2.5 and libfyaml 0.9.6](../yaml-mode-rivals/README.md) | measured | measured | measured, common consumer | measured, common consumer | [measured](yaml/README.md) |
| TOML | [tomlc17](config/README.md), [toml++ 3.5.1](config/tomlpp_README.md) | no equivalent rival event API timed | measured | no equivalent timed | no equivalent timed | not measured |
| INI | [inih, common dialect](config/README.md) | measured | measured, shared materializer | measured, common consumer | measured, common consumer | no inih writer |
| XML | [libxml2 2.9.14; direct Expat 2.9.0 backend control](text/README.md) | forward visit | measured, shared flat materializer | measured, common consumer | measured, common consumer | ConfigForge codec read-only |
| Java Properties | [OpenJDK 21 Properties.load(Reader)](text/README.md) | not equivalent | measured, sorted map + visit | not equivalent | not equivalent | ConfigForge codec read-only |
| CBOR | [libcbor 0.14.0](binary/README.md) | measured | measured | measured, common consumer | measured, common consumer | [measured, byte exact](binary/writer-README.md) |
| TLV LE / BE | [caller-described fixed layouts](binary/README.md) | no verified equivalent published rival | same | same | same | ConfigForge codec read-only |

CSV, BSON and MessagePack are not native codecs in this snapshot. Dotenv, SQLite and the ConfigForge image use other APIs. Codec composition is a dispatch wrapper, not a wire format. The automatic mode chooses a contract above; it is not an additional parser. No rival is ranked against an unrelated hybrid, or against a different wire layout. Internal TLV contracts and byte order were already checked in #292 ([mode pilot](https://github.com/develooper1994/configforge/tree/fa61db90a2570d1f5e19fc2675ccdb3b9fd55313/bench/format_modes)); that is not a rival performance result.

## What the measurements show

Each line compares **within one format, fixture family and output contract**; times are warmed median process CPU per document. Fixture sizes differ across pilots, so never rank formats by these numbers.

- **JSON:** RapidJSON has lower CPU in all four read modes on the tested large escaped object (SAX 2.81 vs ConfigForge 6.01 ms). ConfigForge DOM peak RSS was lower (4,864 vs 5,356 KiB). Pretty JSON event output to matching bounded sinks: 6.66 vs 0.83 ms (ConfigForge / RapidJSON).
- **JSON5:** on the broader tested grammar, native yyjson DOM 2.07 vs ConfigForge 8.15 ms. A RapidJSON shared-subset result is not a full JSON5 counterpart.
- **YAML:** ConfigForge won the large escaped CPU cases, but its SAX process peak RSS was higher. Large plain SAX vs libfyaml was within measured noise. With identical event-writing work, LibYAML beat ConfigForge on the large escaped fixture (6.33 vs 7.59 ms).
- **CBOR:** on the large definite flat map, libcbor SAX 0.40 vs ConfigForge 0.69 ms. ConfigForge complete materialization 1.09 vs libcbor 2.77 ms. Native libcbor event-to-byte output 0.13 vs ConfigForge 0.36 ms, same encoded bytes.
- **TOML / INI:** canonical full TOML materialization on 10k plain keys: 6.05 ms ConfigForge, 7.08 toml++, 144.76 tomlc17. Keep the toml++ comparison in view; wide-object behavior is not a general tomlc17 ranking. On the 10k INI case, ConfigForge SAX 1.23 vs inih 3.55 ms, with slightly higher process peak RSS.
- **XML / Properties:** ConfigForge did not lead XML: the independent libxml2 forward reader took 1.81 vs 3.00 ms for complete visitation of the escaped 2,048-child fixture. The direct Expat baseline shares ConfigForge's backend, so is not an independent parser. Properties sorted map + visit: 0.94 vs OpenJDK 6.83 ms; JVM startup/compiler/JIT residency make its RSS a process result, not a parser-only comparison.

## Interpretation and reproducibility

Every published rank first checked an independent expected output on a bounded shared corpus, or encoder round-trip to the same key/value stream. Unsupported dialect rules, source positions and cross-library diagnostic text are not declared equal. Most cases are flat and focus on decoded strings; CBOR uses flat integers. The raw files preserve timing phases, input sizes, seeds and result checks to the extent noted in each method. CPU/wall measurement excludes file reads; process peak RSS includes the loaded input and runtime. A/A is provided where recorded; text/Java rows did not run that control. Neither default selection nor optimization policy is changed based on these results.
