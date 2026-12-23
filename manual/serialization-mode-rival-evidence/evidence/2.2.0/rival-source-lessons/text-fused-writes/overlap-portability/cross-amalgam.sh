set -eu
export ZIG_GLOBAL_CACHE_DIR="$PWD/zig-global" ZIG_LOCAL_CACHE_DIR="$PWD/zig-local"
export PATH="$PWD/tools/bin:$PATH"
for a in base pr2; do
 python3 "$a/scripts/generate/amalgamate.py" "$a" "a-$a"
 sed 's|<configforge/cf_serialize.h>|<configforge/configforge.h>|' pr2/lib/serialize/tests/test_serialize_alone.c > "a-$a/test_full.c"
done
for spec in 'arm-linux-musleabihf:arm' 'powerpc64-linux-musl:ppc64';do
 target=${spec%:*}; arch=${spec#*:}
 for a in base pr2;do
  ( tools/bin/python -m ziglang cc -target "$target" -static -O2 -std=c89 -I"a-$a" "a-$a/configforge.c" "a-$a/test_full.c" -o "sdk-$a-$arch"
    readelf -h "sdk-$a-$arch" | grep -E 'Class:|Data:|Machine:'
    "emulator/usr/bin/qemu-$arch" "./sdk-$a-$arch" ) > "log-$a-$arch" 2>&1 &
 done
done
wait
for a in base pr2;do for arch in arm ppc64;do echo "--- $a $arch";tail -10 "log-$a-$arch";grep -q 'serialize_alone: ok' "log-$a-$arch";done;done
