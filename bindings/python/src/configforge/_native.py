"""The C library, loaded and declared: the one module that knows ctypes.

Found as $CONFIGFORGE_LIB, then beside this package, then by the
platform's own search (ctypes.util.find_library). It must be a shared
build (-DBUILD_SHARED_LIBS=ON). The struct layouts follow the build's
limits, which are checked against the library's own (D-45) before the
first call that fills an error.
"""

from __future__ import annotations

import ctypes
import ctypes.util
import operator
import os
import sys
from ctypes import (
    CFUNCTYPE,
    POINTER,
    Structure,
    c_char,
    c_char_p,
    c_int,
    c_int64,
    c_long,
    c_size_t,
    c_uint,
    c_uint64,
    c_ulong,
    c_void_p,
)

KEY_MAX = 256
SOURCE_MAX = 64
MESSAGE_MAX = 256


class cf_error(Structure):
    _fields_ = [
        ("size", c_size_t),
        ("code", c_int),
        # The texts are owned by the error (D-176): pointers, "" or NULL when
        # unset, into the inline store behind them. This struct ends at
        # `reason`, so its `size` does not reach the library's blocks for long
        # texts: every text is inline and cut at the store's size.
        ("key", c_void_p),
        ("source", c_void_p),
        ("message", c_void_p),
        ("store_key", c_char * KEY_MAX),
        ("store_source", c_char * SOURCE_MAX),
        ("store_message", c_char * MESSAGE_MAX),
        ("where_file", c_void_p),
        ("where_line", c_uint),
        ("where_col", c_uint),
        ("reason", c_int),
    ]


class cf_pair(Structure):
    _fields_ = [("key", c_char_p), ("value", c_char_p)]


class cf_iter(Structure):
    _fields_ = [
        ("cfg", c_void_p),
        ("prefix", c_char_p),
        ("plen", c_size_t),
        ("pos", c_size_t),
        ("children", c_int),
        ("key", POINTER(c_char)),
        ("keylen", c_size_t),
        ("name", POINTER(c_char)),
        ("namelen", c_size_t),
        ("value", c_void_p),
        ("reserved", c_void_p * 4),
    ]


class cf_live_status(Structure):
    _fields_ = [
        ("size", c_size_t),
        ("generation", c_uint64),
        ("reloads", c_uint64),
        ("failures", c_uint64),
        ("last", c_int),
        ("pending", c_int),
        # 1.1; an older library leaves them as they were, zero
        ("rollbacks", c_uint64),
        ("probation", c_int),
    ]


class cf_log_event(Structure):
    _fields_ = [
        ("size", c_size_t),
        ("level", c_int),
        ("event", c_char_p),
        ("code", c_int),
        ("key", c_char_p),
        ("source", c_char_p),
        ("message", c_char_p),
        # 1.1: read only where `size` reaches them
        ("previous", c_uint64),
        ("fingerprint", c_uint64),
    ]


LOG_FN = CFUNCTYPE(None, c_void_p, POINTER(cf_log_event))
ASK_FN = CFUNCTYPE(c_int, c_void_p, c_char_p, POINTER(c_char), c_size_t)
BUILD_FN = CFUNCTYPE(c_void_p, c_void_p)
CHECK_FN = CFUNCTYPE(c_int, c_void_p, c_void_p, c_void_p, c_void_p)
DECODE_FN = CFUNCTYPE(c_int, POINTER(c_char), c_size_t, POINTER(c_char), c_size_t,
                      POINTER(c_size_t), c_void_p, POINTER(c_char), c_size_t)
HEALTH_FN = CFUNCTYPE(c_int, c_void_p, c_void_p, c_void_p)


class cf_live_options(Structure):
    _fields_ = [
        ("size", c_size_t),
        ("mode", c_int),
        ("build", BUILD_FN),
        ("build_user", c_void_p),
        ("check", CHECK_FN),
        ("check_user", c_void_p),
        ("allocator", c_void_p),
        ("log", LOG_FN),
        ("log_user", c_void_p),
        ("log_min", c_int),
        # 1.1: read only by a library that has them
        ("health", HEALTH_FN),
        ("health_user", c_void_p),
        ("probation", c_uint),
    ]

TYPE_NULL, TYPE_BOOL, TYPE_INT, TYPE_REAL, TYPE_TEXT = range(5)
LIST_REPLACE, LIST_APPEND = 1, 2
OK = 0
E_POLICY = 8  # cf_code.def's order: CF_OK is 0


def _candidates() -> list:
    names = {
        "win32": ["configforge.dll"],
        "darwin": ["libconfigforge.dylib"],
    }.get(sys.platform, ["libconfigforge.so"])
    here = os.path.dirname(os.path.abspath(__file__))
    found = [os.environ.get("CONFIGFORGE_LIB")]
    found += [os.path.join(here, n) for n in names]
    found.append(ctypes.util.find_library("configforge"))
    return [p for p in found if p]


def _load() -> ctypes.CDLL:
    tried = []
    for path in _candidates():
        try:
            return ctypes.CDLL(path)
        except OSError as e:
            tried.append(f"{path} ({e})")
    raise ImportError(
        "configforge: no shared libconfigforge; build it with -DBUILD_SHARED_LIBS=ON "
        "and set CONFIGFORGE_LIB. Tried: " + "; ".join(tried or ["nothing"])
    )


lib = _load()


def _bounds(t) -> tuple[int, int]:
    bits = 8 * ctypes.sizeof(t)
    signed = t(-1).value < 0
    return (-(1 << (bits - 1)), (1 << (bits - 1)) - 1) if signed else (0, (1 << bits) - 1)


_INTEGERS = {t: _bounds(t) for t in (c_int, c_uint, c_long, c_int64, c_uint64, c_size_t)}


def fit(value, ctype):
    """``value`` for a C integer of ``ctype``. ctypes cuts one that is too
    wide without a word, so it is refused here."""
    if hasattr(value, "__index__"):
        low, high = _INTEGERS[ctype]
        if not low <= operator.index(value) <= high:
            raise OverflowError(
                f"an integer does not fit a {'signed' if low else 'unsigned'} "
                f"{8 * ctypes.sizeof(ctype)}-bit C value"
            )
    return value


def _declare(name: str, restype, *argtypes, optional: bool = False) -> None:
    fn = getattr(lib, name, None)
    if fn is None:
        if optional:
            return
        raise ImportError(f"configforge: the library has no {name}")
    fn.restype = restype
    fn.argtypes = list(argtypes)
    integers = [(i, t) for i, t in enumerate(argtypes) if t in _INTEGERS]
    if integers:
        def call(*args):
            for i, t in integers:
                fit(args[i], t)
            return fn(*args)

        setattr(lib, name, call)


B, C, L = c_void_p, c_void_p, c_void_p  # builder, config, live: opaque
E = POINTER(cf_error)
_declare("cf_reason_name", c_char_p, c_int, optional=True)
ARGV = POINTER(c_char_p)

for _name, _res, _args in [
    ("cf_version", c_char_p, ()),
    ("cf_build_id", c_char_p, ()),
    ("cf_build_limit", c_size_t, (c_char_p,)),
    ("cf_has_feature", c_int, (c_char_p,)),
    ("cf_code_name", c_char_p, (c_int,)),
    ("cf_build", B, (c_void_p,)),
    ("cf_app_builder", B, (c_char_p, c_int, ARGV)),
    ("cf_builder_abort", None, (B,)),
    ("cf_builder_create", C, (B, E)),
    ("cf_builder_cli", c_int, (B, c_char_p, c_int, c_int, ARGV)),
    ("cf_builder_env", c_int, (B, c_char_p, c_int, c_char_p, ARGV)),
    ("cf_builder_file", c_int, (B, c_char_p, c_int, c_char_p, c_char_p, c_uint)),
    ("cf_builder_dir", c_int, (B, c_char_p, c_int, c_char_p, c_char_p, c_uint)),
    ("cf_builder_dotenv", c_int, (B, c_char_p, c_int, c_char_p, c_char_p, c_uint)),
    ("cf_builder_secrets", c_int, (B, c_char_p, c_int, c_char_p, c_char_p, c_uint)),
    ("cf_builder_memory", c_int, (B, c_char_p, c_int, POINTER(cf_pair), c_size_t)),
    ("cf_builder_bool", c_int, (B, c_char_p, c_int, c_uint)),
    ("cf_builder_int", c_int, (B, c_char_p, c_int64, c_int64, c_int64, c_uint)),
    ("cf_builder_text", c_int, (B, c_char_p, c_char_p, c_uint)),
    ("cf_builder_open", c_int, (B, c_char_p)),
    ("cf_builder_unknown", None, (B, c_int)),
    ("cf_builder_document_limits", c_int, (B, c_size_t, c_size_t)),
    ("cf_config_free", None, (C,)),
    ("cf_config_ref", None, (C,)),
    ("cf_has", c_int, (C, c_char_p)),
    ("cf_type_of", c_int, (C, c_char_p)),
    ("cf_try_bool", c_int, (C, c_char_p, POINTER(c_int))),
    ("cf_try_int", c_int, (C, c_char_p, POINTER(c_int64))),
    ("cf_try_text", c_int, (C, c_char_p, POINTER(POINTER(c_char)), POINTER(c_size_t))),
    ("cf_explain", c_size_t, (C, c_char_p, c_char_p, c_size_t)),
    ("cf_inspect", c_size_t, (C, c_char_p, c_size_t)),
    ("cf_diff_text", c_size_t, (C, C, c_char_p, c_size_t)),
    ("cf_schema", c_size_t, (C, c_char_p, c_char_p, c_size_t)),
    ("cf_usage", c_size_t, (C, c_char_p, c_char_p, c_char_p, c_size_t)),
    ("cf_derive", C, (C, c_char_p, POINTER(cf_pair), c_size_t, E)),
    ("cf_digest", c_uint64, (C,)),
    ("cf_count", c_size_t, (C,)),
    ("cf_changed", c_int, (C,)),
    ("cf_iter_keys", c_int, (POINTER(cf_iter), C, c_char_p)),
    ("cf_iter_children", c_int, (POINTER(cf_iter), C, c_char_p)),
    ("cf_iter_next", c_int, (POINTER(cf_iter),)),
    ("cf_live_open", L, (c_int, BUILD_FN, c_void_p, c_void_p, c_void_p, E)),
    ("cf_live_open_with", L, (POINTER(cf_live_options), E)),
    ("cf_builder_log", None, (B, LOG_FN, c_void_p, c_int)),
    ("cf_edit_begin", c_void_p, (C, c_char_p, E)),
    ("cf_edit_set_text", c_int, (c_void_p, c_char_p, c_char_p)),
    ("cf_edit_set_int", c_int, (c_void_p, c_char_p, c_int64)),
    ("cf_edit_set_bool", c_int, (c_void_p, c_char_p, c_int)),
    ("cf_edit_unset", c_int, (c_void_p, c_char_p)),
    ("cf_edit_count", c_size_t, (c_void_p,)),
    ("cf_builder_overrides", c_int, (B, c_char_p, c_int, c_char_p)),
    ("cf_builder_app_files", c_int, (B, c_char_p, c_char_p)),
    ("cf_builder_writable", c_int, (B, c_char_p)),
    ("cf_edit_commit", c_int, (c_void_p, c_char_p, E)),
    ("cf_edit_abort", None, (c_void_p,)),
    ("cf_live_commit", c_int, (L, c_void_p, c_char_p, E)),
    ("cf_live_close", None, (L,)),
    ("cf_live_get", C, (L,)),
    ("cf_live_poll", c_int, (L, E)),
    ("cf_live_reload", c_int, (L, E)),
    ("cf_live_wait", c_int, (L, c_long, E)),
    ("cf_live_pending", C, (L,)),
    ("cf_live_approve", c_int, (L, E)),
    ("cf_live_reject", None, (L,)),
    ("cf_live_generation", c_uint64, (L,)),
    ("cf_live_restarts", c_size_t, (L, c_char_p, c_size_t)),
    ("cf_live_status_get", c_int, (L, POINTER(cf_live_status))),
    ("cf_live_last_error", c_int, (L, E)),
]:
    _declare(_name, _res, *_args)

# Present only where the library was built with reals (CF_WITH_REAL).
_declare("cf_try_real", c_int, C, c_char_p, POINTER(ctypes.c_double), optional=True)
_declare("cf_edit_set_real", c_int, c_void_p, c_char_p, ctypes.c_double, optional=True)
_declare("cf_builder_real", c_int, B, c_char_p, ctypes.c_double, ctypes.c_double,
         ctypes.c_double, c_uint, optional=True)
_declare("cf_builder_track_reads", None, B, optional=True)
_declare("cf_tracks_reads", c_int, C, optional=True)
_declare("cf_was_read", c_int, C, c_char_p, optional=True)
_declare("cf_where", c_char_p, C, c_char_p, optional=True)
_declare("cf_read_count", c_size_t, C, optional=True)
_declare("cf_live_rollback", c_int, c_void_p, c_char_p, POINTER(cf_error), optional=True)
_declare("cf_live_confirm", c_int, c_void_p, optional=True)
_declare("cf_fingerprint", c_uint64, C, optional=True)
_declare("cf_builder_key", c_int, B, c_char_p, c_int, c_char_p, c_char_p, c_char_p,
         c_uint, optional=True)
# 1.8 (D-108): another encoding, by name. A library without them has none.
_declare("cf_encoding_by_name", c_int, c_char_p, POINTER(c_uint), optional=True)
_declare("cf_encoding_name", c_char_p, c_uint, optional=True)
_declare("cf_source_file_encoding", c_char_p, c_void_p, optional=True)
_declare("cf_builder_response_files", c_int, B, optional=True)
_declare("cf_builder_schema", c_int, B, c_char_p, c_size_t, c_char_p, optional=True)
_declare("cf_builder_schema_file", c_int, B, c_char_p, optional=True)
_declare("cf_builder_env_name", c_int, B, c_char_p, c_char_p, optional=True)
_declare("cf_builder_describe", c_int, B, c_char_p, c_char_p, optional=True)
_declare("cf_builder_alias", c_int, B, c_char_p, c_char_p, optional=True)
_declare("cf_builder_argument", c_int, B, c_char_p, optional=True)
_declare("cf_builder_credentials", c_int, B, c_char_p, c_int, c_char_p, c_uint, optional=True)
_declare("cf_builder_preferences", c_int, B, c_char_p, c_int, c_char_p, c_uint, optional=True)
_declare("cf_emit_file", c_int, C, c_char_p, c_char_p, c_int, c_int, c_void_p, E,
         optional=True)
# 2.9: a library of before loads without them, and needs() says so at the call.
_declare("cf_edit_changes", c_int, c_void_p, c_size_t, optional=True)
_declare("cf_builder_profiles", c_int, B, c_char_p, c_char_p, optional=True)
_declare("cf_builder_decoder", c_int, B, c_char_p, DECODE_FN, c_void_p, c_uint, optional=True)
_declare("cf_builder_document_write_depth", c_int, B, c_size_t, optional=True)
_declare("cf_explain_revealed", c_size_t, C, c_char_p, c_char_p, c_size_t, optional=True)
_declare("cf_builder_missing", c_int, B, c_char_p, c_int, optional=True)
_declare("cf_builder_ask", c_int, B, ASK_FN, c_void_p, optional=True)
_declare("cf_builder_search_up", c_int, B, c_char_p, c_int, c_char_p, POINTER(c_char_p),
         POINTER(c_char_p), c_uint, optional=True)


def needs(what: str, name: str) -> None:
    """Refuse ``what`` where the library of an earlier version has no ``name`` (2.9)."""
    if not hasattr(lib, name):
        raise RuntimeError(f"{what} needs libconfigforge 2.9 ({name})")


HAVE_ENCODING = all(
    hasattr(lib, name)
    for name in ("cf_encoding_by_name", "cf_encoding_name", "cf_source_file_encoding")
)
HAVE_RESPONSE_FILES =hasattr(lib, "cf_builder_response_files")
HAVE_ENV_NAME = hasattr(lib, "cf_builder_env_name")
HAVE_DESCRIBE = hasattr(lib, "cf_builder_describe")
HAVE_ARGUMENT = hasattr(lib, "cf_builder_argument")
HAVE_SCHEMA = hasattr(lib, "cf_builder_schema")
HAVE_CREDENTIALS = hasattr(lib, "cf_builder_credentials")
HAVE_PREFERENCES = hasattr(lib, "cf_builder_preferences")
HAVE_REAL = hasattr(lib, "cf_try_real") and lib.cf_has_feature(b"real") != 0
HAVE_LIST = lib.cf_has_feature(b"lists") != 0
HAVE_FINGERPRINT = hasattr(lib, "cf_fingerprint")
HAVE_KEY = hasattr(lib, "cf_builder_key")
HAVE_PROBATION = hasattr(lib, "cf_live_rollback") and hasattr(lib, "cf_live_confirm")
HAVE_READ_TRACKING = all(
    hasattr(lib, name)
    for name in ("cf_builder_track_reads", "cf_tracks_reads", "cf_was_read", "cf_read_count")
)


class cf_text(Structure):
    _fields_ = [("p", c_char_p), ("n", c_size_t)]


class cf_value_u(ctypes.Union):
    _fields_ = [
        ("b", c_int), ("i", c_int64), ("t", cf_text),
    ] + ([("r", ctypes.c_double)] if HAVE_REAL else [])


class cf_value(Structure):
    _fields_ = [("type", c_int), ("u", cf_value_u)]


class cf_def(Structure):
    _fields_ = [
        ("size", c_size_t), ("type", c_int), ("key", c_char_p),
        ("flags", c_uint), ("on_invalid", c_int), ("description", c_char_p),
        ("replaced_by", c_char_p), ("has_default", c_int),
        ("default_value", cf_value), ("has_range", c_int),
        ("imin", c_int64), ("imax", c_int64),
    ] + ([("rmin", ctypes.c_double), ("rmax", ctypes.c_double)] if HAVE_REAL else []) + [
        ("min_len", c_size_t), ("max_len", c_size_t),
        ("allowed", ARGV), ("aliases", ARGV), ("policy", ARGV),
        ("list_mode", c_int), ("list_separator", c_char),
        ("list_defaults", POINTER(cf_value)), ("list_default_count", c_size_t),
        ("unit", c_void_p),
        ("migrate", c_void_p), ("migrate_user", c_void_p),
        ("migrate_from_key", c_char_p), ("migrate_from", c_void_p),
        ("migrate_from_user", c_void_p),
        ("check", c_void_p), ("check_user", c_void_p),
        ("format", c_int),
        ("step", c_int64),
    ]


# A program's own check of a value (cf_check_fn, 2.6).
VALUE_CHECK_FN = CFUNCTYPE(c_int, POINTER(cf_value), c_void_p, POINTER(c_char), c_size_t)


class cf_number_options(Structure):
    _fields_ = [("size", c_size_t), ("keep_text", c_int),
                ("underflow", c_int), ("nonfinite", c_int),
                ("overflow", c_int)]


class cf_file_source_options(Structure):
    _fields_ = [("size", c_size_t), ("format", c_char_p), ("flags", c_uint),
                ("extensions", c_uint), ("max_depth", c_size_t), ("root", c_char_p),
                ("loader", c_void_p), ("expr_max_ops", c_size_t), ("writable", c_int),
                ("lock", c_void_p), ("wait_ms", c_ulong), ("write_attempts", c_uint),
                ("read_attempts", c_uint), ("part", c_char_p), ("under", c_char_p)]


# The init leaves the size the library knows, so a later member that an older
# library does not have is seen by it.
_declare("cf_file_source_options_init_sized", None, POINTER(cf_file_source_options),
         c_size_t, optional=True)
_declare("cf_builder_file_with", c_int, B, c_char_p, c_int, c_char_p,
         POINTER(cf_file_source_options), optional=True)
_declare("cf_builder_file_by", c_int, B, c_char_p, c_int, c_char_p, c_char_p,
         POINTER(cf_file_source_options), optional=True)
HAVE_FILE_SIZED = hasattr(lib, "cf_file_source_options_init_sized")

# Present from the library that keeps a number's text (K-10a, D-241).
_declare("cf_number_options_init", None, POINTER(cf_number_options), optional=True)
_declare("cf_builder_numbers", c_int, B, POINTER(cf_number_options), optional=True)
_declare("cf_get_number_text", c_char_p, C, c_char_p, POINTER(c_size_t), optional=True)
HAVE_NUMBER_TEXT = hasattr(lib, "cf_get_number_text")
HAVE_CHANGES = hasattr(lib, "cf_edit_changes")
_declare("cf_def_init_sized", None, POINTER(cf_def), c_size_t, c_int, c_char_p)
_declare("cf_builder_define", c_int, B, POINTER(cf_def))
_declare("cf_unit_duration_get", c_void_p, optional=True)
HAVE_UNIT = hasattr(lib, "cf_unit_duration_get")


def _has_check() -> bool:
    """Whether the library knows cf_def.check: it clears what it knows."""
    d = cf_def()
    d.check_user = 1
    lib.cf_def_init_sized(ctypes.byref(d), ctypes.sizeof(d), 0, b"k")
    return d.check_user is None


HAVE_CHECK = _has_check()
# cf_text_format (2.8, D-288), in its order; a library that has it has the variables too.
TEXT_FORMATS = ("", "ipv4", "ipv6", "hostname", "uri", "uuid", "date", "date-time")

for _limit, _ours in (("key", KEY_MAX), ("source", SOURCE_MAX), ("message", MESSAGE_MAX)):
    _theirs = lib.cf_build_limit(_limit.encode())
    if _theirs != _ours:
        raise ImportError(
            f"configforge: libconfigforge was built with CF_{_limit.upper()}_MAX {_theirs}; "
            f"this binding expects {_ours}"
        )

# ctypes lets go of the GIL for every call, so two Python threads do reach
# the library at once; a single-threaded build has no atomics to take that.
if lib.cf_has_feature(b"single-threaded"):
    raise ImportError(
        "configforge: libconfigforge was built CF_SINGLE_THREADED, and Python "
        "threads call it at the same time"
    )


def new_error() -> cf_error:
    e = cf_error()
    e.size = ctypes.sizeof(cf_error)
    return e


def fingerprint_text(fp: int) -> str:
    """A fingerprint as reports and logs write it: cf_fingerprint_format."""
    return f"fnv1a:{fp:016x}"


def text(s: str) -> bytes:
    """A C text. It ends at its first NUL, so a str that holds one is refused
    here and never cut short."""
    if "\0" in s:
        raise ValueError("a text holds a NUL character")
    return s.encode("utf-8")


def encode(s: str | None) -> bytes | None:
    return None if s is None else text(s)


def decode(b: bytes | None) -> str:
    return "" if not b else b.decode("utf-8", "replace")


def error_text(p: int | None) -> str:
    """One of a cf_error's texts: its pointer, NULL or "" when unset."""
    return "" if not p else decode(ctypes.string_at(p))


def render(call) -> str:
    """A text the C side writes into a buffer it measures first."""
    n = call(None, 0)
    if n == 0:
        return ""
    buf = ctypes.create_string_buffer(n + 1)
    call(buf, n + 1)
    return buf.raw[:n].decode("utf-8", "replace")
