# Linked application: writeback and MessagePack

This compares the repository's `examples/c/start.c`, which does not save or
read MessagePack. It links the static library. All builds are Linux x86-64,
GCC 14.2, CMake MinSizeRel, without LTO or section garbage collection, with
built-in YAML. The example's output is byte-identical across builds.

| Build | ELF `.text` | ELF `.rodata` | GNU size `text` subtotal |
| --- | ---: | ---: | ---: |
| Both enabled | 220,412 B | 35,680 B | 330,907 B |
| Writeback disabled, MessagePack enabled | 213,249 B | 34,368 B | 320,784 B |
| Both disabled | 208,295 B | 33,440 B | 313,398 B |

GNU size's `text` also counts sections other than `.text` and `.rodata`.
The subtotal can vary with link flags and build ID; the two individual
sections above are the code and plain read-only data. These numbers are
not firmware flash or RAM, or a new budget reference.

A paired test independently varied only MessagePack (on the starting dev
commit `f3e93fa9`, YAML disabled on both builds). `start` retained the codec
object in its on-build link map even though it did not request the codec.
On versus off, `.text` decreased by 4,989 bytes and `.rodata` by 896 bytes;
the GNU `size` text subtotal decreased by 7,389 bytes. A separate consumer
read `81 a1 61 2a` through a `msgpack` document source and reported `a=42`
in the on build. The off build returned the explicit disabled-format error.
The codec registry has a reference to MessagePack, so applications that use
the registry pull it in without explicitly asking for it.

## Repeat the application measurements

From the repository root, run once per pair of settings:

```sh
b=build-size-on-on
cmake -S . -B "$b" -DCMAKE_BUILD_TYPE=MinSizeRel -DBUILD_SHARED_LIBS=OFF \
  -DCF_YAML_BACKEND=builtin -DCF_WITH_WRITEBACK=ON -DCF_WITH_MSGPACK=ON
cmake --build "$b" --target start test_overrides test_emit test_msgpack settings
"$b/examples/c/start" > "$b/start.txt"
size "$b/examples/c/start"
size -A "$b/examples/c/start"
ctest --test-dir "$b" --output-on-failure \
  -R 'unit\.test_(overrides|emit|msgpack)$|example\.settings'
```

Repeat in different build directories with writeback off, then with both
off. Compare the example output with `cmp`. The settings example tests both
a successful save in the full build and a refusal without overwriting the
file in the compact build. The export test stays enabled when writeback is
disabled. The CMake option applies to the library build, not independently
to two executables linking the same installed package. It is not an
additional installed save library.
