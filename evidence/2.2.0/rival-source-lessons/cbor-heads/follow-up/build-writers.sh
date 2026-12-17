set -eu
for a in base direct one both; do
inc=$(find "$a/lib" -type d -name include -printf '-I%p ')
gcc -O3 -std=c11 -Wall -Wextra -Werror $inc -I"b-$a/generated" -Ii-lc/include writer.c "b-$a/libconfigforge_serialize.a" i-lc/lib/libcbor.a -lm -o "writer-$a"
gcc -O3 -std=c11 -Wall -Wextra -Werror $inc -I"b-$a/generated" capacity.c "b-$a/libconfigforge_serialize.a" -lm -o "cap-$a"
"./cap-$a" >"cap-$a.bin"
cmp cap-base.bin "cap-$a.bin"
done
inc=$(find base/lib -type d -name include -printf '-I%p ')
gcc -O3 -std=c11 -Wall -Wextra -Werror $inc -Ib-base/generated -Ii-tiny/include/tinycbor writer-tiny.c b-base/libconfigforge_serialize.a i-tiny/lib/libtinycbor.a -lm -o writer-tiny
size writer-base writer-direct writer-one writer-both writer-tiny
