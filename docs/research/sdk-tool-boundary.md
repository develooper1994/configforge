# SDK and command-line tools

The SDK serves programs that embed ConfigForge. Its contract includes the
libraries, public headers, generated feature header, CMake targets and
pkg-config files. Command-line tools serve users and scripts. They can use
the SDK and add their own dependencies without changing that contract.

## What the build separates today

| Area | Current boundary | Consequence |
| ---- | ---------------- | ----------- |
| SDK build | `CF_BUILD_TOOLS=OFF` skips `tools/`. The full and serialization libraries still build. `lib/serialize` also has its own installable `ConfigForgeSerialize` package. | Consumers can already build without the executables. |
| Dispatch | `configforge` finds and starts sibling executables. `configforge-codec` links the serialization library and tool support. | An optional engine can live in a dedicated executable, with the front end still working when that engine or executable is absent. |
| Query | `tools/CMakeLists.txt` selects `configforge-query` through `CF_WITH_SQLITE`. The tool links SQLite for its SQL engine. The same option enables the SDK's SQLite store and adds SQLite to the full library's static link metadata. | A release can omit `query` even with the other tools enabled. Turning it on today also changes the SDK. `CF_WITH_PQ` is scoped to the query tool and shows how a second engine dependency can stay private. |
| Doctor | The `doctor` executable goes into the `tools` install component. `configforge_doctor`, when built, is also an exported library, and the full install includes Doctor's headers. | An executable, a reusable library and header installation need separate accounting. The location of their sources under `tools/` does not settle the classification. |
| Distribution | The Python wheel and vcpkg recipe disable tools. Native release staging can bundle libraries and executables together. The `tools` install component contains executables, while shared ConfigForge libraries needed by some of those executables are installed separately. | A bundled archive is compatible with separate dependency contracts. A tools-component install alone is not a self-contained distribution for shared builds. |

These checks can be repeated on Linux from the repository root:

```sh
cmake -S . -B build-sdk -DCF_BUILD_TOOLS=OFF -DCF_BUILD_TESTING=OFF -DCF_BUILD_EXAMPLES=OFF
cmake -S . -B build-tools -DCF_BUILD_TOOLS=ON -DCF_WITH_SQLITE=OFF
cmake --build build-sdk
cmake --install build-sdk --prefix "$PWD/stage-sdk"
cmake -S tests/consumer -B build-consumer -DCMAKE_PREFIX_PATH="$PWD/stage-sdk"
cmake --build build-consumer
cmake --build build-tools --target help
```

The installed consumer tests the full and serialization targets. The tools
target list contains `configforge_codec` and omits `configforge_query` in
the SQLite-off build. Both consumers ran against the SDK-only install in
the Linux Cloud build. Its two `.pc` files and generated feature header
were identical to those of the tools build. The static tools-only stage
contained five executables, and its dispatcher ran `codec formats`.

With SQLite 3.46.1 enabled in a shared Linux build, `readelf -d` showed
`libsqlite3.so.0` in both `libconfigforge.so` and `configforge-query`.
`libconfigforge_serialize.so` had no SQLite dependency. Only the full SDK's
`.pc` file gained `-lsqlite3` in `Libs.private`. The query tool returned the
expected `web 8080` row from a JSON document. The test used a workspace copy
of Debian's SQLite headers marked as system headers so GCC's C90 warnings
did not apply to the third-party header.

## Rules for libjq

- **Build.** `CF_WITH_JQ` defaults to `OFF` and is active only when tools are
  built. Do not probe libjq in an SDK-only or jq-disabled build. In an
  enabled tools build, check the header, library and required API together
  at configuration time. Verify literal-number behaviour separately for
  the actual build of libjq. Scope any include paths or compiler settings
  that libjq headers require to the tool target.
- **Link.** Link libjq privately into `configforge-jq`. Keep the adapter
  and `jv` values inside the tool. Read with the serialization APIs and emit
  through the same APIs, with no intermediate JSON text. The dispatcher,
  other tools and SDK targets have no link to libjq. Never put a tool
  dependency in the SDK feature header, installed CMake targets,
  pkg-config files, public symbols, amalgamation or bindings.
- **Run.** A disabled dispatcher command must give the documented error
  without loading libjq. For the enabled executable, test the existing
  time and memory stop condition in a CLI process. The SDK's memory limits
  do not control libjq's own allocations or evaluation.
- **Ship.** A dynamic build must resolve the intended jq library from the
  installed executable. A static build still incorporates libjq and may
  require its own transitive link dependencies. A package that includes
  the executable must account for its engine and required notices. Record
  the dependency on the tool in the release manifest or SBOM. The current
  generated SBOM has a single main package entry, so a tool relationship
  needs its own entry before an enabled distribution can claim that scope.
  The native release smoke test names five executables today. A distribution
  that enables jq must add a staged invocation of the optional executable.

## Checks at the package boundary

| Build or installation | Evidence to collect |
| --------------------- | ------------------- |
| SDK only, with libjq unavailable and with it installed | Configure and install without jq discovery or an executable. Build and run the external CMake consumer. Compare SDK exports, feature headers, static pkg-config flags and public symbols with the SDK from a jq-enabled build of the same SDK options. Compare dependency metadata rather than archive bytes. |
| Tools with jq disabled | The dispatcher reports the disabled command and exits 2. Other tools still run on a machine without libjq. |
| Tools with jq enabled | Missing or incompatible libjq is a configuration error. For a compatible dependency, verify a filter using installed binaries, inspect the tool's load or static link dependencies, and confirm that the executable owns the release dependency and its notices. Exercise static and shared packaging where supported. |
| A cross-compiled SDK | Configure without host tools or target libjq. Any tools for the developer's machine are built with the host toolchain in a separate build directory. |

## Follow-on work

The jq card can enforce the boundary within the existing build. The next
independent candidate is `query`: separate selection of the SQL executable
from selection of the SQLite SDK store. The proof is a working installed
`query` with the SDK store disabled and the full SDK's metadata unchanged.
Preserve the existing SQLite-enabled route during that change.

In a link experiment, the existing query objects linked against the
SQLite-store-off SDK archive and the SQLite runtime. The same document
query still returned `web 8080`. The archive had no unresolved `sqlite3_*`
symbols, and the executable carried the SQLite dependency. This covers the
link and a sample query. A separate build option still needs a clean compile
and the query test suite in both SDK store configurations.

A separate tools build against an already installed SDK is a further step.
The `codec` dependency is a starting point. Audit shared tool support and
users of the internal API first, including `query`; an installed public SDK
cannot promise those symbols. Reuse the current combined build and native
release scripts until an installed-SDK tools build and both packaging paths
have their own checks. The build boundary does not require separate source
repositories or release schedules.
