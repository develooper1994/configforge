# Windows packaging policies

MSVC remains the Windows release toolchain. MinGW-w64 UCRT64 is a separate x64 Windows build and CI preview, not the MSVC SDK and not yet a release asset. Do not mix the MinGW `.a`/GCC C++ ABI with MSVC `.lib`/C++ ABI.

- **Debug:** Never strip Debug executables, PDBs, or SDK archives. Keep original build outputs; package-only changes happen to staged release copies before checksums and attestation.
- **MSVC:** Do not use GNU strip on PE files built by MSVC. The Microsoft linker already provides `/OPT:REF` for unreferenced COMDATs and `/OPT:ICF` for eligible identical COMDATs. When validating an optimized build with symbols, use a separate matching PDB (`/DEBUG:FULL` with explicit Release optimization policy), verify debugger loading and public ABI on the packaged PE, and do not publish private symbols by default. No new linker switches or public PDB are enabled by this preview.
- **MinGW:** Build on native Windows using the pinned MSYS2 action with UCRT64. Stage only Release executables, strip those staged copies with the matching UCRT64 binutils, and reject unexpected MSYS/GNU runtime DLL dependencies. Verify the front command, Doctor, gen, codec and diff using the staged prefix. Static SDK archives stay intact.

Promotion checklist: green native build/tests; staged smoke; named runtime DLL inventory (and clean Windows without MSYS2 on PATH); external C consumer from a relocated SDK; version, ABI and manifests; separate artifact name, checksums and attestation. Do not infer a release-ready package from a preview-only build.

Primary sources: [MSVC linker options](https://learn.microsoft.com/en-us/cpp/build/reference/opt-optimizations), [MSVC debug information](https://learn.microsoft.com/en-us/cpp/build/reference/debug-generate-debug-info), and [MSYS2 environments](https://www.msys2.org/docs/environments/).
