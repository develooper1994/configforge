package configforge

// #include <stdlib.h>
// #include <string.h>
// #include <configforge/configforge.h>
// extern int cfgoDecode(char*, size_t, char*, size_t, size_t*, void*, char*, size_t);
import "C"

import (
	"sync"
	"unsafe"
)

// decoders has the functions that Decoder was given, each by the address of a byte
// that is freed with its configuration.
var decoders sync.Map

// Decoder makes ${name::text} in a value what decode makes of the text: a file that
// anybody may read then has one secret in it, and the key to it is the program's. The
// key of such a value must be Sensitive. What an error says is shown, so it must have
// nothing of the text in it.
func (b *Builder) Decoder(name string, decode func(text string) (string, error)) *Builder {
	return b.decoder(name, decode, 0)
}

// PlainDecoder is Decoder for texts that are no secret: any key may have one.
func (b *Builder) PlainDecoder(name string, decode func(text string) (string, error)) *Builder {
	return b.decoder(name, decode, C.CF_DECODES_PLAIN)
}

func (b *Builder) decoder(name string, decode func(string) (string, error), flags C.uint) *Builder {
	h := b.live()
	if h == nil {
		return b
	}
	var fn C.cf_decode_fn
	at := unsafe.Pointer(b.text(""))
	if decode != nil {
		decoders.Store(at, decode)
		fn = C.cf_decode_fn(C.cfgoDecode)
	}
	C.cf_builder_decoder(h, b.text(name), fn, at, flags)
	return b
}

//export cfgoDecode
func cfgoDecode(text *C.char, n C.size_t, out *C.char, room C.size_t, need *C.size_t, user unsafe.Pointer, why *C.char, whyRoom C.size_t) (ok C.int) {
	defer func() {
		// A panic must not unwind into C, and what it says may have the text in it.
		if recover() != nil {
			say(why, whyRoom, "its decoder panicked")
			ok = 0
		}
	}()
	fn, _ := decoders.Load(user)
	made, err := fn.(func(string) (string, error))(string(unsafe.Slice((*byte)(unsafe.Pointer(text)), int(n))))
	if err != nil {
		say(why, whyRoom, err.Error())
		return 0
	}
	*need = C.size_t(len(made))
	if len(made) <= int(room) {
		copy(unsafe.Slice((*byte)(unsafe.Pointer(out)), int(room)), made)
	}
	return 1
}

// say writes a reason, cut to its room, and a NUL.
func say(why *C.char, room C.size_t, text string) {
	to := unsafe.Slice((*byte)(unsafe.Pointer(why)), int(room))
	to[copy(to[:len(to)-1], text)] = 0
}
