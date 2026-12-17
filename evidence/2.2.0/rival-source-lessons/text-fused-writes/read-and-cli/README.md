# Read and full-process validation of text writer probes

Baselines: published v2.1.0 `33b4cd4ebbd8e2ecc3f7935125a5beaca7fa040b`, current dev `72997647786e7c564c66969ecfda284769f41b8c` twice (A/A), and that exact dev plus the previous INI/TOML or JSON evidence-only candidates. Linux AMD EPYC 9V74 x86-64, GCC/G++ 14.2, static Release, one pinned CPU, normal stack and compiler gates. New fixtures (32, 4096 and 16000 keys) and a second held-out set of three unrelated seeds for 16k, with shuffled execution.

- **Read panel** parses the same file bytes already in memory, fully visits the flat signed-integer map, and returns identical sorted owned key/int records. ConfigForge decodes to events into owned rows and lends workspace to preserve TOML checks; SimpleIni 4.28 (`2b09bcb4fe08e8677b023f31bed1259ee076ee05`), toml++ 3.4.0 (`30172438cee64926dc41fdd9c11fb3ba5b2ba9de`) and RapidJSON upstream (`297637bc0a0f00dc504dbc1a47ebdaa577f8ae19`, encoding validation enabled) use native parsed representations before producing the same rows. This is not pure SAX vs SAX. RapidJSON's v1.1.0 writer from the prior write panel is not the reader build: its document header did not compile under the chosen GCC for this harness.
- **CLI panel** runs the actual built `configforge codec check` and `configforge codec convert` with fresh processes, opening the input and writing a complete stdout file through the OS (temporary file, no fsync). The published front command dispatches to the codec tool; the measurement includes this, startup, I/O, conversion and writes. This is a real product operation, not a claim about all of ConfigForge (merge/reload/Doctor not tested here). No equivalent rivals' CLIs with matched validation, switches and output contract were added to this panel. CLI RSS from wait4 is noisy and can include a pre-exec process floor; no memory win inferred.

2,223 timed process observations; 450 exact comparisons against dev excluding dev's own golden run, including A/A, release, candidate and rival where applicable. Reader compares all owned rows. CLI compares exit success, stdout and stderr; plus 18 exact diagnostic and nested examples with success/failure and stderr, all matches. Seeded generators, commands and raw CPU/wall/RSS below.

## 16,000 long-key records, second set

CPU medians in ms; the candidates are not released.

| Format | Read dev / candidate / rival | CLI convert release / dev / A/A / candidate |
| --- | ---: | ---: |
| INI | 3.42 / 3.66 / 22.55 | 11.81 / 11.91 / 11.80 / 11.17 |
| TOML | 9.84 / 9.41 / 38.57 | 18.54 / 19.04 / 19.18 / 18.34 |
| JSON | 5.20 / 5.40 / 4.03 | 33.30 / 18.87 / 18.37 / 17.75 |

Per-trial paired medians (second set, CPU): fresh CLI convert INI -2.7%, TOML -5.0%, JSON -6.7% vs dev; A/A -0.9%, +2.3%, -4.3%. First set -13.5%, -8.0%, -14.1% vs A/A -9.5%, -7.6%, -5.6%. Some independent seed medians are near zero or reverse direction; no multi-platform or broad CLI gain claim and isolated writer percentages do not carry over intact. JSON current dev is clearly faster than the release in this workload; the experimental additional win is less clear.

INI **read** showed a repeatable warning: paired median candidate +7.1% and +3.9% in the two sets, with each seed median positive; A/A +2.9% and -1.5%. Decoder C source unchanged, but compiled ini_decode is 4,765 vs 4,813 bytes, and disassembly differs. This demonstrates a codegen/layout change, not that layout or cache alone explained timings. Investigate separate compilation or narrow out-of-line writer placement, with exact read+write+CLI retest, rather than accepting a writer-only win as a general improvement. TOML/JSON read differences were within trial variation or inconsistent. Keep all as evidence, no dev changes.

## Reproduce

In a scratch folder pin cf, simpleini, tomlpp and rj (SHAs above, cf evidence branch parent of this folder), fetch the dev commit and v2.1.0 tag into cf. Run bash build.sh to configure/build the actual front/codec from those trees and the already-documented patches. Then bash link-readers.sh; python3 prepare.py; python3 run.py; python3 confirm.py; python3 diagnostics.py. Confirm.py is a larger fresh-seed repetition of the same harness. Alphabetically concatenate primary-* and confirm-* CSV fragments per set; they each have one header. Exact TSVs record output matching. All time units in CSV are ns, process peak RSS KiB.

