//! The program's own struct, filled in one call (D-46, D-256):
//! [`load`], the macro [`settings!`](crate::settings) that makes a struct
//! or an enumeration loadable, and the types a field can have.

use crate::{c, flag, sys, Builder, Config, Def, DefValue, Edit, Error, ListMode, Unknown};
use std::fmt;
use std::os::raw::c_int;
use std::path::PathBuf;
use std::str::FromStr;
use std::time::Duration;

/// A struct whose field list is its contract; [`settings!`](crate::settings)
/// implements it.
pub trait Settings: Sized {
    /// Every field's definition, nested structs' too, added to `b`.
    fn define(b: Builder) -> Builder {
        Self::define_in(b, "")
    }
    /// The struct, filled from a configuration that `define` had a part in.
    /// It fails for a value no contract can refuse beforehand: a [`Text`]
    /// its type does not read, or a required field in a configuration made
    /// without `define`.
    fn read(cfg: &Config) -> Result<Self, Error> {
        Self::read_in(cfg, "")
    }
    /// [`define`](Settings::define) with every key under `key`, for a second
    /// struct of the same type: `cache.a` and `cache.b`.
    fn define_under(b: Builder, key: &str) -> Builder {
        Self::define_in(b, &format!("{key}."))
    }
    /// [`read`](Settings::read) of what `define_under` defined.
    fn read_under(cfg: &Config, key: &str) -> Result<Self, Error> {
        Self::read_in(cfg, &format!("{key}."))
    }
    #[doc(hidden)]
    fn define_in(b: Builder, prefix: &str) -> Builder;
    #[doc(hidden)]
    fn read_in(cfg: &Config, prefix: &str) -> Result<Self, Error>;
    /// Every field, set in `e`; [`Edit::put`](crate::Edit::put) calls it.
    #[doc(hidden)]
    fn put_in(&self, e: &mut Edit, prefix: &str) {
        e.refuse(prefix, "only a struct of settings! is written back");
    }
}

/// The program's settings, from its command line (`--server.port=9000`),
/// its environment (`MYAPP_SERVER__PORT`) and the defaults its fields have;
/// a key `T` does not have is refused.
///
/// ```no_run
/// configforge::settings! {
///     pub struct Settings {
///         token: configforge::Secret,        // no default: required
///         server: Server,                    // server.host, server.port
///         level: Level => Level::Info,
///         workers: Option<u32>,              // None when unset
///     }
///     pub struct Server {
///         /// The address to listen on.
///         host: String => "0.0.0.0",
///         port: u16 = _ in 1..=65535 => 8080,
///     }
///     #[derive(Clone, Copy)]
///     pub enum Level { Debug = "debug", Info = "info" }
/// }
///
/// let settings: Settings = configforge::load("myapp").unwrap_or_else(|e| e.exit());
/// println!("{}:{}", settings.server.host, settings.server.port);
/// ```
///
/// The [`Error`]'s text is for the person who runs the program. For
/// [`explain`](Config::explain), keep the [`Config`]: `Settings::define(b)`
/// and `Settings::read(&cfg)` are the two halves of this call.
pub fn load<T: Settings>(app: &str) -> Result<T, Error> {
    load_from(Builder::app(app).unknown(Unknown::Reject))
}

/// [`load`] with a builder of the program's own: its files, its ranks and
/// its policy for a key `T` does not have.
///
/// ```no_run
/// # configforge::settings! { struct Settings { port: u16 => 8080, } }
/// use configforge::{rank, Builder, OPTIONAL};
/// let b = Builder::app("myapp").file("file", rank::SYS_FILE, "/etc/myapp.toml", OPTIONAL, None);
/// let settings: Settings = configforge::load_from(b)?;
/// # let _ = settings.port;
/// # Ok::<(), configforge::Error>(())
/// ```
pub fn load_from<T: Settings>(b: Builder) -> Result<T, Error> {
    T::read(&T::define(b).create()?)
}

/// What a field says of its key beside its type.
#[doc(hidden)]
pub struct Spec<B> {
    pub range: Option<(B, B)>,
    pub flags: u32,
    pub doc: String,
}

/// A type a field of [`settings!`](crate::settings) can have: `bool`, the
/// integers, `f64`, `String`, [`Secret`], `PathBuf`, `Duration`, [`Text`] for
/// any type with a `FromStr`, an enumeration or a struct of
/// [`settings!`](crate::settings), and `Vec` of any of them and `Option` of
/// any but a struct.
pub trait Setting: Sized {
    /// How the field's default is written.
    type Default;
    /// How the ends of its range are written; [`NoRange`] when it has none.
    type Bound;
    #[doc(hidden)]
    fn define(
        b: Builder,
        key: &str,
        dflt: Option<Self::Default>,
        spec: Spec<Self::Bound>,
    ) -> Builder;
    #[doc(hidden)]
    fn read(
        cfg: &Config,
        key: &str,
        dflt: Option<Self::Default>,
        flags: u32,
    ) -> Result<Self, Error>;
}

/// The range of a type that has none: a value of it cannot be written.
pub enum NoRange {}

/// The default of a nested struct, which its own fields have.
pub enum NoDefault {}

/// A number as a contract's range has it.
#[doc(hidden)]
#[derive(Clone, Copy, PartialEq)]
pub enum Number {
    Int(i64),
    Real(f64),
}

/// A type with one value: what `Option` can hold, and `Vec`.
pub trait Single: Sized {
    #[doc(hidden)]
    type Written;
    #[doc(hidden)]
    type End;
    #[doc(hidden)]
    const KIND: c_int;
    #[doc(hidden)]
    const FLAGS: u32 = 0;
    #[doc(hidden)]
    const DURATION: bool = false;
    #[doc(hidden)]
    fn allowed() -> &'static [&'static str] {
        &[]
    }
    /// The least and the greatest the type holds, when that is less than
    /// the contract's own types hold.
    #[doc(hidden)]
    fn width() -> Option<(Number, Number)> {
        None
    }
    #[doc(hidden)]
    fn end(e: Self::End) -> Result<Number, String>;
    /// A default as the contract has it.
    #[doc(hidden)]
    fn stored(d: &Self::Written) -> Result<DefValue, String>;
    #[doc(hidden)]
    fn from_written(d: Self::Written) -> Result<Self, String>;
    /// The value of `key`; None when it has none that is of this type.
    #[doc(hidden)]
    fn find(cfg: &Config, key: &str) -> Result<Option<Self>, String>;
}

macro_rules! no_range {
    () => {
        type End = NoRange;
        fn end(e: NoRange) -> Result<Number, String> {
            match e {}
        }
    };
}

impl Single for bool {
    type Written = bool;
    no_range!();
    const KIND: c_int = sys::CF_TYPE_BOOL;
    fn stored(d: &bool) -> Result<DefValue, String> {
        Ok(DefValue::Bool(*d))
    }
    fn from_written(d: bool) -> Result<bool, String> {
        Ok(d)
    }
    fn find(cfg: &Config, key: &str) -> Result<Option<bool>, String> {
        Ok(cfg.get(key))
    }
}

macro_rules! integer {
    ($($t:ty),*) => {$(
        impl Single for $t {
            type Written = $t;
            type End = i64;
            const KIND: c_int = sys::CF_TYPE_INT;
            fn width() -> Option<(Number, Number)> {
                let (lo, hi) = int_width!($t);
                ((lo, hi) != (i64::MIN, i64::MAX)).then_some((Number::Int(lo), Number::Int(hi)))
            }
            fn end(e: i64) -> Result<Number, String> {
                Ok(Number::Int(e))
            }
            fn stored(d: &$t) -> Result<DefValue, String> {
                i64::try_from(*d)
                    .map(DefValue::Int)
                    .map_err(|_| format!("{d} is above {}, the greatest integer there is", i64::MAX))
            }
            fn from_written(d: $t) -> Result<$t, String> {
                Ok(d)
            }
            fn find(cfg: &Config, key: &str) -> Result<Option<$t>, String> {
                Ok(cfg.get(key))
            }
        }
    )*};
}
/// A type's ends, each at most an i64's.
macro_rules! int_width {
    ($t:ty) => {
        (
            i64::try_from(<$t>::MIN).unwrap_or(i64::MIN),
            i64::try_from(<$t>::MAX).unwrap_or(i64::MAX),
        )
    };
}
integer!(i8, i16, i32, i64, isize, u8, u16, u32, u64, usize);

impl Single for f64 {
    type Written = f64;
    type End = f64;
    const KIND: c_int = sys::CF_TYPE_REAL;
    fn end(e: f64) -> Result<Number, String> {
        Ok(Number::Real(e))
    }
    fn stored(d: &f64) -> Result<DefValue, String> {
        Ok(DefValue::Real(*d))
    }
    fn from_written(d: f64) -> Result<f64, String> {
        Ok(d)
    }
    fn find(cfg: &Config, key: &str) -> Result<Option<f64>, String> {
        Ok(cfg.get(key))
    }
}

macro_rules! text {
    ($t:ty, $flags:expr, $make:expr) => {
        impl Single for $t {
            type Written = &'static str;
            no_range!();
            const KIND: c_int = sys::CF_TYPE_TEXT;
            const FLAGS: u32 = $flags;
            fn stored(d: &&'static str) -> Result<DefValue, String> {
                Ok(DefValue::Text(d.to_string()))
            }
            fn from_written(d: &'static str) -> Result<$t, String> {
                Ok($make(d.to_string()))
            }
            fn find(cfg: &Config, key: &str) -> Result<Option<$t>, String> {
                Ok(cfg.get::<String>(key).map($make))
            }
        }
    };
}
text!(String, 0, |s| s);
text!(PathBuf, 0, |s: String| PathBuf::from(s));
text!(Secret, flag::SENSITIVE, Secret);

/// A text that no message, report or `{:?}` shows: its key is
/// [`SENSITIVE`](flag::SENSITIVE), and the value is reached by
/// [`expose`](Secret::expose) alone.
#[derive(Clone, PartialEq, Eq)]
pub struct Secret(String);

impl Secret {
    pub fn expose(&self) -> &str {
        &self.0
    }
}

impl fmt::Debug for Secret {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("<secret>")
    }
}

/// A duration, written "1m30s" or in milliseconds. Its range is written as
/// text too: `timeout: Duration = _ in "1s"..="1h" => Duration::from_secs(30)`.
impl Single for Duration {
    type Written = Duration;
    type End = &'static str;
    const KIND: c_int = sys::CF_TYPE_INT;
    const DURATION: bool = true;
    fn width() -> Option<(Number, Number)> {
        Some((Number::Int(0), Number::Int(i64::MAX)))
    }
    fn end(e: &'static str) -> Result<Number, String> {
        let text = c(e);
        let mut ms = 0i64;
        let ok = unsafe {
            sys::cf_unit_parse(
                sys::cf_unit_duration_get(),
                text.as_ptr(),
                e.len(),
                &mut ms,
                std::ptr::null_mut(),
            )
        };
        if ok == 0 {
            return Err(format!("'{e}' is not a duration"));
        }
        Ok(Number::Int(ms))
    }
    fn stored(d: &Duration) -> Result<DefValue, String> {
        match i64::try_from(d.as_millis()) {
            Ok(ms) if *d == Duration::from_millis(ms.unsigned_abs()) => Ok(DefValue::Int(ms)),
            _ => Err(format!("{d:?} is not a whole number of milliseconds")),
        }
    }
    fn from_written(d: Duration) -> Result<Duration, String> {
        Ok(d)
    }
    fn find(cfg: &Config, key: &str) -> Result<Option<Duration>, String> {
        Ok(cfg.get(key))
    }
}

/// Any type with a `FromStr`, read from a text:
/// `listen: Text<std::net::SocketAddr> => "127.0.0.1:8080"`. A text the type
/// does not read is refused with its key and place, as the contract refuses
/// one. The value is the first member, and what a `Text` dereferences to.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct Text<T>(pub T);

impl<T> std::ops::Deref for Text<T> {
    type Target = T;
    fn deref(&self) -> &T {
        &self.0
    }
}

impl<T: FromStr> Single for Text<T>
where
    T::Err: fmt::Display,
{
    type Written = &'static str;
    no_range!();
    const KIND: c_int = sys::CF_TYPE_TEXT;
    fn stored(d: &&'static str) -> Result<DefValue, String> {
        Self::from_written(d)?;
        Ok(DefValue::Text(d.to_string()))
    }
    fn from_written(d: &'static str) -> Result<Text<T>, String> {
        d.parse().map(Text).map_err(|e: T::Err| e.to_string())
    }
    fn find(cfg: &Config, key: &str) -> Result<Option<Text<T>>, String> {
        match cfg.str(key) {
            None => Ok(None),
            Some(s) => s
                .parse()
                .map(|v| Some(Text(v)))
                .map_err(|e: T::Err| e.to_string()),
        }
    }
}

/// A field's value written back: what every type of a field has but a [`Text`] whose
/// type has no `Display`.
#[doc(hidden)]
pub trait Put {
    fn put(&self, e: &mut Edit, key: &str);
}

macro_rules! put {
    ($($t:ty),*) => {$(
        impl Put for $t {
            fn put(&self, e: &mut Edit, key: &str) {
                e.stored(key, <$t as Single>::stored(self));
            }
        }
    )*};
}
put!(bool, i8, i16, i32, i64, isize, u8, u16, u32, u64, usize, f64, Duration);

impl Put for String {
    fn put(&self, e: &mut Edit, key: &str) {
        e.set(key, self.as_str());
    }
}

impl Put for Secret {
    fn put(&self, e: &mut Edit, key: &str) {
        e.set(key, self.expose());
    }
}

impl Put for PathBuf {
    fn put(&self, e: &mut Edit, key: &str) {
        match self.to_str() {
            Some(s) => e.set(key, s),
            None => e.refuse(key, "the path is not UTF-8"),
        };
    }
}

impl<T: fmt::Display> Put for Text<T> {
    fn put(&self, e: &mut Edit, key: &str) {
        e.set(key, self.0.to_string());
    }
}

impl<T: Put> Put for Option<T> {
    fn put(&self, e: &mut Edit, key: &str) {
        match self {
            Some(v) => v.put(e, key),
            None => {
                e.unset(key);
            }
        }
    }
}

impl<T: Put> Put for Vec<T> {
    fn put(&self, e: &mut Edit, key: &str) {
        for (i, v) in self.iter().enumerate() {
            v.put(e, &format!("{key}.{i}"));
        }
        e.set(&format!("{key}.count"), self.len() as i64);
    }
}

macro_rules! put_named {
    ($($map:ident),*) => {$(
        impl<T: Put> Put for std::collections::$map<String, T> {
            fn put(&self, e: &mut Edit, key: &str) {
                e.unset(key); // the names that are no more
                for (name, v) in self {
                    if name.is_empty() || name.contains('.') {
                        e.refuse(key, &format!("{name:?} is no part of a key"));
                    } else {
                        v.put(e, &format!("{key}.{name}"));
                    }
                }
            }
        }
    )*};
}
put_named!(BTreeMap, HashMap);

/// A field in the macro's code, where its type is known: the method of one with
/// [`Put`] is found first, and another's is the refusal.
#[doc(hidden)]
pub struct Field<'a, T>(pub &'a T);

impl<T: Put> Field<'_, T> {
    pub fn put_field(&self, e: &mut Edit, key: &str) {
        self.0.put(e, key);
    }
}

#[doc(hidden)]
pub trait NoPut {
    fn put_field(&self, e: &mut Edit, key: &str);
}

impl<T> NoPut for Field<'_, T> {
    fn put_field(&self, e: &mut Edit, key: &str) {
        e.refuse(key, "its type has no Display, so it is not written back");
    }
}

fn definition(b: &mut Builder, key: &str, why: String) {
    b.refuse(Error::of(
        sys::CF_E_DEFINITION,
        key,
        "",
        format!("{key}: {why}"),
    ));
}

/// What `T`'s definition has whether it is a list's or not.
fn def_of<T: Single>(key: &str, spec: Spec<T::End>, required: bool) -> Result<Def, String> {
    let mut def = Def::new(T::KIND, key);
    let mut ends = T::width();

    def.flags = spec.flags | T::FLAGS | if required { flag::REQUIRED } else { 0 };
    def.description = (!spec.doc.is_empty()).then_some(spec.doc);
    def.duration = T::DURATION;
    def.allowed = T::allowed().iter().map(|s| s.to_string()).collect();
    if let Some((lo, hi)) = spec.range {
        let (lo, hi) = (T::end(lo)?, T::end(hi)?);
        if let (Some((Number::Int(least), Number::Int(most))), Number::Int(l), Number::Int(h)) =
            (ends, lo, hi)
        {
            if l < least || h > most {
                return Err("its range is wider than its type".to_string());
            }
        }
        ends = Some((lo, hi));
    }
    match ends {
        Some((Number::Int(lo), Number::Int(hi))) => def.range = Some((lo, hi)),
        Some((Number::Real(lo), Number::Real(hi))) => def.real_range = Some((lo, hi)),
        _ => {}
    }
    Ok(def)
}

fn define_one<T: Single>(
    mut b: Builder,
    key: &str,
    dflt: Option<T::Written>,
    spec: Spec<T::End>,
    required: bool,
) -> Builder {
    let made = def_of::<T>(key, spec, required && dflt.is_none()).and_then(|mut def| {
        def.default = dflt.map(|d| T::stored(&d)).transpose()?;
        Ok(def)
    });
    match made {
        Ok(def) => b.define(def),
        Err(why) => {
            definition(&mut b, key, why);
            b
        }
    }
}

/// The refusal of a value the contract took, in the words of its type. A
/// secret's has no reason, which could have the value in it.
pub(crate) fn refused(cfg: &Config, key: &str, flags: u32, why: &str) -> Error {
    let place = cfg.place(key).unwrap_or_default();
    let at = if place.is_empty() {
        String::new()
    } else {
        format!("{place}: ")
    };
    let why = if flags & flag::SENSITIVE != 0 || cfg.is_sensitive(key) {
        "the value is not of its type"
    } else {
        why
    };
    Error::of(sys::CF_E_CONVERT, key, &place, format!("{at}{key}: {why}"))
}

fn missing(key: &str) -> Error {
    Error::of(
        sys::CF_E_REQUIRED,
        key,
        "",
        format!("'{key}' is required and has no value"),
    )
}

fn read_one<T: Single>(
    cfg: &Config,
    key: &str,
    dflt: Option<T::Written>,
    flags: u32,
) -> Result<Option<T>, Error> {
    if let Some(v) = T::find(cfg, key).map_err(|why| refused(cfg, key, flags, &why))? {
        return Ok(Some(v));
    }
    dflt.map(T::from_written)
        .transpose()
        .map_err(|why| refused(cfg, key, flags, &why))
}

#[doc(hidden)]
pub fn define_single<T: Single>(
    b: Builder,
    key: &str,
    dflt: Option<T::Written>,
    spec: Spec<T::End>,
) -> Builder {
    define_one::<T>(b, key, dflt, spec, true)
}

#[doc(hidden)]
pub fn read_single<T: Single>(
    cfg: &Config,
    key: &str,
    dflt: Option<T::Written>,
    flags: u32,
) -> Result<T, Error> {
    read_one::<T>(cfg, key, dflt, flags)?.ok_or_else(|| missing(key))
}

/// A `Setting` is what a `Single` is, for one type at a time: over all of
/// them at once it would be in the way of `Option`'s and `Vec`'s.
#[doc(hidden)]
#[macro_export]
macro_rules! __configforge_setting {
    ($t:ty) => { $crate::__configforge_setting!(@ [] $t [] ); };
    (@ [$($g:tt)*] $t:ty [$($w:tt)*]) => {
        impl $($g)* $crate::Setting for $t $($w)* {
            type Default = <$t as $crate::Single>::Written;
            type Bound = <$t as $crate::Single>::End;
            fn define(
                b: $crate::Builder,
                key: &str,
                dflt: Option<Self::Default>,
                spec: $crate::made::Spec<Self::Bound>,
            ) -> $crate::Builder {
                $crate::made::define_single::<$t>(b, key, dflt, spec)
            }
            fn read(
                cfg: &$crate::Config,
                key: &str,
                dflt: Option<Self::Default>,
                flags: u32,
            ) -> Result<Self, $crate::Error> {
                $crate::made::read_single::<$t>(cfg, key, dflt, flags)
            }
        }
        impl $($g)* $crate::made::Element for $t $($w)* {
            type Written = <$t as $crate::Single>::Written;
            type End = <$t as $crate::Single>::End;
            fn define_all(
                b: $crate::Builder,
                key: &str,
                dflt: Option<Vec<Self::Written>>,
                spec: $crate::made::Spec<Self::End>,
            ) -> $crate::Builder {
                $crate::made::define_list::<$t>(b, key, dflt, spec)
            }
            fn read_all(
                cfg: &$crate::Config,
                key: &str,
                dflt: Option<Vec<Self::Written>>,
                flags: u32,
            ) -> Result<Vec<Self>, $crate::Error> {
                $crate::made::read_list::<$t>(cfg, key, dflt, flags)
            }
            fn define_named(
                b: $crate::Builder,
                key: &str,
                spec: $crate::made::Spec<Self::End>,
            ) -> $crate::Builder {
                $crate::made::define_values::<$t>(b, key, spec)
            }
            fn read_named(
                cfg: &$crate::Config,
                key: &str,
                flags: u32,
            ) -> Result<Self, $crate::Error> {
                $crate::made::read_single::<$t>(cfg, key, None, flags)
            }
        }
    };
}

macro_rules! setting_of {
    ($($t:ty),*) => {$( $crate::__configforge_setting!($t); )*};
}
setting_of!(
    bool, i8, i16, i32, i64, isize, u8, u16, u32, u64, usize, f64, String, PathBuf, Secret,
    Duration
);
__configforge_setting!(@ [<T: FromStr>] Text<T> [where T::Err: fmt::Display]);

/// `None` when unset, which a `null` in a document is too; a default makes it `Some` in every configuration that
/// does not say otherwise.
impl<T: Single> Setting for Option<T> {
    type Default = T::Written;
    type Bound = T::End;
    fn define(b: Builder, key: &str, dflt: Option<T::Written>, mut spec: Spec<T::End>) -> Builder {
        spec.flags |= flag::NULLABLE;
        define_one::<T>(b, key, dflt, spec, false)
    }
    fn read(
        cfg: &Config,
        key: &str,
        dflt: Option<T::Written>,
        flags: u32,
    ) -> Result<Option<T>, Error> {
        read_one::<T>(cfg, key, dflt, flags)
    }
}

/// What a `Vec` and a map can hold: every [`Single`], and a struct of
/// [`settings!`](crate::settings), which is a table of a list.
pub trait Element: Sized {
    #[doc(hidden)]
    type Written;
    #[doc(hidden)]
    type End;
    #[doc(hidden)]
    fn define_all(
        b: Builder,
        key: &str,
        dflt: Option<Vec<Self::Written>>,
        spec: Spec<Self::End>,
    ) -> Builder;
    #[doc(hidden)]
    fn read_all(
        cfg: &Config,
        key: &str,
        dflt: Option<Vec<Self::Written>>,
        flags: u32,
    ) -> Result<Vec<Self>, Error>;
    #[doc(hidden)]
    fn define_named(b: Builder, key: &str, spec: Spec<Self::End>) -> Builder;
    /// One of a map's, by its whole key.
    #[doc(hidden)]
    fn read_named(cfg: &Config, key: &str, flags: u32) -> Result<Self, Error>;
}

/// A list: a file's array, a variable's text split at its commas, an option
/// given again and again. The range and the allowed texts are its elements'.
///
/// Of a struct it is a list of tables, `[[server]]` in TOML, and every table
/// has the struct's contract. Its range is how many there may be, and its
/// one default is `vec![]`.
impl<T: Element> Setting for Vec<T> {
    type Default = Vec<T::Written>;
    type Bound = T::End;
    fn define(b: Builder, key: &str, dflt: Option<Vec<T::Written>>, spec: Spec<T::End>) -> Builder {
        T::define_all(b, key, dflt, spec)
    }
    fn read(
        cfg: &Config,
        key: &str,
        dflt: Option<Vec<T::Written>>,
        flags: u32,
    ) -> Result<Vec<T>, Error> {
        T::read_all(cfg, key, dflt, flags)
    }
}

/// A map whose names the user picks, `[server.alpha]` and `[server.beta]`, of
/// structs or of values. It is empty when there are none, and has no default.
/// The range is its values'; a map of structs has none.
macro_rules! named {
    ($map:ident) => {
        impl<T: Element> Setting for std::collections::$map<String, T> {
            type Default = NoDefault;
            type Bound = T::End;
            fn define(b: Builder, key: &str, _: Option<NoDefault>, spec: Spec<T::End>) -> Builder {
                T::define_named(b, key, spec)
            }
            fn read(
                cfg: &Config,
                key: &str,
                _: Option<NoDefault>,
                flags: u32,
            ) -> Result<Self, Error> {
                cfg.children(key)
                    .into_iter()
                    .map(|name| {
                        let one = T::read_named(cfg, &format!("{key}.{name}"), flags)?;
                        Ok((name, one))
                    })
                    .collect()
            }
        }
    };
}
named!(BTreeMap);
named!(HashMap);

#[doc(hidden)]
pub fn define_values<T: Single>(mut b: Builder, key: &str, spec: Spec<T::End>) -> Builder {
    match def_of::<T>(&format!("{key}.<name>"), spec, false) {
        Ok(def) => b.define(def),
        Err(why) => {
            definition(&mut b, key, why);
            b
        }
    }
}

#[doc(hidden)]
pub fn define_named<T: Settings>(mut b: Builder, key: &str, spec: Spec<i64>) -> Builder {
    if b.is_refused() {
        return b;
    }
    let why = if key.len() + ".<name>.".len() >= sys::CF_KEY_MAX {
        "a struct inside itself"
    } else if spec.range.is_some() || spec.flags != 0 {
        "a map of structs has no range and no flags; their fields have"
    } else {
        return T::define_in(b, &format!("{key}.<name>."));
    };
    definition(&mut b, key, why.to_string());
    b
}

#[doc(hidden)]
pub fn define_list<T: Single>(
    mut b: Builder,
    key: &str,
    dflt: Option<Vec<T::Written>>,
    spec: Spec<T::End>,
) -> Builder {
    let made = def_of::<T>(key, spec, dflt.is_none()).and_then(|def| {
        let mut def = def.list(ListMode::Replace, b',');
        def.list_defaults = dflt
            .map(|all| all.iter().map(T::stored).collect())
            .transpose()?;
        Ok(def)
    });
    match made {
        Ok(def) => b.define(def),
        Err(why) => {
            definition(&mut b, key, why);
            b
        }
    }
}

#[doc(hidden)]
pub fn read_list<T: Single>(
    cfg: &Config,
    key: &str,
    dflt: Option<Vec<T::Written>>,
    flags: u32,
) -> Result<Vec<T>, Error> {
    let Some(count) = cfg.get::<usize>(&format!("{key}.count")) else {
        return dflt
            .ok_or_else(|| missing(key))?
            .into_iter()
            .map(|d| T::from_written(d).map_err(|why| refused(cfg, key, flags, &why)))
            .collect();
    };
    (0..count)
        .map(|i| {
            let at = format!("{key}.{i}");
            read_one::<T>(cfg, &at, None, flags)?.ok_or_else(|| missing(&at))
        })
        .collect()
}

/// The length of a list of tables has a definition when something is said
/// of it; its tables' fields always have theirs.
#[doc(hidden)]
pub fn define_tables<T: Settings>(
    mut b: Builder,
    key: &str,
    dflt: Option<Vec<NoDefault>>,
    spec: Spec<i64>,
) -> Builder {
    // A struct with a list of itself has no last table; its key ends, and what
    // is refused is not gone through again.
    if b.is_refused() {
        return b;
    }
    if key.len() + ".*.".len() >= sys::CF_KEY_MAX {
        definition(&mut b, key, "a struct inside itself".to_string());
        return b;
    }
    if spec.flags & flag::SENSITIVE != 0 {
        definition(
            &mut b,
            key,
            "a list of structs is not sensitive; their fields are".to_string(),
        );
        return b;
    }
    if dflt.is_none() || spec.range.is_some() || spec.flags != 0 || !spec.doc.is_empty() {
        let mut def = Def::new(sys::CF_TYPE_INT, &format!("{key}.count"));
        def.flags = spec.flags | if dflt.is_none() { flag::REQUIRED } else { 0 };
        def.description = (!spec.doc.is_empty()).then_some(spec.doc);
        def.range = Some(spec.range.unwrap_or((0, i64::MAX)));
        b = b.define(def);
    }
    T::define_in(b, &format!("{key}.*."))
}

#[doc(hidden)]
pub fn read_tables<T: Settings>(
    cfg: &Config,
    key: &str,
    dflt: Option<Vec<NoDefault>>,
) -> Result<Vec<T>, Error> {
    let length = format!("{key}.count");
    match cfg.get::<usize>(&length) {
        Some(count) => (0..count)
            .map(|i| T::read_in(cfg, &format!("{key}.{i}.")))
            .collect(),
        None => dflt.map(|_| Vec::new()).ok_or_else(|| missing(&length)),
    }
}

/// A key that is whole has no place in a table of a list or a map, which are many.
#[doc(hidden)]
pub fn within(mut b: Builder, prefix: &str, field: &str, named: Option<&str>) -> Builder {
    if named.is_some() && (prefix.contains(".*.") || prefix.contains('<')) {
        definition(
            &mut b,
            &format!("{prefix}{field}"),
            "it names a whole key, and a table in a list or a map has none".to_string(),
        );
    }
    b
}

/// The key of a field: the one it names, else its own name under its struct's.
#[doc(hidden)]
pub fn key_of(prefix: &str, field: &str, named: Option<&str>) -> String {
    match named {
        Some(key) => key.to_string(),
        None => format!("{prefix}{}", field.strip_prefix("r#").unwrap_or(field)),
    }
}

/// A field's documentation as the contract's description: its lines, joined.
#[doc(hidden)]
pub fn doc_of(lines: &[&str]) -> String {
    let lines: Vec<&str> = lines
        .iter()
        .map(|l| l.trim())
        .filter(|l| !l.is_empty())
        .collect();
    lines.join(" ")
}

/// A nested struct has neither a range nor flags, which would say nothing.
#[doc(hidden)]
pub fn define_section<T: Settings>(mut b: Builder, key: &str, flags: u32) -> Builder {
    if flags != 0 {
        definition(
            &mut b,
            key,
            "a struct has no flags; its fields have".to_string(),
        );
    }
    T::define_in(b, &format!("{key}."))
}

/// The enumeration's side of [`Single`]: one text for each variant.
#[doc(hidden)]
pub fn not_among(key: &str) -> String {
    format!("the text is none of the values '{key}' can have")
}

/// The program's own struct, whose fields are read from a configuration and
/// whose field list is the contract; [`load`](crate::load) fills it.
///
/// ```no_run
/// use configforge::{flag, Secret};
/// use std::{collections::BTreeMap, time::Duration};
///
/// configforge::settings! {
///     #[derive(Debug)]
///     pub struct Settings {
///         token: Secret,
///         server: Server,
///         hosts: Vec<String> => vec!["localhost"],
///         mirror: Vec<Mirror> = _ in 0..=8 => vec![],   // [[mirror]] in TOML
///         site: BTreeMap<String, Mirror>,               // [site.alpha]
///         level: Level = "log.level" => Level::Info,
///         cache: Option<u32> = _ in 1..=64,
///     }
///
///     #[derive(Debug)]
///     pub struct Mirror { url: String, weight: u32 => 1 }
///
///     #[derive(Debug)]
///     pub struct Server {
///         /// The port to listen on.
///         pub port: u16 = _ in 1..=65535 with flag::RESTART => 8080,
///         pub timeout: Duration => Duration::from_secs(30),
///     }
///
///     #[derive(Debug, Clone, Copy)]
///     pub enum Level { Debug = "debug", Info = "info" }
/// }
///
/// let settings: Settings = configforge::load("myapp").unwrap_or_else(|e| e.exit());
/// ```
///
/// A field is `name: Type`, then what it needs of these, in this order:
///
/// - `= "key"`: its whole key. Without it, or with `= _`, the key is the
///   field's name, under the name of the field its struct is in:
///   `server.port`. In a `Vec` or a map of a struct no key is whole, and none is named.
/// - `in lo..=hi`: the range of a number, a `Duration` or a list's elements;
///   of a `Vec` of a struct, how many there may be.
///   An integer without one has its type's: a value a `u16` cannot hold is
///   refused, with its key and its place.
/// - `with flags`: its definition's [`flag`](crate::flag)s.
/// - `=> value`: its default, a `String`'s written as `&'static str`. A field
///   without one is required, an `Option` without one is `None`.
///
/// Its documentation is the key's description, in the usage text and in the
/// schema. The types are those of [`Setting`](crate::Setting).
///
/// The struct also has `define` and `read` of its own, for a program that
/// keeps its [`Config`](crate::Config):
///
/// ```no_run
/// # configforge::settings! { struct Settings { port: u16 => 8080, } }
/// let cfg = Settings::define(configforge::Builder::app("myapp")).create()?;
/// let settings = Settings::read(&cfg);
/// print!("{}", cfg.explain("port"));
/// # let _ = settings.port;
/// # Ok::<(), configforge::Error>(())
/// ```
///
/// This `read` panics where [`Settings::read`](crate::Settings::read) of the
/// trait returns an error: a [`Text`](crate::Text) its type does not read, a
/// required field in a configuration made without `define`.
#[macro_export]
macro_rules! settings {
    () => {};

    (
        $(#[$($meta:tt)*])*
        $vis:vis struct $name:ident {
            $(
                $(#[$($fmeta:tt)*])*
                $fvis:vis $field:ident : $ty:ty
                    $(= $key:tt $(in $lo:literal ..= $hi:literal)? $(with $flags:expr)?)?
                    $(=> $default:expr)?
            ),* $(,)?
        }
        $($rest:tt)*
    ) => {
        $(#[$($meta)*])*
        $vis struct $name {
            $( $(#[$($fmeta)*])* $fvis $field: $ty, )*
        }

        impl $name {
            /// Every field's definition, added to `b`.
            #[allow(dead_code)]
            $vis fn define(b: $crate::Builder) -> $crate::Builder {
                <$name as $crate::Settings>::define(b)
            }

            /// Every field, read from `cfg`; an unset one has its default.
            #[allow(dead_code)]
            $vis fn read(cfg: &$crate::Config) -> $name {
                match <$name as $crate::Settings>::read(cfg) {
                    Ok(settings) => settings,
                    Err(e) => panic!("{}", e),
                }
            }
        }

        impl $crate::Settings for $name {
            fn define_in(b: $crate::Builder, prefix: &str) -> $crate::Builder {
                let _ = prefix;
                $(
                    let b = $crate::made::within(
                        b,
                        prefix,
                        stringify!($field),
                        $crate::settings!(@key $($key)?),
                    );
                    let b = <$ty as $crate::Setting>::define(
                        b,
                        &$crate::made::key_of(
                            prefix,
                            stringify!($field),
                            $crate::settings!(@key $($key)?),
                        ),
                        $crate::settings!(@some $($default)?),
                        $crate::made::Spec {
                            range: $crate::settings!(@some $($((($lo), ($hi)))?)?),
                            flags: $crate::settings!(@flags $($($flags)?)?),
                            doc: $crate::made::doc_of(&[
                                $( $crate::settings!(@doc $($fmeta)*) ),*
                            ]),
                        },
                    );
                )*
                b
            }

            fn read_in(cfg: &$crate::Config, prefix: &str) -> Result<$name, $crate::Error> {
                let _ = (cfg, prefix);
                Ok($name {
                    $( $field: <$ty as $crate::Setting>::read(
                        cfg,
                        &$crate::made::key_of(
                            prefix,
                            stringify!($field),
                            $crate::settings!(@key $($key)?),
                        ),
                        $crate::settings!(@some $($default)?),
                        $crate::settings!(@flags $($($flags)?)?),
                    )?, )*
                })
            }

            fn put_in(&self, e: &mut $crate::Edit, prefix: &str) {
                #[allow(unused_imports)]
                use $crate::made::NoPut as _;
                let _ = (&e, prefix);
                $(
                    $crate::made::Field(&self.$field).put_field(
                        e,
                        &$crate::made::key_of(
                            prefix,
                            stringify!($field),
                            $crate::settings!(@key $($key)?),
                        ),
                    );
                )*
            }
        }

        impl $crate::made::Put for $name {
            fn put(&self, e: &mut $crate::Edit, key: &str) {
                <$name as $crate::Settings>::put_in(self, e, &format!("{key}."));
            }
        }

        impl $crate::Setting for $name {
            type Default = $crate::NoDefault;
            type Bound = $crate::NoRange;
            fn define(
                b: $crate::Builder,
                key: &str,
                _: Option<$crate::NoDefault>,
                spec: $crate::made::Spec<$crate::NoRange>,
            ) -> $crate::Builder {
                $crate::made::define_section::<$name>(b, key, spec.flags)
            }
            fn read(
                cfg: &$crate::Config,
                key: &str,
                _: Option<$crate::NoDefault>,
                _: u32,
            ) -> Result<$name, $crate::Error> {
                <$name as $crate::Settings>::read_in(cfg, &format!("{}.", key))
            }
        }

        impl $crate::made::Element for $name {
            type Written = $crate::NoDefault;
            type End = i64;
            fn define_all(
                b: $crate::Builder,
                key: &str,
                dflt: Option<Vec<$crate::NoDefault>>,
                spec: $crate::made::Spec<i64>,
            ) -> $crate::Builder {
                $crate::made::define_tables::<$name>(b, key, dflt, spec)
            }
            fn read_all(
                cfg: &$crate::Config,
                key: &str,
                dflt: Option<Vec<$crate::NoDefault>>,
                _: u32,
            ) -> Result<Vec<$name>, $crate::Error> {
                $crate::made::read_tables::<$name>(cfg, key, dflt)
            }
            fn define_named(
                b: $crate::Builder,
                key: &str,
                spec: $crate::made::Spec<i64>,
            ) -> $crate::Builder {
                $crate::made::define_named::<$name>(b, key, spec)
            }
            fn read_named(
                cfg: &$crate::Config,
                key: &str,
                _: u32,
            ) -> Result<$name, $crate::Error> {
                <$name as $crate::Settings>::read_in(cfg, &format!("{key}."))
            }
        }

        $crate::settings! { $($rest)* }
    };

    (
        $(#[$($meta:tt)*])*
        $vis:vis enum $name:ident {
            $( $(#[$($vmeta:tt)*])* $variant:ident = $text:literal ),+ $(,)?
        }
        $($rest:tt)*
    ) => {
        $(#[$($meta)*])*
        $vis enum $name {
            $( $(#[$($vmeta)*])* $variant, )+
        }

        impl $crate::Single for $name {
            type Written = $name;
            type End = $crate::NoRange;
            const KIND: ::std::os::raw::c_int = $crate::sys::CF_TYPE_TEXT;
            fn allowed() -> &'static [&'static str] {
                &[$($text),+]
            }
            fn end(e: $crate::NoRange) -> Result<$crate::made::Number, String> {
                match e {}
            }
            fn stored(d: &$name) -> Result<$crate::made::DefValue, String> {
                Ok($crate::made::DefValue::Text(
                    match d {
                        $( $name::$variant => $text, )+
                    }
                    .to_string(),
                ))
            }
            fn from_written(d: $name) -> Result<$name, String> {
                Ok(d)
            }
            fn find(cfg: &$crate::Config, key: &str) -> Result<Option<$name>, String> {
                match cfg.str(key) {
                    None => Ok(None),
                    $( Some($text) => Ok(Some($name::$variant)), )+
                    Some(_) => Err($crate::made::not_among(key)),
                }
            }
        }
        $crate::__configforge_setting!($name);

        impl $crate::made::Put for $name {
            fn put(&self, e: &mut $crate::Edit, key: &str) {
                e.set(key, match self {
                    $( $name::$variant => $text, )+
                });
            }
        }

        $crate::settings! { $($rest)* }
    };

    (@some) => { None };
    (@some $e:expr) => { Some($e) };
    (@key) => { None };
    (@key _) => { None };
    (@key $k:literal) => { Some($k) };
    (@flags) => { 0u32 };
    (@flags $f:expr) => { $f };
    (@doc doc = $text:expr) => { $text };
    (@doc $($other:tt)*) => { "" };
}
