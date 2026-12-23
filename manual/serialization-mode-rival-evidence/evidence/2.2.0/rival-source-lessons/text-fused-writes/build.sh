set -eu
export PATH="$PWD/tools/bin:$PATH"
for a in base fused; do
 mkdir -p "$a"
 git -C cf archive 72997647786e7c564c66969ecfda284769f41b8c | tar -x -C "$a"
 if [ "$a" = fused ]; then python3 fuse.py "$a"; fi
 (cmake -G Ninja -S "$a/lib/serialize" -B "b-$a" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF &&
 cmake --build "b-$a" -j3) >"log-$a" 2>&1 &
done
wait
for a in base fused; do
 inc=$(find "$a/lib" -type d -name include -printf '-I%p ')
 g++ -O3 -std=c++17 -DSI_NO_CONVERSION $inc -I"b-$a/generated" -I simpleini -I tomlpp/include writer.cpp "b-$a/libconfigforge_serialize.a" -lm -o "writer-$a"
done
size writer-base writer-fused
