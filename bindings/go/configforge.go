// Package configforge is ConfigForge for Go: configuration whose every
// value can say why it is what it is. It is the C library compiled into
// the package by cgo (D-171), so a Go program gets the C library's answers
// and its refusals unchanged; the surface is the Python binding's builder
// and configuration, and no more.
//
//	cfg, err := configforge.App("myapp", os.Args).
//		DefineInt("server.port", 8080, 1, 65535).
//		Create()
//	if err != nil { ... }
//	defer cfg.Close()
//	port, _ := cfg.Int("server.port")
//	why, _ := cfg.Explain("server.port")
package configforge

// #include <stdlib.h>
// #include <configforge/configforge.h>
// cf_builder* cfgo_app_utf8(const char*, int, char**, char**);
//
// /* cgo cannot index a C array of pointers; these two write one. */
// static char** cfgo_argv(size_t n) { return (char**)calloc(n + 1, sizeof(char*)); }
// static void cfgo_argv_set(char** a, size_t i, char* s) { a[i] = s; }
// static cf_pair* cfgo_pairs(size_t n) { return (cf_pair*)calloc(n + 1, sizeof(cf_pair)); }
// static void cfgo_pair_set(cf_pair* p, size_t i, char* k, char* v) {
//     p[i].key = k;
//     p[i].value = v;
// }
// static void cfgo_file_options(cf_file_source_options* o) { cf_file_source_options_init(o); }
// /* By value: Go's pointer rules let no Go memory with C pointers in it be passed. */
// static void cfgo_file_with(cf_builder* b, const char* name, int rank, const char* path,
//                            cf_file_source_options o) {
//     (void)cf_builder_file_with(b, name, rank, path, &o);
// }
// static void cfgo_file_by(cf_builder* b, const char* name, int rank, const char* key,
//                          const char* pattern, cf_file_source_options o) {
//     (void)cf_builder_file_by(b, name, rank, key, pattern, &o);
// }
// static cf_error* cfgo_error(void) {
//     cf_error* e = (cf_error*)calloc(1, sizeof(cf_error));
//     if (e != NULL) e->size = sizeof(cf_error);
//     return e;
// }
import "C"

import (
	"fmt"
	"os"
	"runtime"
	"strconv"
	"strings"
	"sync"
	"unsafe"
)

// Source ranks, equal to the C library's CF_RANK_*: a lower rank wins.
const (
	RankOverride = int(C.CF_RANK_OVERRIDE)
	RankCli      = int(C.CF_RANK_CLI)
	RankEnv      = int(C.CF_RANK_ENV)
	RankUserFile = int(C.CF_RANK_USER_FILE)
	RankSysFile  = int(C.CF_RANK_SYS_FILE)
	RankDefault  = int(C.CF_RANK_DEFAULT)
)

// Definition flags, equal to the C library's.
const (
	Required   = uint(C.CF_REQUIRED)
	Sensitive  = uint(C.CF_SENSITIVE)
	Deprecated = uint(C.CF_DEPRECATED)
	Transient  = uint(C.CF_TRANSIENT)
	Restart    = uint(C.CF_RESTART)
	Unique     = uint(C.CF_UNIQUE)
	// A relative path in a file is relative to that file.
	FileRelative = uint(C.CF_FILE_RELATIVE)
	// Each time an int's option stands on the command line adds one: -vvv is 3.
	Counted = uint(C.CF_COUNTED)
	// A text with allowed values: the program's command, the first argument
	// without a dash. The table of its name has its keys.
	Command = uint(C.CF_COMMAND)
	// Hidden is a key that no usage, sample or completion offers.
	Hidden = uint(C.CF_HIDDEN)
	// A document may have a null here, which says nothing: the sources below and the default count.
	Nullable = uint(C.CF_NULLABLE)
	// NotSecret is a key whose name says that it is a secret, and it is none.
	NotSecret = uint(C.CF_NOT_SECRET)
)

// What a configuration does with a key no definition names.
type UnknownPolicy int

const (
	UnknownIgnore = UnknownPolicy(C.CF_UNKNOWN_IGNORE)
	UnknownWarn   = UnknownPolicy(C.CF_UNKNOWN_WARN)
	UnknownReject = UnknownPolicy(C.CF_UNKNOWN_REJECT)
)

// A FileOption changes how File reads its file.
type FileOption uint

// Optional: a missing file is no error (CF_OPTIONAL). An unreadable one
// still is.
const Optional = FileOption(C.CF_OPTIONAL)

// TrustedDir is for SearchUp: a file that somebody else could have put there is
// refused, where the platform can say.
const TrustedDir = FileOption(C.CF_TRUSTED_DIR)

// Stream: a large file is read a window at a time and not whole (CF_STREAM).
const Stream = FileOption(C.CF_STREAM)

// FoldNames: the names in the file are made into keys, Label into label and
// "creation date" into creation_date; two that are one key are refused
// (CF_FOLD_NAMES).
const FoldNames = FileOption(C.CF_FOLD_NAMES)

// What a file is compressed with, when its name and its bytes are not to say:
// nothing (compressed bytes are refused), gzip or zstd. One of the three.
const (
	CompressedNone = FileOption(C.CF_COMPRESSED_NONE)
	CompressedGzip = FileOption(C.CF_COMPRESSED_GZIP)
	CompressedZstd = FileOption(C.CF_COMPRESSED_ZSTD)
)

// Error is the C library's one error, with the key and the source. Its
// Error() is the message a person reads.
type Error struct {
	Code    int    // the cf_code, nonzero; -1 for the binding's own two
	Name    string // the code's name: "validate", "source", ...
	Key     string
	Source  string // at most 63 bytes of it; Message has it whole
	Message string
	Reason  string // the refusal's reason ("syntax", ...), "" when unset
	Line    int    // 0 when unknown
	Col     int
	absent  bool // a read of a key that has no value
}

func (e *Error) Error() string { return e.Message }

// ErrClosed is returned by every method of a Config after Close.
var ErrClosed = &Error{Code: -1, Name: "closed", Message: "configuration is closed"}

func goText(p *C.char) string {
	if p == nil {
		return ""
	}
	return C.GoString(p)
}

// fromCError copies a C error into an *Error and clears the C one.
func fromCError(e *C.cf_error) error {
	if e == nil {
		return &Error{Code: int(C.CF_E_MEMORY), Name: "memory", Message: "no room for an error"}
	}
	r := &Error{
		Code:    int(e.code),
		Name:    goText(C.cf_code_name(C.cf_code(e.code))),
		Key:     goText(e.key),
		Source:  goText(e.source),
		Message: goText(e.message),
		Line:    int(e.where.line),
		Col:     int(e.where.col),
	}
	if e.reason != 0 {
		r.Reason = goText(C.cf_reason_name(e.reason))
	}
	C.cf_error_clear(e)
	return r
}

// pins: C memory a builder hands to C, freed with the configuration.
type pins []unsafe.Pointer

func (p *pins) text(s string) *C.char {
	c := C.CString(s)
	*p = append(*p, unsafe.Pointer(c))
	return c
}

func (p *pins) argv(items []string) **C.char {
	a := C.cfgo_argv(C.size_t(len(items)))
	*p = append(*p, unsafe.Pointer(a))
	for i, s := range items {
		C.cfgo_argv_set(a, C.size_t(i), p.text(s))
	}
	return a
}

func (p *pins) free() {
	for _, q := range *p {
		decoders.Delete(q)
		C.free(q)
	}
	*p = nil
}

// Builder gathers sources and definitions; Create resolves them once.
// Each method returns the same *Builder; a source the library cannot add
// is held and Create reports it. A Builder is not safe for concurrent use.
type Builder struct {
	b    *C.cf_builder
	keep pins
	err  error // the binding's own first error, reported by Create
	used bool
}

// New is an empty builder.
func New() *Builder {
	return &Builder{b: C.cf_build(nil)}
}

// App is a builder with the supplied command line and a process-environment
// snapshot. argv[0] is the program's name.
func App(name string, argv []string) *Builder {
	b := &Builder{}
	n := b.text(name)
	b.b = C.cfgo_app_utf8(n, C.int(len(argv)), b.argv(argv), b.argv(os.Environ()))
	return b
}

// text is s for C, kept by the builder. A C text ends at its first NUL, so
// a string that holds one is the binding's error "argument": Create reports
// it, and nothing is cut short.
func (b *Builder) text(s string) *C.char {
	b.whole(s)
	return b.keep.text(s)
}

func (b *Builder) whole(s string) {
	if strings.IndexByte(s, 0) >= 0 && b.err == nil {
		b.err = &Error{Code: -1, Name: "argument", Message: "a text holds a NUL character"}
	}
}

func (b *Builder) argv(items []string) **C.char {
	for _, s := range items {
		b.whole(s)
	}
	return b.keep.argv(items)
}

func (b *Builder) live() *C.cf_builder {
	if b.used || b.err != nil {
		return nil
	}
	return b.b
}

// Cli is a command line: --key=value arguments, argv[0] skipped.
func (b *Builder) Cli(name string, rank int, argv []string) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_cli(h, b.text(name), C.int(rank), C.int(len(argv)), b.argv(argv))
	}
	return b
}

// Env captures the process environment; variables that start with prefix are configuration keys.
func (b *Builder) Env(name string, rank int, prefix string) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_env(h, b.text(name), C.int(rank), b.text(prefix), b.argv(os.Environ()))
	}
	return b
}

// File is a file, its format from its extension or its content.
func (b *Builder) File(name string, rank int, path string, opts ...FileOption) *Builder {
	var flags C.uint
	for _, o := range opts {
		flags |= C.uint(o)
	}
	if h := b.live(); h != nil {
		C.cf_builder_file(h, b.text(name), C.int(rank), b.text(path), nil, flags)
	}
	return b
}

// AppFiles is a program's files from where its platform keeps them, config.toml of
// the system and of the user, and a profile's; one that is not there is no error.
func (b *Builder) AppFiles(name, format string) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_app_files(h, b.text(name), b.text(format))
	}
	return b
}

// FileBy is the file that the value of key chooses: the value goes in the place of the *
// in pattern, "conf/db-*.toml". It is a name of letters, digits, _ and -; with none, no
// file is read. under is as in FilePart, and a name of "" is the key's.
func (b *Builder) FileBy(name string, rank int, key, pattern, under string, opts ...FileOption) *Builder {
	h := b.live()
	if h == nil {
		return b
	}
	var o C.cf_file_source_options
	C.cfgo_file_options(&o)
	for _, f := range opts {
		o.flags |= C.uint(f)
	}
	if under != "" {
		o.under = b.text(under)
	}
	if name == "" {
		name = key
	}
	C.cfgo_file_by(h, b.text(name), C.int(rank), b.text(key), b.text(pattern), o)
	return b
}

// Profiles makes [profile.production], in every file added after it, go over the keys
// beside it when that is the profile. active is its name, "" to find it in the command
// line and the environment as AppFiles does; table is what the table is called, "" for
// profile.
func (b *Builder) Profiles(active, table string) *Builder {
	if h := b.live(); h != nil {
		var name, in *C.char
		if active != "" {
			name = b.text(active)
		}
		if table != "" {
			in = b.text(table)
		}
		C.cf_builder_profiles(h, in, name)
	}
	return b
}

// SearchUp is a file looked for from the directory from, "" for the current one, up
// to the root of its project: the nearest directory with one of files gives it. The
// root has one of roots, nil for ".git"; nothing above it is read, and without one
// only from itself is.
func (b *Builder) SearchUp(name string, rank int, from string, files, roots []string, opts ...FileOption) *Builder {
	h := b.live()
	if h == nil {
		return b
	}
	var flags C.uint
	for _, o := range opts {
		flags |= C.uint(o)
	}
	var start *C.char
	if from != "" {
		start = b.text(from)
	}
	var marks **C.char
	if roots != nil {
		marks = b.argv(roots)
	}
	C.cf_builder_search_up(h, b.text(name), C.int(rank), start, b.argv(files), marks, flags)
	return b
}

// FilePart is the table part of a file, "tool.myapp", as if it were the file,
// with every key of it under the key under; "" for either is none. The names
// outside the part need not be keys, and a file without it has none.
func (b *Builder) FilePart(name string, rank int, path, part, under string, opts ...FileOption) *Builder {
	h := b.live()
	if h == nil {
		return b
	}
	var o C.cf_file_source_options
	C.cfgo_file_options(&o)
	for _, f := range opts {
		o.flags |= C.uint(f)
	}
	if part != "" {
		o.part = b.text(part)
	}
	if under != "" {
		o.under = b.text(under)
	}
	C.cfgo_file_with(h, b.text(name), C.int(rank), b.text(path), o)
	return b
}

// realText is x as the shortest text that reads back as x and still says it
// is a real: 1.0, not 1, which the library would take for an integer.
func realText(x float64) string {
	s := strconv.FormatFloat(x, 'g', -1, 64)
	if !strings.ContainsAny(s, ".eEnN") {
		s += ".0"
	}
	return s
}

// Memory is a source of key and value pairs. A value is a string, a bool,
// an int, an int64 or a float64; any other type is the binding's error
// "argument", reported by Create.
func (b *Builder) Memory(name string, rank int, values map[string]any) *Builder {
	h := b.live()
	if h == nil {
		return b
	}
	texts := make([][2]string, 0, len(values))
	for k, v := range values {
		var s string
		switch x := v.(type) {
		case string:
			s = x
		case bool:
			s = strconv.FormatBool(x)
		case int:
			s = strconv.Itoa(x)
		case int64:
			s = strconv.FormatInt(x, 10)
		case float64:
			s = realText(x)
		default:
			b.err = &Error{Code: -1, Name: "argument", Key: k, Source: name,
				Message: fmt.Sprintf("%s: a value of type %T, which a memory source cannot hold", k, v)}
			return b
		}
		texts = append(texts, [2]string{k, s})
	}
	p := C.cfgo_pairs(C.size_t(len(texts)))
	b.keep = append(b.keep, unsafe.Pointer(p))
	for i, kv := range texts {
		C.cfgo_pair_set(p, C.size_t(i), b.text(kv[0]), b.text(kv[1]))
	}
	C.cf_builder_memory(h, b.text(name), C.int(rank), p, C.size_t(len(texts)))
	return b
}

func cbool(v bool) C.cf_bool {
	if v {
		return C.CF_TRUE
	}
	return C.CF_FALSE
}

func sumFlags(flags []uint) C.uint {
	var f C.uint
	for _, x := range flags {
		f |= C.uint(x)
	}
	return f
}

// DefineBool defines a boolean key and its default.
func (b *Builder) DefineBool(key string, def bool, flags ...uint) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_bool(h, b.text(key), cbool(def), sumFlags(flags))
	}
	return b
}

// DefineInt defines an integer key, its default and its range; min and
// max both 0 is no range.
func (b *Builder) DefineInt(key string, def, min, max int64, flags ...uint) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_int(h, b.text(key), C.cf_i64(def), C.cf_i64(min), C.cf_i64(max),
			sumFlags(flags))
	}
	return b
}

// DefineText defines a text key and its default.
func (b *Builder) DefineText(key, def string, flags ...uint) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_text(h, b.text(key), b.text(def), sumFlags(flags))
	}
	return b
}

// DefineReal defines a real key, its default and its range.
func (b *Builder) DefineReal(key string, def, min, max float64, flags ...uint) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_real(h, b.text(key), C.double(def), C.double(min), C.double(max),
			sumFlags(flags))
	}
	return b
}

// Schema is the contract from a JSON Schema's text; name is where it is
// said to come from in messages.
func (b *Builder) Schema(text, name string) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_schema(h, b.text(text), C.size_t(len(text)), b.text(name))
	}
	return b
}

// SchemaFile is the contract from a JSON Schema file.
func (b *Builder) SchemaFile(path string) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_schema_file(h, b.text(path))
	}
	return b
}

// Alias names one more option that gives key, without its dashes: Alias("port",
// "p") is -p 80 and -p80, and flags of one letter are one word, -xvf. The key is
// defined before.
func (b *Builder) Alias(key, name string) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_alias(h, b.text(key), b.text(name))
	}
	return b
}

// Argument says that the next argument without a dash gives key; a list takes all
// that are left. One more than the program takes is then refused.
func (b *Builder) Argument(key string) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_argument(h, b.text(key))
	}
	return b
}

// Describe says what a table of keys is for, or a command: Describe("server", "Where
// it listens"). The usage has its keys under that line. The keys are defined before.
func (b *Builder) Describe(table, text string) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_describe(h, b.text(table), b.text(text))
	}
	return b
}

// EnvName names an environment variable that also gives key, by its whole name:
// EnvName("server.port", "PORT"). The key is defined before.
func (b *Builder) EnvName(key, name string) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_env_name(h, b.text(key), b.text(name))
	}
	return b
}

// Unknown sets what is done with a key no definition names.
func (b *Builder) Unknown(policy UnknownPolicy) *Builder {
	if h := b.live(); h != nil {
		C.cf_builder_unknown(h, C.cf_unknown_policy(policy))
	}
	return b
}

// DocumentLimits lowers the limits of every document read: levels of nesting,
// the document the first, and bytes of keys and values. 0 keeps the usual one;
// a depth past the library's own is Create's error.
func (b *Builder) DocumentLimits(maxDepth, maxBytes uint) *Builder {
	if h := b.live(); h != nil {
		if C.cf_builder_document_limits(h, C.size_t(maxDepth), C.size_t(maxBytes)) == 0 {
			b.err = pastDepth(maxDepth)
		}
	}
	return b
}

// DocumentWriteDepth is the levels of a document that is written. 0, the
// default, is the number of the readers.
func (b *Builder) DocumentWriteDepth(maxDepth uint) *Builder {
	if h := b.live(); h != nil {
		if C.cf_builder_document_write_depth(h, C.size_t(maxDepth)) == 0 {
			b.err = pastDepth(maxDepth)
		}
	}
	return b
}

// MissingIsError makes it an error of Create that an optional source - by its
// name or its path - is not there, or that no source gives a key. "" is every
// optional source and every key left with no value.
func (b *Builder) MissingIsError(what string) *Builder {
	if h := b.live(); h != nil {
		var w *C.char
		if what != "" {
			w = C.CString(what) // copied by the library
			defer C.free(unsafe.Pointer(w))
		}
		if C.cf_builder_missing(h, w, C.CF_LOG_ERROR) == 0 {
			b.err = &Error{Code: -1, Name: "memory", Message: "no room for the level"}
		}
	}
	return b
}

func pastDepth(n uint) error {
	return &Error{Code: -1, Name: "argument",
		Message: fmt.Sprintf("a depth of %d is past the most the library takes", n)}
}

// Close discards a Builder without resolving it. Calling it more than once
// or after Create is harmless. Do not copy a Builder or share it between threads.
func (b *Builder) Close() {
	if b == nil || b.used {
		return
	}
	b.used = true
	if b.b != nil {
		C.cf_builder_abort(b.b)
		b.b = nil
	}
	b.keep.free()
}

// Create resolves the sources against the definitions: a *Config, or the
// first refusal as an *Error. It consumes the Builder, even on failure.
func (b *Builder) Create() (*Config, error) {
	if b.used {
		return nil, &Error{Code: -1, Name: "argument", Message: "this builder was already consumed"}
	}
	b.used = true
	h := b.b
	b.b = nil
	if h == nil {
		b.keep.free()
		return nil, &Error{Code: int(C.CF_E_MEMORY), Name: "memory", Message: "no room for a builder"}
	}
	if b.err != nil {
		C.cf_builder_abort(h)
		b.keep.free()
		return nil, b.err
	}
	e := C.cfgo_error()
	defer C.free(unsafe.Pointer(e))
	c := C.cf_builder_create(h, e)
	if c == nil {
		b.keep.free()
		return nil, fromCError(e)
	}
	cfg := &Config{c: c, keep: b.keep}
	b.keep = nil
	runtime.SetFinalizer(cfg, (*Config).Close)
	return cfg, nil
}

// Config is a resolved configuration: read, never changed. Its methods
// are safe for concurrent use; Close frees it, and a finalizer frees one
// that was never closed.
type Config struct {
	mu   sync.RWMutex
	c    *C.cf_config
	keep pins
}

// Close frees the configuration. Every method after it returns ErrClosed;
// a second Close does nothing.
func (c *Config) Close() {
	c.mu.Lock()
	defer c.mu.Unlock()
	if c.c != nil {
		C.cf_config_free(c.c)
		c.c = nil
		c.keep.free()
		runtime.SetFinalizer(c, nil)
	}
}

// refused is the error of a typed read the library refused.
func refused(code C.cf_code, key string) error {
	return &Error{
		Code:    int(code),
		Name:    goText(C.cf_code_name(code)),
		Key:     key,
		Message: key + ": " + goText(C.cf_code_description(code)),
		absent:  code == C.CF_E_KEY,
	}
}

// read runs f with the configuration held for reading.
func (c *Config) read(key string, f func(*C.cf_config, *C.char) C.cf_code) error {
	c.mu.RLock()
	defer c.mu.RUnlock()
	if c.c == nil {
		return ErrClosed
	}
	if strings.IndexByte(key, 0) >= 0 {
		return &Error{Code: -1, Name: "argument", Key: key, Message: "a key holds a NUL character"}
	}
	k := C.CString(key)
	defer C.free(unsafe.Pointer(k))
	if code := f(c.c, k); code != C.CF_OK {
		return refused(code, key)
	}
	return nil
}

// Int is an integer key's value.
func (c *Config) Int(key string) (int64, error) {
	var v C.cf_i64
	err := c.read(key, func(h *C.cf_config, k *C.char) C.cf_code { return C.cf_try_int(h, k, &v) })
	return int64(v), err
}

// Bool is a boolean key's value.
func (c *Config) Bool(key string) (bool, error) {
	var v C.cf_bool
	err := c.read(key, func(h *C.cf_config, k *C.char) C.cf_code { return C.cf_try_bool(h, k, &v) })
	return v != 0, err
}

// Real is a real key's value.
func (c *Config) Real(key string) (float64, error) {
	var v C.double
	err := c.read(key, func(h *C.cf_config, k *C.char) C.cf_code { return C.cf_try_real(h, k, &v) })
	return float64(v), err
}

// Text is a key's text, copied into Go.
func (c *Config) Text(key string) (string, error) {
	var s string
	err := c.read(key, func(h *C.cf_config, k *C.char) C.cf_code {
		var p *C.char
		var n C.size_t
		code := C.cf_try_text(h, k, &p, &n)
		if code == C.CF_OK {
			s = C.GoStringN(p, C.int(n))
		}
		return code
	})
	return s, err
}

// Has is whether the key has a value.
func (c *Config) Has(key string) bool {
	found := false
	_ = c.read(key, func(h *C.cf_config, k *C.char) C.cf_code {
		found = C.cf_has(h, k) != 0
		return C.CF_OK
	})
	return found
}

// Usage is the --help text of the program, from its contract; with the prefix of the
// environment's variables, "MYAPP_", each key's variable too, and none with "".
func (c *Config) Usage(program, envPrefix string) (string, error) {
	var s string
	name := C.CString(program)
	defer C.free(unsafe.Pointer(name))
	var prefix *C.char
	if envPrefix != "" {
		prefix = C.CString(envPrefix)
		defer C.free(unsafe.Pointer(prefix))
	}
	err := c.read("", func(h *C.cf_config, _ *C.char) C.cf_code {
		n := C.cf_usage(h, name, prefix, nil, 0)
		buf := (*C.char)(C.malloc(n + 1))
		defer C.free(unsafe.Pointer(buf))
		C.cf_usage(h, name, prefix, buf, n+1)
		s = C.GoStringN(buf, C.int(n))
		return C.CF_OK
	})
	return s, err
}

// Explain is the key's provenance: which source gave its value, where,
// and what it overrode.
func (c *Config) Explain(key string) (string, error) {
	var s string
	err := c.read(key, func(h *C.cf_config, k *C.char) C.cf_code {
		n := C.cf_explain(h, k, nil, 0)
		if n == 0 {
			return C.CF_OK
		}
		buf := (*C.char)(C.malloc(n + 1))
		defer C.free(unsafe.Pointer(buf))
		m := C.cf_explain(h, k, buf, n+1)
		if m > n {
			m = n
		}
		s = C.GoStringN(buf, C.int(m))
		return C.CF_OK
	})
	return s, err
}

// ExplainRevealed is Explain with every secret shown: who reads the text is
// the caller's to answer for.
func (c *Config) ExplainRevealed(key string) (string, error) {
	var s string
	err := c.read(key, func(h *C.cf_config, k *C.char) C.cf_code {
		n := C.cf_explain_revealed(h, k, nil, 0)
		if n == 0 {
			return C.CF_OK
		}
		buf := (*C.char)(C.malloc(n + 1))
		defer C.free(unsafe.Pointer(buf))
		m := C.cf_explain_revealed(h, k, buf, n+1)
		if m > n {
			m = n
		}
		s = C.GoStringN(buf, C.int(m))
		return C.CF_OK
	})
	return s, err
}
