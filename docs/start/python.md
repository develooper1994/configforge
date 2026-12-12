# Start here: Python

Five minutes, from the build to a value and the reason it has that value.
Everything here runs: the code is `examples/python/start.py`.

## 1. Get it

From the repository's root:

```sh
python -m pip install .
```

It builds a wheel with the library inside, so it needs CMake and a C
compiler. Other ways in: [Guide, the Python section](../Guide.md#python).

## 2. A contract

The key `server.port`: an integer, 8080 unless something says otherwise,
and nothing outside 1 to 65535. `Builder.app` with the program's name reads its command line and its
environment (`START_` and the key, a dot as a double underscore).

<!-- from examples/python/start.py start:2 -->
```python
builder = cf.Builder.app("start").define("server.port", 8080, min=1, max=65535)
```

## 3. Read a value

`create()` is the one place anything can fail: a value out of range, a
key the contract does not have. It raises `configforge.Error`; after it,
a read cannot fail.

<!-- from examples/python/start.py start:3 -->
```python
try:
    cfg = builder.create()
except cf.Error as e:
    print(e, file=sys.stderr)
    return 1
print(f"server.port = {cfg['server.port']}")
```

Run with no arguments, it prints `server.port = 8080`.

## 4. Override it

```sh
python start.py --server.port=7000
```

The command line wins over the environment and the default;
`START_SERVER__PORT=9090` does the same from the environment, and
`--server.port=99999` is refused by `create()`, with the range in the
message.

## 5. Ask why

<!-- from examples/python/start.py start:5 -->
```python
print(cfg.explain("server.port"), end="")
```

What `python start.py --server.port=7000` prints, the value and every source
that had one:

<!-- output examples/python/start.py -->
```text
server.port = 7000
server.port = 7000  (int)
  cli         7000                  selected   argv[1]
  default     8080                  shadowed
  env         not present
```

## 6. Where next

- [A contract](../Guide.md#3-a-contract): types, ranges, required keys,
  descriptions and `--help`.
- [Asking why](../Guide.md#5-asking-why): explain for every key, and what
  a report holds.
- [Errors](../Guide.md#7-errors): what the person running your program
  sees for each mistake.
