//! `Builder::search_up` (Y-77, D-298) and `Builder::app_files`.

use configforge::{rank, Builder, OPTIONAL};
use std::fs;

#[test]
fn up_to_the_root() {
    let top = std::env::temp_dir().join(format!("cf-search-{}", std::process::id()));
    let deep = top.join("p/a/b");
    fs::create_dir_all(&deep).unwrap();
    fs::create_dir_all(top.join("p/.git")).unwrap();
    for (path, text) in [
        ("app.ini", "n = 9\n"),
        ("p/app.ini", "n = 1\n"),
        ("p/a/x.ini", "n = 2\n"),
    ] {
        fs::write(top.join(path), text).unwrap();
    }
    let from = deep.to_str().unwrap();
    let cases: [(&[&str], Option<&[&str]>, i64); 4] = [
        (&["app.ini"], None, 1),
        (&["app.ini", "x.ini"], None, 2),
        (&["app.ini"], Some(&["b"]), 0),
        (&["app.ini"], Some(&["no-such-marker"]), 0),
    ];
    for (files, roots, want) in cases {
        let cfg = Builder::new()
            .define_int("n", 0, 0, 100, 0)
            .search_up(
                "project",
                rank::USER_FILE,
                Some(from),
                files,
                roots,
                OPTIONAL,
            )
            .create()
            .unwrap();
        assert_eq!(cfg.int("n", -1), want, "{files:?} {roots:?}");
    }
    fs::remove_dir_all(&top).unwrap();
}

#[test]
fn refused() {
    let relative = Builder::new().search_up("p", rank::USER_FILE, Some("rel"), &["a.ini"], None, 0);
    assert!(relative.create().is_err());
    assert!(Builder::new().app_files("..", "ini").create().is_err());
}

#[test]
fn no_app_files() {
    let cfg = Builder::new()
        .define_int("n", 3, 0, 100, 0)
        .app_files("cf-no-such-program", "ini")
        .create()
        .unwrap();
    assert_eq!(cfg.int("n", -1), 3);
}

/// `Builder::profiles` (Y-80, D-301).
#[test]
fn a_profile_in_the_file() {
    let path = std::env::temp_dir().join(format!("cf-profiles-{}.ini", std::process::id()));
    fs::write(&path, "n = 1\n[profile.live]\nn = 2\n").unwrap();
    for (active, want) in [(Some("live"), 2), (Some(""), 1), (None, 1)] {
        let cfg = Builder::new()
            .define_int("n", 0, 0, 100, 0)
            .profiles(active, None)
            .file("file", rank::USER_FILE, path.to_str().unwrap(), 0, None)
            .create()
            .unwrap();
        assert_eq!(cfg.int("n", -1), want, "{active:?}");
    }
    fs::remove_file(path).unwrap();
}

/// `Builder::file_by` (Y-81, D-302).
#[test]
fn a_file_that_a_value_chooses() {
    let dir = std::env::temp_dir().join(format!("cf-by-{}", std::process::id()));
    fs::create_dir_all(&dir).unwrap();
    fs::write(dir.join("db-a.ini"), "n = 7\n").unwrap();
    let cfg = Builder::new()
        .define_text("db", Some("a"), 0)
        .file_by(
            "db",
            dir.join("db-*.ini").to_str().unwrap(),
            rank::USER_FILE,
            Some("c"),
            0,
        )
        .create()
        .unwrap();
    assert_eq!(cfg.int("c.n", -1), 7);
    fs::remove_dir_all(dir).unwrap();
}
