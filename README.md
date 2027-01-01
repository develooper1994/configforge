<h1 align="center">ConfigForge</h1>

![ConfigForge: Every setting has a source. Multiple inputs converge on one selected value.](docs/assets/configforge-cover.webp)

<p align="center">
  <b>The configuration library that answers <i>why</i>.</b><br>
  Which file, line, variable or flag set this value, what it beat, and never the password itself.<br>
  For C, C++, Rust, Python, Go and .NET. No dependency.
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
  <img alt="Bindings" src="https://img.shields.io/badge/bindings-C%2B%2B%20%7C%20Rust%20%7C%20Python%20%7C%20Go%20%7C%20.NET-orange">
  <a href="https://develooper1994.github.io/configforge/"><img alt="Documentation" src="https://img.shields.io/badge/docs-main-informational"></a>
</p>

<p align="center">
  <a href="#ask-why">Ask why</a> ·
  <a href="#formats">Formats</a> ·
  <a href="#the-command-line">Command line</a> ·
  <a href="#install">Install</a> ·
  <a href="docs/AI.md">For AI assistants</a> ·
  <a href="docs/Scenarios.md">What it is good for</a> ·
  <a href="docs/Features.md">Features</a> ·
  <a href="https://develooper1994.github.io/configforge/">Documentation</a>
</p>

## Not one more converter

Several projects are called ConfigForge, and most of them turn one file into another.
This one does that too, and it is not what it is for:

| | |
| --- | --- |
| **It knows why** | `--cf.explain=server.port` names the winner and everything it beat, with file, line and column |
| **It keeps secrets** | a password is hidden in every message, report and diff, even one that you forgot to mark |
| **It refuses early** | an unknown key stops the start and is told what it meant: `did you mean 'log'?` |
| **It changes while it runs** | a broken edit is refused and the old settings go on; one that made things worse is taken back |
| **It asks across files** | SQL over YAML, TOML, JSON and a database together, and `UPDATE` that keeps the comments |
| **It fits anywhere** | C89, from a server to a chip with no files and no heap |

Each with what you type and what comes back: [What it is good for](docs/Scenarios.md).

## Ask why

A setting has a value. ConfigForge also keeps **where it came from, and what it
beat**: every key carries the chain of its sources (file with line and column,
environment variable, command line argument, default). .NET has `GetDebugView()`,
Spring Boot `/actuator/env`, Git `config --show-origin`; this is that for C,
C++ and Rust, Python, Go and .NET through their bindings.

A file, `app.toml`:

```toml
# the service
[server]
host = "127.0.0.1"
port = 8000   # public
```

A whole program ([`examples/readme/why.c`](https://github.com/develooper1994/configforge/blob/main/examples/readme/why.c)):

<!-- from examples/readme/why.c start:1 -->
```c
#include <configforge/configforge.h>

#include <stdio.h>

int main(int argc, char** argv) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_app_builder("myapp", argc, argv); /* --key and MYAPP_KEY */
    cf_config*  cfg;

    cf_builder_read(b, "app.toml", NULL);                /* one file */
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0); /* the contract */
    cf_builder_text(b, "server.host", "0.0.0.0", 0);
    cf_builder_text(b, "cf.explain", NULL, CF_TRANSIENT); /* the question */

    cfg = cf_builder_create(b, &err); /* the one place it can fail */
    if (cfg == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }

    if (cf_has(cfg, "cf.explain")) {
        char why[1024];

        cf_explain(cfg, cf_get_text(cfg, "cf.explain", ""), why, sizeof why);
        fputs(why, stdout);
    } else {
        printf("listening on %s:%d\n", cf_get_text(cfg, "server.host", ""),
               (int)cf_get_int(cfg, "server.port", 0));
    }

    cf_config_free(cfg);
    return 0;
}
```

`MYAPP_SERVER__PORT=9090 ./why --server.port=7000 --cf.explain=server.port` prints:

<!-- output examples/readme/why.c -->
```text
server.port = 7000  (int)
  cli         7000                  selected   argv[1]
  env         9090                  shadowed   MYAPP_SERVER__PORT
  app.toml    8000                  shadowed   app.toml:4:8
  default     8080                  shadowed
```

A value the contract refuses (`--server.port=99999`) stops the program at the one
place it can fail: `server.port: 99999 is outside 1..65535`. The library can also
[refuse an unknown key and suggest the right one](docs/Guide.md#3-a-contract),
[change a value and save it](docs/Guide.md#10-changing-saving-reloading),
[reload a changed file](docs/Guide.md#reloading-in-the-mode-the-operators-chose) and
[explain a captured report again](docs/Doctor.md). The test suite builds the
program above, runs it, and compares both blocks with it.

## Formats

The library has its own reader for each format below; there is nothing to install.

| | Read and write | Read | With your schema |
| --- | --- | --- | --- |
| Text | JSON, JSON Lines, JSON5/JSONC, TOML, YAML, INI, `.properties`, KDL, HCL, HOCON, XML, XML plist, CSV, TSV | `.env`, HTML | |
| Binary | CBOR, MessagePack, BSON, UBJSON, Smile, binary plist, Ion, bencode | Avro, TLV (a layout in C) | Protocol Buffers, Thrift, read and written; FlatBuffers, Cap'n Proto, read |

TLV can also be edited in place. SQLite is a source and a store
(`CF_WITH_SQLITE`), and `convert --to sql` writes a SQLite or PostgreSQL script.
The standard, the test-suite score and every refusal of each:
[Formats](docs/Formats.md).

## The command line

`configforge` does the same for files, with no program of yours:

```text
$ configforge convert app.toml --to json
{ "server": { "host": "127.0.0.1", "port": 8000 } }          # laid out over lines

$ configforge codec set app.toml server.port 9100            # comments stay
$ grep port app.toml
port = 9100   # public

$ configforge diff app.toml prod.toml                        # exit 1: they differ
changed	$["server"]["port"]

$ configforge redact app.toml --mask /server/host --to json
{ "server": { "host": "REDACTED", "port": 9100 } }           # laid out over lines

$ configforge query "select path, value from app where value is not null" --source app=app.toml
server.host  127.0.0.1
server.port  9100
```

`query` changes a file too, with its comments kept: `"update app set value = 9200 where
path = 'server.port'" --source app=app.toml --write`. It needs a build with `-DCF_WITH_SQLITE=ON`. `configforge doctor lint` reads
the reports of running programs and finds the settings that can never win
([Doctor](docs/Doctor.md)). Every command: [The tools](docs/Tools.md).

## Install

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
cmake --install build --prefix "$HOME/.local"
PKG_CONFIG_PATH="$HOME/.local/lib/pkgconfig" sh -c \
  'cc app.c $(pkg-config --cflags --libs configforge) -o app'
```

C89 or later, with no mandatory dependency. Without CMake there is a two-file
[amalgamation](docs/Build.md#without-a-build-system); there are also a
[Conan recipe and a vcpkg port](docs/Build.md#from-a-package-manager) and
[release archives](docs/Build.md#from-a-release). Every option, profile, size
and limit: [Building](docs/Build.md).

## Bindings

C++ (one header, C++98 to C++23), [Rust](docs/start/rust.md),
[Python](docs/start/python.md) (`python -m pip install .`),
[Go](docs/start/go.md) and [.NET](docs/start/dotnet.md). Start with
[C](docs/start/c.md) or [C++](docs/start/cpp.md).

## How fast

A benchmark compares each reader with the usual library of its format. ConfigForge
leads on some (TOML, INI and YAML parsing) and trails on others (simdjson on
JSON). The lines, computed from the measurements,
with the machine and compiler: [Performance](docs/Performance.md#lead-lines).

## Where to read on

* [Guide](docs/Guide.md): from the first line to a device with no heap; its first table lists every example by the situation it shows
* [API](docs/API.md), [Design](docs/Design.md), [Architecture](docs/Architecture.md) and the [component map](docs/Components.md)
* [Decisions](docs/Decisions.md): each one, the options weighed and what settled it
* [Safety](docs/Safety.md), [Guarantees](docs/Guarantees.md), [Limits](docs/Limits.md), [Conformance](docs/Conformance.md)
* [Serialization SDK](lib/serialize/README.md): the readers and writers alone
* [For AI coding assistants](docs/AI.md) and [`llms.txt`](https://github.com/develooper1994/configforge/blob/main/llms.txt)
* [Roadmap](docs/Roadmap.md) and [Dependencies](docs/Dependencies.md)

From 1.0 the C interface follows semantic versioning (D-56). The documentation
site follows `main`, with unreleased work: see the
[release follow-up](docs/Roadmap.md#release-follow-up) before using an older
release archive.

## Contributing and licence

[`CONTRIBUTING.md`](CONTRIBUTING.md) maps the repository and the
build-verify-commit loop; security reports go privately ([`SECURITY.md`](SECURITY.md)).
zlib licence, copyright (C) 2026 Mustafa Selçuk Çağlar ([`LICENSE`](LICENSE)):
a binary owes nobody a notice; every source distribution keeps it.
