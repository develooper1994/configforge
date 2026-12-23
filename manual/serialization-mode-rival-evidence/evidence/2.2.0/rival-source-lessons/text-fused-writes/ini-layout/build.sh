set -eu
export PATH="$PWD/tools/bin:$PATH"
p=cf/evidence/2.2.0/rival-source-lessons/text-fused-writes
sha=72997647786e7c564c66969ecfda284769f41b8c
for a in base inline noinline split layout rel; do
 mkdir -p "$a"
 if [ "$a" = rel ];then
    git -C cf archive 33b4cd4ebbd8e2ecc3f7935125a5beaca7fa040b | tar -x -C "$a"
 else
    git -C cf archive "$sha" | tar -x -C "$a"
 fi
 if [ "$a" != base ] && [ "$a" != rel ];then
    python3 "$p/fuse.py" "$a"
    if [ "$a" != inline ];then python3 isolate.py "$a"; fi
 fi
 (cmake -G Ninja -S "$a" -B "b-$a" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCF_BUILD_TESTING=OFF && cmake --build "b-$a" --target configforge_codec configforge_front -j2) >"log-$a" 2>&1 &
done
wait
