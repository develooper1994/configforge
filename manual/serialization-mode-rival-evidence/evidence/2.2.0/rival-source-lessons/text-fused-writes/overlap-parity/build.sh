set -eu
export PATH="$PWD/tools/bin:$PATH"
for a in base oldpr rel;do
 mkdir -p "$a"
 case $a in base) sha=72997647786e7c564c66969ecfda284769f41b8c;; oldpr) sha=1b361e10c2e1d0eda80cf3ddf1ac787b0862bb1c;; rel) sha=33b4cd4ebbd8e2ecc3f7935125a5beaca7fa040b;;esac
 git -C pr archive "$sha" | tar -x -C "$a"
done
for a in base oldpr rel pr;do
 (cmake -G Ninja -S "$a" -B "b-$a" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCF_BUILD_TESTING=OFF &&
 cmake --build "b-$a" --target configforge_codec configforge_front -j3) >"log-$a" 2>&1 &
done
(cmake -G Ninja -S pr/lib/serialize -B b-sdk -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCF_BUILD_TESTING=ON &&
 cmake --build b-sdk -j3 && ctest --test-dir b-sdk --output-on-failure) >log-sdk 2>&1 &
(cmake -G Ninja -S pr -B b-check -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCF_BUILD_TESTING=ON &&
 cmake --build b-check -j3 && ctest --test-dir b-check --output-on-failure -R 'gate.helpers|gate.apiref|gate.codemap|gate.layering|gate.amalgamation|unit.test_serialize|codec') >log-check 2>&1 &
wait
for a in base oldpr rel pr;do test -x "b-$a/tools/bin/configforge-codec";done
grep '100% tests passed' log-sdk log-check
