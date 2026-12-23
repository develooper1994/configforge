set -eu
export PATH="$PWD/tools/bin:$PATH"
export ZIG_GLOBAL_CACHE_DIR="$PWD/zig-global" ZIG_LOCAL_CACHE_DIR="$PWD/zig-local"
for spec in 'arm-linux-musleabihf:arm:armv7' 'powerpc64-linux-musl:ppc64:powerpc64';do
 t=${spec%%:*}; tail=${spec#*:}; a=${tail%%:*}; cpu=${tail#*:}
 cat > "cc-$a" <<EOF
#!/bin/sh
exec "$PWD/tools/bin/python" -m ziglang cc -target "$t" "\$@"
EOF
 chmod +x "cc-$a"
 for src in base pr2;do
 (
 cmake -G Ninja -S "$src/lib/serialize" -B "b-$src-$a" -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR="$cpu" -DCMAKE_C_COMPILER="$PWD/cc-$a" -DCMAKE_EXE_LINKER_FLAGS=-static -DCMAKE_CROSSCOMPILING_EMULATOR="$PWD/emulator/usr/bin/qemu-$a" -DBUILD_TESTING=ON -DCF_BUILD_TESTING=ON -DCF_FORCE_PORTABLE=ON -DCF_SINGLE_THREADED=ON -DCF_WITH_YAML=OFF -DCF_WITH_XML=OFF
 cmake --build "b-$src-$a" -j2
 ctest --test-dir "b-$src-$a" --output-on-failure
 ) >"standalone-$src-$a.log" 2>&1 &
 done
done
wait
for src in base pr2;do for a in arm ppc64;do echo "--- $src $a";tail -18 "standalone-$src-$a.log";grep -q '100% tests passed' "standalone-$src-$a.log";done;done
