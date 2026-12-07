# s390x Linux: big endian, 64 bit; the byte swaps of CBOR, TLV and the image
# header run here.
#
#   cmake -S . -B build-s390x --toolchain cmake/toolchains/s390x-linux.cmake
#
# The distribution's cross compiler (s390x-linux-gnu-gcc) and qemu-user
# (qemu-s390x): in Ubuntu, gcc-s390x-linux-gnu and qemu-user. Tests run through
# CMAKE_CROSSCOMPILING_EMULATOR with the target's library path. CI's
# `targets` job (D-156) builds and runs the unit tests this way; the tests
# qemu-user cannot run are named in scripts/check/targets-skip.txt.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR s390x)

set(CMAKE_C_COMPILER s390x-linux-gnu-gcc)
set(CMAKE_CROSSCOMPILING_EMULATOR "qemu-s390x;-L;/usr/s390x-linux-gnu")

# Programs (python, cmake scripts) are the host's, never the target's.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
