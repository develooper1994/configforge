//! The C interface, declared by hand from lib/*/include/configforge - the part
//! the safe API uses. Written out rather than generated: bindgen would
//! need libclang wherever the crate is built, for a few dozen functions.
//!
//! The struct layouts follow the build's limits, which build.rs leaves at
//! their defaults (cf_build_options.h): CF_KEY_MAX 256, CF_MESSAGE_MAX
//! 256, CF_SOURCE_MAX 64. A library built with others is not this one.

#![allow(non_camel_case_types)]

use std::os::raw::{c_char, c_int, c_void};

pub const CF_KEY_MAX: usize = 256;
pub const CF_SOURCE_MAX: usize = 64;
pub const CF_MESSAGE_MAX: usize = 256;

pub type cf_bool = c_int;
pub type cf_i64 = i64;

// cf_code.def: malformed filesystem input at the Rust boundary.
pub const CF_E_SOURCE: c_int = 6;

pub const CF_RANK_OVERRIDE: c_int = -10;
pub const CF_RANK_CLI: c_int = 0;
pub const CF_RANK_ENV: c_int = 10;
pub const CF_RANK_USER_FILE: c_int = 20;
pub const CF_RANK_SYS_FILE: c_int = 30;
pub const CF_RANK_DEFAULT: c_int = 40;

pub const CF_OPTIONAL: u32 = 1 << 16;
pub const CF_TRUSTED_DIR: u32 = 1 << 17;
pub const CF_ANY_WRITER: u32 = 1 << 18;
pub const CF_STREAM: u32 = 1 << 19;
pub const CF_FOLD_NAMES: u32 = 1 << 20;
pub const CF_COMPRESSED_NONE: u32 = 1 << 28;
pub const CF_COMPRESSED_GZIP: u32 = 2 << 28;
pub const CF_COMPRESSED_ZSTD: u32 = 3 << 28;

pub const CF_REQUIRED: u32 = 1 << 0;
pub const CF_SENSITIVE: u32 = 1 << 1;
pub const CF_DEPRECATED: u32 = 1 << 2;
pub const CF_TRANSIENT: u32 = 1 << 3;
pub const CF_RESTART: u32 = 1 << 4;
pub const CF_UNIQUE: u32 = 1 << 5;
pub const CF_FILE_RELATIVE: u32 = 1 << 6;
pub const CF_COUNTED: u32 = 1 << 7;
pub const CF_COMMAND: u32 = 1 << 8;
pub const CF_HIDDEN: u32 = 1 << 9;
pub const CF_NULLABLE: u32 = 1 << 10;
pub const CF_NOT_SECRET: u32 = 1 << 11;

pub const CF_OK: c_int = 0;
pub const CF_E_CONVERT: c_int = 3;
pub const CF_E_DEFINITION: c_int = 2;
pub const CF_E_REQUIRED: c_int = 5;

pub const CF_LIVE_MANUAL: c_int = 0;
pub const CF_LIVE_APPROVE: c_int = 1;
pub const CF_LIVE_AUTO: c_int = 2;

pub const CF_LIVE_FAILED: c_int = -1;
pub const CF_LIVE_UNCHANGED: c_int = 0;
pub const CF_LIVE_SWAPPED: c_int = 1;
pub const CF_LIVE_PENDING: c_int = 2;
pub const CF_LIVE_ROLLED_BACK: c_int = 3;
pub const CF_E_POLICY: c_int = 8;

pub const CF_UNKNOWN_IGNORE: c_int = 0;
pub const CF_UNKNOWN_WARN: c_int = 1;
pub const CF_UNKNOWN_REJECT: c_int = 2;

#[repr(C)]
pub struct cf_loc {
    pub file: *const c_char,
    pub line: u32,
    pub col: u32,
}

#[repr(C)]
pub struct cf_error {
    pub size: usize,
    pub code: c_int,
    // The texts are owned by the error (D-176): pointers, "" or NULL when
    // unset, into the inline store behind them. This struct ends at `reason`,
    // so its `size` does not reach the library's blocks for long texts: every
    // text here is inline and cut at the store's size, as it always was.
    pub key: *const c_char,
    pub source: *const c_char,
    pub message: *const c_char,
    pub cfi_key: [c_char; CF_KEY_MAX],
    pub cfi_source: [c_char; CF_SOURCE_MAX],
    pub cfi_message: [c_char; CF_MESSAGE_MAX],
    pub where_: cf_loc,
    pub reason: c_int,
}

/// 2.1 (experimental): the options of a file source (cf_file_source_options).
#[repr(C)]
pub struct cf_file_source_options {
    pub size: usize,
    pub format: *const c_char,
    pub flags: u32,
    pub extensions: u32,
    pub max_depth: usize,
    pub root: *const c_char,
    pub loader: *const std::ffi::c_void,
    /// With the `expr` extension: the most operations one expression may hold
    /// (256 by default, 0 unlimited).
    pub expr_max_ops: usize,
    pub writable: cf_bool,
    pub lock: *const std::ffi::c_void,
    pub wait_ms: std::ffi::c_ulong,
    pub write_attempts: u32,
    pub read_attempts: u32,
    /// 2.9: the one table of the file that is read, and the key all is under.
    pub part: *const c_char,
    pub under: *const c_char,
}

#[repr(C)]
pub struct cf_number_options {
    pub size: usize,
    pub keep_text: cf_bool,
    pub underflow: c_int,
    pub nonfinite: c_int,
    pub overflow: c_int,
}

#[repr(C)]
pub struct cf_pair {
    pub key: *const c_char,
    pub value: *const c_char,
}

pub const CF_TYPE_NULL: c_int = 0;
pub const CF_TYPE_BOOL: c_int = 1;
pub const CF_TYPE_INT: c_int = 2;
pub const CF_TYPE_REAL: c_int = 3;
pub const CF_TYPE_TEXT: c_int = 4;

pub const CF_LIST_NONE: c_int = 0;
pub const CF_LIST_REPLACE: c_int = 1;
pub const CF_LIST_APPEND: c_int = 2;

pub const CF_INVALID_STRICT: c_int = 0;
pub const CF_INVALID_FALLBACK: c_int = 1;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct cf_text {
    pub p: *const c_char,
    pub n: usize,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub union cf_value_u {
    pub b: cf_bool,
    pub i: cf_i64,
    pub r: f64,
    pub t: cf_text,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct cf_value {
    pub type_: c_int,
    pub u: cf_value_u,
}

/// cf_define.h's descriptor, with CF_WITH_REAL on (the default build).
/// The binding refuses a library built without reals (check_limits), whose
/// cf_def has no rmin/rmax and so another layout.
#[repr(C)]
pub struct cf_def {
    pub size: usize,
    pub type_: c_int,
    pub key: *const c_char,
    pub flags: u32,
    pub on_invalid: c_int,
    pub description: *const c_char,
    pub replaced_by: *const c_char,
    pub has_default: cf_bool,
    pub default_value: cf_value,
    pub has_range: cf_bool,
    pub imin: cf_i64,
    pub imax: cf_i64,
    pub rmin: f64,
    pub rmax: f64,
    pub min_len: usize,
    pub max_len: usize,
    pub allowed: *const *const c_char,
    pub aliases: *const *const c_char,
    pub policy: *const *const c_char,
    pub list_mode: c_int,
    pub list_separator: c_char,
    pub list_defaults: *const cf_value,
    pub list_default_count: usize,
    pub unit: *const cf_unit,
    pub migrate: *const c_void,
    pub migrate_user: *mut c_void,
    pub migrate_from_key: *const c_char,
    pub migrate_from: *const c_void,
    pub migrate_from_user: *mut c_void,
    pub check: Option<cf_check_fn>,
    pub check_user: *mut c_void,
    pub format: c_int,
    pub step: i64,
}

pub type cf_check_fn =
    extern "C" fn(v: *const cf_value, user: *mut c_void, why: *mut c_char, cap: usize) -> cf_bool;

#[repr(C)]
pub struct cf_unit {
    _opaque: [u8; 0],
}

#[repr(C)]
pub struct cf_defset {
    _opaque: [u8; 0],
}

/// cf_iterate.h's iterator: plain fields, filled by the library.
#[repr(C)]
pub struct cf_iter {
    pub cfg: *const cf_config,
    pub prefix: *const c_char,
    pub plen: usize,
    pub pos: usize,
    pub children: cf_bool,
    pub key: *const c_char,
    pub keylen: usize,
    pub name: *const c_char,
    pub namelen: usize,
    pub value: *const cf_value,
    pub reserved: [*mut std::ffi::c_void; 4],
}

#[repr(C)]
pub struct cf_builder {
    _opaque: [u8; 0],
}

#[repr(C)]
pub struct cf_config {
    _opaque: [u8; 0],
}

#[repr(C)]
pub struct cf_live {
    _opaque: [u8; 0],
}

#[repr(C)]
pub struct cf_live_reader {
    _opaque: [u8; 0],
}

#[repr(C)]
pub struct cf_edit {
    _opaque: [u8; 0],
}

#[repr(C)]
pub struct cf_live_status {
    pub size: usize,
    pub generation: u64,
    pub reloads: u64,
    pub failures: u64,
    pub last: c_int,
    pub pending: cf_bool,
    pub rollbacks: u64,
    pub probation: cf_bool,
}

#[repr(C)]
pub struct cf_log_event {
    pub size: usize,
    pub level: c_int,
    pub event: *const c_char,
    pub code: c_int,
    pub key: *const c_char,
    pub source: *const c_char,
    pub message: *const c_char,
    pub previous: u64,
    pub fingerprint: u64,
}

pub type cf_decode_fn = extern "C" fn(
    text: *const c_char,
    n: usize,
    out: *mut c_char,
    cap: usize,
    need: *mut usize,
    user: *mut std::ffi::c_void,
    why: *mut c_char,
    whycap: usize,
) -> cf_bool;
pub type cf_ask_fn = extern "C" fn(
    user: *mut std::ffi::c_void,
    key: *const c_char,
    buf: *mut c_char,
    cap: usize,
) -> cf_bool;
pub type cf_log_fn = extern "C" fn(user: *mut std::ffi::c_void, e: *const cf_log_event);

#[repr(C)]
pub struct cf_live_options {
    pub size: usize,
    pub mode: c_int,
    pub build: Option<cf_live_build_fn>,
    pub build_user: *mut std::ffi::c_void,
    pub check: *const std::ffi::c_void,
    pub check_user: *mut std::ffi::c_void,
    pub allocator: *const std::ffi::c_void,
    pub log: Option<cf_log_fn>,
    pub log_user: *mut std::ffi::c_void,
    pub log_min: c_int,
    pub health: Option<cf_live_health_fn>,
    pub health_user: *mut std::ffi::c_void,
    pub probation: std::os::raw::c_uint,
    pub settle: std::os::raw::c_uint,
    pub swapped: *const std::ffi::c_void,
    pub swapped_user: *mut std::ffi::c_void,
}

/// A struct that carries its size has no padding at its end: the library would
/// read what a later version put there, and find what the stack held.
macro_rules! whole {
    ($($t:ident: $last:ident $l:ty),*) => {$(
        const _: () = assert!(
            std::mem::size_of::<$t>() == std::mem::offset_of!($t, $last) + std::mem::size_of::<$l>()
        );
    )*};
}
whole!(
    cf_live_options: swapped_user *mut std::ffi::c_void,
    cf_def: step i64,
    cf_number_options: overflow c_int,
    cf_log_event: fingerprint u64
);

pub type cf_live_health_fn = extern "C" fn(
    user: *mut std::ffi::c_void,
    running: *const cf_config,
    err: *mut cf_error,
) -> cf_bool;

pub type cf_live_build_fn = extern "C" fn(user: *mut std::ffi::c_void) -> *mut cf_builder;

extern "C" {
    pub fn cf_build(alloc: *const std::ffi::c_void) -> *mut cf_builder;
    pub fn cf_app_builder(
        name: *const c_char,
        argc: c_int,
        argv: *const *mut c_char,
    ) -> *mut cf_builder;
    pub fn cf_builder_response_files(b: *mut cf_builder) -> cf_bool;
    pub fn cf_builder_abort(b: *mut cf_builder);
    pub fn cf_builder_create(b: *mut cf_builder, err: *mut cf_error) -> *mut cf_config;

    pub fn cf_builder_cli(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        argc: c_int,
        argv: *const *mut c_char,
    ) -> cf_bool;
    pub fn cf_builder_env(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        prefix: *const c_char,
        environment: *const *mut c_char,
    ) -> cf_bool;
    pub fn cf_builder_file(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        path: *const c_char,
        format: *const c_char,
        flags: u32,
    ) -> cf_bool;
    pub fn cf_builder_app_files(
        b: *mut cf_builder,
        name: *const c_char,
        format: *const c_char,
    ) -> cf_bool;
    /// 2.9 (experimental).
    pub fn cf_builder_file_by(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        key: *const c_char,
        pattern: *const c_char,
        o: *const cf_file_source_options,
    ) -> cf_bool;
    pub fn cf_builder_profiles(
        b: *mut cf_builder,
        table: *const c_char,
        active: *const c_char,
    ) -> cf_bool;
    pub fn cf_builder_decoder(
        b: *mut cf_builder,
        name: *const c_char,
        decode: Option<cf_decode_fn>,
        user: *mut std::ffi::c_void,
        flags: u32,
    ) -> cf_bool;
    pub fn cf_builder_search_up(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        from: *const c_char,
        files: *const *const c_char,
        roots: *const *const c_char,
        flags: u32,
    ) -> cf_bool;
    pub fn cf_emit_file(
        cfg: *const cf_config,
        path: *const c_char,
        format: *const c_char,
        what: c_int,
        rank: c_int,
        options: *const std::ffi::c_void,
        err: *mut cf_error,
    ) -> cf_bool;
    /// 2.1 (experimental): a file with options, and the extensions a text
    /// names (D-228).
    pub fn cf_builder_file_with(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        path: *const c_char,
        o: *const cf_file_source_options,
    ) -> cf_bool;
    pub fn cf_file_source_options_init(o: *mut cf_file_source_options);
    pub fn cf_file_source_options_init_sized(o: *mut cf_file_source_options, size: usize);
    pub fn cf_extensions_parse(text: *const c_char, bits: *mut u32, err: *mut cf_error) -> cf_bool;
    /// 1.8: the flags' encoding for a name, and a name for the flags
    /// (cf_encoding.h), and the encoding a file source read (D-108).
    pub fn cf_encoding_by_name(name: *const c_char, flags: *mut u32) -> cf_bool;
    pub fn cf_encoding_name(flags: u32) -> *const c_char;
    pub fn cf_source_file_encoding(s: *const std::ffi::c_void) -> *const c_char;
    pub fn cf_builder_dir(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        path: *const c_char,
        format: *const c_char,
        flags: u32,
    ) -> cf_bool;
    pub fn cf_builder_dotenv(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        path: *const c_char,
        prefix: *const c_char,
        flags: u32,
    ) -> cf_bool;
    pub fn cf_builder_credentials(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        prefix: *const c_char,
        flags: u32,
    ) -> cf_bool;
    pub fn cf_builder_preferences(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        domain: *const c_char,
        flags: u32,
    ) -> cf_bool;
    pub fn cf_builder_memory(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        pairs: *const cf_pair,
        count: usize,
    ) -> cf_bool;

    pub fn cf_builder_bool(
        b: *mut cf_builder,
        key: *const c_char,
        dflt: cf_bool,
        flags: u32,
    ) -> cf_bool;
    pub fn cf_builder_int(
        b: *mut cf_builder,
        key: *const c_char,
        dflt: cf_i64,
        min: cf_i64,
        max: cf_i64,
        flags: u32,
    ) -> cf_bool;
    pub fn cf_builder_text(
        b: *mut cf_builder,
        key: *const c_char,
        dflt: *const c_char,
        flags: u32,
    ) -> cf_bool;
    pub fn cf_builder_key(
        b: *mut cf_builder,
        key: *const c_char,
        type_: c_int,
        dflt: *const c_char,
        min: *const c_char,
        max: *const c_char,
        flags: u32,
    ) -> cf_bool;
    pub fn cf_builder_schema(
        b: *mut cf_builder,
        text: *const c_char,
        n: usize,
        name: *const c_char,
    ) -> cf_bool;
    pub fn cf_builder_schema_file(b: *mut cf_builder, path: *const c_char) -> cf_bool;
    pub fn cf_def_init_sized(d: *mut cf_def, size: usize, type_: c_int, key: *const c_char);
    pub fn cf_has_feature(name: *const c_char) -> cf_bool;
    pub fn cf_value_text(v: *mut cf_value, p: *const c_char, n: usize);
    pub fn cf_value_int(v: *mut cf_value, i: cf_i64);
    pub fn cf_value_bool(v: *mut cf_value, b: cf_bool);
    pub fn cf_value_real(v: *mut cf_value, r: f64);
    pub fn cf_unit_duration_get() -> *const cf_unit;
    pub fn cf_unit_parse(
        u: *const cf_unit,
        s: *const c_char,
        n: usize,
        out: *mut cf_i64,
        reason: *mut *const c_char,
    ) -> cf_bool;
    pub fn cf_defs(c: *const cf_config) -> *const cf_defset;
    pub fn cf_defset_find(d: *const cf_defset, key: *const c_char, n: usize) -> *const cf_def;
    pub fn cf_where(c: *const cf_config, key: *const c_char) -> *const c_char;
    pub fn cf_builder_define(b: *mut cf_builder, d: *const cf_def) -> cf_bool;
    pub fn cf_builder_alias(b: *mut cf_builder, key: *const c_char, name: *const c_char)
        -> cf_bool;
    pub fn cf_builder_argument(b: *mut cf_builder, key: *const c_char) -> cf_bool;
    pub fn cf_builder_describe(
        b: *mut cf_builder,
        table: *const c_char,
        text: *const c_char,
    ) -> cf_bool;
    pub fn cf_builder_env_name(
        b: *mut cf_builder,
        key: *const c_char,
        name: *const c_char,
    ) -> cf_bool;
    pub fn cf_builder_open(b: *mut cf_builder, prefix: *const c_char) -> cf_bool;
    pub fn cf_builder_unknown(b: *mut cf_builder, policy: c_int);
    pub fn cf_builder_document_limits(
        b: *mut cf_builder,
        max_depth: usize,
        max_decode_bytes: usize,
    ) -> cf_bool;
    pub fn cf_builder_document_write_depth(b: *mut cf_builder, max_depth: usize) -> cf_bool;
    pub fn cf_number_options_init(o: *mut cf_number_options);
    pub fn cf_builder_numbers(b: *mut cf_builder, o: *const cf_number_options) -> cf_bool;
    pub fn cf_get_number_text(
        c: *const cf_config,
        key: *const c_char,
        len: *mut usize,
    ) -> *const c_char;
    pub fn cf_builder_track_reads(b: *mut cf_builder);
    pub fn cf_tracks_reads(c: *const cf_config) -> cf_bool;
    pub fn cf_was_read(c: *const cf_config, key: *const c_char) -> cf_bool;
    pub fn cf_read_count(c: *const cf_config) -> usize;

    pub fn cf_iter_keys(it: *mut cf_iter, c: *const cf_config, prefix: *const c_char) -> cf_bool;
    pub fn cf_iter_children(
        it: *mut cf_iter,
        c: *const cf_config,
        prefix: *const c_char,
    ) -> cf_bool;
    pub fn cf_iter_next(it: *mut cf_iter) -> cf_bool;
    pub fn cf_config_free(c: *mut cf_config);
    pub fn cf_digest(c: *const cf_config) -> u64;
    pub fn cf_fingerprint(c: *const cf_config) -> u64;
    pub fn cf_has(c: *const cf_config, key: *const c_char) -> cf_bool;
    pub fn cf_get_bool(c: *const cf_config, key: *const c_char, fallback: cf_bool) -> cf_bool;
    pub fn cf_get_int(c: *const cf_config, key: *const c_char, fallback: cf_i64) -> cf_i64;
    pub fn cf_get_text(
        c: *const cf_config,
        key: *const c_char,
        fallback: *const c_char,
    ) -> *const c_char;
    pub fn cf_usage(
        c: *const cf_config,
        program: *const c_char,
        env_prefix: *const c_char,
        buf: *mut c_char,
        cap: usize,
    ) -> usize;
    pub fn cf_explain(
        c: *const cf_config,
        key: *const c_char,
        buf: *mut c_char,
        cap: usize,
    ) -> usize;
    pub fn cf_explain_revealed(
        c: *const cf_config,
        key: *const c_char,
        buf: *mut c_char,
        cap: usize,
    ) -> usize;
    pub fn cf_inspect(c: *const cf_config, buf: *mut c_char, cap: usize) -> usize;
    pub fn cf_diff_text(
        a: *const cf_config,
        b: *const cf_config,
        buf: *mut c_char,
        cap: usize,
    ) -> usize;
    pub fn cf_derive(
        base: *const cf_config,
        source: *const c_char,
        pairs: *const cf_pair,
        count: usize,
        err: *mut cf_error,
    ) -> *mut cf_config;
    pub fn cf_code_name(code: c_int) -> *const c_char;
    pub fn cf_reason_name(reason: c_int) -> *const c_char;
    pub fn cf_version() -> *const c_char;
    pub fn cf_build_limit(name: *const c_char) -> usize;
    pub fn cf_build_id() -> *const c_char;

    pub fn cf_try_bool(c: *const cf_config, key: *const c_char, out: *mut cf_bool) -> c_int;
    pub fn cf_try_int(c: *const cf_config, key: *const c_char, out: *mut cf_i64) -> c_int;
    pub fn cf_try_real(c: *const cf_config, key: *const c_char, out: *mut f64) -> c_int;
    pub fn cf_try_text(
        c: *const cf_config,
        key: *const c_char,
        out: *mut *const c_char,
        len: *mut usize,
    ) -> c_int;
    pub fn cf_config_ref(c: *mut cf_config);

    pub fn cf_live_open(
        mode: c_int,
        build: cf_live_build_fn,
        check: *const std::ffi::c_void,
        user: *mut std::ffi::c_void,
        alloc: *const std::ffi::c_void,
        err: *mut cf_error,
    ) -> *mut cf_live;
    pub fn cf_live_open_with(o: *const cf_live_options, err: *mut cf_error) -> *mut cf_live;
    pub fn cf_builder_missing(b: *mut cf_builder, what: *const c_char, level: c_int) -> cf_bool;
    pub fn cf_builder_ask(
        b: *mut cf_builder,
        f: cf_ask_fn,
        user: *mut std::ffi::c_void,
    ) -> cf_bool;
    pub fn cf_builder_log(
        b: *mut cf_builder,
        f: cf_log_fn,
        user: *mut std::ffi::c_void,
        min: c_int,
    );
    pub fn cf_live_close(l: *mut cf_live);
    pub fn cf_edit_begin(
        c: *mut cf_config,
        target: *const c_char,
        err: *mut cf_error,
    ) -> *mut cf_edit;
    pub fn cf_edit_set_text(e: *mut cf_edit, key: *const c_char, v: *const c_char) -> cf_bool;
    pub fn cf_edit_set_int(e: *mut cf_edit, key: *const c_char, v: i64) -> cf_bool;
    pub fn cf_edit_set_bool(e: *mut cf_edit, key: *const c_char, v: cf_bool) -> cf_bool;
    pub fn cf_edit_set_real(e: *mut cf_edit, key: *const c_char, v: f64) -> cf_bool;
    pub fn cf_edit_unset(e: *mut cf_edit, key: *const c_char) -> cf_bool;
    pub fn cf_edit_count(e: *const cf_edit) -> usize;
    pub fn cf_edit_changes(e: *mut cf_edit, from: usize) -> cf_bool;
    pub fn cf_builder_overrides(
        b: *mut cf_builder,
        name: *const c_char,
        rank: c_int,
        path: *const c_char,
    ) -> cf_bool;
    pub fn cf_builder_writable(b: *mut cf_builder, name: *const c_char) -> cf_bool;
    pub fn cf_edit_commit(e: *mut cf_edit, note: *const c_char, err: *mut cf_error) -> cf_bool;
    pub fn cf_edit_abort(e: *mut cf_edit);
    pub fn cf_live_commit(
        l: *mut cf_live,
        e: *mut cf_edit,
        note: *const c_char,
        err: *mut cf_error,
    ) -> c_int;
    pub fn cf_live_get(l: *mut cf_live) -> *mut cf_config;
    pub fn cf_live_poll(l: *mut cf_live, err: *mut cf_error) -> c_int;
    pub fn cf_live_reload(l: *mut cf_live, err: *mut cf_error) -> c_int;
    pub fn cf_live_wait(
        l: *mut cf_live,
        timeout_ms: std::os::raw::c_long,
        err: *mut cf_error,
    ) -> c_int;
    pub fn cf_live_pending(l: *const cf_live) -> *const cf_config;
    pub fn cf_live_approve(l: *mut cf_live, err: *mut cf_error) -> c_int;
    pub fn cf_live_reject(l: *mut cf_live);
    pub fn cf_live_rollback(l: *mut cf_live, reason: *const c_char, err: *mut cf_error) -> c_int;
    pub fn cf_live_confirm(l: *mut cf_live) -> cf_bool;
    pub fn cf_live_generation(l: *mut cf_live) -> u64;
    pub fn cf_live_reader_open(l: *mut cf_live, err: *mut cf_error) -> *mut cf_live_reader;
    pub fn cf_live_reader_close(r: *mut cf_live_reader);
    pub fn cf_live_reader_get(r: *mut cf_live_reader) -> *const cf_config;
    pub fn cf_live_reader_generation(r: *const cf_live_reader) -> u64;
    pub fn cf_live_reader_release(r: *mut cf_live_reader);
    pub fn cf_live_restarts(l: *const cf_live, buf: *mut c_char, cap: usize) -> usize;
    pub fn cf_live_status_get(l: *mut cf_live, out: *mut cf_live_status) -> cf_bool;
    pub fn cf_live_last_error(l: *mut cf_live, err: *mut cf_error) -> cf_bool;
}
