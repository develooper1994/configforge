set -eu
export ZIG_GLOBAL_CACHE_DIR="$PWD/zig-global" ZIG_LOCAL_CACHE_DIR="$PWD/zig-local"
for spec in 'arm-linux-musleabihf:arm' 'powerpc64-linux-musl:ppc64';do
 target=${spec%:*};arch=${spec#*:}
 for a in base pr2;do
 (tools/bin/python -m ziglang cc -target "$target" -static -O2 -std=c89 -I"a-$a" "a-$a/configforge.c" offset_parity.c -o "offset-$a-$arch" &&
 "emulator/usr/bin/qemu-$arch" "./offset-$a-$arch" > "offset-$a-$arch.bin") >"offset-$a-$arch.log" 2>&1 &
 done
done
wait
for a in base pr2;do for arch in arm ppc64;do test -s "offset-$a-$arch.bin"; cmp offset-base-arm.bin "offset-$a-$arch.bin";done;done
sha256sum offset-*.bin
