# Start here: C++

Five minutes, from the build to a value and the reason it has that value.
Everything here runs: the code is `examples/cpp/start.cpp`.

## 1. Get it

The same library and the same CMake target as C:

```cmake
add_subdirectory(third_party/configforge)
target_link_libraries(app PRIVATE ConfigForge::configforge)
```

Then `#include <configforge/configforge.hpp>`, one header from C++98 on.
Other ways in: [Guide, section 1](../Guide.md#1-getting-it-into-a-build).

## 2. A contract

The key `server.port`: an integer, 8080 unless something says otherwise,
and nothing outside 1 to 65535. `cf::Builder` with the program's name and command line also reads the
environment (`START_` and the key, a dot as a double underscore).

<!-- from examples/cpp/start.cpp start:2 -->
```cpp
cf::Config cfg = cf::Builder("start", argc, argv)
                     .defineInt("server.port", 8080, 1, 65535)
                     .create();
```

## 3. Read a value

`create()` is the one place anything can fail: a value out of range, a
key the contract does not have. A `Config` that failed is false and holds
the error; after that, a read cannot fail.

<!-- from examples/cpp/start.cpp start:3 -->
```cpp
if (!cfg) {
    std::fprintf(stderr, "%s\n", cfg.error().message());
    return 1;
}
std::printf("server.port = %d\n", cfg.get<int>("server.port", 0));
```

Run with no arguments, it prints `server.port = 8080`.

## 4. Override it

```sh
./start_cpp --server.port=7000
```

The command line wins over the environment and the default;
`START_SERVER__PORT=9090` does the same from the environment, and
`--server.port=99999` is refused at `create()`, with the range in the
message.

## 5. Ask why

<!-- from examples/cpp/start.cpp start:5 -->
```cpp
std::fputs(cfg.explain("server.port").c_str(), stdout);
```

What `./start_cpp --server.port=7000` prints, the value and every source
that had one:

<!-- output examples/cpp/start.cpp -->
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
