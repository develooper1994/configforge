set -eu
export PATH="$PWD/tools/bin:$PATH"
run_cfg() {
  a=$1
  mkdir -p "$a"
  git -C cf archive 72997647786e7c564c66969ecfda284769f41b8c | tar -x -C "$a"
  case "$a" in direct) patch -s -d "$a" -p1 < direct.patch;; esac
  case "$a" in suffix|sone|sd) python3 apply-suffix.py "$a" "$a";; esac
  case "$a" in sone|sd) sed -i 's/cbor_put(out, m | (unsigned)arg, 0, 0);/cf_sink_putc(out, (char)(m | (unsigned)arg));/' "$a/lib/serialize/src/cbor.c";; esac
  cmake -G Ninja -S "$a/lib/serialize" -B "b-$a" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
  cmake --build "b-$a" -j2
}
for a in base direct suffix sone sd; do
 (run_cfg "$a") >"log-$a" 2>&1 &
done
(cmake -G Ninja -S lc -B b-lc -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PWD/i-lc" -DWITH_EXAMPLES=OFF -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF -DCMAKE_INSTALL_LIBDIR=lib && cmake --build b-lc -j2 && cmake --install b-lc) >log-lc 2>&1 &
(cmake -G Ninja -S tiny -B b-tiny -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PWD/i-tiny" -DBUILD_SHARED_LIBS=OFF -DBUILD_TOOLS=OFF -DBUILD_TESTING=OFF -DWITH_CBOR2JSON=OFF -DCMAKE_INSTALL_LIBDIR=lib && cmake --build b-tiny -j2 && cmake --install b-tiny) >log-tiny 2>&1 &
wait
for a in base direct suffix sone sd; do
 inc=$(find "$a/lib" -type d -name include -printf '-I%p ')
 gcc -O3 -std=c11 -Wall -Wextra -Werror $inc -I"b-$a/generated" -Ii-lc/include writer.c "b-$a/libconfigforge_serialize.a" i-lc/lib/libcbor.a -lm -o "writer-$a"
 gcc -O3 -std=c11 -Wall -Wextra -Werror $inc -I"b-$a/generated" capacity.c "b-$a/libconfigforge_serialize.a" -lm -o "cap-$a"
 "./cap-$a" >"cap-$a.bin"
 cmp cap-base.bin "cap-$a.bin"
done
inc=$(find base/lib -type d -name include -printf '-I%p ')
gcc -O3 -std=c11 -Wall -Wextra -Werror $inc -Ib-base/generated -Ii-tiny/include/tinycbor writer-tiny.c b-base/libconfigforge_serialize.a i-tiny/lib/libtinycbor.a -lm -o writer-tiny
size writer-base writer-direct writer-suffix writer-sone writer-sd
