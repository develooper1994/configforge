//! `Builder::decoder` (Y-79, D-300).

use configforge::{flag, rank, Builder, Config, Error};

fn build<F>(text: &str, decode: F) -> Result<Config, Error>
where
    F: Fn(&str) -> Result<String, String> + Send + Sync + 'static,
{
    Builder::new()
        .memory("file", rank::USER_FILE, &[("key", text)])
        .define_text("key", Some(""), flag::SENSITIVE)
        .decoder("vault", decode)
        .create()
}

#[test]
fn values() {
    let cfg = build("a ${vault::x}", |t| Ok(format!("{t}y"))).unwrap();
    assert_eq!(cfg.text("key").unwrap(), "a xy");
    let next = cfg.derive("change", &[]).unwrap();
    drop(cfg);
    assert_eq!(next.text("key").unwrap(), "a xy");
    let cfg = build("${vault::}", |_| Ok("z".repeat(9000))).unwrap();
    assert_eq!(cfg.text("key").unwrap().len(), 9000);
    let cfg = Builder::new()
        .memory("file", rank::USER_FILE, &[("key", "${up::x}")])
        .define_text("key", Some(""), 0)
        .plain_decoder("up", |t| Ok(t.to_uppercase()))
        .create()
        .unwrap();
    assert_eq!(cfg.text("key").unwrap(), "X");
}

#[test]
fn refused() {
    let e = build("${vault::x}", |_| Err("another key".into())).unwrap_err();
    assert!(e.to_string().contains("another key"), "{e}");
    let e = build("${vault::TOP}", |t| panic!("{t}")).unwrap_err();
    assert!(!e.to_string().contains("TOP"), "{e}");
}

#[test]
fn what_is_not_there() {
    let make = || Builder::new().define_text("db.password", None, configforge::flag::REQUIRED);
    let cfg = make().ask(|key| Some(format!("{key}!"))).create().unwrap();
    assert_eq!(cfg.text("db.password").unwrap(), "db.password!");
    assert!(make().ask(|_| None).create().is_err());
    assert!(make().ask(|_| panic!("no")).create().is_err());
    let e = Builder::new()
        .define_int("server.port", 8080, 1, 65535, 0)
        .missing(Some("server.port"), Some(configforge::Level::Error))
        .create()
        .unwrap_err();
    assert!(e.to_string().contains("server.port"), "{e}");
}
