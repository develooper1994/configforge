set -eu
p=cf/evidence/2.2.0/rival-source-lessons/text-fused-writes
for a in base inline shared rel; do
 (
 inc=$(find "$a/lib" -type d -name include -printf '-I%p ')
 hdr="-I simpleini -I tomlpp/include -I rj/include"
 wrap=''
 if [ "$a" = shared ]; then wrap="$(find b-shared -name probe.c.o) -Wl,--wrap=cf_codec_by_name -Wl,--wrap=cf_codec_by_path";fi
 g++ -O3 -std=c++17 -DSI_NO_CONVERSION -Wno-deprecated-declarations $inc -I"b-$a/generated" $hdr "$p/read-and-cli/reader.cpp" $wrap "b-$a/libconfigforge_serialize.a" -lm -o "reader-$a"
 g++ -O3 -std=c++17 -DSI_NO_CONVERSION $inc -I"b-$a/generated" $hdr "$p/writer.cpp" $wrap "b-$a/libconfigforge_serialize.a" -lm -o "writer-$a"
 ) >"link-$a.log" 2>&1 &
done
wait
for a in base shared inline rel; do test -x "reader-$a";test -x "writer-$a";done
