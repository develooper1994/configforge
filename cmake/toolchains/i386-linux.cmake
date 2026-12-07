# i386 Linux: little endian, 32 bit; a 32-bit size_t and long run here.
#
#   cmake -S . -B build-i386 --toolchain cmake/toolchains/i386-linux.cmake
#
# The distribution's cross compiler (i686-linux-gnu-gcc) and qemu-user
# (qemu-i386): in Ubuntu, gcc-i686-linux-gnu and qemu-user. Tests run through
# CMAKE_CROSSCOMPILING_EMULATOR with the target's library path. CI's
# `targets` job (D-156) builds and runs the unit tests this way; the tests
# qemu-user cannot run are named in scripts/check/targets-skip.txt.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR i686)

set(CMAKE_C_COMPILER i686-linux-gnu-gcc)
# Floating point in SSE2: the job shows word size and byte order (D-156);
# x87's 80-bit registers round twice and cf_text_to_f64 misreads "0.1"
# there (K-12), a fault of its own.
# Use the large-file ABI so stat and readdir can represent host inode numbers.
set(CMAKE_C_FLAGS_INIT "-msse2 -mfpmath=sse -D_FILE_OFFSET_BITS=64")
set(CMAKE_CROSSCOMPILING_EMULATOR "qemu-i386;-L;/usr/i686-linux-gnu")

# Programs (python, cmake scripts) are the host's, never the target's.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
