//! ConfigForge for Rust: configuration whose every value can say why it
//! is what it is - which source won, which lost, and where each was set.
//!
//! A safe layer over the C library, which build.rs builds from this
//! checkout: a [`Builder`] that consumes itself into a [`Config`], reads
//! that cannot fail, and [`Config::explain`]. The C library does the work,
//! so a Rust program and a C one built from the same contract resolve,
//! refuse and explain identically - the examples in `examples/rust` are
//! checked for the same lines as `examples/c`.
//!
//! ```no_run
//! let cfg = configforge::Builder::app("myapp")
//!     .define_int("server.port", 8080, 1, 65535, 0)
//!     .create()
//!     .unwrap_or_else(|e| panic!("{}", e));
//! let port = cfg.int("server.port", 8080);
//! print!("{}", cfg.explain("server.port"));
//! # let _ = port;
//! ```
//!
//! A [`Config`] is an immutable snapshot (D-14), so it is `Send` and
//! `Sync`: read it from any thread, change it with [`Config::derive`].

#[cfg(feature = "serde")]
mod de;
mod edit;
mod live;
mod log;
#[macro_use]
mod settings;
/// The C declarations the safe layer is written over. Hidden, and not part
/// of this crate's semver: they follow the C headers, and a program that
/// reaches for them has left what the crate promises.
#[doc(hidden)]
pub mod sys;
mod typed;

pub use edit::{Edit, EditValue};
pub use live::{Live, LiveReader, LocalReader, Mode, Options as LiveOptions, Reload, Status};
pub use log::{Level, LogEvent};
pub use settings::{load, load_from, NoDefault, NoRange, Secret, Setting, Settings, Single, Text};
/// What the macro `settings!` writes into a program, and no program itself.
#[doc(hidden)]
pub mod made {
    pub use crate::settings::{
        define_list, define_named, define_section, define_single, define_tables, define_values,
        doc_of, key_of, not_among, read_list, read_single, read_tables, within, Element, Field,
        NoPut, Number, Put, Spec,
    };
    pub use crate::DefValue;
}
pub use typed::{key_is_valid, DefDefault, Field, Key, Value};

use std::ffi::{CStr, CString};
use std::fmt;
use std::os::raw::{c_char, c_int};
use std::ptr;

/// Source ranks: lower wins.
pub mod rank {
    pub const OVERRIDE: i32 = super::sys::CF_RANK_OVERRIDE;
    pub const CLI: i32 = super::sys::CF_RANK_CLI;
    pub const ENV: i32 = super::sys::CF_RANK_ENV;
    pub const USER_FILE: i32 = super::sys::CF_RANK_USER_FILE;
    pub const SYS_FILE: i32 = super::sys::CF_RANK_SYS_FILE;
    pub const DEFAULT: i32 = super::sys::CF_RANK_DEFAULT;
}

/// Definition flags.
pub mod flag {
    pub const REQUIRED: u32 = super::sys::CF_REQUIRED;
    pub const SENSITIVE: u32 = super::sys::CF_SENSITIVE;
    pub const DEPRECATED: u32 = super::sys::CF_DEPRECATED;
    pub const TRANSIENT: u32 = super::sys::CF_TRANSIENT;
    /// Cannot change while the program runs; see [`Live`](crate::Live).
    pub const RESTART: u32 = super::sys::CF_RESTART;
    /// Of a list: no value is in it twice.
    pub const UNIQUE: u32 = super::sys::CF_UNIQUE;
    /// A relative path in a file is relative to that file.
    pub const FILE_RELATIVE: u32 = super::sys::CF_FILE_RELATIVE;
    /// Each time an int's option stands on the command line adds one: `-vvv` is 3.
    pub const COUNTED: u32 = super::sys::CF_COUNTED;
    /// A text with allowed values: the program's command, the first argument without a
    /// dash. The table of its name has its keys.
    pub const COMMAND: u32 = super::sys::CF_COMMAND;
    /// Not in the usage, a sample or a shell's completion; read like any other key.
    pub const HIDDEN: u32 = super::sys::CF_HIDDEN;
    /// A document may have a null here, which says nothing: the sources below and the default count.
    pub const NULLABLE: u32 = super::sys::CF_NULLABLE;
    /// Its name says that it is a secret, and it is none.
    pub const NOT_SECRET: u32 = super::sys::CF_NOT_SECRET;
}

/// A file or directory that may be absent.
pub const OPTIONAL: u32 = sys::CF_OPTIONAL;

/// A file read a window at a time and not whole, for a large one (D-174).
pub const STREAM: u32 = sys::CF_STREAM;

/// A drop-in directory held to the check a secrets directory is: nobody but
/// its owner and root may be able to change what it hands over (D-83).
pub const TRUSTED_DIR: u32 = sys::CF_TRUSTED_DIR;

/// A secrets or credentials directory others may write to, read all the
/// same (D-83).
pub const ANY_WRITER: u32 = sys::CF_ANY_WRITER;

/// A file or drop-in directory whose names are made into keys: `Label` is
/// `label` and `creation date` `creation_date`; two that are one key are
/// refused (D-271).
pub const FOLD_NAMES: u32 = sys::CF_FOLD_NAMES;

/// A file or drop-in directory that refuses compressed bytes (D-200).
pub const COMPRESSED_NONE: u32 = sys::CF_COMPRESSED_NONE;

/// One whose bytes are gzip, whatever it is called (D-200).
pub const COMPRESSED_GZIP: u32 = sys::CF_COMPRESSED_GZIP;

/// One whose bytes are zstd, whatever it is called (D-200).
pub const COMPRESSED_ZSTD: u32 = sys::CF_COMPRESSED_ZSTD;

/// What to do with a key nobody defined.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[non_exhaustive]
pub enum Unknown {
    Ignore,
    Warn,
    Reject,
}

/// What went wrong, with the key and the place - the C library's one
/// error, built once.
#[derive(Clone, Debug, PartialEq, Eq)]
#[non_exhaustive]
pub struct Error {
    pub code: i32,
    pub name: String,
    pub key: String,
    pub source: String,
    pub message: String,
    pub reason: String,
    pub line: u32,
    pub column: u32,
}

fn text_of(p: *const c_char) -> String {
    if p.is_null() {
        return String::new();
    }
    unsafe { CStr::from_ptr(p) }.to_string_lossy().into_owned()
}

impl Error {
    fn of(code: c_int, key: &str, source: &str, message: String) -> Error {
        Error {
            code,
            name: text_of(unsafe { sys::cf_code_name(code) }),
            key: key.to_string(),
            source: source.to_string(),
            message,
            reason: String::new(),
            line: 0,
            column: 0,
        }
    }

    /// Say it on standard error and end the program with status 1: what a
    /// `main` does with a configuration it cannot start with.
    pub fn exit(&self) -> ! {
        eprintln!("{self}");
        std::process::exit(1)
    }

    fn from_raw(e: &sys::cf_error) -> Error {
        Error {
            code: e.code,
            name: text_of(unsafe { sys::cf_code_name(e.code) }),
            key: text_of(e.key),
            source: text_of(e.source),
            message: text_of(e.message),
            reason: if e.reason == 0 {
                String::new()
            } else {
                text_of(unsafe { sys::cf_reason_name(e.reason) })
            },
            line: e.where_.line,
            column: e.where_.col,
        }
    }
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.message)
    }
}

impl std::error::Error for Error {}

/// The library's limits against the ones this binding's cf_error was
/// written for (D-45): a library built with others would be misread, so
/// it is refused, once, before the first call that fills an error.
fn check_limits() {
    static CHECKED: std::sync::Once = std::sync::Once::new();
    CHECKED.call_once(|| {
        for (name, ours) in [
            ("key", sys::CF_KEY_MAX),
            ("source", sys::CF_SOURCE_MAX),
            ("message", sys::CF_MESSAGE_MAX),
        ] {
            let n = c(name);
            let theirs = unsafe { sys::cf_build_limit(n.as_ptr()) };
            assert_eq!(
                theirs,
                ours,
                "libconfigforge was built with CF_{}_MAX {}, this binding expects {}",
                name.to_uppercase(),
                theirs,
                ours
            );
        }
        // Config and LiveReader are Send + Sync because the library's
        // reference counts are atomic; in a single-threaded build they are
        // not, and nothing here could say so to the compiler.
        let single = c("single-threaded");
        assert!(
            unsafe { sys::cf_has_feature(single.as_ptr()) } == 0,
            "libconfigforge was built CF_SINGLE_THREADED; this binding's types are Send + Sync"
        );
        // cf_def's layout has rmin and rmax only where reals are built.
        let real = c("real");
        assert!(
            unsafe { sys::cf_has_feature(real.as_ptr()) } != 0,
            "libconfigforge was built without CF_WITH_REAL; this binding's cf_def has reals"
        );
    });
}

fn new_error() -> sys::cf_error {
    check_limits();
    sys::cf_error {
        size: std::mem::size_of::<sys::cf_error>(),
        code: 0,
        key: std::ptr::null(),
        source: std::ptr::null(),
        message: std::ptr::null(),
        cfi_key: [0; sys::CF_KEY_MAX],
        cfi_source: [0; sys::CF_SOURCE_MAX],
        cfi_message: [0; sys::CF_MESSAGE_MAX],
        where_: sys::cf_loc {
            file: std::ptr::null(),
            line: 0,
            col: 0,
        },
        reason: 0,
    }
}

/// A string for the C side. No configuration string can hold a NUL, so a
/// Rust string with one never panics here: each NUL becomes U+0001,
/// which no key may contain, so a read of such a key finds nothing and a
/// definition of one is refused by the library. A *value* with a NUL is
/// refused before it reaches the library (Keep::s, Edit::set).
fn c(s: &str) -> CString {
    CString::new(s).unwrap_or_else(|_| {
        CString::new(s.replace('\0', "\u{1}")).expect("no NUL is left to refuse")
    })
}

/// Everything the C side borrows: kept alive with the configuration that
/// may point at it. Moving a CString or a Vec does not move its buffer.
#[derive(Default)]
struct Keep {
    strings: Vec<CString>,
    pairs: Vec<Vec<sys::cf_pair>>,
    lists: Vec<Vec<*const c_char>>,
    argv: Vec<Vec<*mut c_char>>,
    /// Where the first string handed over that held a NUL had it (the
    /// byte offset): refused at create or derive, rather than silently
    /// changed. Only the offset is kept - the string may be a secret.
    nul: Option<usize>,
    /// The first encoding name handed over that the library does not
    /// know: refused at create or derive, with the name.
    bad_encoding: Option<String>,
    /// The first definition this binding refuses by itself.
    refused: Option<Error>,
    /// The log this builder's configurations call, kept with each of
    /// them - and with every one derived - so it outlives the calls.
    logger: Option<log::SharedLogger>,
    /// What is asked for a missing key, while the builder is made.
    asker: Option<std::sync::Arc<log::Asker>>,
    /// The checks of its definitions, kept as the logger is.
    checks: Vec<std::sync::Arc<Check>>,
    /// Its decoders, kept the same way.
    decoders: Vec<std::sync::Arc<Decoder>>,
}

impl Keep {
    /// The error for a string with a NUL, if one was handed over.
    fn refusal(&self) -> Option<Error> {
        if self.refused.is_some() {
            return self.refused.clone();
        }
        if let Some(name) = &self.bad_encoding {
            return Some(Error {
                code: sys::CF_E_POLICY,
                reason: String::new(),
                line: 0,
                column: 0,
                name: text_of(unsafe { sys::cf_code_name(sys::CF_E_POLICY) }),
                key: String::new(),
                source: String::new(),
                message: format!(
                    "'{name}' is not an encoding this library reads (utf-8, iso-8859-1, \
                     windows-1252, windows-1254, iso-8859-9, utf-16le, utf-16be)"
                ),
            });
        }
        self.nul.map(|at| nul_refusal("a string", at))
    }

    /// A depth the library did not take is kept to be refused when the builder is made.
    fn depth_taken(&mut self, ok: bool, depth: usize) {
        if !ok && self.refused.is_none() {
            self.refused = Some(Error {
                code: sys::CF_E_POLICY,
                reason: String::new(),
                line: 0,
                column: 0,
                name: text_of(unsafe { sys::cf_code_name(sys::CF_E_POLICY) }),
                key: String::new(),
                source: String::new(),
                message: format!("a depth of {depth} is past the most the library takes"),
            });
        }
    }

    /// `flags` with the encoding of `name` in them (cf_encoding_by_name),
    /// or as they were when there is none. A name the library does not
    /// know is kept to be refused when the builder is made.
    fn encoding(&mut self, flags: u32, name: Option<&str>) -> u32 {
        let Some(name) = name else { return flags };
        let p = self.s(name);
        let mut found = 0u32;
        if unsafe { sys::cf_encoding_by_name(p, &mut found) } != 0 {
            return flags | found;
        }
        if self.bad_encoding.is_none() {
            self.bad_encoding = Some(name.to_string());
        }
        flags
    }
}

/// The error for a string with a NUL at byte `at`, naming only what kind
/// of string it was: the string itself may be a password or a token, and
/// an error message is what ends up in a log.
pub(crate) fn nul_refusal(what: &str, at: usize) -> Error {
    Error {
        code: sys::CF_E_CONVERT,
        reason: String::new(),
        line: 0,
        column: 0,
        name: text_of(unsafe { sys::cf_code_name(sys::CF_E_CONVERT) }),
        key: String::new(),
        source: String::new(),
        message: format!(
            "{what} holds a NUL byte (at byte {at}), which no configuration string can"
        ),
    }
}

// The raw pointers point into the CStrings and Vecs this same value
// owns, whose buffers do not move when the Keep does; nothing else
// reaches them. Moving a Keep to another thread moves its owner too.
unsafe impl Send for Keep {}

impl Keep {
    fn s(&mut self, v: &str) -> *const c_char {
        if self.nul.is_none() {
            self.nul = v.find('\0');
        }
        let cs = c(v);
        let p = cs.as_ptr();
        self.strings.push(cs);
        p
    }

    fn opt(&mut self, v: Option<&str>) -> *const c_char {
        v.map_or(ptr::null(), |v| self.s(v))
    }

    /// A NULL-terminated array of strings, as argv and environ are.
    fn argv(&mut self, items: &[String]) -> *const *mut c_char {
        let mut v: Vec<*mut c_char> = items.iter().map(|i| self.s(i) as *mut c_char).collect();
        v.push(ptr::null_mut());
        let p = v.as_ptr();
        self.argv.push(v);
        p
    }

    fn list(&mut self, items: &[&str]) -> *const *const c_char {
        let mut v: Vec<*const c_char> = items.iter().map(|i| self.s(i)).collect();
        v.push(ptr::null());
        let p = v.as_ptr();
        self.lists.push(v);
        p
    }

    fn pairs(&mut self, items: &[(&str, &str)]) -> (*const sys::cf_pair, usize) {
        let v: Vec<sys::cf_pair> = items
            .iter()
            .map(|(k, val)| sys::cf_pair {
                key: self.s(k),
                value: self.s(val),
            })
            .collect();
        let r = (v.as_ptr(), v.len());
        self.pairs.push(v);
        r
    }
}

/// A full definition, for what the define_* shorthands do not say: a
/// permitted set, a fallback, a policy, a replacement.
pub struct Def {
    key: String,
    kind: c_int,
    flags: u32,
    fallback: bool,
    default: Option<DefValue>,
    allowed: Vec<String>,
    format: Option<TextFormat>,
    step: i64,
    policy: Vec<String>,
    replaced_by: Option<String>,
    range: Option<(i64, i64)>,
    real_range: Option<(f64, f64)>,
    description: Option<String>,
    duration: bool,
    list_mode: Option<ListMode>,
    list_separator: u8,
    list_defaults: Option<Vec<DefValue>>,
    aliases: Vec<String>,
    check: Option<std::sync::Arc<Check>>,
}

/// A value on its way through the contract, as [`Def::check`] is given it.
#[derive(Clone, Copy, Debug, PartialEq)]
#[non_exhaustive]
pub enum Checked<'a> {
    Bool(bool),
    Int(i64),
    Real(f64),
    Text(&'a str),
}

type CheckFn = dyn Fn(Checked<'_>) -> Result<(), String> + Send + Sync;

struct Check {
    f: Box<CheckFn>,
}

type DecodeFn = dyn Fn(&str) -> Result<String, String> + Send + Sync;

struct Decoder {
    f: Box<DecodeFn>,
}

/// `text` as far as it fits, and a NUL, at `why`.
unsafe fn say(text: &str, why: *mut c_char, cap: usize) {
    let mut n = text.len().min(cap - 1);
    while !text.is_char_boundary(n) {
        n -= 1;
    }
    unsafe {
        ptr::copy_nonoverlapping(text.as_ptr() as *const c_char, why, n);
        *why.add(n) = 0;
    }
}

/// Called by the library for each `${name::text}` in a value that is used.
extern "C" fn decode_trampoline(
    text: *const c_char,
    n: usize,
    out: *mut c_char,
    cap: usize,
    need: *mut usize,
    user: *mut std::ffi::c_void,
    why: *mut c_char,
    whycap: usize,
) -> sys::cf_bool {
    let decoder = unsafe { &*(user as *const Decoder) };
    let bytes = unsafe { std::slice::from_raw_parts(text as *const u8, n) };
    // A panic must not unwind into C.
    let made = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        (decoder.f)(std::str::from_utf8(bytes).map_err(|_| "not UTF-8".to_string())?)
    }))
    .unwrap_or_else(|_| Err("its decoder panicked".to_string()));
    match made {
        Ok(made) => unsafe {
            *need = made.len();
            if made.len() <= cap {
                ptr::copy_nonoverlapping(made.as_ptr() as *const c_char, out, made.len());
            }
            1
        },
        Err(reason) => {
            unsafe { say(&reason, why, whycap) };
            0
        }
    }
}

/// Called by the library for each value of a key that has a check.
extern "C" fn check_trampoline(
    v: *const sys::cf_value,
    user: *mut std::os::raw::c_void,
    why: *mut c_char,
    cap: usize,
) -> sys::cf_bool {
    let (check, v) = unsafe { (&*(user as *const Check), &*v) };
    // A panic must not unwind into C; a check that panicked took nothing.
    let said = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        (check.f)(match v.type_ {
            sys::CF_TYPE_BOOL => Checked::Bool(unsafe { v.u.b } != 0),
            sys::CF_TYPE_INT => Checked::Int(unsafe { v.u.i }),
            sys::CF_TYPE_REAL => Checked::Real(unsafe { v.u.r }),
            _ => {
                let t = unsafe { v.u.t };
                let bytes = if t.n == 0 {
                    &[]
                } else {
                    unsafe { std::slice::from_raw_parts(t.p as *const u8, t.n) }
                };
                match std::str::from_utf8(bytes) {
                    Ok(s) => Checked::Text(s),
                    Err(_) => return Err("not UTF-8".to_string()),
                }
            }
        })
    }));
    let text = match said {
        Ok(Ok(())) => return 1,
        Ok(Err(text)) => text,
        Err(_) => "its check panicked".to_string(),
    };
    unsafe { say(&text, why, cap) };
    0
}

/// What a text has to be, by the rules JSON Schema's `format` points to
/// (D-288). It is a check: the value stays the text that was written.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[non_exhaustive]
pub enum TextFormat {
    /// `192.0.2.1`
    Ipv4 = 1,
    /// `2001:db8::1`, without a zone
    Ipv6 = 2,
    /// A name of RFC 1123, without a dot at its end
    Hostname = 3,
    /// A URI of RFC 3986, with its scheme
    Uri = 4,
    /// A UUID of any version
    Uuid = 5,
    /// `2026-12-25`
    Date = 6,
    /// `2026-12-25T10:00:00Z`
    DateTime = 7,
}

/// How a declared scalar list combines its sources.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[non_exhaustive]
pub enum ListMode {
    Replace,
    Append,
}

#[doc(hidden)]
pub enum DefValue {
    Text(String),
    Int(i64),
    Bool(bool),
    Real(f64),
}

impl DefValue {
    fn native(&self, keep: &mut Keep) -> sys::cf_value {
        unsafe {
            let mut value: sys::cf_value = std::mem::zeroed();
            match self {
                DefValue::Text(t) => sys::cf_value_text(&mut value, keep.s(t), t.len()),
                DefValue::Int(i) => sys::cf_value_int(&mut value, *i),
                DefValue::Bool(b) => sys::cf_value_bool(&mut value, *b as sys::cf_bool),
                DefValue::Real(r) => sys::cf_value_real(&mut value, *r),
            }
            value
        }
    }
}

impl Def {
    fn new(kind: c_int, key: &str) -> Def {
        Def {
            key: key.to_string(),
            kind,
            flags: 0,
            fallback: false,
            default: None,
            allowed: Vec::new(),
            format: None,
            step: 0,
            policy: Vec::new(),
            replaced_by: None,
            range: None,
            real_range: None,
            description: None,
            duration: false,
            list_mode: None,
            list_separator: 0,
            list_defaults: None,
            aliases: Vec::new(),
            check: None,
        }
    }
    pub fn text(key: &str) -> Def {
        Def::new(sys::CF_TYPE_TEXT, key)
    }
    pub fn int(key: &str) -> Def {
        Def::new(sys::CF_TYPE_INT, key)
    }
    pub fn boolean(key: &str) -> Def {
        Def::new(sys::CF_TYPE_BOOL, key)
    }
    pub fn real(key: &str) -> Def {
        Def::new(sys::CF_TYPE_REAL, key)
    }
    /// An integer of milliseconds, which a source can write as "1m30s";
    /// `cfg.get::<Duration>(key)` reads it.
    pub fn duration(key: &str) -> Def {
        let mut def = Def::int(key);
        def.duration = true;
        def
    }
    /// What the usage text and the schema say of the key.
    pub fn description(mut self, text: &str) -> Def {
        self.description = Some(text.to_string());
        self
    }
    /// Make this element contract a list. A zero separator disables
    /// environment splitting; CLI occurrences are separate elements.
    pub fn list(mut self, mode: ListMode, separator: u8) -> Def {
        self.list_mode = Some(mode);
        self.list_separator = separator;
        self
    }
    pub fn default_text_list(mut self, values: &[&str]) -> Def {
        self.list_defaults = Some(
            values
                .iter()
                .map(|v| DefValue::Text(v.to_string()))
                .collect(),
        );
        self
    }
    pub fn default_int_list(mut self, values: &[i64]) -> Def {
        self.list_defaults = Some(values.iter().map(|v| DefValue::Int(*v)).collect());
        self
    }
    pub fn default_bool_list(mut self, values: &[bool]) -> Def {
        self.list_defaults = Some(values.iter().map(|v| DefValue::Bool(*v)).collect());
        self
    }
    pub fn default_real_list(mut self, values: &[f64]) -> Def {
        self.list_defaults = Some(values.iter().map(|v| DefValue::Real(*v)).collect());
        self
    }
    /// Command-line aliases, without dashes.
    pub fn aliases(mut self, items: &[&str]) -> Def {
        self.aliases = items.iter().map(|s| s.to_string()).collect();
        self
    }
    pub fn flags(mut self, flags: u32) -> Def {
        self.flags = flags;
        self
    }
    pub fn default_text(mut self, v: &str) -> Def {
        self.default = Some(DefValue::Text(v.to_string()));
        self
    }
    pub fn default_int(mut self, v: i64) -> Def {
        self.default = Some(DefValue::Int(v));
        self
    }
    pub fn default_bool(mut self, v: bool) -> Def {
        self.default = Some(DefValue::Bool(v));
        self
    }
    pub fn default_real(mut self, v: f64) -> Def {
        self.default = Some(DefValue::Real(v));
        self
    }
    pub fn range(mut self, min: i64, max: i64) -> Def {
        self.range = Some((min, max));
        self
    }
    pub fn real_range(mut self, min: f64, max: f64) -> Def {
        self.real_range = Some((min, max));
        self
    }
    /// The permitted spellings of a text value: an enum.
    pub fn allowed(mut self, items: &[&str]) -> Def {
        self.allowed = items.iter().map(|s| s.to_string()).collect();
        self
    }
    /// What a text, or each of a list of them, has to be.
    ///
    /// ```
    /// use configforge::{Builder, Def, TextFormat};
    /// let e = Builder::new()
    ///     .define(Def::text("url").default_text("example.org").format(TextFormat::Uri))
    ///     .create()
    ///     .unwrap_err();
    /// assert!(e.message.contains("not in the format uri"));
    /// ```
    pub fn format(mut self, format: TextFormat) -> Def {
        self.format = Some(format);
        self
    }
    /// What an integer, or each of a list of them, is a multiple of, from 1 on.
    ///
    /// ```
    /// use configforge::{Builder, Def};
    /// let e = Builder::new()
    ///     .define(Def::int("block").default_int(1000).step(512))
    ///     .create()
    ///     .unwrap_err();
    /// assert!(e.message.contains("not a multiple of 512"));
    /// ```
    pub fn step(mut self, step: i64) -> Def {
        self.step = step;
        self
    }
    /// The program's own rule, asked after the type, the range and the
    /// permitted values, of the default, of every source's value and of each
    /// element of a list. The reason of an `Err` is shown with the key and the
    /// place, unless the key is sensitive (D-269).
    ///
    /// ```
    /// use configforge::{Builder, Checked, Def};
    /// let port = Def::int("port").default_int(8080).check(|v| match v {
    ///     Checked::Int(p) if p % 2 != 0 => Err(format!("{p} is an odd port")),
    ///     _ => Ok(()),
    /// });
    /// let e = Builder::new()
    ///     .define(port)
    ///     .memory("m", configforge::rank::CLI, &[("port", "81")])
    ///     .create()
    ///     .unwrap_err();
    /// assert!(e.message.contains("81 is an odd port"));
    /// ```
    pub fn check<F>(mut self, f: F) -> Def
    where
        F: Fn(Checked<'_>) -> Result<(), String> + Send + Sync + 'static,
    {
        self.check = Some(std::sync::Arc::new(Check { f: Box::new(f) }));
        self
    }
    /// A refused value hands over to the next candidate (D-05).
    pub fn fallback(mut self) -> Def {
        self.fallback = true;
        self
    }
    /// The only sources that may set it, in decreasing precedence (D-33).
    pub fn policy(mut self, sources: &[&str]) -> Def {
        self.policy = sources.iter().map(|s| s.to_string()).collect();
        self
    }
    /// Renamed: the old key's values feed `key` (D-43).
    pub fn replaced_by(mut self, key: &str) -> Def {
        self.replaced_by = Some(key.to_string());
        self.flags |= flag::DEPRECATED;
        self
    }
}

/// How numbers are read (`Builder::numbers_with`, D-241); the default is
/// every member false.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct NumberOptions {
    /// Keep each number's literal for `Config::number_text`.
    pub keep_text: bool,
    /// Refuse a real that would read as zero though its digits are not.
    pub refuse_underflow: bool,
    /// Read TOML's `inf` and `nan` and YAML's `.inf` and `.nan` as reals.
    pub accept_nonfinite: bool,
    /// Keep a number past 64 bits or an `f64` as its text.
    pub overflow_text: bool,
}

/// A configuration being assembled. Each call adds a source or a
/// definition; [`Builder::create`] resolves it all, once, and is where
/// every error is reported.
pub struct Builder {
    b: *mut sys::cf_builder,
    keep: Keep,
}

impl Builder {
    pub fn new() -> Builder {
        Builder {
            b: unsafe { sys::cf_build(ptr::null()) },
            keep: Keep::default(),
        }
    }

    /// The usual sources for a program: command line, environment
    /// (NAME_ prefix) and defaults, as cf_app installs them.
    pub fn app(name: &str) -> Builder {
        let mut keep = Keep::default();
        let args: Vec<String> = std::env::args().collect();
        let argc = args.len() as c_int;
        let argv = keep.argv(&args);
        let n = keep.s(name);
        Builder {
            b: unsafe { sys::cf_app_builder(n, argc, argv) },
            keep,
        }
    }

    /// Expand `@file` arguments on the command line of a builder made by
    /// [`Builder::app`] (off by default: an argument that starts with `@`
    /// is an ordinary argument, so an untrusted one cannot inject options
    /// or tell which files exist). A file that cannot be read is an error
    /// from [`Builder::create`]. Needs libconfigforge 1.4.1.
    pub fn response_files(self) -> Builder {
        unsafe { sys::cf_builder_response_files(self.b) };
        self
    }

    /// Arguments as a program would see them after its own name.
    pub fn cli(mut self, name: &str, rank: i32, args: &[&str]) -> Builder {
        let mut all = vec!["program".to_string()];
        all.extend(args.iter().map(|a| a.to_string()));
        let argc = all.len() as c_int;
        let argv = self.keep.argv(&all);
        let n = self.keep.s(name);
        unsafe { sys::cf_builder_cli(self.b, n, rank, argc, argv) };
        self
    }

    /// Variables given here, as NAME=value pairs - the process's own with
    /// [`Builder::process_env`].
    pub fn env(mut self, name: &str, rank: i32, prefix: &str, vars: &[(&str, &str)]) -> Builder {
        let items: Vec<String> = vars.iter().map(|(k, v)| format!("{}={}", k, v)).collect();
        let envp = self.keep.argv(&items);
        let (n, p) = (self.keep.s(name), self.keep.s(prefix));
        unsafe { sys::cf_builder_env(self.b, n, rank, p, envp) };
        self
    }

    pub fn process_env(self, name: &str, rank: i32, prefix: &str) -> Builder {
        let vars: Vec<(String, String)> = std::env::vars().collect();
        let refs: Vec<(&str, &str)> = vars.iter().map(|(k, v)| (k.as_str(), v.as_str())).collect();
        self.env(name, rank, prefix, &refs)
    }

    /// A file, with format selected from its extension or content by the C
    /// builder. A non-UTF-8 encoding can be supplied separately (D-108).
    pub fn file(
        self,
        name: &str,
        rank: i32,
        path: &str,
        flags: u32,
        encoding: Option<&str>,
    ) -> Builder {
        self.file_with_format(name, rank, path, None, flags, encoding)
    }

    /// A file in an explicitly named format, without format guessing.
    /// An unknown or unavailable format is reported by `create`.
    pub fn file_as(
        self,
        name: &str,
        rank: i32,
        path: &str,
        format: &str,
        flags: u32,
        encoding: Option<&str>,
    ) -> Builder {
        self.file_with_format(name, rank, path, Some(format), flags, encoding)
    }

    /// Add a required user file, detecting its format.
    pub fn read(self, path: &str) -> Builder {
        self.file(path, rank::USER_FILE, path, 0, None)
    }

    /// Add a required user file with an explicit format.
    pub fn read_as(self, path: &str, format: &str) -> Builder {
        self.file_as(path, rank::USER_FILE, path, format, 0, None)
    }

    fn file_with_format(
        mut self,
        name: &str,
        rank: i32,
        path: &str,
        format: Option<&str>,
        flags: u32,
        encoding: Option<&str>,
    ) -> Builder {
        let flags = self.keep.encoding(flags, encoding);
        let (n, p) = (self.keep.s(name), self.keep.s(path));
        let fmt = format.map_or(ptr::null(), |value| self.keep.s(value));
        unsafe { sys::cf_builder_file(self.b, n, rank, p, fmt, flags) };
        self
    }

    /// A file whose `$include` and `$import` members read other files
    /// (D-228; experimental in 2.1). `extensions` names what is on, as
    /// `cf_extensions_parse` reads it ("include,import", "expr", "all"); `root`
    /// is the directory the loader may reach (the file's own by default)
    /// and `max_depth` how deep includes nest (0: unlimited; 16 is the
    /// library's default). A name that is not an extension is the error
    /// `create` returns.
    #[allow(clippy::too_many_arguments)]
    pub fn file_with(
        mut self,
        name: &str,
        rank: i32,
        path: &str,
        flags: u32,
        extensions: &str,
        root: Option<&str>,
        max_depth: usize,
    ) -> Builder {
        let (n, p) = (self.keep.s(name), self.keep.s(path));
        let ext = self.keep.s(extensions);
        let root = root.map_or(ptr::null(), |r| self.keep.s(r));
        let mut bits = 0u32;
        if unsafe { sys::cf_extensions_parse(ext, &mut bits, ptr::null_mut()) } == 0 {
            bits = 1 << 31; // a bit no extension has: the builder refuses it
        }
        let mut o = std::mem::MaybeUninit::<sys::cf_file_source_options>::uninit();
        unsafe {
            sys::cf_file_source_options_init(o.as_mut_ptr());
            let o = &mut *o.as_mut_ptr();
            o.flags = flags;
            o.extensions = bits;
            o.max_depth = max_depth;
            o.root = root;
            sys::cf_builder_file_with(self.b, n, rank, p, o);
        }
        self
    }

    /// The table `part` of a file (`tool.myapp`), as if it were the file, with
    /// every key of it under the key `under`. The names outside the part need
    /// not be keys, and a file without it has none.
    pub fn file_part(
        mut self,
        name: &str,
        rank: i32,
        path: &str,
        part: Option<&str>,
        under: Option<&str>,
        flags: u32,
    ) -> Builder {
        let (n, p) = (self.keep.s(name), self.keep.s(path));
        let part = part.map_or(ptr::null(), |t| self.keep.s(t));
        let under = under.map_or(ptr::null(), |t| self.keep.s(t));
        let mut o = std::mem::MaybeUninit::<sys::cf_file_source_options>::uninit();
        unsafe {
            sys::cf_file_source_options_init_sized(
                o.as_mut_ptr(),
                std::mem::size_of::<sys::cf_file_source_options>(),
            );
            let o = &mut *o.as_mut_ptr();
            o.flags = flags;
            o.part = part;
            o.under = under;
            sys::cf_builder_file_with(self.b, n, rank, p, o);
        }
        self
    }

    /// The file that the value of `key` chooses: the value goes in the place of the `*`
    /// in `pattern`, `conf/db-*.toml`. It is a name of letters, digits, `_` and `-`; with
    /// none, no file is read. `under` as in [`Builder::file_part`].
    pub fn file_by(
        mut self,
        key: &str,
        pattern: &str,
        rank: i32,
        under: Option<&str>,
        flags: u32,
    ) -> Builder {
        let (k, p) = (self.keep.s(key), self.keep.s(pattern));
        let under = under.map_or(ptr::null(), |t| self.keep.s(t));
        let mut o = std::mem::MaybeUninit::<sys::cf_file_source_options>::uninit();
        unsafe {
            sys::cf_file_source_options_init_sized(
                o.as_mut_ptr(),
                std::mem::size_of::<sys::cf_file_source_options>(),
            );
            let o = &mut *o.as_mut_ptr();
            o.flags = flags;
            o.under = under;
            sys::cf_builder_file_by(self.b, ptr::null(), rank, k, p, o);
        }
        self
    }

    /// A drop-in directory: every file in byte order, at one rank.
    pub fn dir(mut self, name: &str, rank: i32, path: &str, flags: u32) -> Builder {
        let (n, p) = (self.keep.s(name), self.keep.s(path));
        unsafe { sys::cf_builder_dir(self.b, n, rank, p, ptr::null(), flags) };
        self
    }

    pub fn dotenv(
        mut self,
        name: &str,
        rank: i32,
        path: &str,
        prefix: &str,
        flags: u32,
    ) -> Builder {
        let (n, p, x) = (self.keep.s(name), self.keep.s(path), self.keep.s(prefix));
        unsafe { sys::cf_builder_dotenv(self.b, n, rank, p, x, flags) };
        self
    }

    /// systemd's credentials: the directory `$CREDENTIALS_DIRECTORY` names,
    /// one file a key, read as a directory of secrets is. Every value's
    /// place in [`Config::explain`] is "systemd credential <id> (<file>)".
    /// With the variable unset, [`Builder::create`] fails naming it, and
    /// with [`OPTIONAL`] the source contributes nothing. `name` of `None` is
    /// "credentials".
    pub fn credentials(
        mut self,
        name: Option<&str>,
        rank: i32,
        prefix: Option<&str>,
        flags: u32,
    ) -> Builder {
        let (n, x) = (self.keep.opt(name), self.keep.opt(prefix));
        unsafe { sys::cf_builder_credentials(self.b, n, rank, x, flags) };
        self
    }

    /// macOS's user defaults for a domain, what `defaults read <domain>`
    /// shows: the current user's, on any host. `Server/Port` is
    /// `server.port`, and each value's place in [`Config::explain`] is
    /// "defaults <domain> <path>". The crate compiles with the defaults of
    /// `cf_build_options.h`, where `CF_WITH_PREFERENCES` is off and nothing
    /// links CoreFoundation, so here [`Builder::create`] fails naming
    /// macOS's user defaults, [`OPTIONAL`] or not. `name` of `None` is the
    /// domain.
    pub fn preferences(
        mut self,
        name: Option<&str>,
        rank: i32,
        domain: &str,
        flags: u32,
    ) -> Builder {
        let (n, d) = (self.keep.opt(name), self.keep.s(domain));
        unsafe { sys::cf_builder_preferences(self.b, n, rank, d, flags) };
        self
    }

    /// Pairs from the program itself.
    pub fn memory(mut self, name: &str, rank: i32, pairs: &[(&str, &str)]) -> Builder {
        let n = self.keep.s(name);
        let (p, count) = self.keep.pairs(pairs);
        unsafe { sys::cf_builder_memory(self.b, n, rank, p, count) };
        self
    }

    pub fn define_int(mut self, key: &str, dflt: i64, min: i64, max: i64, flags: u32) -> Builder {
        let k = self.keep.s(key);
        unsafe { sys::cf_builder_int(self.b, k, dflt, min, max, flags) };
        self
    }

    pub fn define_text(mut self, key: &str, dflt: Option<&str>, flags: u32) -> Builder {
        let (k, d) = (self.keep.s(key), self.keep.opt(dflt));
        unsafe { sys::cf_builder_text(self.b, k, d, flags) };
        self
    }

    pub fn define_bool(mut self, key: &str, dflt: bool, flags: u32) -> Builder {
        let k = self.keep.s(key);
        unsafe { sys::cf_builder_bool(self.b, k, dflt as sys::cf_bool, flags) };
        self
    }

    /// Refuse, at `create`, a definition that cannot be handed over.
    fn refuse(&mut self, e: Error) {
        self.keep.refused.get_or_insert(e);
    }

    /// Whether `create` will refuse for a reason that is known already.
    fn is_refused(&self) -> bool {
        self.keep.refused.is_some()
    }

    /// A full definition ([`Def`]).
    pub fn define(mut self, def: Def) -> Builder {
        check_limits();
        if def.list_mode.is_some() || def.list_defaults.is_some() {
            assert!(
                unsafe { sys::cf_has_feature(c("lists").as_ptr()) } != 0,
                "libconfigforge does not support list contracts"
            );
        }
        unsafe {
            let mut d: sys::cf_def = std::mem::zeroed();
            let k = self.keep.s(&def.key);
            sys::cf_def_init_sized(&mut d, std::mem::size_of::<sys::cf_def>(), def.kind, k);
            d.flags = def.flags;
            if def.fallback {
                d.on_invalid = sys::CF_INVALID_FALLBACK;
            }
            if let Some(v) = &def.default {
                d.has_default = 1;
                d.default_value = v.native(&mut self.keep);
            }
            if let Some(mode) = def.list_mode {
                d.list_mode = match mode {
                    ListMode::Replace => sys::CF_LIST_REPLACE,
                    ListMode::Append => sys::CF_LIST_APPEND,
                };
            }
            d.list_separator = def.list_separator as c_char;
            let list_defaults: Option<Vec<sys::cf_value>> = def
                .list_defaults
                .as_ref()
                .map(|values| values.iter().map(|v| v.native(&mut self.keep)).collect());
            if let Some(values) = &list_defaults {
                d.has_default = 1;
                d.list_defaults = values.as_ptr();
                d.list_default_count = values.len();
            }
            if let Some((lo, hi)) = def.range {
                d.has_range = 1;
                d.imin = lo;
                d.imax = hi;
            }
            if let Some((lo, hi)) = def.real_range {
                d.has_range = 1;
                d.rmin = lo;
                d.rmax = hi;
            }
            if let Some(text) = &def.description {
                d.description = self.keep.s(text);
            }
            if def.duration {
                d.unit = sys::cf_unit_duration_get();
            }
            if !def.allowed.is_empty() {
                let items: Vec<&str> = def.allowed.iter().map(|s| s.as_str()).collect();
                d.allowed = self.keep.list(&items);
            }
            if let Some(format) = def.format {
                d.format = format as c_int;
            }
            d.step = def.step;
            if !def.policy.is_empty() {
                let items: Vec<&str> = def.policy.iter().map(|s| s.as_str()).collect();
                d.policy = self.keep.list(&items);
            }
            if !def.aliases.is_empty() {
                let items: Vec<&str> = def.aliases.iter().map(|s| s.as_str()).collect();
                d.aliases = self.keep.list(&items);
            }
            if let Some(r) = &def.replaced_by {
                d.replaced_by = self.keep.s(r);
            }
            if let Some(check) = &def.check {
                d.check = Some(check_trampoline);
                d.check_user = std::sync::Arc::as_ptr(check) as *mut std::os::raw::c_void;
                self.keep.checks.push(check.clone());
            }
            sys::cf_builder_define(self.b, &d);
        }
        self
    }

    /// The contract from a JSON Schema's text, as the library reads one
    /// (`cf_builder_schema`): every key it defines, with its type, range,
    /// default, description and spellings. A keyword the library does not
    /// read is refused, by name and place, at [`Builder::create`].
    pub fn schema(mut self, text: &str, name: &str) -> Builder {
        let (t, n) = (self.keep.s(text), self.keep.s(name));
        unsafe { sys::cf_builder_schema(self.b, t, text.len(), n) };
        self
    }

    /// [`Builder::schema`] from a file.
    pub fn schema_file(mut self, path: &str) -> Builder {
        let p = self.keep.s(path);
        unsafe { sys::cf_builder_schema_file(self.b, p) };
        self
    }

    /// One more option that gives `key`, without its dashes: `alias("port", "p")` is
    /// `-p 80` and `-p80`, and flags of one letter are one word, `-xvf`. The key is
    /// defined before.
    pub fn alias(mut self, key: &str, name: &str) -> Builder {
        let (k, n) = (self.keep.s(key), self.keep.s(name));
        unsafe { sys::cf_builder_alias(self.b, k, n) };
        self
    }

    /// A program's files from where its platform keeps them, `config.toml` of the
    /// system and of the user, and a profile's; one that is not there is no error.
    pub fn app_files(mut self, name: &str, format: &str) -> Builder {
        let (n, f) = (self.keep.s(name), self.keep.s(format));
        unsafe { sys::cf_builder_app_files(self.b, n, f) };
        self
    }

    /// A file looked for from the directory `from`, `None` for the current one, up to
    /// the root of its project: the nearest directory with one of `files` gives it. The
    /// root has one of `roots`, `None` for `.git`; nothing above it is read, and without
    /// one only `from` itself is.
    pub fn search_up(
        mut self,
        name: &str,
        rank: i32,
        from: Option<&str>,
        files: &[&str],
        roots: Option<&[&str]>,
        flags: u32,
    ) -> Builder {
        let (n, d) = (self.keep.s(name), self.keep.opt(from));
        let f = self.keep.list(files);
        let r = roots.map_or(ptr::null(), |r| self.keep.list(r));
        unsafe { sys::cf_builder_search_up(self.b, n, rank, d, f, r, flags) };
        self
    }

    /// In every file added after this, `[profile.production]` is over the keys beside it
    /// when that is the profile. `active` is its name, `Some("")` for none; `None` finds
    /// it in the command line and the environment, as [`Builder::app_files`] does.
    /// `table` is what the table is called, `None` for `profile`.
    pub fn profiles(mut self, active: Option<&str>, table: Option<&str>) -> Builder {
        let (t, a) = (self.keep.opt(table), self.keep.opt(active));
        unsafe { sys::cf_builder_profiles(self.b, t, a) };
        self
    }

    /// `${name::text}` in a value is what `decode` makes of the text: a file that
    /// anybody may read then has one secret in it, and the key to it is the program's.
    /// The key of such a value must be [`flag::SENSITIVE`]. What an `Err` says is shown, so
    /// it must have nothing of the text in it.
    pub fn decoder<F>(self, name: &str, decode: F) -> Builder
    where
        F: Fn(&str) -> Result<String, String> + Send + Sync + 'static,
    {
        self.decoder_with(name, Box::new(decode), 0)
    }

    /// [`Builder::decoder`] for texts that are no secret: any key may have one.
    pub fn plain_decoder<F>(self, name: &str, decode: F) -> Builder
    where
        F: Fn(&str) -> Result<String, String> + Send + Sync + 'static,
    {
        self.decoder_with(name, Box::new(decode), 1)
    }

    fn decoder_with(mut self, name: &str, f: Box<DecodeFn>, flags: u32) -> Builder {
        let decoder = std::sync::Arc::new(Decoder { f });
        let user = std::sync::Arc::as_ptr(&decoder) as *mut std::ffi::c_void;
        let n = self.keep.s(name);
        self.keep.decoders.push(decoder);
        unsafe { sys::cf_builder_decoder(self.b, n, Some(decode_trampoline), user, flags) };
        self
    }

    /// A file that the program writes too, through [`Edit`]: it may be missing until
    /// the first write. It is the program's own: a write keeps its values and not its
    /// comments.
    pub fn overrides(mut self, name: &str, rank: i32, path: &str) -> Builder {
        let (n, p) = (self.keep.s(name), self.keep.s(path));
        unsafe {
            if sys::cf_builder_overrides(self.b, n, rank, p) != 0 {
                sys::cf_builder_writable(self.b, n);
            }
        }
        self
    }

    /// The next argument without a dash gives `key`; a list takes all that are left.
    /// One more than the program takes is then refused.
    pub fn argument(mut self, key: &str) -> Builder {
        let k = self.keep.s(key);
        unsafe { sys::cf_builder_argument(self.b, k) };
        self
    }

    /// What a table of keys is for, or a command: `describe("server", "Where it
    /// listens")`. The usage has its keys under that line. The keys are defined before.
    pub fn describe(mut self, table: &str, text: &str) -> Builder {
        let (n, t) = (self.keep.s(table), self.keep.s(text));
        unsafe { sys::cf_builder_describe(self.b, n, t) };
        self
    }

    /// An environment variable that also gives `key`, by its whole name:
    /// `env_name("server.port", "PORT")`. The key is defined before.
    pub fn env_name(mut self, key: &str, name: &str) -> Builder {
        let (k, n) = (self.keep.s(key), self.keep.s(name));
        unsafe { sys::cf_builder_env_name(self.b, k, n) };
        self
    }

    /// A prefix whose keys the program cannot know in advance.
    pub fn open(mut self, prefix: &str) -> Builder {
        let p = self.keep.s(prefix);
        unsafe { sys::cf_builder_open(self.b, p) };
        self
    }

    /// Where what is not an error goes, from `min` up (cf_log.h); a
    /// configuration derived from this one logs there too.
    pub fn log<F>(mut self, min: Level, f: F) -> Builder
    where
        F: Fn(&LogEvent<'_>) + Send + Sync + 'static,
    {
        let lg = log::logger(f);
        unsafe { sys::cf_builder_log(self.b, log::trampoline, log::Logger::user(&lg), min.raw()) };
        self.keep.logger = Some(lg);
        self
    }

    /// How loud it is that an optional source - by its name or its path - or a key is
    /// not there; `None` for `what` is every optional source and every key left with no
    /// value. `None` for `level` says nothing, [`Level::Error`] fails
    /// [`Builder::create`], the others go to [`Builder::log`]'s function. What must be
    /// there stays an error at every level.
    pub fn missing(mut self, what: Option<&str>, level: Option<Level>) -> Builder {
        let w = self.keep.opt(what);
        // A level of ours is one of the library's: what is refused is no memory, and
        // create() has that error.
        let _ = unsafe { sys::cf_builder_missing(self.b, w, level.map_or(0, Level::raw)) };
        self
    }

    /// `f` is asked for each required key that no source gives: its text is read and
    /// checked like any other's, and `None` leaves the key missing. An answer of 1024
    /// bytes or more, or with a NUL, is none. The first function given is kept.
    pub fn ask<F>(mut self, f: F) -> Builder
    where
        F: Fn(&str) -> Option<String> + Send + Sync + 'static,
    {
        let a = std::sync::Arc::new(log::Asker(Box::new(f)));
        let user = std::sync::Arc::as_ptr(&a) as *mut std::ffi::c_void;
        if unsafe { sys::cf_builder_ask(self.b, log::ask, user) } != 0 {
            self.keep.asker = Some(a);
        }
        self
    }

    pub fn unknown(self, policy: Unknown) -> Builder {
        let p = match policy {
            Unknown::Ignore => sys::CF_UNKNOWN_IGNORE,
            Unknown::Warn => sys::CF_UNKNOWN_WARN,
            Unknown::Reject => sys::CF_UNKNOWN_REJECT,
        };
        unsafe { sys::cf_builder_unknown(self.b, p) };
        self
    }

    /// Lower limits for every document read: levels of nesting, the document the
    /// first, and bytes of keys and values. 0 keeps the usual one; a depth past the
    /// library's own is the error of [`Builder::create`].
    pub fn document_limits(mut self, max_depth: usize, max_bytes: usize) -> Builder {
        let ok = unsafe { sys::cf_builder_document_limits(self.b, max_depth, max_bytes) };
        self.keep.depth_taken(ok != 0, max_depth);
        self
    }

    /// The levels of a document that is written. 0, the default, is the number of the
    /// readers.
    pub fn document_write_depth(mut self, max_depth: usize) -> Builder {
        let ok = unsafe { sys::cf_builder_document_write_depth(self.b, max_depth) };
        self.keep.depth_taken(ok != 0, max_depth);
        self
    }

    /// How numbers are read. With `keep_text`, each number's literal is
    /// kept for `Config::number_text` (D-241); the default keeps nothing.
    pub fn numbers(self, keep_text: bool) -> Builder {
        self.numbers_with(NumberOptions {
            keep_text,
            ..NumberOptions::default()
        })
    }

    /// `numbers` with every option.
    pub fn numbers_with(self, options: NumberOptions) -> Builder {
        let mut o: sys::cf_number_options = unsafe { std::mem::zeroed() };
        unsafe { sys::cf_number_options_init(&mut o) };
        o.keep_text = options.keep_text as sys::cf_bool;
        o.underflow = options.refuse_underflow as _;
        o.nonfinite = options.accept_nonfinite as _;
        o.overflow = options.overflow_text as _;
        unsafe { sys::cf_builder_numbers(self.b, &o) };
        self
    }

    /// Record which keys the program reads: a getter and `has` count;
    /// iterating, explaining and reporting do not. A derived snapshot
    /// tracks too, from nothing.
    pub fn track_reads(self) -> Builder {
        unsafe { sys::cf_builder_track_reads(self.b) };
        self
    }

    /// Resolve everything, once. The error names the key and the place.
    pub fn create(mut self) -> Result<Config, Error> {
        if let Some(refused) = self.keep.refusal() {
            return Err(refused); /* Drop aborts the builder */
        }
        let mut e = new_error();
        let c = unsafe { sys::cf_builder_create(self.b, &mut e) };
        self.b = ptr::null_mut(); /* consumed either way */
        if c.is_null() {
            return Err(Error::from_raw(&e));
        }
        Ok(Config {
            c,
            _keep: std::sync::Arc::new(std::mem::take(&mut self.keep)),
            _shared: None,
        })
    }
}

impl Default for Builder {
    fn default() -> Builder {
        Builder::new()
    }
}

impl Drop for Builder {
    fn drop(&mut self) {
        if !self.b.is_null() {
            unsafe { sys::cf_builder_abort(self.b) };
        }
    }
}

/// A resolved configuration: an immutable snapshot whose reads cannot
/// fail, and which can say why each value is what it is.
pub struct Config {
    c: *mut sys::cf_config,
    /// An [`Edit`] keeps it too.
    _keep: std::sync::Arc<Keep>,
    /// For a snapshot a [`Live`] built: the strings of every builder it
    /// was given, which the snapshot's sources may point into.
    _shared: Option<std::sync::Arc<std::sync::Mutex<Vec<Keep>>>>,
}

// Immutable after construction, its reference count atomic (D-14).
unsafe impl Send for Config {}
unsafe impl Sync for Config {}

fn render(f: impl Fn(*mut c_char, usize) -> usize) -> String {
    let n = f(ptr::null_mut(), 0);
    if n == 0 {
        return String::new();
    }
    let mut buf = vec![0u8; n + 1];
    f(buf.as_mut_ptr() as *mut c_char, n + 1);
    buf.truncate(n);
    String::from_utf8_lossy(&buf).into_owned()
}

impl Config {
    fn shared(c: *mut sys::cf_config, kept: std::sync::Arc<std::sync::Mutex<Vec<Keep>>>) -> Config {
        Config {
            c,
            _keep: std::sync::Arc::default(),
            _shared: Some(kept),
        }
    }

    /// Export configured values. Without a format, use the target extension.
    /// This does not write back to a managed source.
    pub fn write_file(&self, path: &str, format: Option<&str>) -> Result<(), Error> {
        fn checked(value: &str, name: &str) -> Result<CString, Error> {
            CString::new(value).map_err(|_| Error {
                code: sys::CF_E_SOURCE,
                name: "source".into(),
                key: String::new(),
                source: String::new(),
                message: format!("output {name} must not contain a NUL"),
                reason: String::new(),
                line: 0,
                column: 0,
            })
        }

        let path = checked(path, "path")?;
        let format = format.map(|value| checked(value, "format")).transpose()?;
        let fmt = format.as_ref().map_or(ptr::null(), |value| value.as_ptr());
        let mut err = new_error();
        // CF_EMIT_CONFIGURED in cf_emit.h. No custom file options.
        if unsafe { sys::cf_emit_file(self.c, path.as_ptr(), fmt, 1, 0, ptr::null(), &mut err) }
            != 0
        {
            Ok(())
        } else {
            Err(Error::from_raw(&err))
        }
    }

    /// What identifies this configuration in a log or a trace; a secret
    /// counts only by the digest a value-blind report shows for it.
    pub fn fingerprint(&self) -> u64 {
        unsafe { sys::cf_fingerprint(self.c) }
    }

    /// [`Config::fingerprint`] as a report's `fingerprint` field says it.
    pub fn fingerprint_text(&self) -> String {
        fingerprint_text(self.fingerprint())
    }

    pub fn has(&self, key: &str) -> bool {
        let k = c(key);
        unsafe { sys::cf_has(self.c, k.as_ptr()) != 0 }
    }

    /// Whether the builder asked for [`Builder::track_reads`].
    pub fn tracks_reads(&self) -> bool {
        unsafe { sys::cf_tracks_reads(self.c) != 0 }
    }

    /// Whether the program has read `key`; asking is not a read.
    pub fn was_read(&self, key: &str) -> bool {
        let k = c(key);
        unsafe { sys::cf_was_read(self.c, k.as_ptr()) != 0 }
    }

    /// How many keys the program has read, each counted once.
    pub fn read_count(&self) -> usize {
        unsafe { sys::cf_read_count(self.c) }
    }

    pub fn int(&self, key: &str, fallback: i64) -> i64 {
        let k = c(key);
        unsafe { sys::cf_get_int(self.c, k.as_ptr(), fallback) }
    }

    pub fn boolean(&self, key: &str, fallback: bool) -> bool {
        let k = c(key);
        unsafe { sys::cf_get_bool(self.c, k.as_ptr(), fallback as sys::cf_bool) != 0 }
    }

    /// The text of a key, or None when it has no value.
    pub fn text(&self, key: &str) -> Option<String> {
        let k = c(key);
        let p = unsafe { sys::cf_get_text(self.c, k.as_ptr(), ptr::null()) };
        if p.is_null() {
            None
        } else {
            Some(text_of(p))
        }
    }

    /// The text of a key without a copy: a view into this snapshot,
    /// borrowed for as long as the `Config` is - which the compiler holds
    /// the caller to. None when the key is absent, holds another type,
    /// or is not UTF-8.
    pub fn str(&self, key: &str) -> Option<&str> {
        let k = c(key);
        let mut p: *const c_char = ptr::null();
        let mut n: usize = 0;
        if unsafe { sys::cf_try_text(self.c, k.as_ptr(), &mut p, &mut n) } != sys::CF_OK {
            return None;
        }
        // The bytes live in the snapshot's arena, which `self` keeps alive
        // and nothing changes: a snapshot is immutable (D-14).
        let bytes = unsafe { std::slice::from_raw_parts(p as *const u8, n) };
        std::str::from_utf8(bytes).ok()
    }

    /// The literal of an int or a real as its document spelt it, kept
    /// when the builder asked (`Builder::numbers`), borrowed from this
    /// snapshot. None when the key is absent, not a number, or nothing
    /// was kept.
    pub fn number_text(&self, key: &str) -> Option<&str> {
        let k = c(key);
        let mut n: usize = 0;
        let p = unsafe { sys::cf_get_number_text(self.c, k.as_ptr(), &mut n) };
        if p.is_null() {
            return None;
        }
        let bytes = unsafe { std::slice::from_raw_parts(p as *const u8, n) };
        std::str::from_utf8(bytes).ok()
    }

    fn walk(&self, prefix: &str, children: bool) -> Vec<String> {
        let p = c(prefix);
        let mut it: sys::cf_iter = unsafe { std::mem::zeroed() };
        let mut out = Vec::new();
        unsafe {
            if children {
                sys::cf_iter_children(&mut it, self.c, p.as_ptr());
            } else {
                sys::cf_iter_keys(&mut it, self.c, p.as_ptr());
            }
            while sys::cf_iter_next(&mut it) != 0 {
                let (s, n) = if children {
                    (it.name, it.namelen)
                } else {
                    (it.key, it.keylen)
                };
                let bytes = std::slice::from_raw_parts(s as *const u8, n);
                out.push(String::from_utf8_lossy(bytes).into_owned());
            }
        }
        out
    }

    /// Each distinct immediate child of a prefix, once: how a program
    /// discovers what is configured rather than being told in advance.
    pub fn children(&self, prefix: &str) -> Vec<String> {
        self.walk(prefix, true)
    }

    /// Every key under a prefix.
    pub fn keys(&self, prefix: &str) -> Vec<String> {
        self.walk(prefix, false)
    }

    /// Every candidate for one key, the winner and why.
    /// Where the value of `key` was set, as an error says it: "app.toml:3:8",
    /// "MYAPP_PORT", or the source's name. None when it has no value.
    pub fn place(&self, key: &str) -> Option<String> {
        let k = c(key);
        let p = unsafe { sys::cf_where(self.c, k.as_ptr()) };
        (!p.is_null()).then(|| text_of(p))
    }

    /// What the contract says of `key` ([`Def::description`]).
    pub fn description(&self, key: &str) -> Option<String> {
        self.definition(key)
            .filter(|d| !d.description.is_null())
            .map(|d| text_of(d.description))
    }

    fn definition(&self, key: &str) -> Option<&sys::cf_def> {
        let k = c(key);
        unsafe { sys::cf_defset_find(sys::cf_defs(self.c), k.as_ptr(), key.len()).as_ref() }
    }

    /// Whether the contract says that `key`'s value is not to be shown.
    fn is_sensitive(&self, key: &str) -> bool {
        self.definition(key)
            .is_some_and(|d| d.flags & flag::SENSITIVE != 0)
    }

    /// The `--help` text of the program, from its contract; with the prefix of the
    /// environment's variables each key's variable too.
    pub fn usage(&self, program: &str, env_prefix: Option<&str>) -> String {
        let (p, e) = (c(program), env_prefix.map(c));
        let e = e.as_ref().map_or(ptr::null(), |e| e.as_ptr());
        render(|buf, cap| unsafe { sys::cf_usage(self.c, p.as_ptr(), e, buf, cap) })
    }

    /// Why `key` has the value it has: every source that set it.
    pub fn explain(&self, key: &str) -> String {
        let k = c(key);
        render(|buf, cap| unsafe { sys::cf_explain(self.c, k.as_ptr(), buf, cap) })
    }

    /// `explain` with every secret shown: who reads the text is the caller's to answer for.
    pub fn explain_revealed(&self, key: &str) -> String {
        let k = c(key);
        render(|buf, cap| unsafe { sys::cf_explain_revealed(self.c, k.as_ptr(), buf, cap) })
    }

    /// Every key, explained.
    pub fn inspect(&self) -> String {
        render(|buf, cap| unsafe { sys::cf_inspect(self.c, buf, cap) })
    }

    /// What changed since `before`, a line per key, secrets redacted.
    pub fn changes_since(&self, before: &Config) -> String {
        render(|buf, cap| unsafe { sys::cf_diff_text(before.c, self.c, buf, cap) })
    }

    /// A new snapshot with `pairs` applied as a source named `source`;
    /// this one is unchanged.
    pub fn derive(&self, source: &str, pairs: &[(&str, &str)]) -> Result<Config, Error> {
        let mut keep = Keep {
            logger: self._keep.logger.clone(),
            checks: self._keep.checks.clone(),
            decoders: self._keep.decoders.clone(),
            ..Keep::default()
        };
        let s = keep.s(source);
        let (p, n) = keep.pairs(pairs);
        if let Some(refused) = keep.refusal() {
            return Err(refused);
        }
        let mut e = new_error();
        let d = unsafe { sys::cf_derive(self.c, s, p, n, &mut e) };
        if d.is_null() {
            return Err(Error::from_raw(&e));
        }
        // The derived configuration copies the name and the values; the
        // strings are kept with it all the same, as the builder's are.
        Ok(Config {
            c: d,
            _keep: std::sync::Arc::new(keep),
            _shared: self._shared.clone(),
        })
    }
}

/// The keys and the fingerprint, not the values: a value may be a secret,
/// and a `{:?}` in a log line is where secrets leak. Not the digest
/// either, which hashes a secret's value itself.
impl fmt::Debug for Config {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("Config")
            .field("keys", &self.keys(""))
            .field("fingerprint", &format_args!("{}", self.fingerprint_text()))
            .finish()
    }
}

/// A fingerprint as reports and logs write it: "fnv1a:" and sixteen hex
/// digits (cf_fingerprint_format).
pub fn fingerprint_text(fp: u64) -> String {
    format!("fnv1a:{:016x}", fp)
}

impl Drop for Config {
    fn drop(&mut self) {
        unsafe { sys::cf_config_free(self.c) };
    }
}

/// The library's version, and the commit it was built from.
pub fn version() -> String {
    format!(
        "{} ({})",
        text_of(unsafe { sys::cf_version() }),
        text_of(unsafe { sys::cf_build_id() })
    )
}

#[cfg(test)]
mod list_tests {
    use super::{rank, Builder, Checked, Def, ListMode};

    #[test]
    fn builder_file_format_can_be_automatic_or_explicit() {
        let dir = std::env::temp_dir().join(format!("cf_rust_format_{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let unnamed = dir.join("unnamed");
        let misleading = dir.join("settings.ini");
        let output = dir.join("export.json");
        let unknown_output = dir.join("export.unknown");
        for p in [&unnamed, &misleading] {
            std::fs::write(p, br#"{"port":9090}"#).unwrap();
        }
        let auto = Builder::new()
            .read(unnamed.to_str().unwrap())
            .create()
            .unwrap();
        let explicit = Builder::new()
            .read_as(misleading.to_str().unwrap(), "json")
            .create()
            .unwrap();
        let unknown = Builder::new()
            .read_as(misleading.to_str().unwrap(), "no-such-format")
            .create();
        assert_eq!(auto.int("port", 0), 9090);
        assert_eq!(explicit.int("port", 0), 9090);
        assert!(unknown.is_err());
        let bad_path = auto.write_file("\0", None).unwrap_err();
        assert_eq!(bad_path.code, super::sys::CF_E_SOURCE);
        assert!(bad_path.message.contains("path"));
        let bad_format = auto
            .write_file(output.to_str().unwrap(), Some("\0"))
            .unwrap_err();
        assert!(bad_format.message.contains("format"));
        assert!(!output.exists());
        auto.write_file(output.to_str().unwrap(), None).unwrap();
        assert!(auto
            .write_file(unknown_output.to_str().unwrap(), None)
            .is_err());
        assert!(!unknown_output.exists());
        auto.write_file(unknown_output.to_str().unwrap(), Some("json"))
            .unwrap();
        let readback = Builder::new()
            .read(output.to_str().unwrap())
            .create()
            .unwrap();
        assert_eq!(readback.int("port", 0), 9090);
        assert_eq!(
            std::fs::read(&output).unwrap(),
            std::fs::read(&unknown_output).unwrap()
        );
        std::fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn a_check_of_the_programs_own_outlives_its_builder() {
        let short = |v: Checked<'_>| match v {
            Checked::Text("panic") => panic!("on purpose"),
            Checked::Text(s) if s.len() > 5 => Err("ü".repeat(400)),
            Checked::Text(_) => Ok(()),
            other => Err(format!("{other:?}")),
        };
        let cfg = Builder::new()
            .define(Def::text("name").default_text("").check(short))
            .define(Def::boolean("on").default_bool(false).check(|v| match v {
                Checked::Bool(true) => Err(String::new()),
                _ => Ok(()),
            }))
            .create()
            .unwrap();
        let ok = cfg.derive("d", &[("name", "ok")]).unwrap();
        assert_eq!(ok.text("name").as_deref(), Some("ok"));
        let why = |k: &str, v: &str| {
            let next = cfg.derive("a", &[]).unwrap();
            next.derive("d", &[(k, v)]).unwrap_err().message
        };
        assert!(why("name", "longer").contains("üüü"));
        assert!(why("name", "panic").contains("its check panicked"));
        assert!(why("on", "true").contains("refused by the program"));
    }

    #[test]
    fn lists_append_and_keep_their_contract_when_derived() {
        let cfg = Builder::new()
            .define(
                Def::text("tags")
                    .list(ListMode::Append, b',')
                    .default_text_list(&["base"])
                    .aliases(&["t"]),
            )
            .env("env", rank::ENV, "APP_", &[("APP_TAGS", "e1,e2")])
            .cli("cli", rank::CLI, &["--tags=c1", "-t", "c2"])
            .create()
            .unwrap();
        assert_eq!(cfg.int("tags.count", -1), 5);
        for (i, expected) in ["base", "e1", "e2", "c1", "c2"].iter().enumerate() {
            assert_eq!(cfg.text(&format!("tags.{i}")).as_deref(), Some(*expected));
        }
        let derived = cfg.derive("view", &[]).unwrap();
        drop(cfg);
        assert_eq!(derived.int("tags.count", -1), 5);
        assert_eq!(derived.text("tags.4").as_deref(), Some("c2"));
    }

    #[test]
    fn list_defaults_are_typed_and_can_be_empty() {
        let cfg = Builder::new()
            .define(
                Def::int("ports")
                    .list(ListMode::Replace, b',')
                    .default_int_list(&[1, 2])
                    .range(1, 9),
            )
            .define(
                Def::boolean("switches")
                    .list(ListMode::Append, 0)
                    .default_bool_list(&[false, true]),
            )
            .define(
                Def::text("empty")
                    .list(ListMode::Replace, b',')
                    .default_text_list(&[]),
            )
            .create()
            .unwrap();
        assert_eq!(cfg.int("ports.1", 0), 2);
        assert!(!cfg.boolean("switches.0", true));
        assert!(cfg.boolean("switches.1", false));
        assert_eq!(cfg.int("empty.count", -1), 0);
        assert!(Builder::new()
            .define(
                Def::int("ports")
                    .list(ListMode::Append, b',')
                    .default_int_list(&[10])
                    .range(1, 9)
            )
            .create()
            .is_err());
        assert!(Builder::new()
            .define(
                Def::int("ports")
                    .list(ListMode::Append, b',')
                    .default_text_list(&["1"])
            )
            .create()
            .is_err());
        assert!(Builder::new()
            .define(
                Def::text("tags")
                    .list(ListMode::Append, b',')
                    .default_text("not a list")
            )
            .create()
            .is_err());
    }

    #[test]
    fn list_policy_and_unsplit_environment_are_preserved() {
        let cfg = Builder::new()
            .define(
                Def::text("tags")
                    .list(ListMode::Append, 0)
                    .default_text_list(&["base"])
                    .policy(&["env"]),
            )
            .env("env", rank::ENV, "APP_", &[("APP_TAGS", "a,b")])
            .cli("cli", rank::CLI, &["--tags=ignored"])
            .create()
            .unwrap();
        assert_eq!(cfg.int("tags.count", -1), 2);
        assert_eq!(cfg.text("tags.1").as_deref(), Some("a,b"));
    }
}

#[cfg(test)]
mod nul_tests {
    use super::{rank, Builder};

    #[test]
    fn a_string_with_a_nul_is_refused_without_being_quoted() {
        let refused = Builder::new()
            .memory("mem", rank::USER_FILE, &[("db.password", "hunter\0two")])
            .create();
        let err = match refused {
            Ok(_) => panic!("a value with a NUL was accepted"),
            Err(err) => err,
        };
        assert_eq!(err.code, super::sys::CF_E_CONVERT);
        assert!(err.message.contains("byte 6"), "{}", err.message);
        assert!(!err.message.contains("hunter"), "{}", err.message);
    }
}

#[cfg(test)]
mod read_tests {
    use super::{Builder, Def};

    #[test]
    fn reads_are_recorded_when_asked_for() {
        let plain = Builder::new()
            .define(Def::int("port").default_int(8080))
            .create()
            .unwrap();
        assert!(!plain.tracks_reads());
        let cfg = Builder::new()
            .define(Def::int("port").default_int(8080))
            .define(Def::text("host").default_text("web1"))
            .define(Def::boolean("tls").default_bool(false))
            .track_reads()
            .create()
            .unwrap();
        assert!(cfg.tracks_reads());
        cfg.explain("port");
        cfg.keys("");
        assert!(
            !cfg.was_read("port"),
            "explaining and listing are not reads"
        );
        assert_eq!(cfg.int("port", 0), 8080);
        assert!(cfg.has("tls"));
        assert!(cfg.was_read("port") && cfg.was_read("tls"));
        assert!(!cfg.was_read("host"));
        assert_eq!(cfg.read_count(), 2);
        let derived = cfg.derive("admin", &[]).unwrap();
        assert!(derived.tracks_reads());
        assert_eq!(derived.read_count(), 0, "a derived snapshot starts afresh");
    }
}

/// `Builder::app` reads the process's real command line, so the test runs
/// this binary again with an `@file` argument (a test filter that matches
/// nothing, to the harness) and reads what the child says.
#[cfg(test)]
mod response_file_tests {
    use super::Builder;
    use std::process::Command;

    #[test]
    fn response_files_child() {
        if std::env::var("RSP_CHILD").is_err() {
            return;
        }
        let mut b = Builder::app("rsp");
        if std::env::var("RSP_ON").as_deref() == Ok("1") {
            b = b.response_files();
        }
        match b.create() {
            Ok(c) => println!("RSP:ok {:?}", c.text("rsp.key")),
            Err(e) => println!("RSP:err {}", e.message),
        }
    }

    fn ask(on: bool, arg: &str) -> String {
        let out = Command::new(std::env::current_exe().unwrap())
            .args(["response_files_child", "--nocapture"])
            .arg(arg)
            .env("RSP_CHILD", "1")
            .env("RSP_ON", if on { "1" } else { "0" })
            .output()
            .unwrap();
        String::from_utf8_lossy(&out.stdout)
            .lines()
            .find_map(|l| l.strip_prefix("RSP:").map(str::to_string))
            .unwrap_or_else(|| "child said nothing".to_string())
    }

    #[test]
    fn response_files_are_opt_in() {
        let dir = std::env::temp_dir();
        let file = dir.join(format!("cf_rsp_args_{}.txt", std::process::id()));
        std::fs::write(&file, "--rsp.key=from-file\n").unwrap();
        let there = format!("@{}", file.display());
        let absent = format!("@{}", dir.join("cf_rsp_absent.txt").display());

        assert_eq!(ask(false, &there), "ok None", "off: the file is not read");
        assert_eq!(ask(false, &absent), "ok None", "off: a missing one is fine");
        assert_eq!(ask(true, &there), "ok Some(\"from-file\")");
        let refused = ask(true, &absent);
        assert!(
            refused.starts_with("err ") && refused.contains("cf_rsp_absent"),
            "{refused}"
        );
        std::fs::remove_file(&file).unwrap();
    }

    #[test]
    fn a_builder_with_no_command_line_takes_it_harmlessly() {
        assert!(Builder::new()
            .response_files()
            .response_files()
            .create()
            .is_ok());
    }
}

/// The library reads `$CREDENTIALS_DIRECTORY` through the C runtime, so the
/// test runs this binary again with the variable set (or not) for the
/// child, as the response-file test does, and `set_var` stays out of it.
#[cfg(test)]
mod credentials_tests {
    use super::{rank, Builder, OPTIONAL};
    use std::process::Command;

    #[test]
    fn credentials_child() {
        if std::env::var("CRED_CHILD").is_err() {
            return;
        }
        let flags = if std::env::var("CRED_OPTIONAL").as_deref() == Ok("1") {
            OPTIONAL
        } else {
            0
        };
        match Builder::new()
            .credentials(None, rank::ENV, None, flags)
            .create()
        {
            Ok(c) => println!(
                "CRED:ok {:?} {:?} {}",
                c.text("db.password"),
                c.text("token"),
                c.explain("db.password").replace('\n', " ")
            ),
            Err(e) => println!("CRED:err {}", e.message),
        }
    }

    fn ask(directory: Option<&str>, optional: bool) -> String {
        let mut cmd = Command::new(std::env::current_exe().unwrap());
        cmd.args(["credentials_child", "--nocapture"])
            .env("CRED_CHILD", "1")
            .env("CRED_OPTIONAL", if optional { "1" } else { "0" })
            .env_remove("CREDENTIALS_DIRECTORY");
        if let Some(d) = directory {
            cmd.env("CREDENTIALS_DIRECTORY", d);
        }
        let out = cmd.output().unwrap();
        String::from_utf8_lossy(&out.stdout)
            .lines()
            .find_map(|l| l.strip_prefix("CRED:").map(str::to_string))
            .unwrap_or_else(|| "child said nothing".to_string())
    }

    #[test]
    fn a_directory_of_credentials_loads_and_says_where_from() {
        let dir = std::env::temp_dir().join(format!("cf_credentials_{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("db.password"), "hunter2\n").unwrap();
        std::fs::write(dir.join("token"), "abc").unwrap();
        let said = ask(Some(dir.to_str().unwrap()), false);
        assert!(
            said.starts_with("ok Some(\"hunter2\") Some(\"abc\")"),
            "{said}"
        );
        assert!(said.contains("systemd credential"), "{said}");
        std::fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn unset_is_nothing_when_optional_and_names_the_variable_otherwise() {
        assert!(ask(None, true).starts_with("ok None None"));
        let refused = ask(None, false);
        assert!(
            refused.starts_with("err ") && refused.contains("CREDENTIALS_DIRECTORY"),
            "{refused}"
        );
    }
}

/// Off macOS the user defaults source fails by name: the crate is built with
/// the defaults of `cf_build_options.h`, where `CF_WITH_PREFERENCES` is off.
#[cfg(all(test, not(target_os = "macos")))]
mod preferences_tests {
    use super::{rank, Builder, OPTIONAL};

    #[test]
    fn user_defaults_fail_by_name_off_macos() {
        let refused = Builder::new()
            .preferences(None, rank::ENV, "com.example.app", 0)
            .create();
        let said = refused.err().map(|e| e.message).unwrap_or_default();
        assert!(said.contains("macOS's user defaults"), "{said}");
        let optional = Builder::new()
            .preferences(None, rank::ENV, "com.example.app", OPTIONAL)
            .create();
        assert!(optional.is_err());
    }
}

#[cfg(test)]
mod schema_tests {
    use super::{rank, Builder};

    const SCHEMA: &str = r#"{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "type": "object",
  "properties": {
    "server": {
      "type": "object",
      "properties": {
        "port": {"type": "integer", "minimum": 1, "maximum": 65535, "default": 8080}
      }
    }
  }
}"#;

    #[test]
    fn a_schema_defines_the_contract() {
        let cfg = Builder::new().schema(SCHEMA, "s.json").create().unwrap();
        assert_eq!(cfg.int("server.port", 0), 8080);
    }

    #[test]
    fn a_value_outside_the_schema_is_refused_at_create() {
        let refused = Builder::new()
            .schema(SCHEMA, "s.json")
            .memory("m", rank::USER_FILE, &[("server.port", "70000")])
            .create();
        match refused {
            Ok(_) => panic!("a port of 70000 was accepted"),
            Err(err) => assert!(err.message.contains("server.port"), "{}", err.message),
        }
    }

    #[test]
    fn a_variable_of_a_chosen_name_gives_its_key() {
        let made = |key: &str| {
            Builder::new()
                .define_int("server.port", 80, 1, 65535, 0)
                .env_name(key, "PORT")
                .env("env", 10, "APP_", &[("PORT", "9092")])
                .create()
        };
        let cfg = made("server.port").expect("the name is taken");
        assert_eq!(cfg.int("server.port", 0), 9092);
        assert!(made("server.prot").is_err());
    }

    #[test]
    fn a_schema_file_that_is_not_there_is_refused_at_create() {
        let refused = Builder::new()
            .schema_file("no-such-dir/no-such.schema.json")
            .create();
        assert!(refused.is_err());
    }
}

#[cfg(test)]
mod encoding_tests {
    use super::{rank, Builder, COMPRESSED_GZIP};

    #[test]
    fn a_compression_flag_reaches_the_library() {
        let path = std::env::temp_dir().join(format!("cf_rust_gz_{}.ini", std::process::id()));
        std::fs::write(&path, b"port=1\n").unwrap();
        let result = Builder::new()
            .file(
                "f",
                rank::USER_FILE,
                path.to_str().unwrap(),
                COMPRESSED_GZIP,
                None,
            )
            .create();
        let _ = std::fs::remove_file(&path);
        // "is not gzip", or a build that names the option it needs.
        let err = result.expect_err("plain text is not gzip");
        assert!(
            err.message.contains("not gzip") || err.message.contains("CF_WITH_COMPRESS"),
            "{}",
            err.message
        );
    }

    #[test]
    fn malformed_json_reports_its_reason_and_place() {
        let path = std::env::temp_dir().join(format!("cf_reason_{}.json", std::process::id()));
        std::fs::write(&path, br#"{"a" 1}"#).unwrap();
        let result = Builder::new()
            .file("doc", rank::USER_FILE, path.to_str().unwrap(), 0, None)
            .create();
        std::fs::remove_file(path).unwrap();
        let error = result.expect_err("missing colon");
        assert_eq!(error.reason, "syntax");
        assert_eq!((error.line, error.column), (1, 6));
    }

    #[test]
    fn a_file_in_another_encoding_is_read_by_its_name() {
        let path =
            std::env::temp_dir().join(format!("cf_rust_encoding_{}.ini", std::process::id()));
        // ad=Sukru with its Turkish letters, written in Windows-1254.
        std::fs::write(&path, b"ad=\xDE\xFCkr\xFC\n").unwrap();
        let p = path.to_str().unwrap();

        let cfg = Builder::new()
            .file("f", rank::USER_FILE, p, 0, Some("windows-1254"))
            .define_text("ad", Some(""), 0)
            .create()
            .unwrap();
        assert_eq!(cfg.text("ad").as_deref(), Some("\u{15e}\u{fc}kr\u{fc}"));

        let refused = Builder::new()
            .file("f", rank::USER_FILE, p, 0, Some("klingon"))
            .define_text("ad", Some(""), 0)
            .create();
        let _ = std::fs::remove_file(&path);
        match refused {
            Ok(_) => panic!("an encoding the library does not know was accepted"),
            Err(err) => assert!(err.message.contains("klingon"), "{}", err.message),
        }
    }
}

#[cfg(test)]
mod include_tests {
    use super::{rank, Builder, Def};

    #[test]
    fn a_file_includes_another_when_the_extension_is_on() {
        let dir = std::env::temp_dir().join(format!("cf_rust_inc_{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("base.toml"), "port = 1\nhost = \"h\"\n").unwrap();
        let app = dir.join("app.toml");
        std::fs::write(&app, "\"$include\" = \"base.toml\"\nport = 9000\n").unwrap();
        let app = app.to_str().unwrap();

        let cfg = Builder::new()
            .define(Def::int("port").default_int(1))
            .define(Def::text("host").default_text("none"))
            .file_with("app", rank::USER_FILE, app, 0, "include", None, 16)
            .create()
            .unwrap();
        assert_eq!(cfg.int("port", -1), 9000);
        assert_eq!(cfg.text("host").as_deref(), Some("h"));

        // off by default: the same file is refused
        let off = Builder::new()
            .define(Def::int("port").default_int(1))
            .file("app", rank::USER_FILE, app, 0, None)
            .create();
        assert!(off.is_err());
        let _ = std::fs::remove_dir_all(&dir);
    }
}

#[cfg(test)]
mod expr_tests {
    use super::{rank, Builder, Def};

    #[test]
    fn an_expression_is_evaluated_when_the_extension_is_on() {
        let dir = std::env::temp_dir().join(format!("cf_rust_expr_{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let app = dir.join("app.toml");
        std::fs::write(&app, "port = \"${= 8000 + 80}\"\n").unwrap();
        let app = app.to_str().unwrap();

        let cfg = Builder::new()
            .define(Def::int("port").default_int(1))
            .file_with("app", rank::USER_FILE, app, 0, "expr", None, 16)
            .create()
            .unwrap();
        assert_eq!(cfg.int("port", -1), 8080);

        // off by default: a "${=" is refused as before
        let off = Builder::new()
            .define(Def::int("port").default_int(1))
            .file("app", rank::USER_FILE, app, 0, None)
            .create();
        assert!(off.is_err());
        let _ = std::fs::remove_dir_all(&dir);
    }
}

#[cfg(test)]
mod number_text_tests {
    use super::{rank, Builder};

    fn build(keep: bool) -> super::Config {
        let path = std::env::temp_dir().join(format!(
            "cf_rust_number_text_{}_{}.json",
            std::process::id(),
            keep
        ));
        std::fs::write(&path, br#"{"a": 6.62607015e-34}"#).unwrap();
        let b = Builder::new();
        let b = if keep { b.numbers(true) } else { b };
        let cfg = b
            .file("n", rank::USER_FILE, path.to_str().unwrap(), 0, None)
            .create()
            .unwrap();
        std::fs::remove_file(path).unwrap();
        cfg
    }

    #[test]
    fn the_literal_is_kept_on_request() {
        let cfg = build(true);
        assert_eq!(cfg.number_text("a"), Some("6.62607015e-34"));
        assert_eq!(cfg.number_text("nope"), None);
    }

    #[test]
    fn a_number_past_the_range_is_its_text() {
        let path =
            std::env::temp_dir().join(format!("cf_rust_number_over_{}.json", std::process::id()));
        std::fs::write(&path, br#"{"a": 123456789012345678901234567890}"#).unwrap();
        let cfg = Builder::new()
            .numbers_with(super::NumberOptions {
                overflow_text: true,
                ..Default::default()
            })
            .file("n", rank::USER_FILE, path.to_str().unwrap(), 0, None)
            .create()
            .unwrap();
        std::fs::remove_file(path).unwrap();
        assert_eq!(cfg.number_text("a"), Some("123456789012345678901234567890"));
    }

    #[test]
    fn nothing_is_kept_by_default() {
        assert_eq!(build(false).number_text("a"), None);
    }
}
