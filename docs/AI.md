# ConfigForge for an AI coding assistant

Read this, not the whole tree. Each block below is cut from a program in
[`examples/ai/`](https://github.com/develooper1994/configforge/tree/main/examples/ai)
(which has the includes, declarations and `main`) that the test suite builds and runs;
`gate.start` fails when a block and its file differ. Input of the recipes that
read `service.toml`: [`data/service.toml`](https://github.com/develooper1994/configforge/blob/main/examples/ai/data/service.toml).

## You want X: call Y, see Z

| You want | Call | See |
| --- | --- | --- |
| settings from command line and environment | `cf_app` | [read](#read) |
| files, types, ranges, required keys | `cf_build`, `cf_builder_read`, `cf_builder_int`, `cf_builder_define` | [contract](#contract) |
| why a key has its value | `cf_explain`, `cf_where` | [explain](#explain) |
| arrays, or keys you do not know in advance | `cf_array_count`, `cf_iter_children`, `cf_iter_keys` | [list](#list) |
| reload a changed file | `cf_changed`, `cf_diff_text` | [reload](#reload) |
| change a user's file, keep comments | `cf_docedit_*` (`cf_docedit.h`) | [edit](#edit) |
| convert JSON, TOML, YAML, CBOR, ... | `cf_dom_read`, `cf_dom_write` (`cf_dom.h`) | [convert](#convert) |
| walk any document | `cf_dom_root`, `cf_dom_first`, `cf_dom_next`, `cf_dom_value` | [API](API.md) |
| save what a user changed | `cf_builder_overrides`, `cf_write` | [save](#save) |
| C++ / Python | `configforge.hpp`, `import configforge` | [C++ and Python](#c-and-python) |
| no program at all | `configforge convert, diff, codec set, redact, query` | [Tools](Tools.md) |
| every function, signature and comment | | [API](API.md) (search it, do not read it whole) |

## Recipes

### read
`cf_app` reads **no file**: command line and environment (`MYAPP_SERVER__PORT`).

<!-- from examples/ai/read.c start:1 -->
```c
cf_error   err = CF_ERROR_INIT;
cf_config* cfg = cf_app("myapp", argc, argv, &err); /* reads no file */

if (cfg == NULL) {
    fprintf(stderr, "%s\n", err.message);
    return 1;
}
printf("port %d\n", (int)cf_get_int(cfg, "server.port", 8080));
printf("host %s\n", cf_get_text(cfg, "server.host", "0.0.0.0"));
cf_config_free(cfg); /* every text cf_get_text gave is gone now */
```
### contract
`cf_builder_create` is the one place a build can fail; reads never do.

<!-- from examples/ai/contract.c start:1 -->
```c
cf_builder_int(b, "server.port", 8080, 1, 65535, CF_REQUIRED);

cf_def_init(&level, CF_TYPE_TEXT, "log.level"); /* sets level.size */
level.allowed = levels;
cf_builder_define(b, &level);

cf_builder_unknown(b, CF_UNKNOWN_REJECT); /* a typo is an error */

cfg = cf_builder_create(b, &err); /* frees b, whatever happens */
if (cfg == NULL) {
    printf("%s | key %s | %s\n", cf_code_name((cf_code)err.code), err.key,
           err.message);
    cf_error_clear(&err); /* frees a long text the error owned */
    return;
}
printf("ok %d\n", (int)cf_get_int(cfg, "server.port", 0));
cf_config_free(cfg);
```
### explain
<!-- from examples/ai/explain.c start:1 -->
```c
cf_builder_read(b, "service.toml", NULL); /* format from the name */
cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
cfg = cf_builder_create(b, &err);
if (cfg == NULL) {
    fprintf(stderr, "%s\n", err.message);
    return 1;
}
cf_explain(cfg, "server.port", text, sizeof text);
fputs(text, stdout);
printf("set at %s\n", cf_where(cfg, "server.port"));
printf("has server.tls: %s\n", cf_has(cfg, "server.tls") ? "yes" : "no");
```
### list
<!-- from examples/ai/list.c start:1 -->
```c
n = cf_array_count(cfg, "server.hosts");
for (i = 0; i < n; ++i) {
    cf_array_key(key, sizeof key, "server.hosts", i);
    printf("host %s\n", cf_get_text(cfg, key, ""));
}

if (cf_iter_children(&it, cfg, "plugins.")) { /* auth, cache */
    while (cf_iter_next(&it)) {
        printf("plugin %.*s\n", (int)it.namelen, it.name);
    }
}
if (cf_iter_keys(&it, cfg, "plugins.")) { /* every key under it */
    while (cf_iter_next(&it)) {
        printf("key %s\n", it.key);
    }
}
cf_config_free(cfg);
```
### reload
A configuration is immutable: build the new one and swap. `load` is your function
that builds. For threads and `cf_live` see [Guide 10](Guide.md#10-changing-saving-reloading).

<!-- from examples/ai/reload.c start:1 -->
```c
if (cf_changed(cfg)) { /* you ask; the library calls nothing back */
    next = load(&err);
    if (next == NULL) {
        fprintf(stderr, "kept the old one: %s\n", err.message);
    } else {
        char changes[512];

        cf_diff_text(cfg, next, changes, sizeof changes);
        fputs(changes, stdout);
        cf_config_free(cfg);
        cfg = next;
    }
}
```
### edit
`e` is `cf_docedit_open("service.toml", NULL, NULL, &err)`; check it for NULL.

<!-- from examples/ai/edit.c start:1 -->
```c
if (!cf_docedit_set_int(e, "server.port", 9100) ||
    !cf_docedit_set_bool(e, "server.tls", CF_TRUE) ||
    !cf_docedit_unset(e, "plugins.cache.size")) {
    cf_docedit_abort(e);
    return 1;
}
if (!cf_docedit_commit(e, &err)) { /* frees e; all or nothing */
    fprintf(stderr, "%s\n", err.message);
    return 1;
}
```
### convert
No contract, no layers. Comments do not survive a conversion; `edit` keeps them.

<!-- from examples/ai/convert.c start:1 -->
```c
cf_blob_mem(&in, toml, strlen(toml), "inline.toml");
dom = cf_dom_read(cf_codec_by_name("toml"), &in, NULL, &err);
if (dom == NULL) {
    fprintf(stderr, "%s\n", err.message);
    return 1;
}
cf_sink_init(&sink, out, sizeof out);
ok = cf_dom_write(dom, cf_codec_by_name("json"), &sink, &err);
cf_dom_free(dom);
if (!ok || cf_sink_overflowed(&sink)) {
    fprintf(stderr, "%s\n", ok ? "out is too small" : err.message);
    return 1;
}
cf_sink_terminate(&sink);
```
### save
<!-- from examples/ai/save.c start:1 -->
```c
cf_builder_overrides(b, "user", CF_RANK_USER_FILE, "user.json");
cf_builder_writable(b, "user"); /* without this cf_write refuses */
```
<!-- from examples/ai/save.c start:2 -->
```c
change.key = "server.port";
change.op  = CF_WRITE_SET;
cf_value_int(&change.value, 9000);
if (!cf_write(cfg, "user", &change, 1, "settings screen", &err)) {
    fprintf(stderr, "%s\n", err.message);
}
cf_config_free(cfg); /* the old snapshot still says 8080 */
```
### C++ and Python
<!-- from examples/ai/typed.cpp start:1 -->
```cpp
cf::Config cfg = cf::Builder("myapp", argc, argv)
                     .defineInt("server.port", 8080, 1, 65535)
                     .create();
if (!cfg) { // no exception: ask the object
    std::fprintf(stderr, "%s\n", cfg.error().message());
    return 1;
}
std::printf("port %d\n", cfg.get<int>("server.port", 0));
std::fputs(cfg.explain("server.port").c_str(), stdout);
```
<!-- from examples/ai/typed.py start:1 -->
```python
builder = cf.Builder.app("myapp").define("server.port", 8080, min=1, max=65535)
try:
    cfg = builder.create()
except cf.Error as e:
    print(e, file=sys.stderr)
    return 1
print("port", cfg["server.port"])
print(cfg.explain("server.port"), end="")
```
## Ownership and lifetime

* `cf_builder_create` consumes the builder, success or not. `cf_builder_abort` is for one you never create.
* `cf_config_free` what you create. Texts from `cf_get_text`, `cf_where` and iterators die with it; copy what you keep.
* A snapshot never changes, so readers need no lock. `cf_derive` makes a changed copy without writing a file.
* `cf_dom_free` frees the tree and its texts. `cf_docedit_commit` and `cf_docedit_abort` free the editor.
* Output buffers are yours. `cf_emit`, `cf_explain`, `cf_diff_text` return the length needed, so call with `NULL, 0` to measure.

## Errors

* `cf_error err = CF_ERROR_INIT;` then read `err.code` (`cf_code_name`), `err.key`, `err.source`, `err.message`.
* Never copy a `cf_error` by assignment (its texts point into itself): `cf_error_copy`. `cf_error_clear` frees a long text.
* A missing key is not an error: `cf_get_*` returns your fallback. Ask `cf_has` when absence matters.
* Without a definition, `--server.port=abc` also gives the fallback, silently. Declare the key.

## Mistakes to avoid

* `--server.port 7000` (a space) works only for a declared key; without one, write `--server.port=7000`.
* `MYAPP_SERVER_PORT` is the key `server_port`; `server.port` is `MYAPP_SERVER__PORT`.
* An unknown key is accepted unless `cf_builder_unknown(b, CF_UNKNOWN_REJECT)`.
* A document's root is a table: `[1, 2]` is refused.
* Options are set when the **library** is built, not in your header: `CF_WITH_SQLITE`, the compressors and `CF_WITH_PATTERN` are off by default. A part that is left out refuses by name; `cf_has_feature` asks.
* `cf_write` refuses a target without `cf_builder_writable`.
* `cf_docedit_*` cannot make an array longer or shorter or set a table; `.env`, HCL, XML and others have no editor ([Tools](Tools.md#editing-a-document)).
* The library is C89: in C89 code, declarations come first and comments are `/* */`.
* A struct with a `size` member is filled by its `_init` function or macro (`cf_def_init`, `CF_ERROR_INIT`, `cf_docedit_options_init`), never `{0}` or by hand.
* `configforge query` is one statement: `SELECT`, or `UPDATE` of a document (a dry run without `--write`); `--source "t=dir/*.yaml#list"` is many files as one table with a column `file`; `JOIN` needs `ON` (no `USING`).

## Build

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
cmake --install build --prefix "$PWD/inst"
export PKG_CONFIG_PATH="$PWD/inst/lib/pkgconfig"
cc  -std=c89  app.c   $(pkg-config --cflags --libs configforge) -o app
c++ -std=c++11 app.cpp $(pkg-config --cflags --libs configforge) -o app
python -m pip install .     # the Python binding, from the repository root
```

In CMake: `find_package(ConfigForge)`, link `ConfigForge::configforge`
(`ConfigForge::configforge_serialize` for `cf_dom.h`, `cf_docedit.h` alone; never
both). No CMake: `python3 scripts/generate/amalgamate.py . out`, then compile
`out/configforge.c` with your program. Options: [Building](Build.md).
