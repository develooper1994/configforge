//! settings.rs - the program's own struct is its contract, and one call
//! fills it (docs/Guide.md, "Rust").
//!
//!     SETTINGS_TOKEN=x cargo run --example settings -- --server.port=7000

use configforge::Secret;
use std::time::Duration;

configforge::settings! {
    #[derive(Debug)]
    struct Settings {
        token: Secret, // no default: required
        server: Server,
        log: Level => Level::Info,
        workers: Option<u32> = _ in 1..=64,
    }

    #[derive(Debug)]
    struct Server {
        host: String => "0.0.0.0",
        /// The port to listen on.
        port: u16 = _ in 1..=65535 => 8080,
        timeout: Duration => Duration::from_secs(30),
    }

    #[derive(Debug, Clone, Copy)]
    enum Level { Debug = "debug", Info = "info", Warn = "warn" }
}

fn main() {
    let settings: Settings = configforge::load("settings").unwrap_or_else(|e| e.exit());
    println!("{settings:?}");
}
