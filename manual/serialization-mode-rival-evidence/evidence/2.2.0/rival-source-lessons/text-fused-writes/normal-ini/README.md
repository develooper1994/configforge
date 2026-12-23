# Normal single-writer INI split

Build a **normal** codec descriptor with one reader and one writer. No environment toggle, linker wrapping, GCC attribute or duplicate encoder. Move the writer plus descriptor to its own source file and leave the unchanged reader in ini.c behind a private declaration. Keep CMake source list and generated amalgamation in sync. Two treatment builds: split-only (original writer) and split+fused name/separator writer. Also compare current dev, A/A, previous same-TU fused writer (INI only) and published 2.1.0. No change to other serialization formats and no source merged.

Both split builds had byte-for-byte identical INI decoder objects, SHA256 4e274a13792b7ef66572cb1cc24bd2b6728c32561533732aaf9c5b1bdb3f0bf2, and decoder code size 4765 bytes (same size as dev; separate object, so not whole-binary byte equivalence). Linked normal codec executable text +272 B vs dev, -64 B vs the prior inline fused candidate; data -24 B, BSS unchanged. Do not infer cache effects or working-memory gains from those section sizes.

## Native evidence

AMD EPYC 9V74 x86-64, GCC 14.2 static Release, shuffled runs pinned to one core and two fresh seed sets. 1,800 process timing observations, 300 exact comparisons of stdout/structured read and CLI status/stderr. The 48 full count-only/clipped-capacity transcripts and 72 exact complex-format status/output/diagnostic cases also matched (sections, arrays, quotes, duplicates, malformed inputs). Standalone Release 4/4 (including OOM), normal 2 KiB frame gate, and generated C89 single-file compilation both with and without emission passed locally. This is not native ARM/Windows or big-endian proof.

Paired median CPU vs current dev (not absolute throughputs), second only where repeated:

| Rows / phase | A/A series 1 / 2 | Split+fused series 1 / 2 | Prior inline series 1 / 2 |
| --- | ---: | ---: | ---: |
| 32 read | -5.6% / — | -2.5% / — | -2.1% / — |
| 4,096 short read | +2.0% / -1.0% | +0.1% / -0.4% | +2.8% / +1.9% |
| 16,000 long read | +0.2% / +1.0% | +0.7% / -2.8% | +1.5% / -0.6% |
| 4,096 short write | -3.0% / -1.2% | -11.4% / -12.6% | -13.0% / -14.5% |
| 16,000 long write | -2.2% / +5.7% | -56.0% / -55.8% | -57.1% / -56.3% |
| 16,000 CLI convert | -0.1% / +0.1% | -7.0% / -5.3% | -6.7% / -5.2% |

No stable end-to-end medium-size gain: one series +7.5%, A/A +6.3%; second -0.5%, A/A +2.0%. Tiny CLI near baseline. Long isolated writer gains clearly survive in a normal build; reads show no reproducible former regression in these cohorts. Long actual CLI conversion second median dev 12.261ms → fused 11.822ms, release 12.544ms (raw medians, not paired percentages). No general speed-up relative to best previous inline scratch for every workload. Next native independent platform, Cortex-M/read-only/shared/amalgamation package and ordinary CI/review before dev. Only after verified outcome, record what transfers; keep other formats out of this lane.

Reproduce pin cf evidence head parent and fetch dev/release into cf. Use the previous exact SimpleIni/toml++/RapidJSON reader pins. Run bash build.sh, bash link.sh, python3 run.py and python3 diagnostics.py. scripts split.py and previous fuse.py generate the exact source trial. Standalone: cmake -S fused/lib/serialize -B standalone -DBUILD_TESTING=ON -DCF_BUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release; build and ctest. Amalgamation: python3 fused/scripts/generate/amalgamate.py fused a-fused then compile a-fused/configforge.c with -std=c89 -pedantic -Werror -I a-fused, repeat -DCF_WITH_EMIT=0. Raw files raw-* concatenate alphabetically with a single leading header.

