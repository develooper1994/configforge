set -eu
export PATH="$PWD/tools/bin:$PATH"
p=cf/evidence/2.2.0/rival-source-lessons/text-fused-writes
sha=72997647786e7c564c66969ecfda284769f41b8c
for a in base inline shared rel; do
 mkdir -p "$a"
 if [ "$a" = rel ];then
    git -C cf archive 33b4cd4ebbd8e2ecc3f7935125a5beaca7fa040b | tar -x -C "$a"
 else
    git -C cf archive "$sha" | tar -x -C "$a"
 fi
done
python3 "$p/fuse.py" inline
python3 make_probe.py inline shared/probe.c
cat >> shared/CMakeLists.txt <<'CM'
target_sources(configforge_codec PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/probe.c")
target_link_options(configforge_codec PRIVATE -Wl,--wrap=cf_codec_by_name -Wl,--wrap=cf_codec_by_path)
CM
for a in base inline shared rel; do
 (cmake -G Ninja -S "$a" -B "b-$a" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCF_BUILD_TESTING=OFF && cmake --build "b-$a" --target configforge_codec configforge_front -j3) >"log-$a" 2>&1 &
done
wait
for a in base shared inline rel; do test -x "b-$a/tools/bin/configforge-codec";done
sha256sum b-base/libconfigforge_serialize.a b-shared/libconfigforge_serialize.a
cmp b-base/libconfigforge_serialize.a b-shared/libconfigforge_serialize.a
