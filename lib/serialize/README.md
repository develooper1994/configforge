# ConfigForge serialization SDK

Readers, writers, codecs and document events: INI, JSON, JSON5, TOML,
YAML, XML, properties, CBOR and TLV, behind one codec interface.
This directory is a standalone CMake project in the ConfigForge
repository. It builds only the serialization library and its required
leaves; it does not build the configuration resolver, tools or bindings.
The full ConfigForge build still uses the same sources.

## Build and install

From the repository root:

```sh
cmake -S lib/serialize -B build-serialize -DCMAKE_BUILD_TYPE=Release
cmake --build build-serialize --config Release
ctest --test-dir build-serialize -C Release --output-on-failure
cmake --install build-serialize --config Release --prefix ./sdk-serialize
```

Static is the default. Use `-DBUILD_SHARED_LIBS=ON` for a shared library,
preferably in a separate build directory. For a narrower SDK, select
formats with the existing `CF_WITH_*` options (for example
`-DCF_WITH_YAML=OFF -DCF_WITH_TOML=OFF`); the installed feature header
describes the chosen build. The YAML parser defaults to the built-in one.
External YAML backends and XML, if selected, need their corresponding
dependencies. Use a separate install prefix from full ConfigForge,
especially when building with different options.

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
