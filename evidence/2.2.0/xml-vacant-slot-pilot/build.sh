set -eu
inc=()
for p in src/lib/*/include; do inc+=("-I$p"); done
common=(-O3 -ffunction-sections -fdata-sections -DCF_WITH_XML=1 -DCF_INTERNAL_API=1 "${inc[@]}")
gcc "${common[@]}" -c bench.c -o bench.o
for f in src/lib/{port,base,text,numeric,lanes}/src/*.c; do gcc "${common[@]}" -c "$f" -o "$(basename "${f%.c}").o"; done
for v in base fast; do
  src=src/lib/serialize/src/xml.c
  if [[ "$v" == fast ]]; then src=xml-fast.c; fi
  gcc "${common[@]}" -c "$src" -o "$v.xml"
  gcc -Wl,--gc-sections ./*.o "$v.xml" -l:libexpat.so.1 -lm -o "$v"
done
