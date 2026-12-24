# ConfigForge serialization SDK

Readers, writers, codecs and document events: INI, JSON, JSON5, TOML,
YAML, XML, properties, CBOR, MessagePack and TLV, behind one codec interface.
This directory is a standalone CMake project in the ConfigForge
repository. It builds only the serialization library and its required
leaves; it does not build the configuration resolver, tools or bindings.
The full ConfigForge build still uses the same sources.

## What you need

* CMake 3.10 or newer, and a C89 compiler: GCC, Clang, Apple Clang or
  Visual Studio. No C++ compiler and no Python.
* XML, which is off by default, needs Expat with its header
  (`libexpat1-dev`, `brew install expat`, `vcpkg install expat`).
* Nothing else: every other format, YAML included, is built in (libyaml or
  libfyaml can be chosen for YAML with `CF_YAML_BACKEND`).

## Build and install

From the repository root:

```sh
cmake -S lib/serialize -B build-serialize -DCMAKE_BUILD_TYPE=Release
cmake --build build-serialize --config Release
ctest --test-dir build-serialize -C Release --output-on-failure
cmake --install build-serialize --config Release --prefix ./sdk-serialize
```

Static is the default. Use `-DBUILD_SHARED_LIBS=ON` for a shared library,
preferably in a separate build directory. Use a separate install prefix
from full ConfigForge, especially when building with different options.

The prefix then holds (`.lib` and `.dll` on Windows):

```text
sdk-serialize/include/configforge/       cf_serialize.h and the headers it includes
sdk-serialize/lib/libconfigforge_serialize.a
sdk-serialize/lib/cmake/ConfigForgeSerialize/
sdk-serialize/share/doc/configforge-serialize/LICENSE
```

It can be moved or copied to another directory: no file in it holds the
path it was installed to.

## Choose the formats

Each format is an option of the first command:

| Option | Default | Formats |
| ------ | ------- | ------- |
| `CF_WITH_JSON` | ON | JSON and JSON5 |
| `CF_WITH_TOML` | ON | TOML |
| `CF_WITH_YAML` | ON | YAML |
| `CF_WITH_INI` | ON | INI |
| `CF_WITH_PROPERTIES` | ON | Java `.properties` |
| `CF_WITH_CBOR` | ON | CBOR |
| `CF_WITH_MSGPACK` | ON | MessagePack |
| `CF_WITH_BSON` | ON | BSON |
| `CF_WITH_UBJSON` | ON | UBJSON |
| `CF_WITH_SMILE` | ON | Smile |
| `CF_WITH_ION` | ON | Ion |
| `CF_WITH_BENCODE` | ON | Bencode |
| `CF_WITH_AVRO` | ON | Avro's container file; needs JSON |
| `CF_WITH_PROTOBUF` | ON | Protocol Buffers, by a descriptor set |
| `CF_WITH_THRIFT` | ON | Thrift's binary and compact protocols, by its compiler's JSON |
| `CF_WITH_FLATBUFFERS` | ON | FlatBuffers, by its compiler's binary schema |
| `CF_WITH_CAPNP` | ON | Cap'n Proto messages by their compiled schema (`cf_schema_codec`) |
| `CF_WITH_PLIST` | ON | Property lists |
| `CF_WITH_HCL` | ON | HCL, its values |
| `CF_WITH_HOCON` | ON | HOCON, one document |
| `CF_WITH_KDL` | ON | KDL 2, a node is a key |
| `CF_WITH_TLV` | ON | TLV, by a layout you give |
| `CF_WITH_XML` | OFF | XML, through Expat |

These serve several formats at once: `CF_WITH_EMIT` (every writer),
`CF_WITH_REAL` (floating point), `CF_WITH_DOM` (the read-only tree),
`CF_WITH_LAZY` (a few values of a large document) and
`CF_WITH_COMPOSE` (codecs made of others). An SDK for JSON alone:

```sh
cmake -S lib/serialize -B build-json -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DCF_WITH_TOML=OFF -DCF_WITH_YAML=OFF -DCF_WITH_INI=OFF \
  -DCF_WITH_PROPERTIES=OFF -DCF_WITH_CBOR=OFF -DCF_WITH_MSGPACK=OFF -DCF_WITH_BSON=OFF -DCF_WITH_UBJSON=OFF -DCF_WITH_SMILE=OFF -DCF_WITH_ION=OFF -DCF_WITH_BENCODE=OFF -DCF_WITH_AVRO=OFF -DCF_WITH_PROTOBUF=OFF -DCF_WITH_THRIFT=OFF -DCF_WITH_FLATBUFFERS=OFF -DCF_WITH_CAPNP=OFF -DCF_WITH_PLIST=OFF -DCF_WITH_HCL=OFF -DCF_WITH_HOCON=OFF -DCF_WITH_KDL=OFF \
  -DCF_WITH_TLV=OFF
cmake --build build-json --config MinSizeRel
cmake --install build-json --config MinSizeRel --prefix ./sdk-json
```

A format that was left out is refused by name and never guessed at:
`cf_codec_by_name("toml")` answers `NULL`. The installed
`cf_build_options.h` says what the build holds.

## A first program

The directory `examples/serialize_sdk` is a project of its own that checks a
document:

```sh
cmake -S examples/serialize_sdk -B build-example -DCMAKE_PREFIX_PATH="$PWD/sdk-json"
cmake --build build-example
echo '{"a": }' > bad.json
./build-example/checkdoc json bad.json      # bad.json:1:7: expected a value
./build-example/checkdoc toml bad.json      # toml: not in this build of the SDK
```

With Visual Studio the program is `build-example\Debug\checkdoc.exe`; a
shared SDK's DLL (`sdk-json\\bin`) must be on `PATH` or beside it.

## Use from another CMake project

Configure your consumer with `-DCMAKE_PREFIX_PATH=/path/to/sdk-serialize`:

```cmake
find_package(ConfigForgeSerialize 2 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE ConfigForge::configforge_serialize)
```

Or keep the whole ConfigForge checkout as a source dependency:

```cmake
add_subdirectory(path/to/configforge/lib/serialize build-configforge-serialize)
target_link_libraries(my_app PRIVATE ConfigForge::configforge_serialize)
```

Include `<configforge/cf_serialize.h>` in C code. Link one provider only:
if you already link the full ConfigForge library, it already contains the
serialization implementation. CMake rejects an already loaded, different
provider instead of silently reusing it. The SDK exports one public target,
not parser helpers, tests or build-only compile definitions. The generated
header supplies the public ABI settings; optional static backend packages
remain link dependencies. This entry point does not change the official
full-package release.

## What it costs

`checkdoc`, `MinSizeRel`, GCC 13.3 on x86-64 Linux, bytes (2026-12-22).
**Which formats are in** is one gain:

| SDK | archive | program, stripped |
| --- | ------: | ----------------: |
| JSON | 183,770 | 85,544 |
| the default formats | 341,748 | 167,464 |
| the default formats and XML | 354,938 | 171,560 |

**The same formats, linked with unused functions dropped** is another. Build
the SDK with `-DCMAKE_C_FLAGS="-ffunction-sections -fdata-sections"` and
link the program with `-Wl,--gc-sections`. The archive grows, the program
shrinks:

| SDK | archive | program, stripped |
| --- | ------: | ----------------: |
| JSON | 248,986 | 43,912 |
| the default formats | 466,188 | 121,736 |

## When it does not work

| What you see | Why, and what to do |
| ------------ | ------------------- |
| `Could not find a package configuration file provided by "ConfigForgeSerialize"` | `CMAKE_PREFIX_PATH` does not name the install prefix; give it as an absolute path |
| `CF_WITH_XML needs expat` | Install Expat, or add its prefix to `CMAKE_PREFIX_PATH` |
| `Could NOT find EXPAT` in your own project | A static SDK with XML links Expat into your program, so your build must find it too |
| `already exposes serialization` | The project loaded full ConfigForge as well; link one of the two |
| `cannot open shared object file` or a missing DLL | A shared SDK's library directory is not where the system looks: use the static SDK, an rpath, `LD_LIBRARY_PATH`, or on Windows `PATH` |
