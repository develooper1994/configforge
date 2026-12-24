//! `Vec` of a struct in `settings!`: a list of tables (C-50, D-270).

use configforge::{load_from, rank, Builder, Error, Secret, Unknown};
use std::time::Duration;

configforge::settings! {
    #[derive(Debug)]
    struct Balancer {
        /// The servers.
        upstream: Vec<Upstream> = _ in 1..=2,
        spare: Vec<Path> => vec![],
    }

    #[derive(Debug)]
    struct Upstream {
        host: String,
        port: u16 = _ in 1..=65535 => 80,
        wait: Duration => Duration::from_secs(1),
        tags: Vec<String> => vec!["x"],
        path: Vec<Path> => vec![],
        tls: Tls,
    }

    #[derive(Debug)]
    struct Tls {
        key: Option<Secret>,
    }

    #[derive(Debug, PartialEq)]
    struct Path {
        name: String,
        max: u8 => 10,
    }

    struct Tree {
        left: Vec<Tree> => vec![],
        right: Vec<Tree>,
    }

    struct Marked {
        each: Vec<Path> = _ with configforge::flag::SENSITIVE => vec![],
    }

    struct Named {
        each: Vec<Whole> => vec![],
    }

    struct Whole {
        n: u8 = "all.n" => 1,
    }
}

fn from(name: &str, text: &str) -> Result<Balancer, Error> {
    let path = std::env::temp_dir().join(format!("cf-tables-{}-{name}.json", std::process::id()));
    std::fs::write(&path, text).unwrap();
    let b = Builder::new()
        .file("file", rank::USER_FILE, path.to_str().unwrap(), 0, None)
        .unknown(Unknown::Reject);
    let made = load_from(b);
    std::fs::remove_file(&path).unwrap();
    made
}

#[test]
fn a_list_of_a_struct_is_a_list_of_tables() {
    let b = from(
        "good",
        r#"{"upstream": [{"host": "a", "tags": ["p", "q"], "tls": {"key": "k"},
                         "path": [{"name": "/"}, {"name": "/x", "max": 3}]},
                        {"host": "b", "port": 9, "wait": "2s"}]}"#,
    )
    .unwrap();
    let (one, two) = (&b.upstream[0], &b.upstream[1]);
    assert_eq!((b.upstream.len(), b.spare.len()), (2, 0));
    assert_eq!((one.host.as_str(), one.port), ("a", 80));
    assert_eq!(one.tags, ["p", "q"]);
    assert_eq!(one.tls.key.as_ref().unwrap().expose(), "k");
    let path = |name: &str, max| Path {
        name: name.to_string(),
        max,
    };
    assert_eq!(one.path, [path("/", 10), path("/x", 3)]);
    assert_eq!((two.host.as_str(), two.port), ("b", 9));
    assert_eq!(two.wait, Duration::from_secs(2));
    assert_eq!(two.tags, ["x"]);
    assert!(two.path.is_empty() && two.tls.key.is_none());
}

#[test]
fn every_table_has_the_contract() {
    for (i, (text, key)) in [
        (r#"{"upstream": [{"host": "a"}, {}]}"#, "upstream.1.host"),
        (
            r#"{"upstream": [{"host": "a", "port": 0}]}"#,
            "upstream.0.port",
        ),
        (
            r#"{"upstream": [{"host": "a", "path": [{"name": "", "max": 256}]}]}"#,
            "upstream.0.path.0.max",
        ),
        (
            r#"{"upstream": [{"host": "a", "hots": 1}]}"#,
            "upstream.0.hots",
        ),
        (r#"{"upstream": []}"#, "upstream.count"),
        ("{}", "upstream.count"),
    ]
    .iter()
    .enumerate()
    {
        assert_eq!(from(&i.to_string(), text).unwrap_err().key, *key, "{text}");
    }
}

#[test]
fn what_is_no_list_of_tables() {
    let e = load_from::<Tree>(Builder::new()).err().unwrap();
    assert!(e.to_string().contains("inside itself"), "{e}");
    let e = load_from::<Named>(Builder::new()).err().unwrap();
    assert!(e.to_string().contains("whole key"), "{e}");
    let e = load_from::<Marked>(Builder::new()).err().unwrap();
    assert!(
        e.to_string()
            .contains("each: a list of structs is not sensitive"),
        "{e}"
    );
}
