# Building and packaging

How to build ConfigForge, what each option, profile and limit does, how large the
result is, where it has run, how it is packaged, and the checks that hold these
claims. The short form is in the [README](../README.md#install).

## Build

```sh
cmake --preset default && cmake --build --preset default && ctest --preset default
```

Before a commit, everything:

```sh
cmake -P scripts/format.cmake                    # format and lint what changed
cmake -DSOURCE=index -P scripts/verify.cmake     # every preset, on what is staged
cmake -DMODE=quick -P scripts/verify.cmake       # the default preset only
```

Written in CMake rather than a shell script so they run wherever the
build does. `scripts/README.md` lists the options.

| Preset | What it is for |
| ------ | -------------- |
| `default` | C89 conformance, full warning set |
| `sanitize` | AddressSanitizer and UndefinedBehaviorSanitizer |
| `analyze` | GCC `-fanalyzer` symbolic execution, plus cppcheck when present |
| `portable` | every opportunistic upgrade disabled, output compared against `default`; built `-O2` |
| `tsan` | the thread sanitiser over the whole suite (`EXTRA=tsan` in `verify.cmake`) |
| `fuzz` | libFuzzer on every reader of untrusted bytes, with ASan and UBSan; clang (`EXTRA=fuzz`) |
| `coverage` | line coverage of the library, held above a floor (`EXTRA=coverage`) |
| `mutation` | the libraries with Mull's plugin, for `EXTRA=mutation` (clang 21, Linux) |
| `minimal` | every optional part but the codecs off, short limits (64-byte keys) and a 1024-byte stack budget, for very small targets; built `-Os` |
| `full` | Every part that builds on a host with sqlite3. |
| `server` | Every format, XML too, and every source but SQLite and preferences. |
| `misra` | The build a MISRA C checker runs against: minimal, one thread, no reals. |
| `embedded-json` | JSON alone, for a device: no files, no reals, one thread, nesting 16. |
| `embedded-cbor` | CBOR alone, for a device: no files, no reals, one thread, nesting 16. |

`minimal` also drops every function and object no program reaches (`CF_GC_SECTIONS`). `CF_LTO` is link-time optimisation, off by default, since the stack budget cannot measure its frames. `portable` and `minimal` are optimised on purpose: inlining merges frames, so a stack
frame that fits in a Debug build can break the budget in a release one.

### Profiles

A profile is a named set of options (`-DCF_PROFILE=<name>`); one given on
the command line still wins, and a build directory keeps the profile it
was configured with. `cmake/profiles/` has the files, and
`-DCF_PROFILE_FILE=<file>` reads one of your own.

<!-- matrix:begin profiles -->
| Profile | Library code | What it is for |
| ------- | -----------: | -------------- |
| `full` | 974.6 KB | Every part that builds on a host with sqlite3, zlib, zstd, liblzma and lz4. |
| `default` | 936.4 KB | What a plain build gives: the formats that need nothing, reals, threads. |
| `minimal` | 494.7 KB | Codecs only, short limits, a 1 KB stack budget, unreached code dropped. |
| `misra` | 695.3 KB | The build a MISRA C checker runs against: minimal, one thread, no reals. |
| `embedded-json` | 413.6 KB | JSON alone, for a device: no files, no reals, one thread, nesting 16. |
| `embedded-cbor` | 377.8 KB | CBOR alone, for a device: no files, no reals, one thread, nesting 16. |
| `server` | 967.0 KB | Every format, XML too, and every source but SQLite and preferences. |
<!-- matrix:end profiles -->

What each profile sets:

<!-- matrix:begin features -->
| Option | full | default | minimal | misra | embedded-json | embedded-cbor | server |
| ------ | ---- | ------- | ------- | ----- | ------------- | ------------- | ------ |
| `CF_WITH_INI` | on | on | on | on | off | off | on |
| `CF_WITH_JSON` | on | on | on | on | on | off | on |
| `CF_WITH_TOML` | on | on | on | on | off | off | on |
| `CF_WITH_PROPERTIES` | on | on | on | on | off | off | on |
| `CF_WITH_CSV` | on | on | on | on | off | off | on |
| `CF_WITH_JSONL` | on | on | on | on | off | off | on |
| `CF_WITH_CBOR` | on | on | on | on | off | on | on |
| `CF_WITH_MSGPACK` | on | on | off | on | off | off | on |
| `CF_WITH_BSON` | on | on | off | on | off | off | on |
| `CF_WITH_UBJSON` | on | on | off | on | off | off | on |
| `CF_WITH_SMILE` | on | on | off | on | off | off | on |
| `CF_WITH_ION` | on | on | off | on | off | off | on |
| `CF_WITH_BENCODE` | on | on | off | on | off | off | on |
| `CF_WITH_AVRO` | on | on | off | on | off | off | on |
| `CF_WITH_PROTOBUF` | on | on | off | on | off | off | on |
| `CF_WITH_THRIFT` | on | on | off | on | off | off | on |
| `CF_WITH_FLATBUFFERS` | on | on | off | on | off | off | on |
| `CF_WITH_CAPNP` | on | on | off | on | off | off | on |
| `CF_WITH_HCL` | on | on | off | on | off | off | on |
| `CF_WITH_HOCON` | on | on | off | on | off | off | on |
| `CF_WITH_KDL` | on | on | off | on | off | off | on |
| `CF_WITH_PLIST` | on | on | off | on | off | off | on |
| `CF_WITH_TLV` | on | on | on | on | off | off | on |
| `CF_WITH_COMPOSE` | on | on | off | off | off | off | on |
| `CF_WITH_COMPRESS` | on | off | off | off | off | off | on |
| `CF_WITH_ZLIB` | on | off | off | off | off | off | on |
| `CF_WITH_INFLATE` | off | off | off | off | off | off | off |
| `CF_WITH_ZSTD` | on | off | off | off | off | off | on |
| `CF_WITH_LZMA` | on | off | off | off | off | off | off |
| `CF_WITH_LZ4` | on | off | off | off | off | off | off |
| `CF_WITH_PATTERN` | on | off | off | off | off | off | on |
| `CF_WITH_XML` | on | on | off | off | off | off | on |
| `CF_WITH_HTML` | on | on | off | off | off | off | on |
| `CF_WITH_YAML` | on | on | on | on | off | off | on |
| `CF_WITH_SQLITE` | on | off | off | off | off | off | off |
| `CF_WITH_PREFERENCES` | off | off | off | off | off | off | off |
| `CF_WITH_ENV` | on | on | on | on | on | on | on |
| `CF_WITH_CLI` | on | on | on | on | on | on | on |
| `CF_WITH_SECRETS` | on | on | on | on | on | on | on |
| `CF_WITH_REGISTRY` | on | on | on | on | on | on | on |
| `CF_WITH_SEARCH` | on | on | on | on | on | on | on |
| `CF_WITH_DIR` | on | on | off | off | off | off | on |
| `CF_WITH_DOTENV` | on | on | off | off | off | off | on |
| `CF_WITH_EMIT` | on | on | off | off | off | off | on |
| `CF_WITH_DOM` | on | on | off | on | on | on | on |
| `CF_WITH_WRITEBACK` | on | on | off | off | off | off | on |
| `CF_WITH_DOCEDIT` | on | on | off | off | off | off | on |
| `CF_WITH_SCHEMA` | on | on | on | on | on | off | on |
| `CF_WITH_INCLUDE` | on | on | on | on | on | on | on |
| `CF_WITH_LIVE` | on | on | on | on | on | on | on |
| `CF_WITH_MEMBERS` | on | on | on | on | on | on | on |
| `CF_WITH_STREAM` | on | on | off | on | off | off | on |
| `CF_WITH_IMAGE` | on | on | off | off | off | off | on |
| `CF_WITH_INSITU` | on | on | off | on | on | on | on |
| `CF_WITH_LAZY` | on | on | off | on | on | on | on |
| `CF_WITH_IMAGE_SHARE` | on | off | off | off | off | off | on |
| `CF_WITH_REPORT` | on | on | off | off | off | off | on |
| `CF_WITH_REAL` | on | on | off | off | off | off | on |
| `CF_WITH_CXX` | on | on | on | off | off | off | on |
| `CF_YAML_BACKEND` | auto | auto | builtin | builtin | auto | auto | auto |
| `CF_PLATFORM` | auto | auto | auto | auto | auto | auto | auto |
| `CF_NO_STDIO` | off | off | off | off | off | off | off |
| `CF_NO_STDLIB` | off | off | off | off | off | off | off |
| `CF_SINGLE_THREADED` | off | off | off | on | on | on | off |
| `CF_FORCE_PORTABLE` | off | off | off | on | on | on | off |
| `CF_GC_SECTIONS` | off | off | on | on | on | on | off |
| `CF_LTO` | off | off | off | off | off | off | off |
| `CF_C89_ONLY` | off | off | on | on | on | on | off |
| `CF_LANES_BACKENDS` | all | all | c89 | scalar | c89 | c89 | all |
| `CF_KEY_MAX` | 256 | 256 | 64 | 64 | 64 | 64 | 256 |
| `CF_MESSAGE_MAX` | 256 | 256 | 128 | 128 | 128 | 128 | 256 |
| `CF_PATH_MAX` | 512 | 512 | 256 | 256 | 256 | 256 | 512 |
| `CF_MAX_DEPTH` | 32 | 32 | 32 | 32 | 16 | 16 | 32 |
| `CF_STREAM_WINDOW` | 4096 | 4096 | 4096 | 4096 | 4096 | 4096 | 4096 |
| `CF_STACK_BUDGET` | 2048 | 2048 | 1024 | 2048 | 1024 | 1024 | 2048 |
| `CF_FIXED_LIMITS` | off | off | on | off | off | off | off |
<!-- matrix:end features -->

<!-- matrix:begin options -->
Options: `CF_ANALYZER` `CF_BUILD_BENCH` `CF_BUILD_DOCTOR`
`CF_BUILD_EXAMPLES` `CF_BUILD_JSON_MODE_PILOT` `CF_BUILD_TESTING`
`CF_BUILD_TOOLS` `CF_C89_ONLY` `CF_CLANG_TIDY` `CF_COVERAGE`
`CF_COVERAGE_MCDC` `CF_CPPCHECK` `CF_ENABLE_GATES` `CF_FIXED_LIMITS`
`CF_FORCE_PORTABLE` `CF_FORMATS` `CF_FUZZ` `CF_FUZZ_ENGINE`
`CF_FUZZ_SANITIZE` `CF_GC_SECTIONS` `CF_GO` `CF_HARDEN`
`CF_LANES_BACKENDS` `CF_LTO` `CF_NO_STDIO` `CF_NO_STDLIB` `CF_PLATFORM`
`CF_PROFILE` `CF_PROFILE_FILE` `CF_RUST` `CF_SANITIZE`
`CF_SANITIZE_MEMORY` `CF_SANITIZE_STRICT` `CF_SANITIZE_THREAD`
`CF_SINGLE_THREADED` `CF_SOURCES` `CF_STREAM_WINDOW` `CF_TOOLS`
`CF_WAKE_KQUEUE` `CF_WERROR` `CF_WITH_AVRO` `CF_WITH_BENCODE`
`CF_WITH_BINARY_FORMATS` `CF_WITH_BSON` `CF_WITH_CAPNP` `CF_WITH_CBOR`
`CF_WITH_CLI` `CF_WITH_COMPOSE` `CF_WITH_COMPRESS` `CF_WITH_CSV`
`CF_WITH_CXX` `CF_WITH_DIR` `CF_WITH_DOCEDIT` `CF_WITH_DOM`
`CF_WITH_DOTENV` `CF_WITH_EMIT` `CF_WITH_ENV` `CF_WITH_FLATBUFFERS`
`CF_WITH_HCL` `CF_WITH_HOCON` `CF_WITH_HTML` `CF_WITH_IMAGE`
`CF_WITH_IMAGE_SHARE` `CF_WITH_INCLUDE` `CF_WITH_INFLATE` `CF_WITH_INI`
`CF_WITH_INSITU` `CF_WITH_ION` `CF_WITH_JSON` `CF_WITH_JSONL`
`CF_WITH_KDL` `CF_WITH_LAZY` `CF_WITH_LIVE` `CF_WITH_LZ4` `CF_WITH_LZMA`
`CF_WITH_MEMBERS` `CF_WITH_MSGPACK` `CF_WITH_PATTERN` `CF_WITH_PLIST`
`CF_WITH_PREFERENCES` `CF_WITH_PROPERTIES` `CF_WITH_PROTOBUF`
`CF_WITH_REAL` `CF_WITH_REGISTRY` `CF_WITH_REPORT` `CF_WITH_SCHEMA`
`CF_WITH_SEARCH` `CF_WITH_SECRETS` `CF_WITH_SMILE` `CF_WITH_SQLITE`
`CF_WITH_STREAM` `CF_WITH_TEXT_FORMATS` `CF_WITH_THRIFT` `CF_WITH_TLV`
`CF_WITH_TOML` `CF_WITH_UBJSON` `CF_WITH_WRITEBACK` `CF_WITH_XML`
`CF_WITH_YAML` `CF_WITH_ZLIB` `CF_WITH_ZSTD` `CF_YAML_BACKEND`
`CF_YAML_INCLUDE_DIR` `CF_YAML_LIBRARY`.
The limits are in the table below.
<!-- matrix:end options -->

### Leaving parts out

What a program does not use, it need not carry. Each part below is on
by default; turned off, its functions remain - a program links against
any build - and each one refuses by name instead of doing nothing, so a
drop-in directory a build cannot read never looks like an empty one
(D-38).

<!-- matrix:begin parts -->
| Option | What goes | Code it saves (x86_64, `-Os`) | Code it saves (Cortex-M4, soft float, `-Os`) |
| ------ | --------- | ------------------------------: | -----------------------------------------: |
| `CF_WITH_EMIT` | cf_emit and every encoder | 152.9 KB | 97.5 KB |
| `CF_WITH_JSON` | the JSON and JSON5 codec, which Report Replay and Doctor read | 109.4 KB | 72.4 KB |
| `CF_WITH_YAML` | the YAML codec | 45.4 KB | 29.5 KB |
| `CF_WITH_DOCEDIT` | a document changed in its own bytes, cf_docedit | 43.5 KB | 26.2 KB |
| `CF_WITH_TOML` | the TOML codec | 39.0 KB | 25.3 KB |
| `CF_WITH_PROTOBUF` | the Protocol Buffers codec made from a descriptor set | 29.2 KB | 19.1 KB |
| `CF_WITH_TLV` | the TLV codecs made from a layout | 27.0 KB | 18.4 KB |
| `CF_WITH_SCHEMA` | a JSON Schema read as the contract, cf_defset_schema | 26.2 KB | 18.3 KB |
| `CF_WITH_REAL` | floating point and its exact formatter | 25.9 KB | 20.4 KB |
| `CF_WITH_THRIFT` | the Thrift codec made from the compiler's JSON | 23.2 KB | 15.6 KB |
| `CF_WITH_FLATBUFFERS` | the FlatBuffers codec made from a binary schema | 21.9 KB | 14.6 KB |
| `CF_WITH_PLIST` | the property list codecs | 21.0 KB | 15.2 KB |
| `CF_WITH_CAPNP` | Cap'n Proto by its compiled schema, through cf_schema_codec | 19.7 KB | 13.8 KB |
| `CF_WITH_INCLUDE` | include, import and expressions in a document (CF_EXT_*, .cfx. files) | 19.3 KB | 11.9 KB |
| `CF_WITH_AVRO` | the Avro container codec | 18.0 KB | 12.4 KB |
| `CF_WITH_REPORT` | the provenance report, Report Replay, the JSON Schema writer - and Doctor | 16.9 KB | 11.4 KB |
| `CF_WITH_CBOR` | the CBOR codec | 16.6 KB | 10.9 KB |
| `CF_WITH_STREAM` | documents read a window at a time; without it a stream is read whole | 15.7 KB | 10.1 KB |
| `CF_WITH_KDL` | the KDL codec | 13.8 KB | 9.3 KB |
| `CF_WITH_ION` | the ION codec | 13.4 KB | 9.2 KB |
| `CF_WITH_MEMBERS` | a contract for the tables of a list, and for tables a user names | 12.6 KB | 7.7 KB |
| `CF_WITH_INI` | the INI codec | 11.3 KB | 6.8 KB |
| `CF_WITH_LIVE` | reloading a configuration, cf_live | 10.2 KB | 7.3 KB |
| `CF_WITH_CSV` | the CSV and TSV codecs | 9.3 KB | 5.9 KB |
| `CF_WITH_MSGPACK` | the MessagePack codec | 8.8 KB | 6.0 KB |
| `CF_WITH_SMILE` | the SMILE codec | 8.5 KB | 5.8 KB |
| `CF_WITH_PROPERTIES` | the Java .properties reader | 7.3 KB | 4.4 KB |
| `CF_WITH_BSON` | the BSON codec | 7.3 KB | 5.4 KB |
| `CF_WITH_HCL` | the HCL codec | 7.1 KB | 4.7 KB |
| `CF_WITH_UBJSON` | the UBJSON codec | 7.0 KB | 5.1 KB |
| `CF_WITH_HOCON` | the HOCON codec | 6.7 KB | 4.5 KB |
| `CF_WITH_CLI` | the command line as a source, and response files | 6.5 KB | 3.7 KB |
| `CF_WITH_IMAGE` | the binary snapshot image | 6.5 KB | 4.1 KB |
| `CF_WITH_SEARCH` | a program's files in its platform's places, and up a project | 5.8 KB | 3.7 KB |
| `CF_WITH_BENCODE` | the BENCODE codec | 5.7 KB | 3.7 KB |
| `CF_WITH_DIR` | the drop-in directory source | 4.0 KB | 2.4 KB |
| `CF_WITH_DOTENV` | the .env source | 2.0 KB | 1.1 KB |
| `CF_WITH_JSONL` | the JSON Lines codec | 1.7 KB | 1.1 KB |
| `CF_WITH_REGISTRY` | the Windows Registry source | 1.6 KB | 1.0 KB |
| `CF_WITH_SECRETS` | a directory of secrets and systemd's credentials | 1.6 KB | 1.0 KB |
| `CF_WITH_ENV` | the environment as a source | 1.3 KB | 0.6 KB |

Leaving out TOML, EMIT, REAL, REPORT, IMAGE, INI, DOTENV and DIR together takes the library from 936 KB to 698 KB.
<!-- matrix:end parts -->

For applications which read existing files and export snapshots but never
save changes back to a writable source, configure with
`-DCF_WITH_WRITEBACK=OFF`. This does not disable `cf_emit` or `cf_emit_file`.
A program which never needs MessagePack can additionally configure with
`-DCF_WITH_MSGPACK=OFF`. Setting the feature off in an application header
cannot change a prebuilt library: configure the library itself. The default
and full profiles keep both features.

A static link with `--gc-sections` already drops functions a program never
calls; the options are for what it cannot drop - a shared library, the
amalgamation, and code reached through a table, as every codec is.
`cf_has_feature()` and every provenance report say which parts a build
has.

### Limits and the stack budget

Every limit is a fixed buffer, and every buffer is stack, so how long a
key may be and how much stack a function may take are one trade - and
it is yours to make (D-37):

| Option | Default | What it bounds, and what it costs |
| ------ | ------- | --------------------------------- |
| `CF_KEY_MAX` | 256 | longest key, terminator included, so 255 bytes; held by every error and by the flattener and decoders |
| `CF_MESSAGE_MAX` | 256 | longest error message; every `cf_error` holds one |
| `CF_PATH_MAX` | 512 | longest file path; the directory source holds several |
| `CF_MAX_DEPTH` | 32 | deepest nesting; the decoders recurse once per level |
| `CF_STACK_BUDGET` | 2048 | bytes a library function's frame may take; `0` measures without checking |

The rest of the limits, and the fixed ones, are on [Limits](Limits.md).

```sh
cmake -B build -DCF_KEY_MAX=64 -DCF_MESSAGE_MAX=128 -DCF_PATH_MAX=256 -DCF_STACK_BUDGET=1024
```

The build measures every frame with the compiler's own figures and
checks it against the budget after the library links:

```text
stack: largest frame 1792 bytes (cf_gen_digits), within 2048
```

The full table is in `build/configforge-stack.txt`. When a frame does
not fit, the build lists every one that does not, by how much, and the
feature it belongs to - so the choice is between named options, not a
guess. To ask "what if" without rebuilding:

```sh
cmake -DOBJDIR=build/CMakeFiles -DBUDGET=1024 -P scripts/check/stack.cmake
```

At the default limits the largest frame is the exact float formatter's
(`CF_WITH_REAL`), and the largest the library always has is about 1.3 KB.
Without floating point and with 64-byte keys every function fits in a
kilobyte, which the `minimal` preset checks on every verify.

A frame is one link of a call chain: a thread also needs room for
`CF_MAX_DEPTH` levels of a decoder's recursion. GCC and Clang report
frame sizes; MSVC does not, and there the budget is not checked.

### Versions

The version is written once, in `lib/config/include/configforge/cf_version.h`;
everything else reads it, and `gate.version` fails if a copy disagrees.
A release is that version dated in `CHANGELOG.md` and tagged:

```sh
cmake -DTO=x.y.z -P scripts/release/version.cmake     # header, vcpkg, Cargo and Python manifests, CHANGELOG section
git tag -a vx.y.z -m "ConfigForge x.y.z" && git push origin vx.y.z
```

`cf_version()` is the version and `cf_build_id()` the commit it was
built from (`configforge doctor --version` prints both), so two builds of one
version can still be told apart.

### From a release

GitHub supplies the source zip and tar archives for each release tag.
Uploaded archives carry the amalgamation and a built library with a
front door and Doctor for Linux, Windows and macOS; `SHA256SUMS` covers those
uploaded archives, not GitHub's generated source downloads. From 1.3.0
each uploaded file also has a signed provenance attestation - which
workflow, commit and runner built it - that
`gh attestation verify <file> -R develooper1994/configforge` checks. The Linux
archive's SBOM is published beside it as `configforge-<v>-linux-x86_64-musl.spdx.json`
and verified the same way. The Linux archive is built against musl and linked statically:
`bin/configforge` and `bin/configforge-doctor` run on any x86-64 Linux
with nothing installed beside them, and the Windows `configforge.exe` and
`configforge-doctor.exe` need no Visual C++ redistributable.
Every archive is made by the suite's own build after the suite has
passed on that platform (`.github/workflows/release.yml`).

### From a package manager

```sh
conan create . --build=missing -tf packaging/conan/test_package
vcpkg install configforge --overlay-ports=packaging/vcpkg
```

Both build from this checkout and are tested against it in CI: Conan
with every `CF_WITH_*` as a recipe option (`with_yaml` brings libyaml
from ConanCenter), vcpkg with a `yaml` feature. Either way the package
carries the library and its headers, and `find_package(ConfigForge)`
gives `ConfigForge::configforge`; its `serialize` component gives the
readers and writers alone, `ConfigForge::configforge_serialize`.

For Python, `python -m pip install .` from a virtual environment builds
and installs a wheel with the native library inside. `python -m build`
creates the source distribution and builds its wheel. For Rust,
`cmake -DWORK=<new-directory> -P scripts/release/package_rust.cmake` makes a
verified standalone crate containing its native sources. Both paths
need CMake and a C compiler when building, and publish nothing.

### The programs by themselves

The programs under `tools/` use the public interface alone, so they also build over a
library that is installed already (D-345):

```sh
cmake -S . -B build -DCF_TOOLS=none -DCF_BUILD_DOCTOR=ON -DCMAKE_INSTALL_PREFIX=sdk
cmake --build build --target install
cmake -S tools -B build-tools -DCMAKE_PREFIX_PATH=$PWD/sdk
cmake --build build-tools
```

What the library was built with decides what they can do; `-DCF_TOOLS=codec,diff` picks
some of them.

### From a build that is not CMake

The install carries a relocatable `configforge.pc`:

```sh
cc app.c $(pkg-config --cflags --libs configforge)
```

### Without a build system

```sh
python3 scripts/generate/amalgamate.py . out
cc -std=c89 -Iout out/configforge.c myapp.c
```

Two files, any compiler, no `make` and no CMake; the file carries the licence at
its top. Generated from the real
sources, and the amalgamation gate compiles and runs it on every commit,
so the fallback is tested rather than merely present. There used to be a
hand-written `Makefile` for this; it needed updating in step with
`CMakeLists.txt` eight times and was never run by anyone. See `D-31`.

## A quick build

The library alone, without the tests, the programs and the examples, is a few seconds' work:

```sh
cmake -B build -G Ninja -DCF_BUILD_TESTING=OFF -DCF_TOOLS=none -DCF_BUILD_EXAMPLES=OFF
cmake --build build
```

- **Ninja** uses every processor by itself; with Make say `--parallel`.
- **One library** is `cmake --build build --target configforge`, or `configforge_serialize` for the formats alone.
- **Fewer formats and sources** (`CF_FORMATS`, `CF_SOURCES`) are fewer files to compile.
- **After an edit**, `-DBUILD_SHARED_LIBS=ON -DCMAKE_LINK_DEPENDS_NO_SHARED=ON` saves linking every test again.
- **ccache** is asked for as in any project: `-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache`.

## Targets

Where the library has run, and how it was shown. A target moves up as a
device or an emulator run becomes available (`docs/targets.txt`).

<!-- matrix:begin targets -->
| Target | Shown by | Where | Note |
| ------ | -------- | ----- | ---- |
| x86-64 Linux, glibc | CI runner | job `gates` | - |
| x86-64 Linux, musl (Alpine) | CI runner | job `alpine` | - |
| arm64 Linux, glibc | CI runner | job `arm64` | - |
| x86-64 Windows, MSVC | CI runner | job `matrix` | - |
| arm64 macOS, Apple clang | CI runner | job `matrix` | - |
| x86-64 Linux, tcc and pcc | CI runner | job `compilers` | - |
| armv7 Linux | qemu | job `targets` | - |
| Cortex-M | built only | job `cortex-m` | M4, soft float, minimal profile, library only |
| s390x Linux (big-endian) | qemu | job `targets` | - |
| i386 Linux | qemu | job `targets` | - |
| riscv64 Linux | not tried | - | planned (docs/Roadmap.md) |

### Run locally

| Target | Note |
| ------ | ---- |
| wasm32-wasi (Node's WASI) | run by scripts/verify.cmake -DEXTRA=wasm, not by CI |
<!-- matrix:end targets -->

## Gates

The build enforces what the design claims, because a claim the build does not check is
a claim that decays.

| Gate | Checks |
| ---- | ------ |
| conformance | `-std=c89 -pedantic -Werror` |
| portability | full suite under `CF_FORCE_PORTABLE`, output compared byte for byte |
| layering | `lib/config/src/core` includes nothing from `sources`, `platform` or `serialize`; no component includes one its `cf_component` declaration (`cmake/ConfigForgeComponent.cmake`) does not allow it |
| cversion | no file is compiled above C89 that `cf_source_needs_c` does not declare |
| profiles | every profile file is complete, and `default` is the options' own defaults |
| detection | only `cf_port.h` and `port.c` may test compiler macros |
| symbols | no locale-sensitive libc function; every export prefixed `cf_` |
| amalgamation | the single-file build compiles as C89 and runs |
| interface | what including the library costs: no unexpected system header, no size jump |
| install | a separate project finds the package, compiles against it and runs |
| formats | every format string against what `cf_fmt` supports |
| version | `cf_version.h` against project(), the vcpkg, Cargo and Python manifests, and the CHANGELOG's newest section |
| abi | the exports match `cmake/configforge.symbols` and `cmake/configforge.internal.symbols` |
| apiref | `docs/API.md` is what `scripts/generate/apiref.cmake` makes from the headers |
| limits | `docs/Limits.md`'s numbers are what `scripts/generate/limits.cmake` reads from the build options and the sources, and the decisions, tests and links it names exist |
| manual | every path and test that [the safety manual](compliance/safety-manual.md) cites exists (D-235) |
| matrix | this page's feature tables match the build, recorded sizes and target evidence |
| text | no NUL and no CR in a tracked text file |
| dependencies | CMake looks for nothing `docs/Dependencies.md` does not name |
| sbom | the SPDX bill of materials is generated from the configured options |
| format | `clang-format` and `cmake-format`, reporting rather than rewriting |
| cmake lint | `cmake-lint` over every build file |
| headers | every public header compiles standalone as C89 |
| golden | `explain()` output compared line by line against a fixed expectation |
| locale | the suite runs under a comma-decimal and a Turkish locale |

The gates that drive the compiler with a GCC-style command line - headers,
amalgamation, install, interface - run under GCC and Clang. They are
about the sources rather than the compiler, and MSVC has no C89 mode to
ask for; under MSVC the library and every test are built at `/W4 /WX` and
the suite runs, which is the check that compiler can give.

Beyond the gates, `test_fuzz` corrupts valid documents and requires every
reader to return rather than crash. It runs one fixed seed in the suite,
so a failure is reproducible, and fresh seeds under the sanitiser in CI.
It found an out-of-bounds read in the binary image reader on its first
run.

`test_starve` does the same for the resource dimension: it runs the whole
pipeline in a fixed buffer, shrinking it byte by byte, and requires that
every size either works correctly or fails with a reason. It found a
window where construction succeeded and returned an empty
configuration.

