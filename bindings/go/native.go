// The C side: the library's amalgamation, compiled into the package by
// cgo (D-171). native/ is not committed; go generate writes it from the
// sources two directories up, as the Rust crate builds from them.

package configforge

//go:generate python3 ../../scripts/generate/amalgamate.py ../.. native
//go:generate python3 stamp.py

// #cgo CFLAGS: -I${SRCDIR}/native
// #cgo windows LDFLAGS: -lws2_32
// #include <stdlib.h>
// #include <configforge/configforge.h>
import "C"
