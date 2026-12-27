<h1 align="center">ConfigForge</h1>

![ConfigForge: Every setting has a source. Multiple inputs converge on one selected value.](docs/assets/configforge-cover.webp)

<p align="center">
  <b>Configuration resolution for C that answers <i>why</i> a value is what it is.</b><br>
  Every key keeps the chain of sources it came from: file, environment, command line, default.
</p>

<p align="center">
  <a href="https://github.com/develooper1994/configforge/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/develooper1994/configforge/actions/workflows/ci.yml/badge.svg?branch=main"></a>
  <a href="https://github.com/develooper1994/configforge/actions/workflows/cflite.yml"><img alt="ClusterFuzzLite" src="https://github.com/develooper1994/configforge/actions/workflows/cflite.yml/badge.svg?branch=main"></a>
  <a href="https://github.com/develooper1994/configforge/actions/workflows/codeql.yml"><img alt="CodeQL" src="https://github.com/develooper1994/configforge/actions/workflows/codeql.yml/badge.svg?branch=main"></a>
  <a href="https://scorecard.dev/viewer/?uri=github.com/develooper1994/configforge"><img alt="OpenSSF Scorecard" src="https://api.scorecard.dev/projects/github.com/develooper1994/configforge/badge"></a>
</p>

<p align="center">
  <a href="https://github.com/develooper1994/configforge/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/develooper1994/configforge?sort=semver"></a>
  <a href="LICENSE"><img alt="License: zlib" src="https://img.shields.io/github/license/develooper1994/configforge"></a>
  <a href="docs/Decisions.md"><img alt="C89 and later" src="https://img.shields.io/badge/C-89%20and%20later-blue"></a>
  <a href="docs/Decisions.md"><img alt="C++98 and later" src="https://img.shields.io/badge/C%2B%2B-98%20and%20later-blue"></a>
  <img alt="Zero dependencies" src="https://img.shields.io/badge/dependencies-none-brightgreen">
  <img alt="Platforms" src="https://img.shields.io/badge/platforms-Linux%20%7C%20Windows%20%7C%20macOS%20%7C%20FreeBSD%20%7C%20Cortex--M%20(built)-lightgrey">
  <img alt="Bindings" src="https://img.shields.io/badge/bindings-C%2B%2B%20%7C%20Rust%20%7C%20Python-orange">
  <a href="https://develooper1994.github.io/configforge/"><img alt="Documentation" src="https://img.shields.io/badge/docs-main-informational"></a>
</p>

<p align="center">
  <a href="docs/Features.md">Features</a> ·
  <a href="#why">Why</a> ·
  <a href="#design">Design</a> ·
  <a href="#build">Build</a> ·
  <a href="#doctor">Doctor</a> ·
  <a href="https://develooper1994.github.io/configforge/">Documentation</a>
</p>

[Searchable documentation](https://develooper1994.github.io/configforge/) follows
`main`, including unreleased work. See the
[release follow-up](docs/Roadmap.md#release-follow-up) before using an existing
release archive.

```c
#include <configforge/configforge.h>

int main(int argc, char** argv)
{
    cf_error    err = CF_ERROR_INIT;
    cf_config*  cfg;
    cf_i64      port;

    cfg = cf_app("myapp", argc, argv, &err);
    if (cfg == NULL) { fputs(err.message, stderr); return 1; }

    port = cf_get_int(cfg, "server.port", 8080);

    cf_config_free(cfg);
    return 0;
}
```

That is `examples/c/tier0.c`, compiled and run by the test suite.

```
$ MYAPP_SERVER__PORT=9090 ./tier1 --server.port=7000 --cf.explain=server.port
server.port = 7000  (int)
  cli         7000                  selected   argv[1]
  env         9090                  shadowed   MYAPP_SERVER__PORT
  default     8080                  shadowed

$ ./tier1 --server.port=99999
configuration error (validate): server.port: 99999 is outside 1..65535
  set at: argv[1]

$ ./tier1 --server.pot=1
configuration error (key): unknown key 'server.pot'; did you mean 'server.port'?
  set at: argv[1]
```

Those are `examples/c/tier1.c`. Both the success and the failure paths are
run by the test suite, so the output above cannot drift from the code.

### The rest of a setting's life

Reading a value is the first half. `examples/c/settings.c` is the second:
change one, save it, and notice the file moving underneath you.

```
$ settings
0.0.0.0:8080  log=info tls=off

$ settings --set=server.port=9000
saved settings.json
0.0.0.0:9000  log=info tls=off

$ cat settings.json
{
  "server": {
    "port": 9000
  }
}
```

The file holds what somebody configured and nothing else, so a later
release can still move a default the user never touched.

```
$ settings --explain=server.port
server.port = 9000  (int)
  settings    9000                  selected   settings.json:3:13
  default     8080                  shadowed
  cli         not present
  env         not present

$ settings --set=server.port=99999
settings: server.port: 99999 is outside 1..65535
```

Changing a setting derives a new configuration rather than altering the
old one, and the contract travels with it — so a value the original
would have refused is refused before anything is written. The old
snapshot stays valid, which is what lets another thread go on reading
it without a lock.

```
$ settings --watch
watching 1 file(s)
  settings.json
changed: no
after an edit, changed: yes
reloaded, changed: no
```

Change notification is a question you ask, never a callback: a library
that owns a thread and calls you back has made a threading decision that
belongs to you. Every line above is produced by the test suite, so none
of it can drift from the code.

A program that already has an event loop can wait instead of polling:

```c
cf_watcher* w = cf_watcher_open(cfg, NULL, &err);
/* add cf_watcher_fd(w) - or cf_watcher_handle(w) on Windows - to the loop */

cf_watcher_drain(w);            /* when it is ready */
if (cf_changed(cfg)) { /* rebuild, swap, reopen the watcher */ }
```

It watches each file's directory, because editors save by renaming a
new file over the old one, so a wake-up means "ask now" and `cf_changed`
stays the answer. inotify on Linux, kqueue on macOS and the BSDs, one
event HANDLE on Windows; anywhere else opening it says so, and polling
works as before.

## Why

`get()` is easy. Precedence is easy. What nobody in C answers is which source won and
why. .NET has `GetDebugView()`, Spring Boot has `/actuator/env`, Rust has `figment`,
Git has `config --show-origin`. C has nothing.

## How fast

<!-- bench:lead:begin -->
- **JSON memory:** 148.9x simdjson-ondemand
- **TOML parse:** 4.3x tomlpp
- **TOML memory:** 3.4x tomlpp
- **INI parse:** 3.2x inih
- **YAML memory:** 1.6x libyaml
- **YAML parse:** 1.4x libyaml
- **CBOR parse:** 1.3x tinycbor
- INI memory: behind inih by 2.1x
- XML parse: behind expat by 2.1x
- CBOR memory: behind tinycbor by 2.1x
- XML memory: behind expat by 2.4x
- JSON parse: behind simdjson-ondemand by 5.5x

All lines, with the machine and compiler: [the benchmark page](docs/Performance.md).
<!-- bench:lead:end -->

## Design

* **C89 baseline**, opportunistic upgrades where the toolchain offers them
* **Flat sorted key space**, five value types; structure is a key naming convention
* **Provenance retained per key** — `get()` is the winner of the chain, not a separate path
* **One error site** — construction is fallible, reads are not
* **The declaration decides the type** — inference runs only where no contract exists
* **Serialization layer** shared by configuration files, provenance reports and replay
* **Binary snapshot image** that loads without parsing or allocating, optionally
  carrying the provenance chain so a device with no filesystem can still explain itself
* **Report Replay** — a captured production report loads as a source, reproducing
  exactly the configuration a process was running
* **Zero mandatory dependencies** in the default build

## Status

From 1.0 the C interface follows semantic versioning: within one major
version, a program built against an earlier release links and runs with
a later one. What counts as breaking, and the `abidiff` check that holds
it before every release, are D-56.

| Component | State |
| --------- | ----- |
| built and tested with GCC, Clang and MSVC; against glibc and musl; with tcc and pcc | done |
| portability layer, numeric conversion with exact shortest round-trip | done |
| value model, flat key space, provenance chain, resolver | done |
| definitions, validation, `cf_config` facade | done |
| `explain()` and `inspect()` | done |
| serialization layer: blob, sink, codecs, document events | done |
| INI and JSON codecs; file, `.env` and drop-in directory sources | done |
| command line: `--key=value`, `--key value`, `--no-key`, aliases, `@file` (opt-in) | done |
| environment with both spellings; UTF-8 arguments on Windows | done |
| provenance report, schema v1, and Report Replay | done |
| binary snapshot image, optionally carrying provenance | done |
| prefix iteration, children, array helpers | done |
| C++ wrapper, one header from C++98 to C++23 (D-47); amalgamation; ConfigForge Doctor | done |
| a value read without repeating its default: `cf::Key`, `cfg["a"]["b"]`, a bound struct (D-46) | done |
| reloading in a mode the program chooses, keys that wait for a restart (`cf_live`, D-48) | done |
| Rust binding (`bindings/rust`), no dependencies: typed keys, `settings!`, `Live` | done |
| Python binding (`bindings/python`), ctypes, standard library only (D-49); Doctor from Python | done |
| per-parameter policy (D-33) | done |
| writing an overrides file (`cf_emit`) | done |
| threading contract (D-14), reference-counted snapshots | done |
| `cf_derive`: changing a value without mutating a snapshot | done |
| change notification (`cf_changed`) | done |
| a handle an event loop can wait on (`cf_watcher`): inotify, kqueue, Windows | done |
| Doctor: SARIF, `--fail-on`, per-project and per-profile severity | done |
| TOML, as the D-23 subset: tables, arrays of tables, inline tables, every scalar but dates | done |
| a codec defined in the program, not the library (`cf_builder_file_codec`), or registered on the builder so its extension, its name and `cf_emit` know it (D-68) | done |
| what a reload changed, and where each new value came from (`cf_diff`) | done |
| the definitions as a JSON Schema for editors (`cf_schema`) | done |
| limits and the stack budget as build options, measured per feature (D-37) | done |
| parts a program can leave out, each refusing by name (D-38) | done |
| secrets kept out of diagnostics and out of freed memory | done |
| YAML 1.2 through a parser of the library's own, on by default, all of yaml-test-suite (D-69); libfyaml or libyaml by `CF_YAML_BACKEND`; typed by the contract (D-39) | done |
| XML, read and written, behind `CF_WITH_XML` (D-23, D-308) | done |
| a SQLite store - typed, written in one transaction, each value with its writer's note - behind `CF_WITH_SQLITE` | done |
| a directory of secrets, one file a key, as containers and systemd hand them over | done |
| The settings inside an HTML page, its JSON scripts and `meta` values, behind `CF_WITH_HTML` | done |
| CSV and TSV, read and written as a table of records, behind `CF_WITH_CSV` | done |
| Java `.properties`, read as java.util.Properties reads it, behind `CF_WITH_PROPERTIES` | done |
| CBOR (RFC 8949), read with each value placed by its byte, written, and chosen from content, behind `CF_WITH_CBOR` (D-91) | done |
| TLV by a layout the program gives - fixed widths or BER-TLV, nests, lists - each value placed by its tag's byte, behind `CF_WITH_TLV` (D-93) | done |
| JSON5 and JSONC (`tsconfig.json`'s dialect), a mode of the JSON reader, held to json5-tests (D-66) | done |
| the Windows Registry as a source, a subkey a section (D-30) | done |
| references between values, `${key}`, after precedence and explained (D-10) | done |
| keeping a change: `cf_write`, asking capability, permission and the contract (D-42) | done |
| a renamed key whose old spelling still configures it (D-43) | done |
| Doctor as a library (`cf_doctor.h`), and adapters for git, Spring Boot, .NET and systemd | done |
| `explain()` as JSON for one key; the report names the build that wrote it | done |
| the public interface as a symbol list, held to the headers and the library (`gate.abi`) | done |
| gsettings, macOS defaults | deferred, see D-30 |

Every line marked done is covered by the suite and by the gates below;
`cmake -P scripts/verify.cmake` is what says so.

### Targets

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
| `full` | 860.5 KB | Every part that builds on a host with sqlite3, zlib, zstd, liblzma and lz4. |
| `default` | 822.3 KB | What a plain build gives: the formats that need nothing, reals, threads. |
| `minimal` | 471.6 KB | Codecs only, short limits, a 1 KB stack budget, unreached code dropped. |
| `misra` | 649.6 KB | The build a MISRA C checker runs against: minimal, one thread, no reals. |
| `embedded-json` | 387.1 KB | JSON alone, for a device: no files, no reals, one thread, nesting 16. |
| `embedded-cbor` | 355.8 KB | CBOR alone, for a device: no files, no reals, one thread, nesting 16. |
| `server` | 852.9 KB | Every format, XML too, and every source but SQLite and preferences. |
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
Options: `CF_ANALYZER` `CF_BUILD_BENCH` `CF_BUILD_EXAMPLES`
`CF_BUILD_JSON_MODE_PILOT` `CF_BUILD_TESTING` `CF_BUILD_TOOLS`
`CF_C89_ONLY` `CF_CLANG_TIDY` `CF_COVERAGE` `CF_COVERAGE_MCDC`
`CF_CPPCHECK` `CF_ENABLE_GATES` `CF_FIXED_LIMITS` `CF_FORCE_PORTABLE`
`CF_FUZZ` `CF_FUZZ_ENGINE` `CF_FUZZ_SANITIZE` `CF_GC_SECTIONS` `CF_GO`
`CF_HARDEN` `CF_LANES_BACKENDS` `CF_LTO` `CF_NO_STDIO` `CF_NO_STDLIB`
`CF_PLATFORM` `CF_PROFILE` `CF_PROFILE_FILE` `CF_RUST` `CF_SANITIZE`
`CF_SANITIZE_MEMORY` `CF_SANITIZE_STRICT` `CF_SANITIZE_THREAD`
`CF_SINGLE_THREADED` `CF_STREAM_WINDOW` `CF_WAKE_KQUEUE` `CF_WERROR`
`CF_WITH_AVRO` `CF_WITH_BENCODE` `CF_WITH_BINARY_FORMATS` `CF_WITH_BSON`
`CF_WITH_CAPNP` `CF_WITH_CBOR` `CF_WITH_COMPOSE` `CF_WITH_COMPRESS`
`CF_WITH_CSV` `CF_WITH_CXX` `CF_WITH_DIR` `CF_WITH_DOCEDIT`
`CF_WITH_DOM` `CF_WITH_DOTENV` `CF_WITH_EMIT` `CF_WITH_FLATBUFFERS`
`CF_WITH_HCL` `CF_WITH_HOCON` `CF_WITH_HTML` `CF_WITH_IMAGE`
`CF_WITH_IMAGE_SHARE` `CF_WITH_INCLUDE` `CF_WITH_INFLATE` `CF_WITH_INI`
`CF_WITH_INSITU` `CF_WITH_ION` `CF_WITH_JSON` `CF_WITH_KDL`
`CF_WITH_LAZY` `CF_WITH_LIVE` `CF_WITH_LZ4` `CF_WITH_LZMA`
`CF_WITH_MEMBERS` `CF_WITH_MSGPACK` `CF_WITH_PATTERN` `CF_WITH_PLIST`
`CF_WITH_PREFERENCES` `CF_WITH_PROPERTIES` `CF_WITH_PROTOBUF`
`CF_WITH_REAL` `CF_WITH_REPORT` `CF_WITH_SCHEMA` `CF_WITH_SMILE`
`CF_WITH_SQLITE` `CF_WITH_STREAM` `CF_WITH_TEXT_FORMATS`
`CF_WITH_THRIFT` `CF_WITH_TLV` `CF_WITH_TOML` `CF_WITH_UBJSON`
`CF_WITH_WRITEBACK` `CF_WITH_XML` `CF_WITH_YAML` `CF_WITH_ZLIB`
`CF_WITH_ZSTD` `CF_YAML_BACKEND` `CF_YAML_INCLUDE_DIR`
`CF_YAML_LIBRARY`.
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
| `CF_WITH_EMIT` | cf_emit and every encoder | 88.3 KB | 53.5 KB |
| `CF_WITH_JSON` | the JSON and JSON5 codec, which Report Replay and Doctor read | 84.6 KB | 55.6 KB |
| `CF_WITH_DOCEDIT` | a document changed in its own bytes, cf_docedit | 43.5 KB | 26.2 KB |
| `CF_WITH_YAML` | the YAML codec | 42.2 KB | 27.5 KB |
| `CF_WITH_TOML` | the TOML codec | 38.5 KB | 25.2 KB |
| `CF_WITH_TLV` | the TLV codecs made from a layout | 27.0 KB | 18.4 KB |
| `CF_WITH_SCHEMA` | a JSON Schema read as the contract, cf_defset_schema | 26.1 KB | 18.2 KB |
| `CF_WITH_REAL` | floating point and its exact formatter | 20.8 KB | 16.9 KB |
| `CF_WITH_INCLUDE` | include, import and expressions in a document (CF_EXT_*, .cfx. files) | 19.3 KB | 11.9 KB |
| `CF_WITH_PROTOBUF` | the Protocol Buffers codec made from a descriptor set | 18.1 KB | 11.9 KB |
| `CF_WITH_REPORT` | the provenance report, Report Replay, the JSON Schema writer - and Doctor | 16.8 KB | 11.3 KB |
| `CF_WITH_PLIST` | the property list codecs | 14.8 KB | 10.8 KB |
| `CF_WITH_CBOR` | the CBOR codec | 14.5 KB | 9.5 KB |
| `CF_WITH_STREAM` | documents read a window at a time; without it a stream is read whole | 14.4 KB | 9.6 KB |
| `CF_WITH_THRIFT` | the Thrift codec made from the compiler's JSON | 14.1 KB | 9.5 KB |
| `CF_WITH_CAPNP` | Cap'n Proto by its compiled schema, through cf_schema_codec | 13.5 KB | 9.4 KB |
| `CF_WITH_FLATBUFFERS` | the FlatBuffers codec made from a binary schema | 13.5 KB | 9.1 KB |
| `CF_WITH_MEMBERS` | a contract for the tables of a list, and for tables a user names | 12.6 KB | 7.7 KB |
| `CF_WITH_AVRO` | the Avro container codec | 11.5 KB | 7.9 KB |
| `CF_WITH_KDL` | the KDL codec | 11.1 KB | 7.5 KB |
| `CF_WITH_INI` | the INI codec | 11.1 KB | 6.6 KB |
| `CF_WITH_LIVE` | reloading a configuration, cf_live | 10.2 KB | 7.3 KB |
| `CF_WITH_CSV` | the CSV and TSV codecs | 9.2 KB | 5.7 KB |
| `CF_WITH_ION` | the ION codec | 8.6 KB | 6.0 KB |
| `CF_WITH_SMILE` | the SMILE codec | 7.3 KB | 4.8 KB |
| `CF_WITH_HCL` | the HCL codec | 7.1 KB | 4.7 KB |
| `CF_WITH_MSGPACK` | the MessagePack codec | 6.9 KB | 4.4 KB |
| `CF_WITH_HOCON` | the HOCON codec | 6.6 KB | 4.5 KB |
| `CF_WITH_IMAGE` | the binary snapshot image | 6.5 KB | 4.1 KB |
| `CF_WITH_BSON` | the BSON codec | 6.3 KB | 4.5 KB |
| `CF_WITH_UBJSON` | the UBJSON codec | 6.2 KB | 4.3 KB |
| `CF_WITH_PROPERTIES` | the Java .properties reader | 5.5 KB | 3.2 KB |
| `CF_WITH_DIR` | the drop-in directory source | 4.0 KB | 2.4 KB |
| `CF_WITH_BENCODE` | the BENCODE codec | 2.7 KB | 1.9 KB |
| `CF_WITH_DOTENV` | the .env source | 2.0 KB | 1.1 KB |

Leaving out TOML, EMIT, REAL, REPORT, IMAGE, INI, DOTENV and DIR together takes the library from 822 KB to 652 KB.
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

The rest of the limits, and the fixed ones, are on [Limits](docs/Limits.md).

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
cmake -DOBJDIR=build/CMakeFiles/configforge.dir -DBUDGET=1024 -P scripts/check/stack.cmake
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

Two files, any compiler, no `make` and no CMake. Generated from the real
sources, and the amalgamation gate compiles and runs it on every commit,
so the fallback is tested rather than merely present. There used to be a
hand-written `Makefile` for this; it needed updating in step with
`CMakeLists.txt` eight times and was never run by anyone. See `D-31`.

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
| manual | every path and test that [the safety manual](docs/compliance/safety-manual.md) cites exists (D-235) |
| matrix | the README's feature tables match the build, recorded sizes and target evidence |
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

## Doctor

```sh
$ configforge doctor lint staging.json
CFD001  error   server.port  app.ini:2:1 always loses to app.ini:9:1, set later
                             by the same source; editing it has no effect
CFD010  warning user-file    supplies 2 value(s) and wins none; everything it
                             sets is shadowed, e.g. staging.ini:3:1
CFD007  error   api.token    sensitive, and supplied on the command line at
                             argv[1], which every user of the machine can read

$ configforge doctor diff prod.json staging.json
CFD002  warning server.host  same value, from 'env' here and 'user-file' there
CFD014  info    db.password  sensitive value differs (by digest)

$ configforge doctor blame server.port prod.json staging.json   # oldest first
BLAME   info    server.port  from 'cli' since staging.json: value changed, now
                             from 'cli' rather than 'env'
```

```sh
$ configforge doctor lint prod.json --baseline .configforge-baseline --fail-on warning
CFD008  warning log.level    no source configured this; the default applies

1 new finding(s): 0 error, 1 warning, 0 info; 1 accepted by the baseline

$ configforge doctor lint prod.json --format sarif > doctor.sarif   # for the pull request
```

The same rules are a library, `cf_doctor.h`, for a program that lints
itself in process - a service refusing to start in production with a
password from the command line, a test asserting there are no findings.

A baseline records what is already there as accepted, one line per
finding, so only new ones fail. The commonest way a lint tool dies is
two hundred findings on its first run against a repository that already
exists: nobody fixes two hundred things, so everybody turns the tool off
and the fifteen that mattered go with the rest. An entry that no longer
matches anything is reported — a rule that stopped firing is either a
fix worth noticing or a rule that quietly broke — but it does not fail
the build, because failing would make people stop keeping the file
rather than start pruning it.

Severity is the project's to choose, in a file of the same shape:
`CFD010 error`, `CFD011 off`, or `CFD008 error production` for one
profile. That last form is what profiles are here - a label on the
report that a rule's severity can follow, not a concept in the library.

Reports do not have to come from this library. `configforge doctor import-git` turns
`git config --list --show-origin --show-scope` into one, and every
command above runs on it unchanged - a scope that wins nothing is
CFD010 there too. `configforge doctor import-spring` does the same for Spring Boot's
`/actuator/env`, `configforge doctor import-dotnet` for .NET's `GetDebugView()`,
and `configforge doctor import-systemd` for `systemd-analyze cat-config`; none
re-implements its ecosystem's precedence, and each writes down only
what the ecosystem itself published.

Doctor reads provenance reports and never resolves configuration itself,
which is what keeps it from becoming a second implementation of every
ecosystem's precedence rules. Reports can be value-blind: presence,
origin, length and a digest, which is everything an audit needs and
nothing a leak would want.

## Documentation

The Markdown documents are complete on their own. The searchable site
is an optional presentation of the same files.

* [`docs/Decisions.md`](docs/Decisions.md) — every decision, the options weighed, and what
  settled it. One is still open (D-12), and it says why
* [Component map](docs/Components.md) — ownership, public targets, tests and links to component-specific documents
* [`docs/Architecture.md`](docs/Architecture.md) — the layers, the rules that keep them, and recipes for adding a format, a source, a definition attribute or a Doctor rule
* [`docs/Conventions.md`](docs/Conventions.md) — naming, memory, errors, project idioms, the forbidden list, and what a good test looks like here
* [Serialization SDK](lib/serialize/README.md) — only the readers and writers, with the formats you choose: build it, install it and link a first program
* Start here: [C](docs/start/c.md), [C++](docs/start/cpp.md), [Rust](docs/start/rust.md), [Python](docs/start/python.md), [Go](docs/start/go.md) and [.NET](docs/start/dotnet.md) — from a first build to a value and its explanation
* [`docs/Guide.md`](docs/Guide.md) — the full guide: from the first line of code to a device with no heap, every program it quotes run by the suite; its first table lists every example in `examples/` by the situation it shows
* [`docs/API.md`](docs/API.md) — every function, its header comment and implementation links; generated, and checked against headers and source by `gate.apiref`
* [`docs/Design.md`](docs/Design.md) — the full specification
* [`docs/Doctor.md`](docs/Doctor.md) — the pre-deployment analysis tool
* [`docs/Formats.md`](docs/Formats.md) — which standard and version each format is read to, and what each does not do
* [`docs/Conformance.md`](docs/Conformance.md) — each reader scored against its standard's own test suite, and the floors that keep the scores
* [`docs/Roadmap.md`](docs/Roadmap.md) — what is next, what is known to be wrong, and the ideas not yet built
* [`docs/Dependencies.md`](docs/Dependencies.md) — every dependency and its licence; the build generates an SPDX SBOM to match

## Contributing

Start with [`CONTRIBUTING.md`](CONTRIBUTING.md): it maps the repository,
the build-verify-commit loop and the traps already fallen into. Security
reports go privately, as [`SECURITY.md`](SECURITY.md) describes.

## Licence

zlib, copyright (C) 2026 Mustafa Selçuk Çağlar - see [`LICENSE`](LICENSE). Chosen for where this library is meant
to run: a binary built with it, firmware included, owes nobody a notice,
while every source distribution keeps one - which is why the single-file
amalgamation carries the licence at its top.
