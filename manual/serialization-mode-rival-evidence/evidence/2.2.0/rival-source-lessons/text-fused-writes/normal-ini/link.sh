set -eu
p=cf/evidence/2.2.0/rival-source-lessons/text-fused-writes
for a in base split fused inline rel; do
 (
 inc=$(find "$a/lib" -type d -name include -printf '-I%p ')
 hdr="-I simpleini -I tomlpp/include -I rj/include"
 g++ -O3 -std=c++17 -DSI_NO_CONVERSION -Wno-deprecated-declarations $inc -I"b-$a/generated" $hdr "$p/read-and-cli/reader.cpp" "b-$a/libconfigforge_serialize.a" -lm -o "reader-$a"
 g++ -O3 -std=c++17 -DSI_NO_CONVERSION $inc -I"b-$a/generated" $hdr "$p/writer.cpp" "b-$a/libconfigforge_serialize.a" -lm -o "writer-$a"
 ) >"link-$a.log" 2>&1 &
done
wait
for a in base split fused inline rel; do test -x "reader-$a";test -x "writer-$a";done
