# Emit-enabled Cortex-M4 INI writer: unchanged generated code

Baseline `88700234b13c5d80abc89c1ab931030d6a70a269`; candidate `448cbd4138b3c4fd51c9f7a42dd804cd18f124a9`. The standard Cortex-M minimal job disables emit, so this check explicitly compiles the writer. The branch uses the same capability decision for freestanding builds, with that decision defined in the existing platform header rather than the serializer. An independent review confirmed the header is in the permitted serialization dependency list and appears before source bodies in the one-file generator.

Generate the standalone SDK configuration with CMake Release-size settings (`CF_PLATFORM=none`, `CF_WITH_EMIT=ON`, `CF_FORCE_PORTABLE=ON`, `CF_SINGLE_THREADED=ON`, only INI enabled among external codecs). Compile each `ini_writer.c` using Zig 0.15.2 clang driver, `-target thumb-linux-musleabi -mcpu=cortex_m4 -ffreestanding -std=c89 -Os`, the generated header and normal include directories, with defines `CF_PLATFORM_NONE=1`, `CF_FORCE_PORTABLE=1`, `CF_SINGLE_THREADED=1` and `CF_INTERNAL_API=1`. This is a Cortex-M4 Thumb-2 object inspection, not execution, a linked firmware build, or a measurement of stack touched.

- ELF ARM attributes: CPU cortex-m4, v7E-M, Thumb-2.
- Both objects: 953 text-class bytes per GNU size; data/BSS 0.
- GNU readelf .text hex dumps are byte-identical (SHA-256 of the identical dump `be27ba8d3a55def480b451ae83dd022b05d4a031614b5b546b66fa929f506f97`), and undefined-symbol lists match, with no memchr import.
- Hosted x86-64 GCC 14.2 optimized writer .text dump and import list match the previous guarded head. Native standalone 4/4.

Do not generalize the object size to a firmware's linked flash usage. The hosted timing evidence remains in [dev confirmation](dev-confirmation.md).
