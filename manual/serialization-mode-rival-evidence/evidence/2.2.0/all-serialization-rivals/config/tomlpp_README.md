# Second TOML DOM benchmark (canonical output ordering)

Adds toml++ [stable v3.5.1](https://github.com/marzer/tomlplusplus/releases/tag/v3.5.1),
commit `efd80e03356af65c7d4e61c56ffb326b34f8d0f4`.
Other two source revisions: ConfigForge `fa61db90a2570d1f5e19fc2675ccdb3b9fd55313`,
tomlc17 `93f6a3eedeaeba594cd6b8831222e1e036823142`.
GNU C/C++ 14.2, AMD EPYC 9V74 Linux x86-64. All three feed the same
owned row array, sort it bytewise, then visit all decoded key/value pairs.
Rivals retain their native document trees before that shared consumer;
ConfigForge constructs its owned flat mapping via decoder callbacks.
This compares the matched full-materialization + canonical walk application
task, not just syntax scanner throughput, nor identical implementation
internals. No nested, number, date, selective or encode claims.

Run `sh tomlpp_build.sh /path/cf /path/cb` from the first benchmark directory
after checking out toml++ v3.5.1 in `tomlplusplus`. `bench.c` is the original
harness; `tomlpp_prepare.py` creates the separate TOML driver, leaving original
artifacts untouched. Run `python3 tomlpp_run.py`.

108 exact canonical transcripts, 3 late-invalid rejections, and 288 timing
samples including ConfigForge A/A. Each cell has six shuffled inputs.
Large (10,000 keys) warmed median CPU ms; peak process RSS KiB in parentheses:

| Style | ConfigForge | toml++ | tomlc17 |
|---|---:|---:|---:|
| Plain | 6.049 (5036) | 7.075 (6348) | 144.761 (4830) |
| Escaped | 6.973 (5118) | 8.073 (6532) | 153.012 (5102) |

ConfigForge A/A was 6.023 ms plain and 7.061 ms escaped. The toml++ gap
is much smaller than the gap with tomlc17 and is specific to this flat
workload. See `tomlpp_raw.csv`, `tomlpp_summary.csv`, and
`tomlpp_verification.txt`; no original benchmark file was modified.
