package configforge

// #include <stdlib.h>
// #include <configforge/configforge.h>
//
// static cf_error* cfgo_edit_error(void) {
//     cf_error* e = (cf_error*)calloc(1, sizeof(cf_error));
//     if (e != NULL) e->size = sizeof(cf_error);
//     return e;
// }
import "C"

import (
	"fmt"
	"math"
	"reflect"
	"runtime"
	"slices"
	"strconv"
	"strings"
	"unsafe"
)

// Edit is a change to one source that can be written, gathered before anything
// is written:
//
//	e := cfg.Edit("user")
//	e.Set("pool.size", 32).Set("log.level", "debug").Unset("feature.beta")
//	err := e.Commit("admin, 2026-10-30: incident 42")
//
// The first refusal is kept, and Commit returns it. An Edit is used by one
// goroutine; Close drops one that is not committed.
type Edit struct {
	h   *C.cf_edit
	c   *Config
	err error
}

// Overrides is a file that the program writes too, through Edit: the file may be
// missing until the first write. It is the program's own: a write keeps its values
// and not its comments.
func (b *Builder) Overrides(name string, rank int, path string) *Builder {
	if h := b.live(); h != nil {
		n := b.text(name)
		if C.cf_builder_overrides(h, n, C.int(rank), b.text(path)) != C.CF_FALSE {
			C.cf_builder_writable(h, n)
		}
	}
	return b
}

// Edit is a change to `target`, a source by its name. Whether it can and may be
// written is asked by Commit, with the rest.
func (c *Config) Edit(target string) *Edit {
	e := &Edit{c: c}
	if strings.IndexByte(target, 0) >= 0 {
		e.err = argument("", "the name of a source has a NUL character in it")
		return e
	}
	t := C.CString(target)
	defer C.free(unsafe.Pointer(t))
	c.mu.RLock()
	defer c.mu.RUnlock()
	if c.c == nil {
		e.err = ErrClosed
		return e
	}
	why := C.cfgo_edit_error()
	defer C.free(unsafe.Pointer(why))
	if e.h = C.cf_edit_begin(c.c, t, why); e.h == nil {
		e.err = fromCError(why)
	}
	if e.h != nil {
		runtime.SetFinalizer(e, (*Edit).Close)
	}
	return e
}

func (e *Edit) with(key string, set func(h *C.cf_edit, k *C.char)) *Edit {
	if e.err != nil || e.h == nil {
		return e
	}
	if strings.IndexByte(key, 0) >= 0 {
		e.err = argument("", "a key has a NUL character in it")
		return e
	}
	k := C.CString(key)
	defer C.free(unsafe.Pointer(k))
	set(e.h, k)
	return e
}

// Set gives a key a bool, an integer, a float or a string; the contract types a
// string as it types a file's.
func (e *Edit) Set(key string, v any) *Edit {
	x := reflect.ValueOf(v)
	if v == nil {
		return e.refuse(key, "nil is no value; Unset takes a key away")
	}
	f, err := typeOf(x.Type())
	if err != nil || f.slice || f.named || f.pointer {
		return e.refuse(key, fmt.Sprintf("a %T is no value of one key", v))
	}
	return e.put(&f, key, x)
}

func (e *Edit) refuse(key, why string) *Edit {
	if e.err == nil {
		e.err = argument(key, why)
	}
	return e
}

func (e *Edit) put(f *field, key string, x reflect.Value) *Edit {
	v, err := f.of(x)
	if err != nil {
		return e.refuse(key, err.Error())
	}
	return e.with(key, func(h *C.cf_edit, k *C.char) {
		switch f.kind {
		case kindBool:
			C.cf_edit_set_bool(h, k, cbool(v.b))
		case kindInt, kindUint, kindDuration:
			C.cf_edit_set_int(h, k, C.cf_i64(v.i))
		case kindReal:
			C.cf_edit_set_real(h, k, C.double(e.real(key, x, v.r)))
		default:
			if strings.IndexByte(v.s, 0) >= 0 {
				e.refuse(key, "the text has a NUL character in it")
				return
			}
			t := C.CString(v.s)
			defer C.free(unsafe.Pointer(t))
			C.cf_edit_set_text(h, k, t)
		}
	})
}

// real is a float64 as it is; a float32 as the double that the configuration has
// for it, or else by its digits: 0.1 and not 0.100000001490116.
func (e *Edit) real(key string, x reflect.Value, v float64) float64 {
	if x.Kind() != reflect.Float32 || math.IsInf(v, 0) || math.IsNaN(v) {
		return v
	}
	if has, err := e.c.Real(key); err == nil && float32(has) == float32(v) {
		return has
	}
	if short, err := strconv.ParseFloat(strconv.FormatFloat(v, 'g', -1, 32), 64); err == nil {
		return short
	}
	return v
}

// Unset deletes a key from the source, so that the next source down gives it.
func (e *Edit) Unset(key string) *Edit {
	return e.with(key, func(h *C.cf_edit, k *C.char) { C.cf_edit_unset(h, k) })
}

// Len is how many keys the edit changes.
func (e *Edit) Len() int {
	return int(C.cf_edit_count(e.h))
}

// Changes leaves only what changes: what the configuration already says, of the
// keys after the first `first`, goes out of the edit again. A list needs its
// length, "ports.count", beside its elements.
func (e *Edit) Changes(first int) *Edit {
	e.c.mu.RLock() // the texts that the configuration points into are its own
	defer e.c.mu.RUnlock()
	if e.c.c == nil {
		return e.fail(ErrClosed)
	}
	if e.err == nil && e.h != nil && first >= 0 {
		C.cf_edit_changes(e.h, C.size_t(first))
	}
	return e
}

// SetStruct writes the struct back that v points to, one that DefineStruct and
// Fill take: every field whose value is not as the configuration has it. A slice
// goes whole, a nil pointer unsets its key, and a map loses the names that it no
// longer has. A field that did not change keeps the source it has.
//
//	s.Port = 9090
//	err := cfg.Edit("user").SetStruct(&s).Commit("")
func (e *Edit) SetStruct(v any) *Edit {
	return e.SetStructUnder("", v)
}

// SetStructUnder is SetStruct for the keys of DefineStructUnder.
func (e *Edit) SetStructUnder(key string, v any) *Edit {
	s, err := target(v)
	if err != nil {
		return e.fail(err)
	}
	p, err := planOf(s.Type(), key)
	if err != nil {
		return e.fail(err)
	}
	first := e.Len()
	for i := range p.fields {
		e.field(&p.fields[i], s.FieldByIndex(p.fields[i].index))
	}
	return e.Changes(first)
}

func (e *Edit) fail(err error) *Edit {
	if e.err == nil {
		e.err = err
	}
	return e
}

func (e *Edit) table(f *field, at string, x reflect.Value) {
	for i := range f.tables.fields {
		g := &f.tables.fields[i]
		e.field(g.under(at), x.FieldByIndex(g.index))
	}
}

func (e *Edit) field(f *field, x reflect.Value) {
	each := func(at string, item reflect.Value) {
		if f.tables != nil {
			e.table(f, at, item)
		} else {
			e.put(f, at, item)
		}
	}
	switch {
	case f.named:
		e.Unset(f.key) // the names that are no more
		names := x.MapKeys()
		slices.SortFunc(names, func(a, b reflect.Value) int { return strings.Compare(a.String(), b.String()) })
		for _, name := range names {
			if n := name.String(); n == "" || strings.Contains(n, ".") {
				e.refuse(f.key, fmt.Sprintf("%q is no part of a key", n))
				return
			}
			each(f.key+"."+name.String(), x.MapIndex(name))
		}
	case f.slice || f.tables != nil:
		for i := 0; i < x.Len(); i++ {
			each(f.key+"."+strconv.Itoa(i), x.Index(i))
		}
		if f.optional && x.Len() == 0 && !e.c.Has(f.key+".count") {
			e.Unset(f.key) // there was none, and it is read as an empty one; what the edit gave it goes
			return
		}
		e.with(f.key+".count", func(h *C.cf_edit, k *C.char) {
			C.cf_edit_set_int(h, k, C.cf_i64(x.Len()))
		})
	case f.pointer && x.IsNil():
		e.Unset(f.key)
	case f.pointer:
		e.put(f, f.key, x.Elem())
	case f.optional && x.IsZero() && !e.c.Has(f.key):
		e.Unset(f.key) // it was not there; a map's name that has nothing else stays
	default:
		e.put(f, f.key, x)
	}
}

// Commit checks the whole change and writes it, `note` (who, when, why) beside
// each value where the source keeps one; or it writes nothing and says why. The
// edit is spent either way.
func (e *Edit) Commit(note string) error {
	if e.err != nil {
		e.Close()
		return e.err
	}
	if e.h == nil {
		return argument("", "the edit was committed or closed")
	}
	if strings.IndexByte(note, 0) >= 0 {
		return argument("", "the note has a NUL character in it")
	}
	n := C.CString(note)
	defer C.free(unsafe.Pointer(n))
	e.c.mu.RLock()
	defer e.c.mu.RUnlock()
	if e.c.c == nil {
		e.Close()
		return ErrClosed
	}
	why := C.cfgo_edit_error()
	defer C.free(unsafe.Pointer(why))
	h := e.h
	e.h = nil
	runtime.SetFinalizer(e, nil)
	if C.cf_edit_commit(h, n, why) == C.CF_FALSE {
		return fromCError(why)
	}
	return nil
}

// Close drops an edit that was not committed; nothing is written.
func (e *Edit) Close() {
	if e.h != nil {
		C.cf_edit_abort(e.h)
		e.h = nil
		runtime.SetFinalizer(e, nil)
	}
}
