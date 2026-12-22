# Directory-sync batch: ABI review follow-up

Base: `dev` at `08161c4b498bbd582dffb66a5bfc131476d82dfb`. The stable
`cf_file_options` declaration and `cf_file_options_init` body compare
byte-for-byte with that base. Opt-in is now an experimental function,
`cf_file_replace_deferred`, followed by `cf_file_sync_directory`.
Ordinary and conditional replacement retain their current sync policy.
POSIX verifies the opened descriptor is a directory before syncing, with a
nonblocking open and `O_DIRECTORY` where available.

On Linux GCC 14.2 Release, the writefile tests ran 219 checks, and the
same test in a hosted no-OS build ran 6 capability checks. The layering,
API reference and codemap checks passed. This is not Windows, macOS,
embedded-hardware, or crash-durability validation.

For a GCC Linux static build, build `cf_many_files` with
`-DCF_BUILD_BENCH=ON` and link its compiled object with `count.c` and
`libconfigforge.a` with `-Wl,--wrap=fsync`. The wrapper counts and forwards
each fsync call. Run `cf_many_files write /path/one 100` and
`cf_many_files batch /path/two 100` with distinct empty directories, then
compare with `diff -qr /path/one /path/two`.

| Mode | Regular file fsync | Directory fsync | Other |
|---|---:|---:|---:|
| Ordinary | 100 | 100 | 0 |
| Deferred plus one explicit sync | 100 | 1 | 0 |

All 100 files were byte-identical. These are call counts, not a new
wall-time measurement. The previous timing table is for the original
prototype. No timing gain is asserted for every filesystem.
