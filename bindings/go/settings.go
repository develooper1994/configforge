package configforge

// #include <stdlib.h>
// #include <string.h>
// #include <configforge/configforge.h>
//
// static cf_def* cfgo_def(int type, const char* key) {
//     cf_def* d = (cf_def*)calloc(1, sizeof(cf_def));
//     if (d != NULL) cf_def_init(d, (cf_type)type, key);
//     return d;
// }
// static cf_value* cfgo_values(size_t n) { return (cf_value*)calloc(n + 1, sizeof(cf_value)); }
// static cf_value* cfgo_value_at(cf_value* v, size_t i) { return v + i; }
// /* The internal header's, of the library that is in this package. */
// extern const cf_def* cf_defset_find(const cf_defset* ds, const char* key, size_t n);
// static int cfgo_sensitive(const cf_config* c, const char* key) {
//     const cf_def* d = cf_defset_find(cf_defs(c), key, strlen(key));
//     return d != NULL && (d->flags & CF_SENSITIVE) != 0;
// }
// static void cfgo_format(cf_def* d, int f) { d->format = (cf_text_format)f; }
// static void cfgo_allowed(cf_def* d, char** a) { d->allowed = (const char* const*)a; }
import "C"

import (
	"encoding"
	"fmt"
	"math"
	"os"
	"reflect"
	"slices"
	"strconv"
	"strings"
	"sync"
	"time"
	"unicode"
	"unsafe"
)

// ErrMissing is what errors.Is finds in the error of a key that has no
// value: a read of an absent key, and a required one that nothing set.
var ErrMissing = &Error{Code: -1, Name: "missing", Message: "the key has no value"}

// Is makes errors.Is(err, ErrMissing) true for an absent key.
func (e *Error) Is(target error) bool {
	return target == error(ErrMissing) && (e.absent || e.Code == int(C.CF_E_REQUIRED))
}

// Load fills the struct that v points to from the command line
// (--server.port=9000), the environment (MYAPP_SERVER__PORT) and the
// defaults, and refuses a key the struct does not have. The struct is
// written only when every field was read.
//
//	type Settings struct {
//		Token   string        `cf:",secret"` // no default: required
//		Server  Server        // a section: server.port
//		Level   string        `cf:"log_level,oneof=debug|info" default:"info"`
//		Timeout time.Duration `default:"30s"`
//		Workers *int          `cf:",min=1,max=64"` // nil when unset
//	}
//	type Server struct {
//		Port uint16 `cf:"port,min=1" default:"8080" doc:"where to listen"`
//	}
//
//	var s Settings
//	if err := configforge.Load(&s, "myapp"); err != nil { log.Fatal(err) }
//
// A field's key is its name in lower case with an underscore between words
// (ServerPort is server_port), or the first part of its cf tag; "-" leaves
// the field out. After it come min= and max=, oneof=a|b, format= with ipv4,
// ipv6, hostname, uri, uuid, date or date-time for a text, step= for what a
// whole number is a multiple of, unique for a slice with no value twice, secret, restart,
// file-relative for a path that a file gives relative to itself, alias=p for the
// option -p too, counted for an int that -vvv makes 3, argument for the next argument
// without a dash (a slice takes all that are left), command behind oneof= for the
// program's commands, hidden for one that no usage or completion offers,
// and optional for a field that may stay as it is. The default is the
// default tag's, or the value the struct already has when that is not zero;
// a field with neither is required, unless it is a pointer. The doc tag is
// the key's description; a section's stands over its keys in the usage.
//
// A field is a bool, an integer (at least its type's range holds), a float,
// a string, a time.Duration, a type with UnmarshalText - its error is the
// refusal - or a slice of one; a struct is a section, and a slice of structs a
// list of tables ([[server]] in TOML), whose min= and max= are how many there
// may be. Every table has the struct's contract; the tables have no default.
// A map from string, of structs or of values, has the names that the user picks
// ([server.alpha] and [server.beta]); it is empty when there are none.
func Load(v any, name string) error {
	return LoadFrom(v, App(name, os.Args).Unknown(UnknownReject))
}

// LoadFrom is Load from the sources of a Builder, which it consumes.
func LoadFrom(v any, b *Builder) error {
	cfg, err := b.DefineStruct(v).Create()
	if err != nil {
		return err
	}
	defer cfg.Close()
	return cfg.Fill(v)
}

// DefineStruct defines a key for each field of the struct v points to, as
// Load does. With Fill it is Load for a program that keeps its Config.
func (b *Builder) DefineStruct(v any) *Builder {
	return b.DefineStructUnder("", v)
}

// DefineStructUnder is DefineStruct with every key under that one, for a second
// struct of the same type: "cache.a" and "cache.b". FillUnder reads it.
func (b *Builder) DefineStructUnder(key string, v any) *Builder {
	s, err := target(v)
	if err == nil {
		var p *plan
		if p, err = planOf(s.Type(), key); err == nil {
			for i := range p.fields {
				if err = b.defineField(&p.fields[i], s.FieldByIndex(p.fields[i].index)); err != nil {
					break
				}
			}
			if err == nil {
				b.describe(p, "")
			}
		}
	}
	if err != nil && b.err == nil {
		b.err = err
	}
	return b
}

// Fill reads each field of the struct v points to; the struct is as it was
// when one of them is refused.
func (c *Config) Fill(v any) error {
	return c.FillUnder("", v)
}

// FillUnder is Fill for the keys of DefineStructUnder.
func (c *Config) FillUnder(key string, v any) error {
	s, err := target(v)
	if err != nil {
		return err
	}
	p, err := planOf(s.Type(), key)
	if err != nil {
		return err
	}
	made := reflect.New(s.Type()).Elem()
	made.Set(s)
	for i := range p.fields {
		f := &p.fields[i]
		if err := c.fillField(f, made.FieldByIndex(f.index)); err != nil {
			return err
		}
	}
	s.Set(made)
	return nil
}

// Get is a key's value as a T, any type a field of Load's struct can have.
// The error of an absent key is ErrMissing for errors.Is.
//
//	port, err := configforge.Get[int](cfg, "server.port")
func Get[T any](c *Config, key string) (T, error) {
	var v T
	t := reflect.TypeOf(&v).Elem()
	f, err := typeOf(t)
	if err != nil {
		return v, argument(key, err.Error())
	}
	f.key = key
	f.optional = false
	err = c.fillField(&f, reflect.ValueOf(&v).Elem())
	if err != nil {
		var none T
		return none, err
	}
	return v, nil
}

// GetOr is Get, and other when the key has no value or none that is a T.
func GetOr[T any](c *Config, key string, other T) T {
	if v, err := Get[T](c, key); err == nil {
		return v
	}
	return other
}

// Where is where the key's value was set, as messages say it: "app.toml:3:8",
// "MYAPP_PORT"; "" when it has none.
func (c *Config) Where(key string) string {
	place := ""
	_ = c.read(key, func(h *C.cf_config, k *C.char) C.cf_code {
		place = goText(C.cf_where(h, k))
		return C.CF_OK
	})
	return place
}

// ---- a struct's fields, read once a type ----

type kind int

const (
	kindBool kind = iota
	kindInt
	kindUint
	kindReal
	kindText
	kindDuration
	kindMade // a type with UnmarshalText
)

var (
	durationType = reflect.TypeOf(time.Duration(0))
	unmarshaler  = reflect.TypeOf((*encoding.TextUnmarshaler)(nil)).Elem()
)

// field is one key: where it is in the struct, and what its tags say.
type field struct {
	index    []int
	key      string
	kind     kind
	item     reflect.Type // the type behind a pointer, in a slice or in a map
	pointer  bool
	slice    bool
	named    bool // a map, whose names the user picks
	optional bool
	flags    uint
	doc      string
	dflt     *string // the default tag
	min, max string
	oneof    []string
	format   int   // a cf_text_format
	step     int64 // or 0
	aliases  []string
	argument bool
	tables   *plan // of a slice or a map of structs, with keys from the element on
}

// under is a table's field with the key it has in an element of its list.
func (f field) under(list string) *field {
	f.key = list + "." + f.key
	return &f
}

type plan struct {
	fields []field
	told   [][2]string // the sections with a doc tag, and what it says
}

// describe says what the sections of the plan are for; list is what stands before
// the plan's keys, "" or "server.*.".
func (b *Builder) describe(p *plan, list string) {
	for _, t := range p.told {
		if b.err == nil {
			b.Describe(list+t[0], t[1])
		}
	}
}

type planned struct {
	p   *plan
	err error
}

var plans sync.Map // reflect.Type -> planned

func argument(key, why string) error {
	return &Error{Code: -1, Name: "argument", Key: key, Message: key + ": " + why}
}

func target(v any) (reflect.Value, error) {
	p := reflect.ValueOf(v)
	if p.Kind() != reflect.Pointer || p.IsNil() || p.Elem().Kind() != reflect.Struct {
		return p, &Error{Code: -1, Name: "argument",
			Message: fmt.Sprintf("a pointer to a struct is needed, not %T", v)}
	}
	return p.Elem(), nil
}

// planOf is the struct's fields with their keys, under `under` where that is one.
func planOf(t reflect.Type, under string) (*plan, error) {
	p := &plan{}
	if under != "" { // as many as the program names, so not kept
		return p, p.add(t, nil, under+".", nil)
	}
	if got, ok := plans.Load(t); ok {
		r := got.(planned)
		return r.p, r.err
	}
	err := p.add(t, nil, "", nil)
	plans.Store(t, planned{p, err})
	return p, err
}

// typeOf is the field that a value of type t is.
func typeOf(t reflect.Type) (field, error) {
	f := field{item: t}
	if t.Kind() == reflect.Pointer {
		f.pointer, f.optional, f.item = true, true, t.Elem()
	} else if t.Kind() == reflect.Slice && !reflect.PointerTo(t).Implements(unmarshaler) {
		f.slice, f.item = true, t.Elem()
	} else if isMap(t) {
		f.named, f.optional, f.item = true, true, t.Elem()
	}
	switch {
	case f.item == durationType:
		f.kind = kindDuration
	case reflect.PointerTo(f.item).Implements(unmarshaler):
		f.kind = kindMade
	default:
		switch f.item.Kind() {
		case reflect.Bool:
			f.kind = kindBool
		case reflect.Int, reflect.Int8, reflect.Int16, reflect.Int32, reflect.Int64:
			f.kind = kindInt
		case reflect.Uint, reflect.Uint8, reflect.Uint16, reflect.Uint32, reflect.Uint64, reflect.Uintptr:
			f.kind = kindUint
		case reflect.Float32, reflect.Float64:
			f.kind = kindReal
		case reflect.String:
			f.kind = kindText
		default:
			return f, fmt.Errorf("no configuration value is a %s; give it UnmarshalText", t)
		}
	}
	return f, nil
}

// isMap is whether t is a map whose names the user picks.
func isMap(t reflect.Type) bool {
	return t.Kind() == reflect.Map && t.Key().Kind() == reflect.String &&
		!reflect.PointerTo(t).Implements(unmarshaler)
}

func isSection(t reflect.Type) bool {
	return t.Kind() == reflect.Struct && !reflect.PointerTo(t).Implements(unmarshaler)
}

func (p *plan) add(t reflect.Type, index []int, prefix string, within []reflect.Type) error {
	for _, w := range within {
		if w == t {
			return argument(strings.TrimSuffix(prefix, "."), "a struct inside itself")
		}
	}
	within = append(within[:len(within):len(within)], t)
	for i := 0; i < t.NumField(); i++ {
		sf := t.Field(i)
		tag, tagged := sf.Tag.Lookup("cf")
		name, options, _ := strings.Cut(tag, ",")
		if name == "-" && options == "" {
			continue
		}
		if !sf.IsExported() {
			if tagged {
				return argument(prefix+sf.Name, "a field that is not exported cannot be set")
			}
			continue
		}
		if name == "" {
			name = keyName(sf.Name)
		}
		at := append(index[:len(index):len(index)], i)
		if isSection(sf.Type) {
			if options != "" {
				return argument(prefix+name, "a struct is a section and takes a name alone")
			}
			had := len(p.fields)
			if err := p.add(sf.Type, at, prefix+name+".", within); err != nil {
				return err
			}
			if doc := sf.Tag.Get("doc"); doc != "" && len(p.fields) > had {
				p.told = append(p.told, [2]string{prefix + name, doc})
			}
			continue
		}
		if e := sf.Type; e.Kind() == reflect.Slice && isSection(e.Elem()) &&
			!reflect.PointerTo(e).Implements(unmarshaler) {
			f := field{index: at, key: prefix + name, kind: kindInt, item: reflect.TypeOf(int64(0)),
				doc: sf.Tag.Get("doc"), tables: &plan{}}
			if _, ok := sf.Tag.Lookup("default"); ok {
				return argument(f.key, "a list of tables has no default")
			}
			if err := f.option(options); err != nil {
				return err
			}
			if err := f.tables.add(e.Elem(), nil, "", within); err != nil {
				return err
			}
			p.fields = append(p.fields, f)
			continue
		}
		if isMap(sf.Type) && isSection(sf.Type.Elem()) {
			f := field{index: at, key: prefix + name, named: true, tables: &plan{}}
			if _, ok := sf.Tag.Lookup("default"); ok || options != "" {
				return argument(f.key, "a map of structs takes a name alone")
			}
			if err := f.tables.add(sf.Type.Elem(), nil, "", within); err != nil {
				return err
			}
			p.fields = append(p.fields, f)
			if doc := sf.Tag.Get("doc"); doc != "" && len(f.tables.fields) > 0 {
				p.told = append(p.told, [2]string{prefix + name, doc})
			}
			continue
		}
		f, err := typeOf(sf.Type)
		if err != nil {
			return argument(prefix+name, err.Error())
		}
		f.index, f.key, f.doc = at, prefix+name, sf.Tag.Get("doc")
		if d, ok := sf.Tag.Lookup("default"); ok {
			f.dflt = &d
		}
		if err := f.option(options); err != nil {
			return err
		}
		p.fields = append(p.fields, f)
	}
	return nil
}

// textFormats has the names of cf_text_format in its order.
var textFormats = []string{"", "ipv4", "ipv6", "hostname", "uri", "uuid", "date", "date-time"}

func (f *field) option(options string) error {
	if options == "" {
		return nil
	}
	ranged := f.kind == kindInt || f.kind == kindUint || f.kind == kindReal || f.kind == kindDuration
	for _, o := range strings.Split(options, ",") {
		name, value, given := strings.Cut(strings.TrimSpace(o), "=")
		switch {
		case (name == "min" || name == "max") && given && ranged:
			if name == "min" {
				f.min = value
			} else {
				f.max = value
			}
		case name == "oneof" && given && (f.kind == kindText || f.kind == kindMade):
			f.oneof = strings.Split(value, "|")
		case name == "format" && given && (f.kind == kindText || f.kind == kindMade):
			f.format = slices.Index(textFormats, value)
			if f.format <= 0 {
				return argument(f.key, fmt.Sprintf("no format is called %q", value))
			}
		case name == "step" && given && (f.kind == kindInt || f.kind == kindUint):
			n, err := strconv.ParseInt(value, 10, 64)
			if err != nil || n < 1 {
				return argument(f.key, fmt.Sprintf("its step is a number from 1, not %q", value))
			}
			f.step = n
		case name == "unique" && !given && f.slice && f.tables == nil:
			f.flags |= Unique
		case name == "secret" && !given:
			f.flags |= Sensitive
		case name == "alias" && given:
			f.aliases = append(f.aliases, value)
		case name == "argument" && !given:
			f.argument = true
		case name == "counted" && !given && !f.slice && (f.kind == kindInt || f.kind == kindUint):
			f.flags |= Counted
		case name == "command" && !given && !f.slice && len(f.oneof) != 0:
			f.flags |= Command
		case name == "hidden" && !given:
			f.flags |= Hidden
		case name == "restart" && !given:
			f.flags |= Restart
		case name == "file-relative" && !given && (f.kind == kindText || f.kind == kindMade):
			f.flags |= FileRelative
		case name == "optional" && !given:
			f.optional = true
		case name == "min" || name == "max" || name == "oneof" || name == "format" || name == "step" || name == "unique" || name == "file-relative" || name == "counted" || name == "command":
			return argument(f.key, "its type has no "+name)
		default:
			return argument(f.key, fmt.Sprintf("the cf tag has no option %q", o))
		}
	}
	return nil
}

// keyName is a field's name as a key: ServerPort is server_port, and
// HTTPPort http_port.
func keyName(name string) string {
	var b strings.Builder
	r := []rune(name)
	for i, c := range r {
		if unicode.IsUpper(c) && i > 0 && r[i-1] != '_' &&
			(!unicode.IsUpper(r[i-1]) || (i+1 < len(r) && unicode.IsLower(r[i+1]))) {
			b.WriteByte('_')
		}
		b.WriteRune(unicode.ToLower(c))
	}
	return b.String()
}

// ---- the contract ----

// value is one value of the contract, before it is C's.
type value struct {
	b bool
	i int64
	r float64
	s string
}

// milliseconds of a duration, which is what the contract counts in.
func milliseconds(d time.Duration) (int64, error) {
	if d%time.Millisecond != 0 {
		return 0, fmt.Errorf("%s is not a whole number of milliseconds", d)
	}
	return int64(d / time.Millisecond), nil
}

// parse is a tag's text as a value of the field's type.
func (f *field) parse(s string) (v value, err error) {
	switch f.kind {
	case kindBool:
		v.b, err = strconv.ParseBool(s)
	case kindInt, kindUint:
		v.i, err = strconv.ParseInt(s, 0, 64)
	case kindReal:
		v.r, err = strconv.ParseFloat(s, 64)
	case kindDuration:
		var d time.Duration
		if d, err = time.ParseDuration(s); err == nil {
			v.i, err = milliseconds(d)
		}
	case kindMade:
		v.s = s
		err = reflect.New(f.item).Interface().(encoding.TextUnmarshaler).UnmarshalText([]byte(s))
	default:
		v.s = s
	}
	return v, err
}

// of is a value the struct already has.
func (f *field) of(x reflect.Value) (v value, err error) {
	switch f.kind {
	case kindBool:
		v.b = x.Bool()
	case kindInt:
		v.i = x.Int()
	case kindUint:
		if x.Uint() > math.MaxInt64 {
			return v, fmt.Errorf("%d is above the greatest integer there is", x.Uint())
		}
		v.i = int64(x.Uint())
	case kindReal:
		v.r = x.Float()
	case kindDuration:
		v.i, err = milliseconds(time.Duration(x.Int()))
	case kindMade:
		p := reflect.New(f.item)
		p.Elem().Set(x)
		m, ok := p.Interface().(encoding.TextMarshaler)
		if !ok {
			return v, fmt.Errorf("a %s has no MarshalText, so its default is a default tag's", f.item)
		}
		var b []byte
		b, err = m.MarshalText()
		v.s = string(b)
	default:
		v.s = x.String()
	}
	return v, err
}

// defaults are the default tag's values, or the struct's own.
func (f *field) defaults(x reflect.Value) (all []value, given bool, err error) {
	switch {
	case f.dflt != nil && f.slice:
		if *f.dflt == "" {
			return nil, true, nil
		}
		for _, s := range strings.Split(*f.dflt, ",") {
			v, err := f.parse(strings.TrimSpace(s))
			if err != nil {
				return nil, false, err
			}
			all = append(all, v)
		}
		return all, true, nil
	case f.dflt != nil:
		v, err := f.parse(*f.dflt)
		return []value{v}, true, err
	case x.IsZero():
		return nil, false, nil
	case f.slice:
		for i := 0; i < x.Len(); i++ {
			v, err := f.of(x.Index(i))
			if err != nil {
				return nil, false, err
			}
			all = append(all, v)
		}
		return all, true, nil
	case f.pointer:
		x = x.Elem()
	}
	v, err := f.of(x)
	return []value{v}, true, err
}

// ends are the range: the tag's, and at least the type's own.
func (f *field) ends() (lo, hi value, has bool, err error) {
	bits := 64
	switch f.kind {
	case kindInt:
		bits = f.item.Bits()
		lo.i, hi.i, has = -1<<(bits-1), 1<<(bits-1)-1, true
	case kindUint:
		bits = f.item.Bits()
		lo.i, hi.i, has = 0, math.MaxInt64, true
		if bits < 64 {
			hi.i = 1<<bits - 1
		}
	case kindDuration:
		lo.i, hi.i, has = 0, int64(math.MaxInt64/time.Millisecond), true
	case kindReal:
		lo.r, hi.r = math.Inf(-1), math.Inf(1)
	}
	typeLo, typeHi := lo.i, hi.i
	if f.min != "" {
		if lo, err = f.parse(f.min); err != nil {
			return lo, hi, false, fmt.Errorf("min: %w", err)
		}
		has = true
	}
	if f.max != "" {
		if hi, err = f.parse(f.max); err != nil {
			return lo, hi, false, fmt.Errorf("max: %w", err)
		}
		has = true
	}
	if (f.kind == kindInt || f.kind == kindUint) &&
		(lo.i < typeLo || lo.i > typeHi || hi.i < typeLo || hi.i > typeHi) {
		return lo, hi, false, fmt.Errorf("its range is wider than a %s", f.item)
	}
	return lo, hi, has, nil
}

func (f *field) ctype() C.int {
	switch f.kind {
	case kindBool:
		return C.CF_TYPE_BOOL
	case kindInt, kindUint, kindDuration:
		return C.CF_TYPE_INT
	case kindReal:
		return C.CF_TYPE_REAL
	default:
		return C.CF_TYPE_TEXT
	}
}

func (f *field) store(b *Builder, to *C.cf_value, v value) {
	switch f.kind {
	case kindBool:
		C.cf_value_bool(to, cbool(v.b))
	case kindInt, kindUint, kindDuration:
		C.cf_value_int(to, C.cf_i64(v.i))
	case kindReal:
		C.cf_value_real(to, C.double(v.r))
	default:
		C.cf_value_text(to, b.text(v.s), C.size_t(len(v.s)))
	}
}

// defineTables defines the fields of a list's tables, "server.*.port", and its
// length where the field says something of that; or those of a map's,
// "server.<name>.port".
func (b *Builder) defineTables(f *field, x reflect.Value) error {
	each := f.key + ".*"
	if f.named {
		each = f.key + ".<name>"
	} else if x.Len() != 0 {
		return argument(f.key, "a list of tables has no default")
	}
	if f.flags&Sensitive != 0 {
		return argument(f.key, "a list of tables is no secret; its fields are")
	}
	if !f.named && (!f.optional || f.min != "" || f.max != "" || f.doc != "" || f.flags != 0) {
		length := *f
		length.key, length.tables = f.key+".count", nil
		if length.min == "" {
			length.min = "0"
		}
		if err := b.defineField(&length, reflect.Zero(length.item)); err != nil {
			return err
		}
	}
	table := reflect.Zero(x.Type().Elem())
	for i := range f.tables.fields {
		g := &f.tables.fields[i]
		if err := b.defineField(g.under(each), table.FieldByIndex(g.index)); err != nil {
			return err
		}
	}
	b.describe(f.tables, each+".")
	return nil
}

func (b *Builder) defineField(f *field, x reflect.Value) error {
	if f.named && (x.Len() != 0 || f.dflt != nil) {
		return argument(f.key, "a map has no default")
	}
	if f.tables != nil {
		return b.defineTables(f, x)
	}
	h := b.live()
	if h == nil {
		return nil // Create says why
	}
	var all []value
	var given bool
	var err error
	key := f.key
	if f.named {
		key += ".<name>"
	} else if all, given, err = f.defaults(x); err != nil {
		return argument(f.key, "its default: "+err.Error())
	}
	lo, hi, ranged, err := f.ends()
	if err != nil {
		return argument(f.key, err.Error())
	}
	d := C.cfgo_def(f.ctype(), b.text(key))
	if d == nil {
		return &Error{Code: int(C.CF_E_MEMORY), Name: "memory", Message: "no room for a definition"}
	}
	b.keep = append(b.keep, unsafe.Pointer(d))
	d.flags = C.uint(f.flags)
	if !given && !f.optional {
		d.flags |= C.CF_REQUIRED
	}
	if f.doc != "" {
		d.description = b.text(f.doc)
	}
	if f.kind == kindDuration {
		d.unit = C.cf_unit_duration_get()
	}
	if ranged {
		d.has_range = C.CF_TRUE
		d.imin, d.imax = C.cf_i64(lo.i), C.cf_i64(hi.i)
		d.rmin, d.rmax = C.double(lo.r), C.double(hi.r)
	}
	if f.oneof != nil {
		C.cfgo_allowed(d, b.argv(f.oneof))
	}
	C.cfgo_format(d, C.int(f.format))
	d.step = C.cf_i64(f.step)
	switch {
	case f.slice:
		d.list_mode = C.CF_LIST_REPLACE
		d.list_separator = ','
		d.has_default = cbool(given)
		if len(all) > 0 {
			list := C.cfgo_values(C.size_t(len(all)))
			b.keep = append(b.keep, unsafe.Pointer(list))
			for i, v := range all {
				f.store(b, C.cfgo_value_at(list, C.size_t(i)), v)
			}
			d.list_defaults = list
			d.list_default_count = C.size_t(len(all))
		}
	case given:
		d.has_default = C.CF_TRUE
		f.store(b, &d.default_value, all[0])
	}
	if b.err == nil {
		C.cf_builder_define(h, d)
		for _, name := range f.aliases {
			b.Alias(f.key, name)
		}
		if f.argument {
			b.Argument(f.key)
		}
	}
	return nil
}

// ---- reading ----

// refuse is the error of a value the contract took and the type does not;
// a secret's says nothing of the value, and Get has only the contract to ask
// whether it is one.
func (c *Config) refuse(f *field, key string, why string) error {
	secret := f.flags&Sensitive != 0
	_ = c.read(key, func(h *C.cf_config, k *C.char) C.cf_code {
		secret = secret || C.cfgo_sensitive(h, k) != 0
		return C.CF_OK
	})
	if secret {
		why = "the value is not of its type"
	}
	place := c.Where(key)
	message := key + ": " + why
	if place != "" {
		message = place + ": " + message
	}
	return &Error{Code: int(C.CF_E_CONVERT), Name: goText(C.cf_code_name(C.CF_E_CONVERT)),
		Key: key, Source: place, Message: message}
}

func (c *Config) one(f *field, key string, to reflect.Value) error {
	switch f.kind {
	case kindBool:
		v, err := c.Bool(key)
		if err != nil {
			return err
		}
		to.SetBool(v)
	case kindInt, kindUint, kindDuration:
		v, err := c.Int(key)
		if err != nil {
			return err
		}
		switch {
		case f.kind == kindDuration:
			if v > int64(math.MaxInt64/time.Millisecond) || v < int64(math.MinInt64/time.Millisecond) {
				return c.refuse(f, key, "the duration is too long for a time.Duration")
			}
			to.SetInt(v * int64(time.Millisecond))
		case f.kind == kindInt && !to.OverflowInt(v):
			to.SetInt(v)
		case f.kind == kindUint && v >= 0 && !to.OverflowUint(uint64(v)):
			to.SetUint(uint64(v))
		default:
			return c.refuse(f, key, fmt.Sprintf("the value is outside a %s's range", f.item))
		}
	case kindReal:
		v, err := c.Real(key)
		if err != nil {
			return err
		}
		if to.OverflowFloat(v) {
			return c.refuse(f, key, fmt.Sprintf("the value is outside a %s's range", f.item))
		}
		to.SetFloat(v)
	default:
		v, err := c.Text(key)
		if err != nil {
			return err
		}
		if f.kind == kindText {
			to.SetString(v)
			return nil
		}
		if err := to.Addr().Interface().(encoding.TextUnmarshaler).UnmarshalText([]byte(v)); err != nil {
			return c.refuse(f, key, err.Error())
		}
	}
	return nil
}

// table is a new struct from the fields under `at`.
func (c *Config) table(f *field, at string, t reflect.Type) (reflect.Value, error) {
	table := reflect.New(t).Elem()
	for j := range f.tables.fields {
		g := &f.tables.fields[j]
		if err := c.fillField(g.under(at), table.FieldByIndex(g.index)); err != nil {
			return table, err
		}
	}
	return table, nil
}

// names are those that the user picked under a map's key, in order.
func (c *Config) names(key string) (all []string, err error) {
	err = c.read(key, func(h *C.cf_config, k *C.char) C.cf_code {
		var it C.cf_iter
		C.cf_iter_children(&it, h, k)
		for C.cf_iter_next(&it) != C.CF_FALSE {
			all = append(all, C.GoStringN(it.name, C.int(it.namelen)))
		}
		return C.CF_OK
	})
	return all, err
}

func (c *Config) fillMap(f *field, to reflect.Value) error {
	names, err := c.names(f.key)
	if err != nil {
		return err
	}
	if len(names) == 0 && f.index == nil {
		return refused(C.CF_E_KEY, f.key) // Get, not a struct
	}
	all := reflect.MakeMapWithSize(to.Type(), len(names))
	for _, name := range names {
		at := f.key + "." + name
		item := reflect.New(to.Type().Elem()).Elem()
		if f.tables != nil {
			item, err = c.table(f, at, to.Type().Elem())
		} else {
			err = c.one(f, at, item)
		}
		if err != nil {
			return err
		}
		all.SetMapIndex(reflect.ValueOf(name).Convert(to.Type().Key()), item)
	}
	to.Set(all)
	return nil
}

func (c *Config) fillTables(f *field, to reflect.Value) error {
	if !c.Has(f.key + ".count") {
		return nil
	}
	n, err := c.Int(f.key + ".count")
	if err != nil {
		return err
	}
	all := reflect.MakeSlice(to.Type(), 0, 0)
	for i := int64(0); i < n; i++ {
		table, err := c.table(f, f.key+"."+strconv.FormatInt(i, 10), to.Type().Elem())
		if err != nil {
			return err
		}
		all = reflect.Append(all, table)
	}
	to.Set(all)
	return nil
}

func (c *Config) fillField(f *field, to reflect.Value) error {
	if f.named {
		return c.fillMap(f, to)
	}
	if f.tables != nil {
		return c.fillTables(f, to)
	}
	if f.slice {
		if !c.Has(f.key + ".count") {
			if f.index == nil {
				return refused(C.CF_E_KEY, f.key) // Get, not a struct
			}
			to.Set(reflect.MakeSlice(to.Type(), 0, 0))
			return nil
		}
		n, err := c.Int(f.key + ".count")
		if err != nil {
			return err
		}
		if n < 0 || n > math.MaxInt32 {
			return c.refuse(f, f.key+".count", "no list has that many")
		}
		all := reflect.MakeSlice(to.Type(), 0, 0)
		for i := int64(0); i < n; i++ {
			item := reflect.New(f.item).Elem()
			if err := c.one(f, f.key+"."+strconv.FormatInt(i, 10), item); err != nil {
				return err
			}
			all = reflect.Append(all, item)
		}
		to.Set(all)
		return nil
	}
	if f.optional && !c.Has(f.key) {
		return nil
	}
	if f.pointer {
		p := reflect.New(f.item)
		if err := c.one(f, f.key, p.Elem()); err != nil {
			return err
		}
		to.Set(p)
		return nil
	}
	item := reflect.New(f.item).Elem()
	if err := c.one(f, f.key, item); err != nil {
		return err
	}
	to.Set(item)
	return nil
}
