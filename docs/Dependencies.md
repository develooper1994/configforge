# Dependencies and their licences

The bill of materials, split by who needs what:

1. **Using the library** - what a program that links ConfigForge needs.
   For the default build, nothing but a C89 compiler and its C library.
2. **Using the tools** - dependencies of the shipped command-line tools,
   in addition to the ConfigForge libraries they use.
3. **Developing the library** - what building its tests and gates
   needs, in two kinds: libraries that get linked into a test build, and
   binary tools that are run and never linked.
4. **Continuous integration** - what the CI jobs install.

Tool dependencies belong to the executable that uses them. A combined
release can include these dependencies without making them part of the SDK's
public headers, exported targets or link metadata.

A machine-readable SBOM (SPDX 2.3) is generated for each build from the
options it was configured with, at `<build>/configforge.spdx.json`, and
installed beside the licence. It is generated rather than written so it
cannot describe a build that was not made.

`gate.dependencies` fails the build if CMake looks for any package or
program that this page does not name - a dependency added without
saying so here is a broken build, not a stale document.

## 1. Using the library

| Component | Licence | When | Notes |
| --------- | ------- | ---- | ----- |
| ConfigForge | Zlib | always | this repository; see [`LICENSE`](../LICENSE) and D-36 |
| C standard library | the platform's | always | C89 functions only; the locale-sensitive ones are forbidden (Conventions.md) |
| POSIX: `stat`, `opendir`, `environ` | the platform's | POSIX builds | part of the system C library |
| Linux: `inotify`, `poll` | the platform's | Linux builds | system calls, through the C library |
| BSD and macOS: `kqueue` | the platform's | macOS and BSD builds | in the system C library |
| Windows: kernel32, shell32 | the platform's | Windows builds | `CommandLineToArgvW` is shell32's; every Windows toolchain links both by default |
| Windows: ws2_32 (Winsock) | the platform's | Windows builds | `cf_serve_report`'s socket (C-10c-m); the build and `configforge.pc` link it, and a program built from the single-file amalgamation adds it itself |

That is the whole list for a default build: no third-party dependency.
TOML is built in like INI and JSON, with its own parser. One format is
not, and has to be asked for:

| Library | Licence | When | Notes |
| ------- | ------- | ---- | ----- |
| libfyaml 0.9.1 or later | MIT | `CF_YAML_BACKEND=libfyaml`; YAML is read by the built-in parser otherwise (D-69) | reading YAML as YAML 1.2 says, all of yaml-test-suite (D-62). Found as `libfyaml.h` and a library named `fyaml`; its version from the `libfyaml.pc` beside the library, and one before 0.9.1, which hangs on malformed input, is refused. Its header needs C11, so `yaml.c` is compiled as C11 in such a build; not on MSVC. Ubuntu 26.04's `libfyaml-dev` is 0.9.4 |
| libyaml | MIT | `CF_YAML_BACKEND=libyaml` | reading YAML 1.1, everywhere, MSVC included; writing YAML is done here, by hand, for either. Found as `yaml.h` and a library named `yaml`, which every packager agrees on |
| sqlite3 | public domain | `CF_WITH_SQLITE=ON`, off by default | the store: a source that reads typed values with their writer's note, and `cf_store_set`, which writes them in one transaction. Found as `sqlite3.h` and a library named `sqlite3` |
| zlib 1.2.13 or later | Zlib | `CF_WITH_ZLIB=ON`, with `CF_WITH_COMPRESS`; off by default | gzip: the deflate bodies and the CRC-32, the framing being read here (D-198). Found as `zlib.h` and a library named `z`; an older one (CVE-2022-37434) is refused when the build is configured, when it is compiled and when it runs. zlib-ng in its compatible build does as well. Its memory is the arena's |
| libzstd 1.5.0 or later | BSD-3-Clause, or GPL-2.0; ConfigForge takes the BSD one | `CF_WITH_ZSTD=ON`, with `CF_WITH_COMPRESS`; off by default | zstd: the frames, walked here first (D-199). Found as `zstd.h` and a library named `zstd`; an older one is refused at the same three times as zlib. Only its whole-buffer call is used: the streaming decoder before 1.6.0 has CVE-2026-124851. Its context (about 160 KB) is libzstd's own memory, freed before `cf_unpack` returns; the library itself still allocates nothing outside its arenas |
| none | - | `CF_WITH_INFLATE=ON`, with `CF_WITH_COMPRESS`, never with `CF_WITH_ZLIB`; off by default | gzip read by `lib/compress/src/inflate.c`, written for this library (D-202) |
| liblzma 5.2.0 or later, never 5.6.0 or 5.6.1 | 0BSD from 5.6.0, public domain before | `CF_WITH_LZMA=ON`, with `CF_WITH_COMPRESS`; off by default | xz, read only (D-203). Found as `lzma.h` and a library named `lzma`. The two releases with the backdoor (CVE-2024-3094) and older ones are refused when the build is configured, when it is compiled and when it runs. Its single-threaded decoder alone is used, with a bound on its memory, which is an arena's and freed before `cf_unpack` returns |
| liblz4 1.9.4 or later | BSD-2-Clause | `CF_WITH_LZ4=ON`, with `CF_WITH_COMPRESS`; off by default | lz4 frames, read only, walked here first (D-203). Found as `lz4frame.h` and a library named `lz4`; an older one (CVE-2021-3520) is refused at the same three times. Its context, two blocks at most, is its own memory, freed before `cf_unpack` returns |

The formats the design names and the build does not yet have - XML and
SQLite (D-23) - would each add a row here when they arrive.

The single-file amalgamation needs the same and nothing else: no build
system, no generated header, no options.

## 2. Using the tools

| Library | Licence | When | Notes |
| ------- | ------- | ---- | ----- |
| sqlite3 | public domain | Building `configforge query`, currently selected by `CF_WITH_SQLITE` | SQL engine of the tool. The same build option enables the library's SQLite store, listed above (D-246). |
| libpq | PostgreSQL | `CF_WITH_PQ=ON`, with `CF_WITH_SQLITE`, `CF_WITH_INI` and the tools. Off by default. | `configforge query` reading a PostgreSQL table (D-246). Found by CMake's `FindPostgreSQL`. |
| libjq (`jq.h`, `libjq`) | MIT | `CF_WITH_JQ=ON` in a Linux tools build, off by default | jq filters through the libjq 1.7 literal-number API. No SDK target links it. Debian and Ubuntu provide `libjq-dev`. |

The jq opt-in build and installed dependency checks are specified in
[Q-17-m](plan/Q-data.md#q-17-m) and the
[SDK and tools study](research/sdk-tool-boundary.md).

## 3. Developing the library

### 3a. Libraries, linked only into test builds

| Library | Licence | Used for |
| ------- | ------- | -------- |
| libkqueue (`pkg-config: libkqueue`) | BSD-2-Clause | `CF_WAKE_KQUEUE=ON` on Linux: building and testing the macOS and BSD wait handle on a machine that is neither. Ubuntu 24.04 only (it left the archive in 26.04): CI's kqueue job runs there, and `EXTRA=kqueue` is skipped on 26.04 |
| Threads (pthreads, through CMake's `Threads`) | the platform's | `test_threads`, the threading contract (D-14) under real threads |
| zlib (CMake's `ZLIB`) | Zlib | the compressed-input example (`examples/c/inflate.c`, Y-14); skipped when absent. The example does not use the library's own method: the program's zlib inflates in its repair |

### 3b. Binary tools, run and never linked

| Tool | Licence | Needed for |
| ---- | ------- | ---------- |
| CMake (`find_package` of `PkgConfig`, `Threads`, `Python3`, and `ConfigForge` in the install gate) | BSD-3-Clause | the build, the gates, `scripts/verify.cmake` |
| CMake `PythonInterp` module (Python 3.8+) | BSD-3-Clause (CMake), PSF-2.0 (Python) | four-mode JSON contract test only, when both `CF_BUILD_JSON_MODE_PILOT` and `CF_BUILD_TESTING` are enabled; not a runtime dependency |
| Valgrind (`valgrind`) | GPL-2.0-or-later | `verify -DEXTRA=valgrind` (tier 2) and the CI job `valgrind`: every unit test under memcheck; also CI's `bench-gate`, which counts the instructions of one read under callgrind (D-111); not linked |
| CBMC (`cbmc`) | BSD-4-Clause | the bounded proofs (`docs/Safety.md`); not linked |
| Frama-C 33.0 (`frama-c`; opam) | LGPL-2.1-only | `EXTRA=eva` (tier 2) and the workflow `eva`: EVA over `port`, `numeric` and `base` (`tests/eva`, `.eva-accepted.txt`); not linked |
| opam 2.6.1 (`opam`) | LGPL-2.1-only with linking exception | installs Frama-C for `eva` (release binary checked by SHA-256); not linked |
| libabigail (`abidiff`) | Apache-2.0 WITH LLVM-exception | `verify -DEXTRA=abi` (tier 2): the shared library against the last release's (D-56); not linked |
| wasi-libc, lld (`wasm-ld`), Node.js (`node`) | Apache-2.0 WITH LLVM-exception, MIT | `verify -DEXTRA=wasm` (tier 2): the library and its unit tests for wasm32-wasi (and the playground, D-162), run under Node's WASI (`scripts/check/wasi_run.js`); wasi-libc is linked into what is built for wasm32 |
| GNU Bash (`bash`) | GPL-3.0-or-later | `doctor.action`: the GitHub Action's and the pre-commit hook's scripts (`actions/doctor`), on a Unix host; not linked, and not needed to build |
| Ninja (`ninja`), `ccache` (optional) | Apache-2.0, GPL-3.0-or-later | `scripts/verify.cmake` uses them where installed (D-50): faster, not required; neither is linked |
| a C89 compiler: GCC, Clang or MSVC | GPL-3.0-or-later with the GCC Runtime Library Exception; Apache-2.0 WITH LLVM-exception; proprietary | compiling. None of their code ends up in a program except each one's own runtime support, under its exception |
| a C++98 compiler, the same three | as above | the C++03 wrapper's example and test |
| clang, clang++ | Apache-2.0 WITH LLVM-exception | `EXTRA=clang` in `scripts/verify.cmake`: the suite under a second compiler |
| musl, through `musl-gcc` (musl-tools) | MIT | `EXTRA=compilers`: the suite against a second C library |
| tcc (the Tiny C Compiler) | LGPL-2.1-or-later | `EXTRA=compilers`: the suite under a compiler that shares nothing with GCC |
| pcc (the Portable C Compiler) | BSD-2-Clause | `EXTRA=compilers`: the same, from the other end of C's history |
| git (`find_package` of `Git`) | GPL-2.0-only | `scripts/verify.cmake -DSOURCE=index` and `scripts/format.cmake`, which ask it what is staged or changed; `actions/doctor/changes.sh` (`doctor.action` runs it; the Doctor action when `config` is given), which reads each changed file at the base and the head; `EXTRA=conformance`, which fetches the suites below at pinned commits; the build, which asks it for the commit `cf_build_id()` reports (`scripts/generate/buildid.cmake`) - without it the id is empty |
| Python 3 (`python3`, or `python` on Windows) | PSF-2.0 | `scripts/prestage.cmake` runs `scripts/check/check_text.py`; `scripts/generate/amalgamate.py`, `scripts/check/check_formats.py`, `scripts/check/conformance.py`; `bindings/python` (the `configforge` package, ctypes, standard library only, and `configforge_doctor`) and their tests, `python.binding` (shared builds) and `doctor.python` |
| Java 11+ (`Java` in CMake; `java` with `jdk.compiler`) | distribution's licence; OpenJDK: GPL-2.0-only WITH Classpath-exception-2.0 | optional `conformance.properties_java` (D-134), using the local source-file launcher; runtime-only images without the compiler module do not run the test. Not linked or required to build the library |
| scikit-build-core, build | MIT | Python wheel/source packaging only: the root `pyproject.toml` uses scikit-build-core to build the shared library with CMake; `python -m build` is the optional frontend. Neither is a runtime dependency or needed for a normal CMake build |
| MkDocs, Pygments | BSD-2-Clause | Documentation site only, pinned in `scripts/docs/requirements.txt`; the built-in theme and search, with code highlighted at build time. No dependency of the library or language bindings |
| Conan | MIT | the Conan recipe, `conanfile.py`, and its CI job |
| vcpkg | MIT | the overlay port in `packaging/vcpkg`, and its CI job |
| pkg-config | GPL-2.0-or-later | finding libkqueue; the install gate's pkg-config consumer |
| libFuzzer (part of LLVM) | Apache-2.0 WITH LLVM-exception | `CF_FUZZ`, `EXTRA=fuzz`: the coverage-guided harnesses in `tests/fuzz` |
| MemorySanitizer and clang's extra UBSan groups (clang's compiler-rt, `libclang-rt-21-dev`) | Apache-2.0 WITH LLVM-exception | the `msan` and `ubsan-strict` presets, `EXTRA=msan`, `EXTRA=ubsan-strict` and the CI jobs of those names. MSan follows initialised memory in shadow memory and needs every library in the program built with it, so the `msan` preset builds with expat, sqlite and C++ off, and **MSan covers no build with expat, libyaml, libfyaml or sqlite**: those are read by the `yaml` job and `EXTRA=yaml` (the built-in YAML parser it does cover) |
| zlib 1.4 (the source release, checked against its SHA-256 in CI) | Zlib | the CI job `msan` only: built with MemorySanitizer so that `examples/c/inflate.c` (`example.inflate`) runs instrumented; never linked into ConfigForge |
| AFL++ (`afl-fuzz`, `afl-clang-fast`; Ubuntu's `afl++` package, 4.33c on 26.04) | Apache-2.0 | `EXTRA=afl` and the CI job `afl`: the libFuzzer harnesses of `tests/fuzz` under a second fuzzer (`scripts/check/afl.cmake`); not linked |
| GNU coreutils (`nproc`, optional) | GPL-3.0-or-later | `scripts/check/afl.cmake` only enables a second AFL++ worker on CI when four logical CPUs are available; missing tools or fewer CPUs retain the serial path |
| gitleaks 8.30.1 (the release binary, checked against its checksum by `setup.sh` and CI) | MIT | the CI job `secrets`: every commit for a committed secret (`.gitleaks.toml`); by hand with `setup.sh`'s copy |
| osv-scanner 2.7.0 (the release binary, checked as above) | Apache-2.0 | the CI job `osv`: `bindings/rust/Cargo.lock`, `scripts/docs/requirements.txt` and `scripts/buildenv/semgrep-requirements.txt` against OSV's database; by hand with `setup.sh`'s copy |
| `ossf/scorecard-action` (a GitHub Action, pinned by commit) | Apache-2.0 | `.github/workflows/scorecard.yml`: the weekly OpenSSF Scorecard run and the badge in `README.md`; no code of it is in a build |
| gcovr | BSD-3-Clause | `EXTRA=coverage`: line coverage from gcov's data |
| setarch (util-linux) | GPL-2.0-or-later | `EXTRA=tsan`: running the thread-sanitised suite with address randomisation off |
| clang-format 22 (`clang-format-22` or `clang-format`; one major version: `cmake/ConfigForgeClangFormat.cmake`; pinned from PyPI by `setup.sh` and CI, LLVM 22 on Windows) | Apache-2.0 WITH LLVM-exception | `gate.format.c`, the `format` target, `scripts/format.cmake` |
| clang-tidy | Apache-2.0 WITH LLVM-exception | `CF_CLANG_TIDY=ON` |
| cmake-format, cmake-lint (cmakelang) | GPL-3.0 | `gate.format.cmake`, `gate.cmake.lint` |
| cppcheck | GPL-3.0-or-later | the `analyze` preset |
| shellcheck (`shellcheck-py`, 0.11.0.1) | GPL-3.0-or-later | `gate.shellcheck`; pinned from PyPI by `setup.sh` and CI |
| ruff 0.17.6 | MIT | `gate.ruff`; pinned as above |
| actionlint (`actionlint-py`, 1.7.12.25) | MIT | `gate.actionlint`; pinned as above |
| codespell 2.4.3 | GPL-2.0-only | `gate.codespell`; pinned as above |
| lychee 0.24.2 (the release binary, checked against its checksum by `setup.sh` and CI) | Apache-2.0 OR MIT | `gate.links`: the links and anchors inside the repository; the weekly `links` job checks those to other sites |
| include-what-you-use (`iwyu`, Ubuntu's package) | NCSA | the CI job `iwyu`: the libraries' sources include what they use; no gate in verify, as its output differs by version |
| Infer 1.3.0 (the release tarball, checked against its checksum by `setup.sh` and CI) | MIT | `EXTRA=infer` (tier 2) and the CI job `infer`: Pulse, buffer overrun and liveness over the libraries' sources (`scripts/check/infer.py`, `.infer-ignore.txt`); not linked |
| Mull 0.39.1 with LLVM 21 (the release packages, checked against their checksums by `setup.sh` and CI) | Apache-2.0 | `EXTRA=mutation` and the workflow `mutation`: the unit tests against mutants of `lib/*/src`, run by `mull-runner-21` on a build with `clang-21` (`scripts/check/mutation.py`, `.mutation-floors.txt`); not linked |
| semgrep 1.186.0 (PyPI; `setup.sh` and CI install it with every package's hash, `scripts/buildenv/semgrep-requirements.txt`; the pinned checkers above are `tools-requirements.txt`, cmakelang on macOS `cmakelang-requirements.txt`, DuckDB `duckdb-requirements.txt`, all made by `requirements-lock.py`) | LGPL-2.1-only | `gate.semgrep`: the project's rules in `.semgrep/`, each with a fixture; no rule from the registry, no metrics |
| DuckDB 2.0.1 (PyPI, with its hash) | MIT | the test `codec.duckdb`, in the CI job `query-remote` and wherever a Python has it or `CF_TEST_DUCKDB` names one; nothing links it |
| Rust: `rustc`, `cargo`, `clippy`, `rustfmt` (`setup.sh` installs 1.99.1 with rustup, checked against its published checksum) | MIT OR Apache-2.0 | `bindings/rust`, and `CF_RUST`: the Rust examples and `cargo test`; clippy and rustfmt check the crate |
| cc 1.11.1, with find-msvc-tools 0.1.15 and shlex 2.0.1 (crates.io, pinned with their checksums in `bindings/rust/Cargo.lock`) | MIT OR Apache-2.0 | the Rust crate's build only (D-70): `build.rs` compiles the C sources with it; cargo runs `--locked` |
| .NET 8 SDK (`dotnet`) | MIT | `bindings/dotnet` (M-3, D-172): `dotnet.test` in a shared build builds the assembly and runs its tests; not linked, and the library builds without it |
| Microsoft.NET.Test.Sdk 17.11.1, xunit 2.9.2, xunit.runner.visualstudio 2.8.2 (NuGet, pinned with their hashes in `bindings/dotnet/ConfigForge.Tests/packages.lock.json`) | MIT, Apache-2.0, Apache-2.0 | the .NET binding's tests only; `dotnet.test` restores in locked mode. The assembly itself has no package dependency |
| Microsoft.Extensions.Configuration 8.0.0, and for the tests Microsoft.Extensions.DependencyInjection and Microsoft.Extensions.Options.ConfigurationExtensions 8.0.0 (NuGet, pinned with their hashes in the projects' `packages.lock.json`) | MIT | the assembly `ConfigForge.Extensions.Configuration` alone, a provider of .NET's own configuration (Y-55); `ConfigForge` itself does not need it |
| Go 1.21 or later (`go`, `gofmt`) | BSD-3-Clause | `bindings/go` (M-1, D-171): `go.test` under `-DCF_GO=ON` writes the amalgamation and runs `gofmt`, `go vet` and `go test`; not linked into the library, and the library builds without it. The package has no module dependency |
| GNU binutils: `nm`, `objdump`, `size` | GPL-3.0-or-later | `gate.symbols`, `gate.abi`, library size measurements |
| JSONTestSuite, toml-test, yaml-test-suite, json5-tests, cbor-test-vectors (test data, fetched and never vendored) | MIT, MIT, MIT, MIT, none stated | `EXTRA=conformance` (tier 2): each reader against its standard's own suite (`docs/Conformance.md`); the documents are read, never run |
| json5 0.17.3 (PyPI, pinned by `setup.sh` in its Python environment, `/opt/cf-tools`) | Apache-2.0 | `EXTRA=conformance`: the reference reader JSON5's values are compared with; without it that column is skipped |
| fastavro 1.14.0 (PyPI) | MIT | `scripts/check/avro_fixtures.py`, run by hand to write `tests/conformance/avro_values.json`; neither the build nor a test runs it |
| protobuf 7.37.1 and grpcio-tools 1.86.1 (PyPI) | BSD-3-Clause, Apache-2.0 | `scripts/check/protobuf_fixtures.py`, run by hand to write `lib/config/tests/protobuf_vectors.h`; neither the build nor a test runs it |
| Apache Thrift's compiler (0.19.0) and `thrift` 0.25.0 (PyPI) | Apache-2.0 | `scripts/check/thrift_fixtures.py`, run by hand to write `lib/config/tests/thrift_vectors.h`; neither the build nor a test runs it |
| FlatBuffers' compiler, `flatc` 2.0.8 | Apache-2.0 | `scripts/check/flatbuffers_fixtures.py`, run by hand to write `lib/config/tests/flatbuffers_vectors.h`; neither the build nor a test runs it |
| Cap'n Proto's compiler, `capnp` 1.0.1 | MIT | `scripts/check/capnp_fixtures.py`, run by hand to write `lib/config/tests/capnp_vectors.h`; neither the build nor a test runs it |

The serialization SDK provides a second first-party CMake package,
`ConfigForgeSerialize`. Its installed-consumer test uses `find_package`
against a staged copy built from this repository. The full ConfigForge
build neither downloads nor links that package.

Every tool in 2b is optional except CMake and a compiler: a gate whose
tool is missing is not registered, and the build says which.

A tool's licence binds the tool, not what it reads: running a GPL
formatter over this code does not change the code's licence.

### 3c. The build environment (`scripts/buildenv`)

What `setup.sh` installs is the tools above. These are what make the
environment itself, and what `freebsd.sh` boots; none is needed to
build or test on a machine that already has the tools.

| Component | Licence | Used for |
| --------- | ------- | -------- |
| Ubuntu 26.04 (the `ubuntu:26.04` image; the `ubuntu-base` tarball) | each package its own; Canonical's image terms | the base of the container and of the WSL distribution, checked against `SHA256SUMS` |
| Podman, or Docker | Apache-2.0 | building and running `Containerfile`; the release's Alpine build, run locally |
| WSL | proprietary (Microsoft) | `wsl-distro.ps1`: the environment on a drive of your choosing |
| QEMU (`qemu-system-x86`, `qemu-utils`) | GPL-2.0-only | `freebsd.sh`: the virtual machine |
| OpenSSH client | BSD-style | `freebsd.sh`: copying the tree in and running the suite |
| FreeBSD 14 (the official BASIC-CI image) | BSD-2-Clause | `freebsd.sh`: the real kqueue, checked against `CHECKSUM.SHA256` |

## 4. Continuous integration

| Component | Licence | Used for |
| --------- | ------- | -------- |
| `actions/checkout` | MIT | every CI job |
| `actions/upload-artifact`, `actions/download-artifact` | MIT | the release workflow: carrying each platform's archive to the job that publishes them; `bench-gate` and `.github/workflows/bench.yml`: carrying the quick and the full results of the benchmark (D-111) |
| `actions/cache` | MIT | the libfuzzer corpus, and the fetched sources of the benchmark's comparison (`bench-smoke`, `compare`), keyed on the hash of `bench/compare/libraries.cmake` |
| yyjson | MIT | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| libxml2 | MIT | `fuzz_xmldiff` only (K-4d): the second XML parser, its SAX2 interface, for well-formedness; fetched by `scripts/bench/fetch.cmake -DFUZZ=ON` at a pinned commit (v2.15.4), built from its own sources into that one target by the `diffs` CI job and by hand, optional and off by default, never linked into a library, a tool or a default build, never shipped |
| simdjson | Apache-2.0 OR MIT | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| RapidJSON | MIT, but for `bin/jsonchecker/` (the JSON licence), which is not built | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| cJSON | MIT | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| libyaml | MIT | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| rapidyaml (with the c4core it carries) | MIT | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| tomlc17 | MIT | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| toml++ | MIT | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| tinycbor | MIT | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| mpack | MIT | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| msgpack-c | BSL-1.0 | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| libbson (of the MongoDB C driver, with the jsonsl it carries, MIT) | Apache-2.0 | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| inih | BSD-3-Clause | the benchmark's comparison, `bench/compare/`, fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| libConfuse | ISC | the comparison of whole libraries, `bench/compare/whole/` (D-281), fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped; its scanner is made by the runner's flex (BSD-2-Clause) |
| libucl | BSD-2-Clause | the comparison of whole libraries, `bench/compare/whole/` (D-281), fetched by `scripts/bench/fetch.cmake` at a pinned commit, built by CI only, never shipped |
| the `alpine:3.20` image (musl, BusyBox, Alpine's gcc) | MIT; GPL-2.0-only; GPL-3.0-or-later with the runtime exception | the Alpine CI job, and the release's static Linux build. Static linking puts musl's code in Doctor, so the archive carries musl's `COPYRIGHT`, fetched from musl's repository at the version linked |
| `actions/setup-go`, `actions/setup-dotnet` | MIT | the `go` and `dotnet` jobs of `ci.yml`: the bindings' toolchains |
| `bazel-contrib/setup-bazel` | MIT | the `recipes` job: Bazel, for `packaging/bazel` |
| `conda-incubator/setup-miniconda` | MIT | the `conda` job: Miniforge, for `packaging/conda` |
| Meson, PlatformIO (from PyPI), Zephyr (by commit), Espressif's image `espressif/idf` (by digest) | Apache-2.0 | the `recipes`, `zephyr` and `esp-idf` jobs: each registry's own tool builds its recipe (D-263) |
| OPA, CUE (release binaries by checksum) | Apache-2.0 | the `recipes` job: the Guide's rules on a report (`examples/recipes/report.rego`, `report.cue`) |
| `pypa/cibuildwheel` | BSD-2-Clause | `release.yml`'s `wheels` job: a Python wheel for each platform |
| `pypa/gh-action-pypi-publish` | BSD-3-Clause | `release.yml`'s `publish-pypi` job, by trusted publishing (D-183) |
| `rust-lang/crates-io-auth-action` | MIT or Apache-2.0 | `release.yml`'s `publish-crates` job: the token crates.io gives this run (D-183) |
| `actions/dependency-review-action` | MIT | `.github/workflows/dependency-review.yml`: a pull request that adds a dependency with a moderate or worse vulnerability, or under GPL-2.0-only, GPL-3.0-only or AGPL-3.0-only, fails |
| GitHub CLI (`gh`, on the runner) | MIT | the release workflow: creating the release |
| Ubuntu packages: libkqueue-dev, cppcheck, clang, clang-tidy, clang-format, locales | as above | the jobs that name them |

## 5. Fetches

No code reaches a build of this repository unpinned and unseen. Every line
of a workflow, script, CMake file, benchmark or packaging file that
downloads or clones (`git clone`, `git fetch`, `curl -`, `wget `,
`Invoke-WebRequest`, `file(DOWNLOAD`, `FetchContent_Declare`,
`ExternalProject_Add`) has an entry in `scripts/check/fetches.txt`: the
file, the URL prefix, and how it is held: `sha256` (and where it is
checked), `commit` (the 40-hex, or where it is), or `data` (why no code
runs from it). `gate.fetches` fails on a fetch line with no entry and on
an entry with no line; it does not prove the hash is checked, the third
field is for the reviewer. `gate.permissions` holds every workflow's
top-level token read-only. The benchmark's and the conformance suites'
fetches (`scripts/bench/fetch.cmake`, `scripts/verify.cmake`) are by commit
and are not seen by the gate, which looks for the commands as written.
