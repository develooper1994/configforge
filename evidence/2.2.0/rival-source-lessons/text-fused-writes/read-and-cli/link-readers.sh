set -eu
for a in base pair jsonfused rel; do
 inc=$(find "$a/lib" -type d -name include -printf '-I%p ')
 g++ -O3 -std=c++17 -DSI_NO_CONVERSION -Wno-deprecated-declarations $inc -I"b-$a/generated" -I simpleini -I tomlpp/include -I rj/include reader.cpp "b-$a/libconfigforge_serialize.a" -lm -o "reader-$a"
done
