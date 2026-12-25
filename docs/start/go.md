# Start here: Go

Five minutes, from the build to a value and the reason it has that value.
Everything here runs: the code is `examples/go/start.go`.

## 1. Get it

The package compiles the library's C sources with cgo, so it needs a C
compiler and Python 3, not CMake. In a checkout of ConfigForge, write the
sources once: `python3 scripts/generate/amalgamate.py . bindings/go/native`,
then `python3 bindings/go/stamp.py`. In your module, point at it:
`go mod edit -replace github.com/develooper1994/configforge/bindings/go=<checkout>/bindings/go`.

Other ways in: [Guide, the Go section](../Guide.md#go).

## 2. A contract

The key `server.port`: an integer, 8080 unless something says otherwise,
and nothing outside 1 to 65535. `App` with the program's name reads
its command line and its environment (`START_` and the key, a dot as a
double underscore).

<!-- from examples/go/start.go start:2 -->
```go
builder := configforge.App("start", os.Args).DefineInt("server.port", 8080, 1, 65535)
```

## 3. Read a value

`Create` is the one place anything can fail: a value out of range, a key
the contract does not have. After it, a read of a key with a default
cannot.

<!-- from examples/go/start.go start:3 -->
```go
cfg, err := builder.Create()
if err != nil {
	fmt.Fprintln(os.Stderr, err)
	os.Exit(1)
}
defer cfg.Close()
fmt.Printf("server.port = %d\n", configforge.GetOr[int64](cfg, "server.port", 0))
```

Run with no arguments, it prints `server.port = 8080`.

## 4. Override it

In `examples/go`, run `go run . --server.port=7000`.

The command line wins over the environment and the default;
`START_SERVER__PORT=9090` does the same from the environment, and
`--server.port=99999` is refused by `Create`, with the range in the
message.

## 5. Ask why

<!-- from examples/go/start.go start:5 -->
```go
why, err := cfg.Explain("server.port")
if err == nil {
	fmt.Print(why)
}
```

The example prints the value and every source that had one:

<!-- output examples/go/start.go -->
```text
server.port = 7000
server.port = 7000  (int)
  cli         7000                  selected   argv[1]
  default     8080                  shadowed
  env         not present
```

## 6. Where next

- [A struct as the contract](../Guide.md#go): one call fills the
  program's own struct.
- [Asking why](../Guide.md#5-asking-why): explain for every key, and what
  a report holds.
- [Errors](../Guide.md#7-errors): what the person running your program
  sees for each mistake.
