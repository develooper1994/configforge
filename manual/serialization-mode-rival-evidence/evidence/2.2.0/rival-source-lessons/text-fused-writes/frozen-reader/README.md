# Freeze the INI reader; switch only the writer

The reader object, lookup and process were previously moving at the same time as the writer change. To separate them, build an **unmodified** ConfigForge serializer archive, and link a sidecar containing just the prior fused INI encoder. For the lab CLI and harness only, GNU linker wrapping of lookup returns a copy of the same INI descriptor with a different encoder function pointer. Original and fused have the same state size, decode function pointer and validation. A sentinel encoder intentionally fails conversion but is not called by check, proving that the hooked writer actually runs. The lab hook is not a proposed feature or production dispatch system.

Dev 72997647786e7c564c66969ecfda284769f41b8c, published v2.1.0 33b4cd4ebbd8e2ecc3f7935125a5beaca7fa040b, previous inline fused scratch writer. GCC 14.2 static Release, AMD EPYC 9V74 x86-64, one pinned CPU. Unwrapped baseline and wrapped test serializer archives are byte-identical, SHA256 92210c218553e247f8e2702068a05e19730a1d5e8dde09eee52cbf0feb7eee26. The lab CLI itself contains both encoders, so its +3,041 B linked text is test overhead, **not** an estimate of a single-writer shipping binary.

Run 1: 1,800 shuffled process observations across read, isolated write, actual CLI check, and actual CLI convert; minimum 32 keys through flat 16k, 2 seed sets for 4,096 and 16,000. 300 exact oracle comparisons (on input/operation groups against same-binary original) plus 48 complete clipped/count-only transcripts for original/fused/dev/inline, includes compact and nested controls. Scope is common flat map semantics and exact stdout, stderr, exit status. Native platform correctness beyond this host still pending.

Run 2: within one process, alternate original, duplicate original and fused on the *same descriptor address*, with only the unused encoder pointer changing between reads. Reuse the exact same reader pointer, arena/vector, and input; check full output every trial. 375 shuffled blocks (1,125 timings) over 15 independently generated fixtures. There is also an earlier separate-descriptor control with 375 blocks; it shows a more variable gap despite the same decode function, illustrating why the same-address test is stronger.

| INI rows | Same-process original vs duplicated original, paired CPU | Same-process fused vs original, paired CPU |
| --- | ---: | ---: |
| 32 | -0.6% | -0.8% |
| 4,096 | +1.4% | +1.2% |
| 16,000 | -2.0% | -2.0% |

Negative is less CPU. Reader output is exact; the claimed read regression disappears into the same-code A/A envelope under stronger isolation. This does not prove which earlier codegen/layout difference caused the separate-binary slowdown, or that any production split will preserve the result.

16k long-key write paired CPU -62.6% and -62.9% versus verified same-binary original. Fresh full CLI convert paired CPU -4.9% and -5.8% (A/A +3.6% and +2.2%); medians 11.02→10.43 and 11.89→11.32 ms; prior inline scratch and release also measured, and smaller cases are not a uniform win. No new memory improvement claimed. No dev, main, release or API changes. Next try a normal single-encoder build with the writer and reader separated and no probe switch, then own-best comparisons, actual ARM and big-endian checks if available, embedded/amalgamation/package gates and regular CI. If measured cross-platform benefit doesn't survive, retain the previous candidate as evidence only.

## Reproduce

Pin cf parent evidence tree and fetch dev plus v2.1.0, and pin SimpleIni 4.28, toml++ 3.4.0 and RapidJSON 297637bc0a0f00dc504dbc1a47ebdaa577f8ae19 as in the read-and-cli report. Run bash build.sh, bash link.sh and `ulimit -c 0; python3 run.py` (sentinel process aborts deliberately; no core needed). Compile interleave.cpp by including reader-common.cpp from the parent read-and-cli reader.cpp, using the same C++ flags and shared objects as link.sh. Run python3 interleave.py. Raw files process-*, same-*, descriptors-* are separate CSV groups; concatenate each alphabetically. `descriptor-pair.cpp` is the earlier two-address control. Medians and paired summary generator are included.

