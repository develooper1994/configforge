# ConfigForge 2.1.0 Cortex-M4 consumer link evidence

MinSizeRel, default profile, platform none, single-threaded, GNU bare-metal 14.2.1, newlib 4.6.0.20260123, CMake 4.5.1, soft-float Thumb-2, function/data sections and linker garbage collection. One strict C89 consumer parses an in-memory JSON document and (ON variant) a TOML document, each with expected port 443, with a fixed 16 KiB arena. Link only: no target, board startup, memory budget, execution, stack high-water mark, or actual arena usage was verified.

| Source / TOML | text B | data B | bss B | Flash content proxy (text+data) B | Static RAM (data+bss) B |
| --- | ---: | ---: | ---: | ---: | ---: |
| Before #247 / OFF | 122678 | 1368 | 17208 | 124046 | 18576 |
| 2.1.0 candidate / OFF | 122678 | 1368 | 17208 | 124046 | 18576 |
| Before #247 / ON | 133098 | 1368 | 17208 | 134466 | 18576 |
| 2.1.0 candidate / ON | 139038 | 1368 | 17208 | 140406 | 18576 |

Both OFF cases omit the TOML codec; both ON cases link it. ON grew by 5940 bytes (+4.42%) in code and initialized content combined, while OFF and static RAM were unchanged. This is not a board firmware image: do not use the objcopy file length as flash consumption since the generic linker layout leaves address gaps. Data layout, board libraries, clocks, bootloader, stack, runtime arena use, and total available flash/RAM require the real application and board. The [canonical archive size gate](https://github.com/develooper1994/configforge/actions/runs/49230051187) remains failed; no baseline adjustment or release waiver.

## Reproduce

Copy these two files to a scratch directory and run there. Clone the ConfigForge repository without checkout as `repo` (full history or the referenced objects must be present). Extract the four verified Ubuntu packages into an `arm` subdirectory with `dpkg-deb -x`; place CMake 4.5.1 and GNU Make on PATH. Run `bash measure.sh`. The script verifies both source commits/trees, creates clean detached worktrees, builds and links sequentially, and leaves maps, ELF segment lists, and symbol tables. Newlib nosys syscall stub warnings are expected for this link-only probe; it is not intended to be booted.

Archive packages used (SHA-256):
- binutils-arm-none-eabi 2.45.50.20251209-1ubuntu1+23build1: `abccb894e824f007bd2f969e2164d164d308badf507910f105c3c3641345b416`
- gcc-arm-none-eabi 14.2.rel1-1: `43e626970e5b2c7b25bf03fb84508a4aff6d85216544038ff80bf6363787c12d`
- libnewlib-dev 4.6.0.20260123-1: `5c90e34938803a087deba5f79417076a71193e4d60c451a26211abbf24190ab9`
- libnewlib-arm-none-eabi 4.6.0.20260123-1: `8a58c66a59d5e57515cc3ca093f67599c682cb880992d87acb87145c47e33d8b`

Fixture hashes: `probe.c` `0e3ff9a96d5212356d3ebdfbbad0b4de5b7fa5bd69d2f8b154c462a3aa3e370b`, `measure.sh` `2869bcbbbe2d66d56e6da17e9b6ecdaf00f7800e565c04bc606d8be52eea2852`.
