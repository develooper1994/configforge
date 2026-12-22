//! start.rs - docs/start/rust.md: from the build to explain() (D-160).
//!
//!     cargo run --example start                        server.port = 8080
//!     cargo run --example start -- --server.port=7000  overridden, and why

fn main() {
    // start:2
    let built = configforge::Builder::app("start")
        .define_int("server.port", 8080, 1, 65535, 0)
        .create();
    // end:2
    // start:3
    let cfg = match built {
        Ok(cfg) => cfg,
        Err(e) => {
            eprintln!("{}", e);
            std::process::exit(1);
        }
    };
    println!("server.port = {}", cfg.int("server.port", 0));
    // end:3
    // start:5
    print!("{}", cfg.explain("server.port"));
    // end:5
}
