# Parallel compilation, not parallel parsing

Exact ConfigForge #295 `252ec23d14b6c0a778e19a743838f025a321317d`, CMake 4.5.1, Ninja 1.13.2, GCC 14.2, native x86-64 AMD EPYC worker. Standalone ConfigForgeSerialize Release, three clean builds per job count in shuffled order. Configuration time excluded.

| CMake job count | Seconds, individual runs | Median |
| --- | --- | --- |
| 1 | 5.225, 5.052, 5.120 | 5.120 s |
| 4 | 1.732, 1.614, 1.663 | 1.663 s |

Both built archives were byte-identical, SHA256 `dcea28a2868fc3f976b3d33ebcec6dd7bd9b5cafb52df7dbece0d9efe66574ea`. Reproduce by configuring separate trees from `lib/serialize` with `-G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF`, cleaning between trials and invoking `cmake --build <tree> --parallel 1` or `--parallel 4`. Build gains vary with host, available memory, cache, and build graph; no corresponding runtime-speed claim.

For the standard repository build, use `cmake --preset default` then `cmake --build --preset default --parallel 4`. Job count is caller-controlled, not hard-coded in checked-in presets. `CMAKE_BUILD_PARALLEL_LEVEL` is the equivalent default-setting mechanism when no explicit job flag is supplied. INI reader and writer are separate translation units in normal builds; amalgamation is a single translation unit by design, so the compiler cannot schedule that one source as multiple independent C files. No runtime thread or release setting changed.
