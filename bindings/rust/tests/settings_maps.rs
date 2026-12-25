//! A map of a struct or of values in `settings!`: names that the user picks
//! (Y-70, D-291).

use configforge::{flag, load_from, rank, Builder, Error, Secret, Settings, Unknown};
use std::collections::{BTreeMap, HashMap};

configforge::settings! {
    #[derive(Debug)]
    struct Fleet {
        server: BTreeMap<String, Site>,
        labels: HashMap<String, u8> = _ in 1..=9,
        tokens: BTreeMap<String, Secret>,
        far: BTreeMap<String, Path> = "a.far",
    }

    #[derive(Debug)]
    struct Site {
        host: String,
        port: u16 => 80,
        path: Vec<Path> => vec![],
        limit: BTreeMap<String, u32>,
    }

    #[derive(Debug, PartialEq)]
    struct Path {
        name: String,
        max: u8 => 10,
    }

    #[derive(Debug)]
    struct Knot { each: BTreeMap<String, Knot> }

    #[derive(Debug)]
    struct Marked { each: BTreeMap<String, Path> = _ with flag::SENSITIVE }

    #[derive(Debug)]
    struct Named { each: BTreeMap<String, Whole> }

    #[derive(Debug)]
    struct Whole { n: u8 = "all.n" => 1 }
}

fn from(name: &str, text: &str) -> Result<Fleet, Error> {
    let path = std::env::temp_dir().join(format!("cf-maps-{}-{name}.json", std::process::id()));
    std::fs::write(&path, text).unwrap();
    let b = Builder::new()
        .file("file", rank::USER_FILE, path.to_str().unwrap(), 0, None)
        .unknown(Unknown::Reject);
    let made = load_from(b);
    std::fs::remove_file(&path).unwrap();
    made
}

#[test]
fn a_map_has_the_names_that_are_there() {
    let f = from(
        "good",
        r#"{"server": {"beta": {"host": "b", "path": [{"name": "/"}]},
                       "alpha": {"host": "a", "port": 9, "limit": {"ann": 3}}},
            "labels": {"one": 1}, "tokens": {"t": "k"}, "a": {"far": {"x": {"name": "y"}}}}"#,
    )
    .unwrap();
    let names: Vec<&str> = f.server.keys().map(String::as_str).collect();
    assert_eq!(names, ["alpha", "beta"]);
    assert_eq!((f.server["alpha"].port, f.server["beta"].port), (9, 80));
    assert_eq!(f.server["alpha"].host, "a");
    assert_eq!(f.server["alpha"].limit["ann"], 3);
    assert_eq!(f.server["beta"].path[0].name, "/");
    assert_eq!((f.labels.len(), f.labels["one"]), (1, 1));
    assert_eq!(f.tokens["t"].expose(), "k");
    assert_eq!(f.far["x"].max, 10);

    let none = from("none", "{}").unwrap();
    assert!(none.server.is_empty() && none.labels.is_empty() && none.far.is_empty());
}

#[test]
fn every_name_has_the_contract() {
    for (i, (text, key)) in [
        (r#"{"server": {"a": {"port": 1}}}"#, "server.a.host"),
        (
            r#"{"server": {"a": {"host": "a", "port": 65536}}}"#,
            "server.a.port",
        ),
        (
            r#"{"server": {"a": {"host": "a", "hots": 1}}}"#,
            "server.a.hots",
        ),
        (r#"{"labels": {"a": 10}}"#, "labels.a"),
    ]
    .iter()
    .enumerate()
    {
        assert_eq!(from(&i.to_string(), text).unwrap_err().key, *key, "{text}");
    }
}

fn why<T: Settings>() -> String {
    load_from::<T>(Builder::new()).err().unwrap().to_string()
}

#[test]
fn what_is_no_map() {
    assert!(why::<Knot>().contains("inside itself"));
    assert!(why::<Named>().contains("whole key"));
    assert!(why::<Marked>().contains("no range and no flags"));
}

#[test]
fn one_struct_under_two_keys() {
    let pairs = [("a.b.name", "x"), ("c.name", "y"), ("c.max", "3")];
    let b = Path::define_under(
        Path::define_under(Builder::new(), "a.b").memory("m", rank::USER_FILE, &pairs),
        "c",
    );
    let cfg = b.unknown(Unknown::Reject).create().unwrap();
    assert_eq!(Path::read_under(&cfg, "a.b").unwrap().max, 10);
    let c = Path::read_under(&cfg, "c").unwrap();
    assert_eq!((c.name.as_str(), c.max), ("y", 3));
    let e = Path::define_under(Builder::new(), "d")
        .create()
        .err()
        .unwrap();
    assert_eq!(e.key, "d.name");
}

#[test]
fn a_part_of_a_file_under_a_key() {
    let path = std::env::temp_dir().join(format!("cf_part_{}.toml", std::process::id()));
    std::fs::write(
        &path,
        "[tool.Other]\nA = 1\n[tool.app]\nname = \"x\"\nmax = 2\n",
    )
    .unwrap();
    let from = |part| {
        let b = Path::define_under(Builder::new(), "c");
        let at = path.to_str().unwrap();
        b.file_part("f", rank::USER_FILE, at, Some(part), Some("c"), 0)
            .create()
    };
    let cfg = from("tool.app").unwrap();
    assert_eq!(Path::read_under(&cfg, "c").unwrap().max, 2);
    assert!(from("tool.app.max").is_err());
    std::fs::remove_file(&path).unwrap();
}

#[test]
fn a_path_relative_to_its_file() {
    let dir = std::env::temp_dir();
    let path = dir.join(format!("cf_relative_{}.toml", std::process::id()));
    std::fs::write(&path, "data = \"x\"\n").unwrap();
    let at = path.to_str().unwrap();
    let cfg = Builder::new()
        .define_text("data", Some("here"), flag::FILE_RELATIVE)
        .define_text("none", Some("here"), flag::FILE_RELATIVE)
        .file("f", rank::USER_FILE, at, 0, None)
        .create()
        .unwrap();
    let front = &at[..at.rfind(['/', '\\']).unwrap() + 1];
    assert_eq!(cfg.text("data").unwrap(), format!("{front}x"));
    assert_eq!(cfg.text("none").unwrap(), "here");
    std::fs::remove_file(&path).unwrap();
}

#[test]
fn letters_counts_and_arguments() {
    let run = |args: &[&str]| {
        Builder::new()
            .define_int("verbose", 0, 0, 9, flag::COUNTED)
            .alias("verbose", "v")
            .define_text("from", Some(""), 0)
            .argument("from")
            .cli("cli", rank::CLI, args)
            .create()
    };
    let cfg = run(&["-vv", "a", "-v"]).unwrap();
    assert_eq!(cfg.int("verbose", 0), 3);
    assert_eq!(cfg.text("from").unwrap(), "a");
    let e = run(&["a", "b"]).err().unwrap();
    assert!(e.message.contains("one argument too many"), "{}", e.message);
}

configforge::settings! {
    pub struct Spare {
        n: i64,
        port: Option<u16>,
        host: Option<String>,
    }
}

#[test]
fn null_is_none() {
    let path = std::env::temp_dir().join(format!("cf-null-{}.json", std::process::id()));
    let load = |text: &str| {
        std::fs::write(&path, text).unwrap();
        let b = Builder::new().file("f", rank::USER_FILE, path.to_str().unwrap(), 0, None);
        load_from::<Spare>(b)
    };
    let got = load(r#"{"n": 1, "port": null, "host": null}"#).unwrap();
    assert!(got.n == 1 && got.port.is_none() && got.host.is_none());
    let e = load(r#"{"n": null}"#).err().unwrap();
    assert!(e.message.contains("null where int"), "{}", e.message);
    let _ = std::fs::remove_file(&path);
}

#[test]
fn the_usage_has_the_tables() {
    let cfg = Builder::new()
        .define_int("a.n", 1, 0, 9, 0)
        .define_int("x", 1, 0, 9, flag::HIDDEN)
        .describe("a", "One")
        .create()
        .unwrap();
    assert_eq!(
        cfg.usage("t", Some("T_")),
        "Usage: t [options]\n\n[a] One\n  --a.n <int>\n        \
         default 1; range 0..9; env T_A_N\n"
    );
    assert!(!cfg.usage("t", None).contains("env"));
}

#[test]
fn commands_have_their_keys() {
    let run = |args: &[&str]| {
        Builder::new()
            .define(
                configforge::Def::text("command")
                    .allowed(&["serve", "build"])
                    .flags(flag::COMMAND),
            )
            .define_int("serve.port", 80, 1, 65535, 0)
            .alias("serve.port", "p")
            .define_text("build.path", Some("out"), 0)
            .alias("build.path", "p")
            .cli("cli", rank::CLI, args)
            .create()
    };
    let cfg = run(&["serve", "-p", "81"]).unwrap();
    assert_eq!(cfg.text("command").unwrap(), "serve");
    assert_eq!(cfg.int("serve.port", 0), 81);
    let cfg = run(&["build", "--path", "x"]).unwrap();
    assert_eq!(cfg.text("build.path").unwrap(), "x");
    assert!(run(&["deploy"]).is_err());
}
