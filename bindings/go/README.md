# ConfigForge for Go

The package `configforge` builds, resolves, reads and explains a
configuration. It is the C library compiled into the package by cgo
(D-171), so a Go program gets the same answers and refusals as C.

The shortest way is a struct and one call:

```go
type Settings struct {
	Token   string        `cf:",secret"` // no default: required
	Port    uint16        `cf:",min=1" default:"8080" doc:"where to listen"`
	Timeout time.Duration `default:"30s"`
	Workers *int          `cf:",min=1,max=64"` // nil when unset
}

var s Settings
if err := configforge.Load(&s, "myapp"); err != nil { // --port=9000, MYAPP_PORT
	log.Fatal(err)
}
```

`go doc configforge.Load` says every tag. With a builder and a
configuration that is kept:

```go
import configforge "github.com/develooper1994/configforge/bindings/go"

cfg, err := configforge.App("myapp", os.Args).
	DefineInt("server.port", 8080, 1, 65535).
	File("app", configforge.RankUserFile, "app.toml", configforge.Optional).
	Env("env", configforge.RankEnv, "MYAPP_").
	Create() // an *configforge.Error names the key and the place
if err != nil {
	log.Fatal(err)
}
defer cfg.Close()

port, _ := cfg.Int("server.port")
why, _ := cfg.Explain("server.port")
```

- **Builder:** `New`, `App`, `Cli`, `Env`, `File`, `Memory`, `DefineBool`,
  `DefineInt`, `DefineText`, `DefineReal`, `Schema`, `SchemaFile`,
  `Unknown`, `DefineStruct`, then `Create`, which spends the builder whatever happens.
- **Config:** `Int`, `Bool`, `Real`, `Text`, `Has`, `Explain`, `Where`, `Fill`,
  `Close`, and the functions `Get[T]` and `GetOr[T]`.
  Safe for concurrent use. After `Close` every method returns `ErrClosed`;
  a finalizer frees a configuration that was never closed.
- **A struct:** `Load`, `LoadFrom`, or `DefineStruct` and `Fill`.
- **Error:** `Code`, `Name`, `Key`, `Source`, `Reason`, `Line`, `Col`,
  and the library's message as `Error()`. The binding adds two of its
  own, with `Code` -1: `ErrClosed`, and `"argument"` for a `Memory` value
  that is not a string, bool, int, int64 or float64, or a struct that cannot be a
  contract. `errors.Is(err, ErrMissing)` is true for a key with no value.

## Building

The package compiles the library's amalgamation, which is not committed:
`go generate` writes it into `native/` from the sources two directories
up, as the Rust crate builds from them. From a checkout:

```sh
cd bindings/go
go generate ./...   # needs Python 3
go test -race ./...
```

A program outside the repository uses the checkout through a `replace`
directive or a `go.work` until the module is published (M-2). cgo needs a
C compiler; on Windows that is MinGW-w64's gcc, not MSVC's cl.

In a CMake build, `-DCF_GO=ON` adds `go.test`, which writes the
amalgamation, checks `gofmt` and `go vet`, and runs `go test` (with
`-race` on Linux and macOS).

`App` uses the supplied UTF-8 arguments on every platform and snapshots the Go
process environment. `Env` snapshots it again when called. Use `defer b.Close()` if a builder may be abandoned before `Create`; closing a consumed builder is safe.
