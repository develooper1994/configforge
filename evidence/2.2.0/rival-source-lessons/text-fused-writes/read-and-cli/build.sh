set -eu
export PATH="$PWD/tools/bin:$PATH" 
p=cf/evidence/2.2.0/rival-source-lessons/text-fused-writes
for a in base pair jsonfused rel; do
  mkdir -p "$a"
  sha=72997647786e7c564c66969ecfda284769f41b8c
  if [ "$a" = rel ];then sha=33b4cd4ebbd8e2ecc3f7935125a5beaca7fa040b;fi
  git -C cf archive "$sha" | tar -x -C "$a"
  if [ "$a" = pair ];then python3 "$p/fuse.py" "$a";fi
  if [ "$a" = jsonfused ];then python3 "$p/json-fuse.py";fi
  (cmake -G Ninja -S "$a" -B "b-$a" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCF_BUILD_TESTING=OFF &&
    cmake --build "b-$a" --target configforge_codec configforge_front -j3) >"log-$a" 2>&1 &
done
wait
