//! A struct of `settings!` written back (Y-76, D-297).

use configforge::{rank, Builder, Config, Edit, Secret, Settings, Text};
use std::collections::{BTreeMap, HashMap};
use std::net::IpAddr;
use std::path::PathBuf;
use std::time::Duration;

#[derive(Debug, Clone, PartialEq)]
struct Mute(u8);

impl std::str::FromStr for Mute {
    type Err = std::num::ParseIntError;
    fn from_str(s: &str) -> Result<Mute, Self::Err> {
        s.parse().map(Mute)
    }
}

configforge::settings! {
    #[derive(Debug, Clone, PartialEq)]
    struct Window {
        token: Option<Secret>,
        width: u32 => 640,
        verb: Verb => Verb::Serve,
        wait: Duration => Duration::from_secs(5),
        addr: Text<IpAddr> => "::1",
        home: PathBuf => "/home",
        recent: Vec<String> => vec!["z"],
        peers: Vec<Peer> => vec![],
        by: BTreeMap<String, Peer>,
        labels: HashMap<String, String>,
        first: Peer,
    }

    #[derive(Debug, Clone, PartialEq)]
    struct Peer {
        host: String => "h",
        load: f64 => 0.5,
    }

    #[derive(Debug, Clone, PartialEq)]
    enum Verb { Serve = "serve", Build = "build" }

    #[derive(Debug, Clone, PartialEq)]
    struct Muted { m: Text<Mute> => "1" }
}

fn open(path: &str) -> Config {
    Window::define_under(
        Builder::new().overrides("user", rank::USER_FILE, path),
        "ui",
    )
    .create()
    .unwrap()
}

fn put(cfg: &Config, w: &Window) -> Result<(), configforge::Error> {
    let mut e = Edit::begin(cfg, "user").unwrap();
    e.put_under("ui", w);
    e.commit(Some("test"))
}

#[test]
fn written_back() {
    let path = std::env::temp_dir().join(format!("cf-put-{}.json", std::process::id()));
    let path = path.to_str().unwrap();
    let cfg = open(path);
    let mut w = Window::read_under(&cfg, "ui").unwrap();
    let mut none = Edit::begin(&cfg, "user").unwrap();
    assert!(none.put_under("ui", &w).is_empty());

    let peer = |host: &str, load| Peer {
        host: host.to_string(),
        load,
    };
    w.width = 800;
    w.verb = Verb::Build;
    w.wait = Duration::from_millis(1500);
    w.addr = Text("10.0.0.1".parse().unwrap());
    w.home = PathBuf::from("/tmp");
    w.recent = vec!["a".to_string(), "b".to_string()];
    w.peers = vec![peer("i", 0.1), peer("j", 0.5)];
    w.by.insert("x".to_string(), peer("k", 2.0));
    w.labels.insert("k".to_string(), "v".to_string());
    w.first.load = 1.25;
    put(&cfg, &w).unwrap();

    let cfg = open(path);
    let mut again = Window::read_under(&cfg, "ui").unwrap();
    assert_eq!(again, w);
    assert_eq!(cfg.place("ui.first.host").as_deref(), Some("default"));
    again.recent.remove(0);
    again.peers.remove(0);
    again.labels.clear();
    put(&cfg, &again).unwrap();
    let last = open(path);
    assert_eq!(Window::read_under(&last, "ui").unwrap(), again);

    again.labels.insert("a.b".to_string(), String::new());
    let err = put(&last, &again).unwrap_err();
    assert_eq!(err.key, "ui.labels");
    std::fs::remove_file(path).unwrap();
}

#[test]
fn an_edit_outlives_its_configuration() {
    let cfg = Window::define(Builder::new().memory("mem", rank::USER_FILE, &[("width", "7")]))
        .create()
        .unwrap();
    let w = Window::read(&cfg);
    let mut e = Edit::begin(&cfg, "mem").unwrap();
    drop(cfg);
    assert!(e.put(&w).is_empty());
}

#[test]
fn a_type_without_display_is_refused() {
    let cfg = Muted::define(Builder::new()).create().unwrap();
    let mut e = Edit::begin(&cfg, "user").unwrap();
    e.put(&Muted::read(&cfg));
    let err = e.commit(None).unwrap_err();
    assert_eq!(err.key, "m");
    assert!(err.message.contains("no Display"), "{}", err.message);
}
