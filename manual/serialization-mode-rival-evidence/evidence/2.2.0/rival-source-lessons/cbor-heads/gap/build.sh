set -eu
export PATH="$PWD/tools/bin:$PATH"
parent=cf/evidence/2.2.0/rival-source-lessons/cbor-heads
for a in sd key; do
 mkdir -p "$a"
 git -C cf archive 72997647786e7c564c66969ecfda284769f41b8c | tar -x -C "$a"
 python3 "$parent/suffix/apply-suffix.py" "$a" sd
 sed -i 's/cbor_put(out, m | (unsigned)arg, 0, 0);/cf_sink_putc(out, (char)(m | (unsigned)arg));/' "$a/lib/serialize/src/cbor.c"
 if [ "$a" = key ]; then python3 key.py "$a"; fi
 python3 - "$a" <<'PY'
from pathlib import Path
import sys
p=Path(sys.argv[1])/'lib/serialize/src/cbor.c'
s=p.read_text()
idx=s.index('#else /* !CF_WITH_EMIT')
p.write_text(s[:idx]+Path('gap-tail.c').read_text()+s[idx:])
PY
 (cmake -G Ninja -S "$a/lib/serialize" -B "b-$a" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF && cmake --build "b-$a" -j2) >"log-$a" 2>&1 &
done
(cmake -G Ninja -S lc -B b-lc -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PWD/i-lc" -DWITH_EXAMPLES=OFF -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF -DCMAKE_INSTALL_LIBDIR=lib && cmake --build b-lc -j2 && cmake --install b-lc) >log-lc 2>&1 &
wait
for a in sd key; do
 inc=$(find "$a/lib" -type d -name include -printf '-I%p ')
 gcc -O3 -std=c11 -Wall -Wextra -Werror $inc -I"b-$a/generated" -Ii-lc/include gap.c "b-$a/libconfigforge_serialize.a" i-lc/lib/libcbor.a -lm -o "gap-$a"
 gcc -O3 -std=c11 -Wall -Wextra -Werror $inc -I"b-$a/generated" "$parent/capacity.c" "b-$a/libconfigforge_serialize.a" -lm -o "cap-$a"
 "./cap-$a" >"cap-$a.bin"
 cmp cap-sd.bin "cap-$a.bin"
done
size gap-sd gap-key
