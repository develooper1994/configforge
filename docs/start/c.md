# Start here: C

Five minutes, from the build to a value and the reason it has that value.
Everything here runs: the code is `examples/c/start.c`.

## 1. Get it

Inside your CMake tree (or fetched with `FetchContent`), add ConfigForge
with `add_subdirectory(third_party/configforge)` and link your target with
`target_link_libraries(app PRIVATE ConfigForge::configforge)`.

Then `#include <configforge/configforge.h>`. Other ways in:
[Guide, section 1](../Guide.md#1-getting-it-into-a-build).

## 2. A contract

The key `server.port`: an integer, 8080 unless something says otherwise,
and nothing outside 1 to 65535. The command line is a source that may say
otherwise.

<!-- from examples/c/start.c start:2 -->
```c
cf_builder* b = cf_build(NULL);
if (b == NULL || !cf_builder_int(b, "server.port", 8080, 1, 65535, 0) ||
    !cf_builder_cli(b, "cli", CF_RANK_CLI, argc, argv)) {
    cf_builder_abort(b);
    return 1;
}
```

## 3. Read a value

`cf_builder_create` checks values selected by the sources against the contract.
An out-of-range value fails creation. The CLI source in this example only
consumes flags for declared keys, so `--server.unknown=7` is ignored.
Read the value only after creation succeeds.

<!-- from examples/c/start.c start:3 -->
```c
cfg = cf_builder_create(b, &err);
if (cfg == NULL) {
    fprintf(stderr, "%s\n", err.message);
    return 1;
}
printf("server.port = %d\n", (int)cf_get_int(cfg, "server.port", 0));
```

Run with no arguments, it prints `server.port = 8080`.

## 4. Override it

Run `./start --server.port=7000`. The command line wins over the default; `--server.port=99999` is refused
at `cf_builder_create`, with the range in the message.

## 5. Ask why

<!-- from examples/c/start.c start:5 -->
```c
cf_explain(cfg, "server.port", why, sizeof why);
fputs(why, stdout);
```

What `./start --server.port=7000` prints, the value and every source that
had one:

<!-- output examples/c/start.c -->
```text
server.port = 7000
server.port = 7000  (int)
  cli         7000                  selected   argv[1]
  default     8080                  shadowed
```

## 6. Where next

- [Your own struct](../Guide.md#2-the-first-program), filled from one table in
  one call: `cf_load`.
- [A contract](../Guide.md#3-a-contract): types, ranges, required keys,
  descriptions and `--help`.
- [Asking why](../Guide.md#5-asking-why): explain for every key, and what
  a report holds.
- [Errors](../Guide.md#7-errors): what the person running your program
  sees for each mistake.
