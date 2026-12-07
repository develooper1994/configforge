# armv7 Linux, hard float: little endian, 32 bit, strict alignment.
#
#   cmake -S . -B build-armv7 --toolchain cmake/toolchains/armv7-linux.cmake
#
# The distribution's cross compiler (arm-linux-gnueabihf-gcc) and qemu-user
# (qemu-arm): in Ubuntu, gcc-arm-linux-gnueabihf and qemu-user. Tests run
# through CMAKE_CROSSCOMPILING_EMULATOR with the target's library path. CI's
# `targets` job (D-156) builds and runs the unit tests this way; the tests
# qemu-user cannot run are named in scripts/check/targets-skip.txt.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR armv7l)

set(CMAKE_C_COMPILER arm-linux-gnueabihf-gcc)
set(CMAKE_CROSSCOMPILING_EMULATOR "qemu-arm;-L;/usr/arm-linux-gnueabihf")

# Programs (python, cmake scripts) are the host's, never the target's.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
