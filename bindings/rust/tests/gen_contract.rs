//! A module written by `configforge gen --lang rust` (D-95), compiled and
//! run: the contract it gives a builder, the `Key` constants and the struct.
//! The golden file is checked against the program's output by `gen.rust`.

use configforge::{rank, Builder};

#[allow(dead_code)]
mod generated {
    include!("../../../tests/gen/contract.rs");
}

#[allow(dead_code)]
mod lists {
    include!("../../../tests/gen/lists.rs");
}

#[allow(dead_code)]
mod maps {
    include!("../../../tests/gen/maps.rs");
}

fn built(pairs: &[(&str, &str)]) -> Result<configforge::Config, configforge::Error> {
    generated::contract(Builder::new())
        .memory("m", rank::USER_FILE, pairs)
        .create()
}

#[test]
fn the_contract_is_the_schemas() {
    assert!(built(&[("server.token", "t")]).is_ok());
}

#[test]
fn settings_read_their_defaults() {
    let cfg = built(&[("server.token", "t")]).unwrap();
    let s = generated::Settings::read(&cfg);
    assert_eq!(s.server_port, 8080);
    assert_eq!(s.server_host, "0.0.0.0");
    assert_eq!(s.ratio, 0.25);
    assert_eq!(s.tags, ["a", "bé"]);
}

/// The module of a schema with lists (D-278), given a document's pairs.
fn listed(pairs: &[(&str, &str)]) -> Result<lists::Settings, configforge::Error> {
    let cfg = lists::contract(Builder::new())
        .memory("m", rank::USER_FILE, pairs)
        .create()?;
    Ok(lists::Settings::read(&cfg))
}

#[test]
fn a_list_that_is_not_set_is_its_default() {
    let s = listed(&[]).unwrap();
    assert_eq!(s.tags, ["a", "b\"c"]);
    assert!(s.ports.is_empty() && s.key.is_empty() && s.srv_up.is_empty());
}

#[test]
fn a_list_of_tables_is_a_vec_of_structs() {
    let s = listed(&[
        ("ports.count", "2"),
        ("ports.0", "1"),
        ("ports.1", "2"),
        ("key.count", "1"),
        ("key.0.type", "ec"),
        ("srv.a.deep.count", "1"),
        ("srv.a.deep.0", "7"),
        ("srv.up.count", "2"),
        ("srv.up.0.host", "a"),
        ("srv.up.0.class", "3"),
        ("srv.up.0.tls.cert", "c"),
        ("srv.up.0.path.count", "2"),
        ("srv.up.0.path.1.name", "/b"),
        ("srv.up.1.host", "b"),
        ("srv.up.1.weight", "2.5"),
        ("srv.up.1.tls.on", "false"),
    ])
    .unwrap();
    assert_eq!((s.ports, s.srv_a_deep), (vec![1, 2], vec![7]));
    assert_eq!(s.key[0].r#type, "ec");
    let (a, b) = (&s.srv_up[0], &s.srv_up[1]);
    assert_eq!((a.host.as_str(), a.weight, a.class), ("a", 0.1, 3));
    assert_eq!((b.host.as_str(), b.weight, b.class), ("b", 2.5, 1));
    assert_eq!(
        (&a.note, a.tls.on, a.tls.cert.as_deref()),
        (&None, true, Some("c"))
    );
    assert_eq!((b.tls.on, &b.tls.cert), (false, &None));
    assert_eq!(
        (a.path[0].name.as_str(), a.path[1].name.as_str()),
        ("/", "/b")
    );
    assert!(b.path.is_empty());
    assert_eq!(b.tags, ["x"]);
}

#[test]
fn a_table_without_its_required_member_is_refused() {
    let e = listed(&[("srv.up.count", "1"), ("srv.up.0.note", "n")])
        .err()
        .unwrap();
    assert!(e.to_string().contains("srv.up.0.host"), "{e}");
}

/// The module of a schema with names that the user picks (D-291).
#[test]
fn names_that_the_user_picks_are_a_map() {
    let mapped = |pairs: &[(&str, &str)]| {
        maps::contract(Builder::new())
            .memory("m", rank::USER_FILE, pairs)
            .create()
            .map(|cfg| maps::Settings::read(&cfg))
    };
    let s = mapped(&[
        ("app.labels.one", "1"),
        ("server.beta.host", "b"),
        ("server.alpha.host", "a"),
        ("server.alpha.port", "9"),
        ("server.alpha.tls.cert", "c"),
        ("server.alpha.env.home", "/root"),
        ("server.alpha.up.count", "1"),
        ("pool.count", "1"),
        ("pool.0.limit.x.max", "7"),
    ])
    .unwrap();
    assert_eq!((s.app_labels["one"], s.server.len()), (1, 2));
    let (a, b) = (&s.server["alpha"], &s.server["beta"]);
    assert_eq!((a.host.as_str(), a.port, b.port), ("a", 9, 80));
    assert_eq!((a.tls.cert.as_deref(), &b.tls.cert), (Some("c"), &None));
    assert_eq!((a.env["home"].as_str(), a.up[0].weight), ("/root", 1));
    assert!(b.env.is_empty() && b.up.is_empty());
    assert_eq!(s.pool[0].limit["x"].max, 7);

    assert!(mapped(&[]).unwrap().server.is_empty());
    let e = mapped(&[("server.a.port", "1")]).err().unwrap();
    assert_eq!(e.key, "server.a.host");
}

#[test]
fn a_key_reads_what_is_set() {
    let cfg = built(&[("server.token", "t"), ("server.port", "9443")]).unwrap();
    assert_eq!(cfg.read(&generated::SERVER_PORT), 9443);
}

#[test]
fn a_value_outside_the_schema_is_refused() {
    assert!(built(&[("server.token", "t"), ("server.port", "70000")]).is_err());
}
