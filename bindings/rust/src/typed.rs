//! Reading a value as the type the program wants, and writing its
//! default once (D-46): [`Config::get`] for any [`Value`] type and
//! [`Key`] for a key declared with its type and default.

use crate::{c, flag, sys, Builder, Config};
use std::os::raw::{c_char, c_int};
use std::path::PathBuf;
use std::ptr;
use std::time::Duration;

/// A type a key can be read as: `bool`, the integer types, `f64`, `String`,
/// `PathBuf` and `Duration`.
///
/// An integer the type cannot hold reads as nothing, never as a wrapped
/// or truncated number - a value is the configured one or absent.
pub trait Value: Sized {
    #[doc(hidden)]
    fn read(cfg: &Config, key: &str) -> Option<Self>;
}

impl Value for bool {
    fn read(cfg: &Config, key: &str) -> Option<bool> {
        let k = c(key);
        let mut v: sys::cf_bool = 0;
        (unsafe { sys::cf_try_bool(cfg.c, k.as_ptr(), &mut v) } == sys::CF_OK).then_some(v != 0)
    }
}

impl Value for String {
    fn read(cfg: &Config, key: &str) -> Option<String> {
        let k = c(key);
        let mut p: *const c_char = ptr::null();
        let mut n: usize = 0;
        if unsafe { sys::cf_try_text(cfg.c, k.as_ptr(), &mut p, &mut n) } != sys::CF_OK {
            return None;
        }
        let bytes = unsafe { std::slice::from_raw_parts(p as *const u8, n) };
        Some(String::from_utf8_lossy(bytes).into_owned())
    }
}

fn read_i64(cfg: &Config, key: &str) -> Option<i64> {
    let k = c(key);
    let mut v: i64 = 0;
    (unsafe { sys::cf_try_int(cfg.c, k.as_ptr(), &mut v) } == sys::CF_OK).then_some(v)
}

macro_rules! integer_value {
    ($($t:ty),*) => {$(
        impl Value for $t {
            fn read(cfg: &Config, key: &str) -> Option<$t> {
                read_i64(cfg, key).and_then(|v| <$t>::try_from(v).ok())
            }
        }
    )*};
}
impl Value for f64 {
    fn read(cfg: &Config, key: &str) -> Option<f64> {
        let k = c(key);
        let mut v = 0.0;
        (unsafe { sys::cf_try_real(cfg.c, k.as_ptr(), &mut v) } == sys::CF_OK).then_some(v)
    }
}

/// A text, taken as a path.
impl Value for PathBuf {
    fn read(cfg: &Config, key: &str) -> Option<PathBuf> {
        cfg.get::<String>(key).map(PathBuf::from)
    }
}

/// An integer, taken as milliseconds, which is what a key defined with
/// [`Def::duration`](crate::Def::duration) holds. None when it is negative.
impl Value for Duration {
    fn read(cfg: &Config, key: &str) -> Option<Duration> {
        cfg.get::<u64>(key).map(Duration::from_millis)
    }
}

integer_value!(i8, i16, i32, i64, isize, u8, u16, u32, u64, usize);

impl Config {
    /// The value of `key` as `T`, or None when it is absent, holds
    /// another type, or is an integer `T` cannot hold.
    ///
    /// ```no_run
    /// # let cfg = configforge::Builder::new().create().unwrap();
    /// let port: Option<u16> = cfg.get("server.port");
    /// let host = cfg.get::<String>("server.host");
    /// ```
    pub fn get<T: Value>(&self, key: &str) -> Option<T> {
        <T as Value>::read(self, key)
    }

    /// A declared key, read as its type, with its default when unset.
    pub fn read<T: Field>(&self, key: &Key<T>) -> T {
        <T as Field>::read(self, key.name, &key.default)
    }
}

/// How a type is defined in the contract and read back: what [`Key`] is
/// built on.
pub trait Field: Value {
    /// How its default is written: `&'static str` for `String`, so a
    /// key can be a constant.
    type Default;
    #[doc(hidden)]
    fn define(
        b: Builder,
        key: &str,
        default: &Self::Default,
        range: Option<(i64, i64)>,
        flags: u32,
    ) -> Builder;
    #[doc(hidden)]
    fn read(cfg: &Config, key: &str, default: &Self::Default) -> Self;
}

impl Field for bool {
    type Default = bool;
    fn define(b: Builder, key: &str, d: &bool, _: Option<(i64, i64)>, flags: u32) -> Builder {
        b.define_bool(key, *d, flags)
    }
    fn read(cfg: &Config, key: &str, d: &bool) -> bool {
        cfg.get(key).unwrap_or(*d)
    }
}

impl Field for String {
    type Default = &'static str;
    fn define(
        b: Builder,
        key: &str,
        d: &&'static str,
        _: Option<(i64, i64)>,
        flags: u32,
    ) -> Builder {
        b.define_text(key, Some(d), flags)
    }
    fn read(cfg: &Config, key: &str, d: &&'static str) -> String {
        cfg.get(key).unwrap_or_else(|| d.to_string())
    }
}

macro_rules! integer_field {
    ($($t:ty),*) => {$(
        impl Field for $t {
            type Default = $t;
            fn define(b: Builder, key: &str, d: &$t, range: Option<(i64, i64)>, flags: u32)
                -> Builder {
                // Without a range of its own, the type's: a value it cannot
                // hold is refused with its place, not read as the default.
                let (lo, hi) = range.unwrap_or(match int_width!($t) {
                    (i64::MIN, i64::MAX) => (0, 0),
                    ends => ends,
                });
                b.define_int(key, *d as i64, lo, hi, flags)
            }
            fn read(cfg: &Config, key: &str, d: &$t) -> $t {
                cfg.get(key).unwrap_or(*d)
            }
        }
    )*};
}
integer_field!(i8, i16, i32, i64, u8, u16, u32);

/// A key declared once, with its type and default, and used both to
/// define the contract and to read it - so the default is written in one
/// place and the reader cannot ask for another type:
///
/// ```no_run
/// use configforge::{Builder, Key};
/// const PORT: Key<u16> = Key::new("server.port", 8080).range(1, 65535);
/// const HOST: Key<String> = Key::new("server.host", "0.0.0.0");
///
/// let cfg = Builder::app("myapp").key(&PORT).key(&HOST).create().unwrap();
/// let port: u16 = cfg.read(&PORT);
/// ```
pub struct Key<T: Field> {
    pub name: &'static str,
    default: T::Default,
    range: Option<(i64, i64)>,
    flags: u32,
}

/// The library's rule for a canonical key (`cf_key_valid`), as a `const`
/// function so that a `const` [`Key`] with a bad name does not compile
/// (D-75): non-empty, dotted segments none of them empty, each of `a-z`,
/// `0-9`, `_` and `-`. The library checks it again at run time, with the
/// length its build allows, so a key made at run time is held to it too.
pub const fn key_is_valid(key: &str) -> bool {
    let b = key.as_bytes();
    if b.is_empty() || b[0] == b'.' || b[b.len() - 1] == b'.' {
        return false;
    }
    let mut i = 0;
    while i < b.len() {
        let c = b[i];
        if c == b'.' {
            if b[i - 1] == b'.' {
                return false;
            }
        } else if !(c.is_ascii_lowercase() || c.is_ascii_digit() || c == b'_' || c == b'-') {
            return false;
        }
        i += 1;
    }
    true
}

impl<T: Field> Key<T> {
    /// In a `const`, a name the library would refuse is a compile error
    /// (D-75); made at run time, it panics here rather than failing later.
    ///
    /// ```compile_fail
    /// const PORT: configforge::Key<u16> = configforge::Key::new("Server.Port", 8080);
    /// let _ = PORT;
    /// ```
    ///
    /// ```compile_fail
    /// const PORT: configforge::Key<u16> = configforge::Key::new("server.port", 8080).range(9, 1);
    /// let _ = PORT;
    /// ```
    pub const fn new(name: &'static str, default: T::Default) -> Key<T> {
        assert!(
            key_is_valid(name),
            "not a canonical key: dotted lowercase ASCII"
        );
        Key {
            name,
            default,
            range: None,
            flags: 0,
        }
    }
    /// The permitted range, for an integer key.
    /// `lo` above `hi` is a compile error in a `const` (D-75).
    pub const fn range(mut self, lo: i64, hi: i64) -> Key<T> {
        assert!(lo <= hi, "a range whose low end is above its high end");
        self.range = Some((lo, hi));
        self
    }
    pub const fn flags(mut self, flags: u32) -> Key<T> {
        self.flags = flags;
        self
    }
    /// Cannot change while the program runs (see [`Live`](crate::Live)).
    pub const fn restart(self) -> Key<T> {
        let f = self.flags | flag::RESTART;
        self.flags(f)
    }
    pub fn default_value(&self) -> &T::Default {
        &self.default
    }
}

impl Builder {
    /// Define a declared [`Key`].
    pub fn key<T: Field>(self, k: &Key<T>) -> Builder {
        T::define(self, k.name, &k.default, k.range, k.flags)
    }

    /// One spelling for every scalar type (D-74), through the library's
    /// one call for it (`cf_builder_key`): the type is the default's -
    /// `def("server.port", 8080)`, `def("tls.enabled", false)`,
    /// `def("server.host", "0.0.0.0")`. The typed `define_*` stay.
    pub fn def<D: DefDefault>(self, key: &str, default: D) -> Builder {
        self.def_with(key, default, None, 0)
    }

    /// [`def`](Builder::def) with a range, of the default's type, and
    /// flags. The library refuses, at `create`, a range on a bool or text.
    pub fn def_with<D: DefDefault>(
        mut self,
        key: &str,
        default: D,
        range: Option<(D, D)>,
        flags: u32,
    ) -> Builder {
        let k = self.keep.s(key);
        let d = self.keep.s(&default.text());
        let (lo, hi) = match range {
            Some((lo, hi)) => (self.keep.s(&lo.text()), self.keep.s(&hi.text())),
            None => (ptr::null(), ptr::null()),
        };
        unsafe { sys::cf_builder_key(self.b, k, D::KIND, d, lo, hi, flags) };
        self
    }
}

/// A default [`Builder::def`] takes, which decides the key's type: its
/// text is what the library reads, by the rules a file's value is read.
pub trait DefDefault {
    #[doc(hidden)]
    const KIND: c_int;
    #[doc(hidden)]
    fn text(&self) -> String;
}

impl DefDefault for bool {
    const KIND: c_int = sys::CF_TYPE_BOOL;
    fn text(&self) -> String {
        (if *self { "true" } else { "false" }).to_string()
    }
}

impl DefDefault for &str {
    const KIND: c_int = sys::CF_TYPE_TEXT;
    fn text(&self) -> String {
        self.to_string()
    }
}

impl DefDefault for String {
    const KIND: c_int = sys::CF_TYPE_TEXT;
    fn text(&self) -> String {
        self.clone()
    }
}

impl DefDefault for f64 {
    const KIND: c_int = sys::CF_TYPE_REAL;
    fn text(&self) -> String {
        format!("{self:?}")
    }
}

macro_rules! integer_default {
    ($($t:ty),*) => {$(
        impl DefDefault for $t {
            const KIND: c_int = sys::CF_TYPE_INT;
            fn text(&self) -> String {
                self.to_string()
            }
        }
    )*};
}
integer_default!(i8, i16, i32, i64, u8, u16, u32);

#[cfg(test)]
mod tests {
    use crate::{rank, Builder, Key};

    const PORT: Key<u16> = Key::new("server.port", 8080).range(1, 65535);
    const HOST: Key<String> = Key::new("server.host", "0.0.0.0");
    const TLS: Key<bool> = Key::new("tls.enabled", false);

    crate::settings! {
        #[allow(dead_code)]
        struct Settings {
            port: u16 = "server.port" in 1..=65535 => 8080,
            host: String = "server.host" => "0.0.0.0",
            tls: bool = "tls.enabled" => false,
            workers: u32 = "server.workers" in 1..=64 => 4,
            secret: String = "db.password" with crate::flag::SENSITIVE => "",
        }
    }

    #[test]
    fn get_is_typed_and_never_truncates() {
        let cfg = Builder::new()
            .memory(
                "m",
                rank::USER_FILE,
                &[("big", "5000000000"), ("neg", "-1"), ("t", "x")],
            )
            .create()
            .unwrap();
        assert_eq!(cfg.get::<i64>("big"), Some(5_000_000_000));
        assert_eq!(cfg.get::<i32>("big"), None, "too big for an i32 is absent");
        assert_eq!(cfg.get::<u32>("neg"), None, "a negative unsigned is absent");
        assert_eq!(cfg.get::<i8>("neg"), Some(-1));
        assert_eq!(cfg.get::<String>("t").as_deref(), Some("x"));
        assert_eq!(cfg.get::<i64>("t"), None, "another type is absent");
        assert_eq!(cfg.str("t"), Some("x"), "text without a copy");
        assert_eq!(cfg.str("big"), None, "an integer is not text");
        assert_eq!(cfg.get::<bool>("nope"), None);
    }

    #[test]
    fn keys_define_and_read() {
        let cfg = Builder::new()
            .memory("m", rank::USER_FILE, &[("server.port", "9443")])
            .key(&PORT)
            .key(&HOST)
            .key(&TLS)
            .create()
            .unwrap();
        assert_eq!(cfg.read(&PORT), 9443u16);
        assert_eq!(cfg.read(&HOST), "0.0.0.0");
        assert!(!cfg.read(&TLS));
        let refused = Builder::new()
            .memory("m", rank::USER_FILE, &[("server.port", "0")])
            .key(&PORT)
            .create();
        assert!(refused.is_err(), "the key's range is the contract's");
    }

    #[test]
    fn the_const_key_rule_is_the_library_s() {
        // D-75: what refuses at compile time is what the library refuses.
        for k in [
            "server.port",
            "a",
            "a-b_c.d9",
            "",
            ".a",
            "a.",
            "a..b",
            "A.b",
            "a b",
            "a/b",
        ] {
            let lib = Builder::new().define_text(k, None, 0).create().is_ok();
            assert_eq!(super::key_is_valid(k), lib, "{k:?}");
        }
    }

    #[test]
    fn one_def_matches_the_typed_calls() {
        // D-74: the type is the default's, and the contract is the same.
        let typed = Builder::new()
            .define_int("server.port", 8080, 1, 65535, 0)
            .define_text("server.host", Some("0.0.0.0"), 0)
            .define_bool("tls.enabled", false, 0)
            .create()
            .unwrap();
        let one = Builder::new()
            .def_with("server.port", 8080u16, Some((1, 65535)), 0)
            .def("server.host", "0.0.0.0")
            .def("tls.enabled", false)
            .create()
            .unwrap();
        assert_eq!(one.fingerprint(), typed.fingerprint());
        assert_eq!(one.get::<i64>("server.port"), Some(8080));
        assert_eq!(one.get::<bool>("tls.enabled"), Some(false));
        assert_eq!(one.get::<String>("server.host").as_deref(), Some("0.0.0.0"));
        let refused = Builder::new()
            .memory("m", rank::USER_FILE, &[("server.port", "0")])
            .def_with("server.port", 8080, Some((1, 65535)), 0)
            .create();
        assert!(refused.is_err(), "the range is the contract's");
        let e = Builder::new()
            .def_with("tls.enabled", true, Some((false, true)), 0)
            .create()
            .expect_err("a range on a bool is refused, by the library");
        assert_eq!(e.name, "definition", "{}", e.message);
    }

    #[test]
    fn a_nul_is_an_error_not_a_panic() {
        let e = Builder::new()
            .define_text("a.b", Some("x\0y"), 0)
            .create()
            .expect_err("a value holding a NUL is refused");
        assert!(e.message.contains("NUL"), "{}", e.message);
        let cfg = Builder::new()
            .memory("m", rank::USER_FILE, &[("a.b", "1")])
            .create()
            .unwrap();
        assert_eq!(
            cfg.get::<i64>("a.b\0"),
            None,
            "a key holding a NUL is absent"
        );
        assert_eq!(cfg.int("a\0b", 7), 7);
    }

    #[test]
    fn settings_struct() {
        let cfg = Settings::define(Builder::new().memory(
            "m",
            rank::USER_FILE,
            &[("server.port", "9443"), ("tls.enabled", "true")],
        ))
        .create()
        .unwrap();
        let s = Settings::read(&cfg);
        assert_eq!(
            (s.port, s.host.as_str(), s.tls, s.workers),
            (9443, "0.0.0.0", true, 4)
        );
        let refused = Settings::define(Builder::new().memory(
            "m",
            rank::USER_FILE,
            &[("server.workers", "65")],
        ))
        .create();
        assert!(refused.is_err(), "a field's range refuses");
    }

    mod one_call {
        use crate::{load_from, rank, Builder, Error, Secret, Text, Unknown};
        use std::net::SocketAddr;
        use std::path::PathBuf;
        use std::time::Duration;

        crate::settings! {
            #[derive(Debug)]
            struct Settings {
                token: Secret,
                server: Server,
                level: Level = "log.level" => Level::Info,
                workers: Option<u32> = _ in 1..=64,
                spare: Option<u8> => 3,
                hosts: Vec<String> => vec!["localhost"],
                ports: Vec<u16> = _ in 1..=9000 => vec![],
                ratio: f64 = _ in 0.0..=1.0 => 0.5,
                listen: Text<SocketAddr> => "127.0.0.1:80",
                r#type: String => "a",
            }

            #[derive(Debug)]
            pub(crate) struct Server {
                /// The port
                /// to listen on.
                port: u16 = _ => 8080,
                #[allow(dead_code)]
                offset: i32 = _ in -5..=5 => -1,
                timeout: Duration = _ in "1s"..="1h" => Duration::from_secs(30),
                root: PathBuf => "/srv",
                tls: Tls,
            }

            #[derive(Debug)]
            struct Tls { on: bool = "tls" => false }

            #[derive(Debug, Clone, Copy, PartialEq)]
            enum Level { Debug = "debug", Info = "info" }
        }

        fn from(pairs: &[(&str, &str)]) -> Result<Settings, Error> {
            load_from(
                Builder::new()
                    .memory("m", rank::USER_FILE, pairs)
                    .unknown(Unknown::Reject),
            )
        }

        fn why(pairs: &[(&str, &str)]) -> String {
            let mut all = vec![("token", "hunter2")];
            all.extend_from_slice(pairs);
            let e = from(&all).expect_err("refused").message;
            assert!(!e.contains("hunter2"), "{e}");
            e
        }

        #[test]
        fn the_defaults_are_the_fields_own() {
            let s = from(&[("token", "hunter2")]).unwrap();
            assert_eq!(s.token.expose(), "hunter2");
            assert_eq!((s.server.port, s.server.offset), (8080, -1));
            assert_eq!(s.server.timeout, Duration::from_secs(30));
            assert_eq!(s.server.root, PathBuf::from("/srv"));
            assert!(!s.server.tls.on);
            assert_eq!((s.level, s.workers, s.spare), (Level::Info, None, Some(3)));
            assert_eq!((s.hosts, s.ports), (vec!["localhost".to_string()], vec![]));
            assert_eq!(
                (s.ratio, s.listen.port(), s.r#type.as_str()),
                (0.5, 80, "a")
            );
        }

        #[test]
        fn a_field_is_its_key() {
            let s = from(&[
                ("token", "hunter2"),
                ("server.port", "9443"),
                ("server.offset", "-5"),
                ("server.timeout", "2m"),
                ("server.root", "/x"),
                ("tls", "true"),
                ("log.level", "debug"),
                ("workers", "8"),
                ("hosts.0", "a"),
                ("hosts.1", "b"),
                ("hosts.count", "2"),
                ("ports.0", "80"),
                ("ports.count", "1"),
                ("ratio", "0.25"),
                ("listen", "[::1]:9"),
                ("type", "b"),
            ])
            .unwrap();
            assert_eq!((s.server.port, s.server.offset), (9443, -5));
            assert_eq!(s.server.timeout, Duration::from_secs(120));
            assert_eq!(
                (s.server.root, s.server.tls.on),
                (PathBuf::from("/x"), true)
            );
            assert_eq!((s.level, s.workers), (Level::Debug, Some(8)));
            assert_eq!(
                (s.hosts, s.ports),
                (vec!["a".to_string(), "b".into()], vec![80])
            );
            assert_eq!(
                (s.ratio, s.listen.port(), s.r#type.as_str()),
                (0.25, 9, "b")
            );
        }

        #[test]
        fn a_refusal_has_the_key_and_the_place() {
            let e = from(&[]).expect_err("a field without a default is required");
            assert_eq!(
                (e.name.as_str(), e.key.as_str()),
                ("required", "token"),
                "{e}"
            );
            for (key, value, says) in [
                ("server.port", "70000", "outside 0..65535"),
                ("server.offset", "6", "outside -5..5"),
                ("server.timeout", "2h", "outside"),
                ("workers", "65", "outside 1..64"),
                ("log.level", "loud", "debug"),
                ("ratio", "1.5", "outside"),
                ("server.pot", "1", "server.port"),
                (
                    "listen",
                    "nowhere",
                    "m: listen: invalid socket address syntax",
                ),
            ] {
                let e = why(&[(key, value)]);
                assert!(e.contains(key) && e.contains(says), "{key}: {e}");
            }
            let e = why(&[("ports.0", "9001"), ("ports.count", "1")]);
            assert!(e.contains("ports") && e.contains("9001"), "{e}");
        }

        #[test]
        fn nothing_shows_a_secret() {
            crate::settings! {
                struct Card { pin: Text<u16> = "pin" with crate::flag::SENSITIVE => "1" }
            }
            let s = from(&[("token", "hunter2")]).unwrap();
            assert!(format!("{s:?}").contains("token: <secret>"), "{s:?}");
            let e = load_from::<Card>(Builder::new().memory("m", 0, &[("pin", "hunter2")]))
                .map(|c| *c.pin)
                .expect_err("not a number");
            assert_eq!((e.key.as_str(), e.name.as_str()), ("pin", "convert"));
            assert!(
                !e.message.contains("hunter2") && !e.message.contains("digit"),
                "{e}"
            );
        }

        #[test]
        fn a_default_the_contract_cannot_hold_is_refused() {
            crate::settings! {
                struct Late { wait: Duration => Duration::from_nanos(1) }
                struct Wide { port: u8 = _ in 0..=256 => 1 }
                struct Bad { at: Text<SocketAddr> => "x" }
                struct Flags { tls: Tls = _ with crate::flag::RESTART }
            }
            let of = |e: Result<(), Error>| e.expect_err("refused").to_string();
            let b = Builder::new;
            assert!(
                of(load_from::<Late>(b()).map(|s| assert!(std::mem::size_of_val(&s.wait) > 0)))
                    .contains("wait: 1ns is not")
            );
            assert!(
                of(load_from::<Wide>(b()).map(|s| assert!(std::mem::size_of_val(&s.port) > 0)))
                    .contains("port: its range")
            );
            assert!(
                of(load_from::<Bad>(b()).map(|s| assert!(std::mem::size_of_val(&s.at) > 0)))
                    .contains("at: invalid socket")
            );
            assert!(
                of(load_from::<Flags>(b()).map(|s| assert!(std::mem::size_of_val(&s.tls) > 0)))
                    .contains("tls: a struct has")
            );
        }

        #[test]
        fn a_field_s_documentation_is_the_key_s() {
            let cfg = Settings::define(Builder::new().memory("m", 0, &[("token", "x")]))
                .create()
                .unwrap();
            let d = cfg.description("server.port");
            assert_eq!(d.as_deref(), Some("The port to listen on."));
            assert_eq!(cfg.place("token").as_deref(), Some("m"));
            assert_eq!(cfg.place("nosuch"), None);
        }

        #[test]
        fn a_key_too_wide_for_its_type_is_refused() {
            const PORT: crate::Key<u16> = crate::Key::new("port", 1);
            let e = Builder::new()
                .memory("m", 0, &[("port", "70000")])
                .key(&PORT)
                .create()
                .expect_err("and not read as its default");
            assert!(e.message.contains("70000"), "{e}");
        }
    }
}
