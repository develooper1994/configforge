// start.go - docs/start/go.md: from the build to Explain (D-160).
//
//	go run .                     server.port = 8080, the default
//	go run . --server.port=7000  the command line overrides it
package main

import (
	"fmt"
	"os"

	configforge "github.com/develooper1994/configforge/bindings/go"
)

func main() {
	// start:2
	builder := configforge.App("start", os.Args).DefineInt("server.port", 8080, 1, 65535)
	// end:2
	// start:3
	cfg, err := builder.Create()
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	defer cfg.Close()
	fmt.Printf("server.port = %d\n", configforge.GetOr[int64](cfg, "server.port", 0))
	// end:3
	// start:5
	why, err := cfg.Explain("server.port")
	if err == nil {
		fmt.Print(why)
	}
	// end:5
}
