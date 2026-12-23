# Recheck of ConfigForge #258 after #262
Exact dev: 225ba1720370e3afa277bb785e75938ae7d2c62e.
Local-only experiment. Strict JSON check ignores values after validating their
grammar, without allocating decoded string buffers. No changes to other
subcommands or to the default product. The patch is not a release candidate.
Apply pilot.patch on that baseline; build the unpatched and patched static Release
configforge_codec using GCC 14.2.0 with CMAKE_C_FLAGS=-DCF_CHECK_PILOT.
The compare script currently names /tmp/cf258w; put the two binaries there.
It checks successful top-level object workloads before timing. First trial fed
top-level arrays, which the CLI rejected: those timings were discarded.
Linux AMD EPYC 9V74, warm filesystem, unpinned, process CPU time;
two seeds, 11 paired repetitions each, alternating A/B, A/A control.
Paired CPU medians: escaped -46.0/-43.9%; mixed -33.8/-39.2%; plain
-2.1/-5.0%; numbers -0.2/-1.4%. Small changes are not robust claims.
In the second seed, wait4 RSS (five reps) averages: plain 5632→3203 KiB,
escaped 1920→1408 KiB, mixed and numbers unchanged at 1280 KiB.
ELF size text column 239504→239840 B; unchanged data and BSS.
94 exact status/stdout/stderr comparisons; shrinking unnecessary allocations
can still remove an OOM class, which must be reviewed explicitly.
Before promotion: verify format parity beyond this smoke, feature-off/static/
shared and portable builds, plus scope of diagnostics and benchmark repeatability.
