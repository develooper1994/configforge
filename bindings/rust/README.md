# ConfigForge for Rust

Configuration whose every value can explain which source won, which
lost, and where it was set. The crate wraps the same C library as the
other interfaces, and cargo builds it as any Rust crate with C in it is
built: `build.rs` compiles the library's C sources with the `cc` crate
and links them statically (D-70). Cargo and a C compiler are all it
needs - no CMake. `cc` is the one build dependency, pinned with its
checksum in `Cargo.lock`; the crate has no other dependency but `serde`,
and that one only with the feature of its name.

The program's own struct is its contract, and one call fills it from the
command line, the environment and its defaults:

```rust
use std::time::Duration;

configforge::settings! {
    #[derive(Debug)]
    struct Settings {
        token: configforge::Secret,          // no default: required
        server: Server,                      // server.port, MYAPP_SERVER__PORT
        level: Level => Level::Info,
        workers: Option<u32>,                // None when unset
    }
    #[derive(Debug)]
    struct Server {
        /// The port to listen on.
        port: u16 = _ in 1..=65535 => 8080,
        timeout: Duration => Duration::from_secs(30),
    }
    #[derive(Debug, Clone, Copy)]
    enum Level { Debug = "debug", Info = "info" }
}

let settings: Settings = configforge::load("myapp").unwrap_or_else(|e| e.exit());
```

With files or ranks of its own, `configforge::load_from(builder)`. With
the feature `serde`, `cfg.deserialize::<T>()` fills any `Deserialize`
type from a configuration.

From a checkout:

```sh
cargo test --locked --manifest-path bindings/rust/Cargo.toml
```

uses the repository's C sources. To create a standalone crate, run from
the repository root:

```sh
cmake -DWORK=/tmp/configforge-crate -P scripts/release/package_rust.cmake
```

`WORK` must not exist. The script stages the C sources, licence and
examples inside the crate, then runs `cargo package --locked` with
verification enabled and tests the unpacked package. The `.crate` is
in `WORK/target/package/`. Nothing is published.

Do not run `cargo publish` directly from `bindings/rust`: that directory
deliberately does not maintain another copy of the C sources. For a
registry publication, use the prepared manifest in
`WORK/package/Cargo.toml`, only after the project's release checks.

Scalar lists use the same definition and indexed reads:

```rust
use configforge::{Builder, Def, ListMode, rank};

let cfg = Builder::new()
    .define(Def::text("tags").list(ListMode::Append, b',')
            .default_text_list(&["base"]).aliases(&["t"]))
    .env("env", rank::ENV, "APP_", &[("APP_TAGS", "one,two")])
    .cli("cli", rank::CLI, &["-t", "three"])
    .create().unwrap();
assert_eq!(cfg.int("tags.count", 0), 4);
assert_eq!(cfg.text("tags.3").as_deref(), Some("three"));
```

`ListMode::Replace` uses the winning count. A zero separator disables
environment splitting; CLI occurrences are separate elements.
`default_int_list` and `default_bool_list` provide typed defaults too;
an empty slice is an empty default. Range, allowed values and policy
remain element constraints. A runtime without the `lists` capability
is refused, not treated as a scalar-only implementation.

systemd's credentials, the directory `$CREDENTIALS_DIRECTORY` names, are a
source of their own: `Builder::new().credentials(None, rank::ENV, None,
OPTIONAL)`; `explain` says "systemd credential <id> (<file>)".

`Builder::schema(text, name)` and `Builder::schema_file(path)` take the
contract from a JSON Schema, as the library reads one; `configforge gen
--lang rust` writes a module that embeds the schema, with a `Key` constant
for each key and a `settings!` struct.

See the repository's `docs/Guide.md`, section 13, for typed settings,
editing, reloads and the examples shared with the C interface.
