# Start here: Rust

Five minutes, from the build to a value and the reason it has that value.
Everything here runs: the code is `examples/rust/start.rs`.

## 1. Get it

In the `[dependencies]` section of your manifest, add
`configforge = { path = "third_party/configforge/bindings/rust" }`.
`cargo build` compiles the library's C sources and needs a C compiler,
not CMake.

Other ways in: [Guide, the Rust section](../Guide.md#rust).

## 2. A contract

The key `server.port`: an integer, 8080 unless something says otherwise,
and nothing outside 1 to 65535. `Builder::app` with the program's name reads its command line and its
environment (`START_` and the key, a dot as a double underscore).

<!-- from examples/rust/start.rs start:2 -->
```rust
let built = configforge::Builder::app("start")
    .define_int("server.port", 8080, 1, 65535, 0)
    .create();
```

## 3. Read a value

`create()` is the one place anything can fail: a value out of range, a
key the contract does not have. It is a `Result`; after it, a read cannot
fail.

<!-- from examples/rust/start.rs start:3 -->
```rust
let cfg = match built {
    Ok(cfg) => cfg,
    Err(e) => {
        eprintln!("{}", e);
        std::process::exit(1);
    }
};
println!("server.port = {}", cfg.int("server.port", 0));
```

Run with no arguments, it prints `server.port = 8080`.

## 4. Override it

Run the bundled example from the root of your project:
`cargo run --locked --manifest-path third_party/configforge/bindings/rust/Cargo.toml --example start -- --server.port=7000`.
If your current directory is the ConfigForge checkout itself, the manifest path
is `bindings/rust/Cargo.toml` instead.

The command line wins over the environment and the default;
`START_SERVER__PORT=9090` does the same from the environment, and
`--server.port=99999` is refused by `create()`, with the range in the
message.

## 5. Ask why

<!-- from examples/rust/start.rs start:5 -->
```rust
print!("{}", cfg.explain("server.port"));
```

The example prints the value and every source that had one:

<!-- output examples/rust/start.rs -->
```text
server.port = 7000
server.port = 7000  (int)
  cli         7000                  selected   argv[1]
  default     8080                  shadowed
  env         not present
```

## 6. Where next

- [A contract](../Guide.md#3-a-contract): types, ranges, required keys,
  descriptions and `--help`.
- [Asking why](../Guide.md#5-asking-why): explain for every key, and what
  a report holds.
- [Errors](../Guide.md#7-errors): what the person running your program
  sees for each mistake.
