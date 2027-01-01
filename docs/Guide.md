# Using ConfigForge

A guide from the first line of code to a configuration on a device with
no heap. Every program it quotes is in `examples/` - C in `examples/c`, C++ in
`examples/cpp`, Rust in `examples/rust` - and is built and run
by the test suite, so what you read here is what the library does today.
The reference for each function is [`API.md`](API.md); the reasons are in
[`Decisions.md`](Decisions.md). Every function in `docs/API.md` not marked
Internal is promised for 1.x.

New to the library? Start here: five minutes from the build to a value
and the reason it has that value, in [C](start/c.md),
[C++](start/cpp.md), [Rust](start/rust.md), [Python](start/python.md),
[Go](start/go.md) or [.NET](start/dotnet.md).

1. [Getting it into a build](#1-getting-it-into-a-build)
2. [The first program](#2-the-first-program)
3. [A contract](#3-a-contract)
4. [Sources and precedence](#4-sources-and-precedence)
5. [Asking why](#5-asking-why)
6. [Reading values](#6-reading-values)
7. [Errors](#7-errors)
8. [Formats](#8-formats)
9. [Secrets](#9-secrets)
10. [Changing, saving, reloading](#10-changing-saving-reloading)
11. [The editor, the report and Doctor](#11-the-editor-the-report-and-doctor)
12. [Small targets](#12-small-targets)
13. [C++](#13-c), [Rust](#rust), [Python](#python), [Go](#go) and [.NET](#net)
14. [Threads](#14-threads)
15. [Threads and processes](#15-threads-and-processes)

### The examples, by what they show

Each is a short program with the reasoning in its comments, built in
every build and run by the suite, which checks the lines that show it
does what its comment says. Where there is a `.cpp` beside the `.c`, it
is the same program through the C++ header, checked for the same
lines.

| Example | What it shows | Section |
| ------- | ------------- | ------- |
| `tier0.c`, `tier0.cpp`, `tier0.rs` | the smallest complete program: command line, environment, defaults | 2 |
| `start.c`, `start.cpp`, `start.rs`, `start.py` | [Start here](start/c.md)'s program: a contract, a value, an override, and why it has the value | 2 |
| `tier1.c`, `tier1.cpp` | the same with a contract | 3, 13 |
| `layers.c`, `layers.cpp`, `layers.rs` | six sources at once, and why each value won | 4 |
| `explain_demo.c` | `explain()` on one key | 5 |
| `references.c`, `references.cpp`, `references.rs` | one value made from others, `${key}`, and a cycle refused | 5 |
| `plugins.c` | a strict contract with one prefix handed to plugins, discovered by iteration; lists | 6 |
| `mistakes.c`, `mistakes.cpp`, `mistakes.rs` | what the person running the program sees for each kind of mistake | 7 |
| `directives.c` | a file format of the program's own, `Directive arguments`: typed, refused and explained as any other | 8 |
| `secrets.c` | a password only the environment may set, never printed, never in a report, wiped | 9 |
| `settings.c` | read, explain, set, save, notice the file change | 10 |
| `runtime.c`, `runtime.cpp`, `runtime.rs` | an admin changing a setting in a running service: readers unaffected, the change explained | 10 |
| `threads_requests.c` | take one snapshot per request while another thread reloads | 15 |
| `sighup_reload.c` | request a reload with a signal; perform it in the event loop | 15 |
| `fork_child.c` | fork before starting threads; both processes read the same initial snapshot | 15 |
| `image_child.c` | hand a private binary snapshot of non-secret values to an exec'd child | 15 |
| `reload.c`, `reload.cpp` | watch a file, rebuild, log what changed | 10 |
| `live.c`, `live.cpp`, `live.rs` | a gateway that reloads itself: applied, a port waiting for a restart, an operator's approval, a broken edit refused | 10 |
| `schema.c` | the contract as a JSON Schema for editors | 11 |
| `preflight.c`, `preflight.cpp` | a service that runs Doctor's rules on itself before it serves, and refuses a password typed as a flag | 11 |
| `policy.c`, `policy.cpp` | a Windows editor: the user's Registry settings, the administrator's policy over them, one key only policy may set | 4 |
| `flags.c`, `flags.cpp`, `flags.rs` | feature flags shipped off, a canary drop-in turning some on, an environment kill switch, the flags discovered by iteration | 6 |
| `migration.c`, `migration.cpp` | a key renamed in version 2, and the files written for version 1 still working | 3 |
| `fields.c`, `settings.cpp`, `settings.rs` | the program's own struct, filled in one call | 2, 13 |
| `embedded.c` | a fixed buffer and an image, no heap, still explaining itself | 12 |
| `readme/why.c` | the [README](../README.md#ask-why)'s program: a file, a contract, `--cf.explain` | 5 |
| `ai/*.c`, `ai/*.cpp`, `ai/*.py` | the recipes of [For AI assistants](AI.md) | - |

## 1. Getting it into a build

Pick whichever your project already uses; each one gives you the same
library and the same header, `<configforge/configforge.h>`.

**CMake, from source**, inside your tree or fetched:

```cmake
add_subdirectory(third_party/configforge)            # or FetchContent
target_link_libraries(app PRIVATE ConfigForge::configforge)
```

Your project gets the library alone. The command-line programs are
applications that show what it can do; `-DCF_TOOLS=all` builds them too
([Tools](Tools.md#which-of-them-a-build-has)).

**CMake, installed**: `find_package(ConfigForge REQUIRED)` and the same
target.

**Not CMake**: the install carries a relocatable pkg-config file.

```sh
cc app.c $(pkg-config --cflags --libs configforge)
```

A program that reads and writes documents and has no configuration links
the serialization library alone: `find_package(ConfigForge REQUIRED
COMPONENTS serialize)` and `ConfigForge::configforge_serialize`, or
`pkg-config configforge_serialize`. Never both libraries:
`ConfigForge::configforge` holds every function of the other.

**A package manager**:

```sh
conan create . --build=missing -tf packaging/conan/test_package
vcpkg install configforge --overlay-ports=packaging/vcpkg
```

`packaging/` holds the recipes of Homebrew, Meson, Bazel and conda-forge
too. With Meson, copy `packaging/meson/configforge.wrap` to `subprojects/`
and `packaging/meson/configforge/` to `subprojects/packagefiles/`, and ask
for `dependency('configforge')`.

**A device**: `python3 scripts/release/packaging.py device <dir>` writes the
two files with a device's options in the header: JSON and CBOR, no
operating system, one thread. With `packaging/esp-idf` or
`packaging/platformio` beside them they are a component or a library of
those. In Zephyr this repository is a module: name it in your manifest,
set `CONFIG_CONFIGFORGE=y`, and see `zephyr/sample`. Another format is
`CF_WITH_TOML=1` for the whole program, or `CONFIG_CONFIGFORGE_TOML=y`.

**No build system at all**: `scripts/generate/amalgamate.py` writes
`configforge/configforge.h` and `configforge.c`. Compile the one file
with the rest of your program.

The library is C89 and needs nothing but the C library. It is built and
tested with GCC, Clang and MSVC, against glibc and musl, and compiles
with the Tiny C Compiler and the Portable C Compiler. The build options are in [Building](Build.md#leaving-parts-out), with the
[limits and the stack budget](Build.md#limits-and-the-stack-budget).

## 2. The first program

`examples/c/tier0.c`:

```c
cf_error   err = CF_ERROR_INIT;
cf_config* cfg = cf_app("myapp", argc, argv, &err);
if (cfg == NULL) { fputs(err.message, stderr); return 1; }

port = cf_get_int(cfg, "server.port", 8080);
cf_config_free(cfg);
```

`cf_app` reads the command line and the environment, in that order of
precedence, above the defaults you give at each read:

```sh
MYAPP_SERVER__PORT=9090 ./app            # environment: double underscore is a dot
./app --server.port=7000                 # command line beats environment
./app --server.port 7000                 # the same, once there is a contract (3)
```

**One struct, one call.** A table names a key for each member, and `cf_load`
fills the struct from the same two sources (`examples/c/fields.c`, D-256):

```c
typedef struct settings { char host[64]; unsigned short port; char token[80]; } settings;

static const cf_field fields[] = {
    CF_FIELD_TEXT(settings, host, "server.host", "0.0.0.0"),
    CF_FIELD_UINT(settings, port, "server.port", 8080, 1, 65535),
    CF_FIELD_TEXT_WITH(settings, token, "token", NULL, CF_REQUIRED | CF_SENSITIVE,
                       "The access token")};

settings s;
if (!cf_load("myapp", argc, argv, CF_FIELDS_OF(fields), &s, &err)) {
    fprintf(stderr, "%s\n", err.message);
    return 1;
}
```

There is a macro for a bool, a signed and an unsigned integer of any width, a
duration, a size, a real, a choice (an enum from its names) and a text. A text
lies in the struct's own array, so nothing is left to free, and one that is too
long is refused, never cut. A number outside its member's range is refused with
the key and the place, a range the member cannot hold when the table is defined.
The struct is written only when every member was read.

Two entries say more of the field before them: that it is a list, and that a
function of yours has to take its value (2.8, D-276):

```c
unsigned short ports[8];                                /* in the struct */
unsigned       ports_count;

static const cf_field_rule local = {is_local, NULL};    /* a cf_check_fn, its user */

CF_FIELD_UINT(settings, ports[0], "ports", 0, 1, 65535),        /* in the table */
CF_FIELD_LIST(settings, ports, ports_count),
CF_FIELD_RULE(settings, local),
```

A file gives an array, the environment `MYAPP_PORTS=80,443`, the command line
`--ports=80 --ports=443`. The range, the names and the rule hold for each
element. More elements than the array has are refused, never cut; with no source
the list is empty. With files or other sources, `cf_fields_define` and `cf_fields_read` stand
around a builder of your own. Where nothing may be read at run time, `gen
build` writes such a struct as constants instead.

One table serves two structs of the same type, each under a key of its own (2.9,
D-292):

```c
(void)cf_fields_define_under(b, "cache.a", CF_FIELDS_OF(cache_fields));
(void)cf_fields_define_under(b, "cache.b", CF_FIELDS_OF(cache_fields));
/* ... the configuration c of b ... */
cf_fields_read_under(c, "cache.a", CF_FIELDS_OF(cache_fields), &a, &err);
```

So does the struct of another language, where the two calls take the key as well:

| Language | Defined | Read |
| -------- | ------- | ---- |
| C++ | `cf::Contract<Cache> a("cache.a")`, `b.define(a)` | `a.read(cfg, out, err)` |
| Python | `cf.define(b, Cache, under="cache.a")` | `cf.read(cfg, Cache, under="cache.a")` |
| Rust | `Cache::define_under(b, "cache.a")` | `Cache::read_under(&cfg, "cache.a")` |
| Go | `b.DefineStructUnder("cache.a", &a)` | `cfg.FillUnder("cache.a", &a)` |
| .NET | `b.Define<Cache>("cache.a")` | `cfg.Read<Cache>("cache.a")` |

Keys are lowercase, dotted paths: `server.port`, `upstream.1.host`. A
key is the same key in every source - that is what makes "which source
won" a question with one answer.

## 3. A contract

Tier 0 infers types and accepts anything. A contract - a definition for
each key the program reads - buys typo detection, ranges, permitted
values, required keys and a type that beats inference, and it does not
add a single place where things can fail: everything is checked in
`cf_builder_create`. `examples/c/tier1.c`:

```c
cf_builder* b = cf_app_builder("myapp", argc, argv);

cf_builder_int (b, "server.port", 8080, 1, 65535, 0);
cf_builder_text(b, "server.host", "0.0.0.0", 0);
cf_builder_bool(b, "tls.enabled", CF_FALSE, 0);
cf_builder_unknown(b, CF_UNKNOWN_REJECT);   /* a typo is an error */

cfg = cf_builder_create(b, &err);           /* the one place it can fail */
```

```text
$ ./tier1 --server.port=99999
configuration error (validate): server.port: 99999 is outside 1..65535
$ ./tier1 --server.pot=1
configuration error (key): unknown key 'server.pot'; did you mean 'server.port'?
$ ./tier1 --help
Usage: tier1 [options]

Options:
  --cf.explain <text>
        env MYAPP_CF_EXPLAIN
  -h, --help
        Print this help and exit.
        env MYAPP_HELP
  --log.level <debug|info|warn>
        How much to log.
        default "info"; env MYAPP_LOG_LEVEL
  ...
```

The last of these is `cf_usage` (1.8, experimental): the `--help` text is 
written from the definitions - each key's flags, description, default, range, 
permitted spellings and environment name - so it cannot drift from the 
contract. The program declares a `help` switch and prints it; the test 
`example.tier1.help` runs it.

One call does for every type (D-74), beside the typed ones:
`cf_builder_key` takes the type as a parameter, or `CF_TYPE_NULL` to let
the default's text decide, and C11 adds `CF_DEFINE`, which goes by the
default's C type. C11's `true` and `false` are the ints 1 and 0, so a
bool default is written `(bool)false`, and C11's `CF_DEFINE_INT` and
`CF_DEFINE_TEXT` take a range or length bounds, which the compiler checks
when they are constants (D-75).

```c
cf_builder_key(b, "server.port", CF_TYPE_NULL, "8080", "1", "65535", 0); /* an int */
cf_builder_key(b, "tls.ca", CF_TYPE_TEXT, NULL, NULL, NULL, 0);          /* no default */
CF_DEFINE(b, "server.host", "0.0.0.0");                      /* C11: text */
CF_DEFINE_INT(b, "server.port", 8080, 1, 65535, 0);  /* C11: checked */
```

C++ has `define("server.port", 8080, 1, 65535)`, Python
`define("server.port", 8080, min=1, max=65535)` and Rust
`def("server.port", 8080)`, each taking the type from the default; Python
and Rust pass through `cf_builder_key`, so what it refuses is refused there
too, at `create`.

The flags on a definition: `CF_REQUIRED` (a source must supply it - a
default does not count), `CF_SENSITIVE` (never shown, section 9),
`CF_DEPRECATED`, and `CF_TRANSIENT` for a command such as `--explain`
that must never be saved into a file. For anything the convenience
calls do not cover - a permitted set, a description, a policy saying
which sources may set the key - fill a `cf_def` and pass it to
`cf_builder_define`; `examples/c/tier1.c` does it for `log.level`.

A key that is renamed keeps its old definition, `CF_DEPRECATED`, with
`replaced_by` naming the new key: a value written under the old name
then configures the new one - below the new spelling in the same file,
by ordinary precedence across sources - and `explain()` places it
`app.ini:2:1 (as db.host)`, the line somebody has to update. Doctor's
CFD009 names it too. `examples/c/migration.c`, and its C++ twin.

A key that changes its unit carries the conversion on its old definition:

```c
cf_def_init(&old, CF_TYPE_INT, "database.timeout_s");
old.flags       = CF_DEPRECATED;
old.replaced_by = "database.timeout_ms";
old.migrate     = seconds_to_ms; /* cf_migrate_fn: in, out, user, why, cap */
cf_builder_define(b, &old);
```

The function runs on each value written under the old name, before
precedence chooses, so a value from any source reaches the new key in its
unit, and `explain()` says `(from database.timeout_s, converted)`. It sets
`out` to a value of the new key's type or writes a reason and returns false,
which fails the build with the old key and the line (never the value of a
sensitive key). It must be pure and cheap: it runs again at every create and
every derive. A value that holds a `${reference}` is refused, not passed on
unconverted.

When a deprecated scalar is split, leave its definition in place without
`replaced_by`. Each new scalar definition sets `migrate_from_key` and its
own `migrate_from` function. In the fourth scene of `examples/c/migration.c`,
an old `address = db3.internal:6432` supplies `database.host` and
`database.port` at its original rank; the old setting still reads as
written. A direct setting at a higher rank wins, a failed conversion
rejects the whole build, and split chains are not allowed.

A rule that is neither a range nor a list of values is a function of the
program's own on the definition (D-269):

```c
static cf_bool page_multiple(const cf_value* v, void* user, char* why, size_t cap) {
    (void)user;
    if (v->u.i % 4096 == 0) {
        return CF_TRUE;
    }
    snprintf(why, cap, "%ld is not a multiple of 4096", (long)v->u.i);
    return CF_FALSE;
}

cf_def_init(&d, CF_TYPE_INT, "cache.bytes");
d.check = page_multiple; /* and d.check_user, which it is given */
```

It is asked last, of a value that already has the type, the range and the
length, whichever source has it, and of the default. What it refuses is refused
as an out-of-range value is: with the key and the place, or for the next source
under `CF_INVALID_FALLBACK`. The reason of a `CF_SENSITIVE` key is not shown. It
must be pure and cheap, since every reload asks it again. A rule about two keys
is a relation, or `cf_live_options.check` over the whole.

A prefix you cannot know in advance - a plugin's settings - is exempted
from unknown-key rejection with `cf_builder_open(b, "plugins")`. A builder
holds eight such prefixes unless `cf_builder_limits` (a `cf_limit_options`
with `max_open_prefixes`, 0 for no limit) says otherwise.

A contract that already exists as a JSON Schema - the one an editor
reads, or a service validates the same file against - is read as
definitions instead of written again (D-64):

```c
cf_builder_schema_file(b, "myapp.schema.json");   /* or cf_builder_schema(b, text, n, name) */
```

Each property is a key; its type, range, length, `enum`, `default`,
`deprecated` and `writeOnly` (sensitive) are its definition; `required`
makes it `CF_REQUIRED`, an array of scalars is a list, and
`"additionalProperties": true` opens a prefix. It is the reverse of
`cf_schema` (section 10), and what `cf_schema` writes reads back as the
same contract. A keyword the library cannot enforce - `patternProperties`,
`$anchor`, an `anyOf` of two types and the rest - is refused by name and place,
never dropped. `pattern` is read by a build with `CF_WITH_PATTERN` (below).

A schema that pydantic or schemars 1 wrote is read too (2.8, D-289): `$ref` names a
part of the same document, by `#/$defs/Server` or any other JSON Pointer, and what
stands beside it adds to that part. `anyOf` of something and `null` is that thing,
and may be absent. A part that leads to itself has no end as keys and is refused with
the way it takes, and another document is not opened.

### Steps, and lists without a value twice

A whole number may have to be a multiple of another, and a list to have each value
once (2.8, D-289):

```c
cf_def d;

cf_def_init(&d, CF_TYPE_INT, "disk.blocks");
d.list_mode = CF_LIST_REPLACE;
d.flags     = CF_UNIQUE;          /* 'disk.blocks.2' has the value of 'disk.blocks.0' */
d.step      = 512;                /* 1000 is not a multiple of 512 */
cf_builder_define(b, &d);
```

| | Step | Each value once |
| --- | --- | --- |
| A table of fields | `CF_FIELD_STEP(settings, 512)` behind the field | `CF_UNIQUE` among its flags |
| `CF_FIELDS`, C++ | `cf::step(512)` | `cf::flags(CF_UNIQUE)` |
| Python | `cf.Step(512)` | `cf.Unique` |
| Go | `step=512` | `unique` |
| .NET | `[Step(512)]` | `[Unique]` |
| Rust | `Def::step(512)` | `flag::UNIQUE` |
| JSON Schema | `"multipleOf": 512` | `"uniqueItems": true` |

A step is of whole numbers only, for 0.1 has no exact value as a `double`.

### A text of a format

A definition says what a text has to be, and a value that is not is refused, as
one out of its range is (2.8, D-288):

```c
cf_def d;

cf_def_init(&d, CF_TYPE_TEXT, "upstream");
d.format = CF_FORMAT_URI;
cf_builder_define(b, &d);          /* upstream: not in the format uri */
```

| Format | Is | From |
| --- | --- | --- |
| `ipv4` | `192.0.2.1`, no zero in front of a number | RFC 2673 |
| `ipv6` | `2001:db8::1`, `::ffff:192.0.2.1`; without a zone | RFC 4291 |
| `hostname` | `db.example.org`; no dot at its end, no `_` | RFC 1123 |
| `uri` | `https://example.org/`; with its scheme | RFC 3986 |
| `uuid` | 32 hexadecimal digits in five groups | RFC 4122 |
| `date` | `2026-12-25`, a day that there is | RFC 3339 |
| `date-time` | `2026-12-25T10:00:00Z`, with its offset | RFC 3339 |

It is a check and no conversion: the value stays the text that was written. A list
has it for each element, and references are replaced before the look. In a table of
fields it is `CF_FIELD_FORMAT(settings, CF_FORMAT_URI)` behind the field, in
`CF_FIELDS` `cf::format(CF_FORMAT_URI)`, in Python `Annotated[str,
cf.Format("uri")]`, in Go the tag's `format=uri`, in .NET
`[Format(TextFormat.Uri)]`, in Rust `Def::format(TextFormat::Uri)`, and in a schema
`"format": "uri"`. A schema's format that is none of the seven, or a number's, says
nothing here, as before.

### Rules between keys

A definition speaks of one key. Five rules speak of several, and there is no
expression language behind them (D-211):

```c
static const char* const cert[]  = {"tls.cert", "tls.key"};
static const char* const min[]   = {"pool.min"};
static const char* const other[] = {"db.socket"};

cf_builder_relation(b, CF_REL_IF_EQUALS, "tls.enabled", cert, 2, "true", &err);
cf_builder_relation(b, CF_REL_AT_LEAST, "pool.max", min, 1, NULL, &err);
cf_builder_relation(b, CF_REL_ONE_OF, "db.url", other, 1, NULL, &err);
cf_builder_relation(b, CF_REL_REQUIRES, "tls.key", cert, 1, NULL, &err);
```

The keys are defined first. The rules are checked when the configuration is
made, after every key's own, and the message has both places and no value:
`'pool.max' (app.toml:7:7) must be at least 'pool.min' (site.toml:2:7)`. A key
is *given* when a source sets it: a default does not satisfy
`CF_REL_REQUIRES`, as it does not satisfy `CF_REQUIRED`. It is still a value,
so `CF_REL_AT_LEAST` compares it and `CF_REL_IF_EQUALS` sees it.
`cf_set` and an edit are checked key by key; a rule they break is refused at
the next load.

`CF_REL_AT_MOST_ONE` is `CF_REL_ONE_OF` for keys that may all be absent: a
`password` or a `password_file` or neither.

Keys of a list's tables, or of what a map has under each name, are related within
each table (2.9, D-305): with

```c
static const char* const own[] = {"peers.*.cert"};
cf_builder_relation(b, CF_REL_REQUIRES, "peers.*.key", own, 1, NULL, &err);
```

a file whose second peer has a key and no certificate is refused with `'peers.1.key'
(app.toml:9:7) requires 'peers.1.cert', which no source sets`. All keys of such a rule
are in the same table. A schema says it in the `items` of the list, or in the
`additionalProperties` of the map.

A build with `CF_WITH_PATTERN` (off by default) has a sixth, of one key: its
text matches a regular expression, the schema's `pattern` (D-218):

```c
cf_builder_relation(b, CF_REL_MATCHES, "db.host", NULL, 0, "^[a-z.-]+$", &err);
```

It matches anywhere in the text unless `^` and `$` say otherwise, as JSON
Schema has it. Literals, classes, `.`, `* + ?`, `{m,n}`, `|`, groups, `\d`,
`\w`, `\s` and `\u` are read; a back-reference, look-around, `\b` and `\p` are
refused where the pattern is given, with the column. A match never goes back,
so its time grows with the text times the pattern and no faster, and takes
1,000,000 steps at most, or what `cf_builder_pattern_budget` allows. The
message has the pattern and the place, never the value.

In a JSON Schema the same rules are `dependentRequired`, `if` and `then`,
`oneOf`, `not` of two keys, and one keyword of the library's own, which other validators ignore:

```json
"allOf": [
  {"if": {"properties": {"tls": {"properties": {"enabled": {"const": true}},
                                 "required": ["enabled"]}}, "required": ["tls"]},
   "then": {"properties": {"tls": {"required": ["cert"]}}, "required": ["tls"]}},
  {"oneOf": [{"required": ["url"]}, {"required": ["socket"]}]},
  {"not": {"required": ["password", "password_file"]}},
  {"x-configforge-atleast": {"key": "pool.max", "other": "pool.min"}}
]
```

`if` asks for one key, present or with a `const` or an `enum` of the key's own
type; `then` and each
schema of a `oneOf` ask for keys by `required`. Under `if` the key is in
`required` too: to JSON Schema an absent property passes any test. `else`, a
pattern, and a `oneOf` or a `not` of anything else are refused by name. `configforge gen
build` and `gen check` hold files to the rules before the program starts.
With `gen build --runtime`, a missing key is one the run may still give.

### Durations and sizes

`"30s"`, `"1h30m"` and `"512MiB"` are the commonest values a configuration
holds. An int definition may carry a unit (D-113, D-222), and then a text
from any source - the command line, the environment, INI, `.properties`,
dotenv, a quoted string in JSON, TOML or YAML, a value made by a reference -
is read as the int in the unit's base, once, where the contract is applied:

```c
cf_def d;
cf_def_init(&d, CF_TYPE_INT, "timeout");
d.unit      = cf_unit_duration_get();    /* the base is the millisecond */
d.has_range = CF_TRUE;
d.imin      = 0;
d.imax      = 86400000;                   /* the range is in the base too */
cf_builder_define(b, &d);                 /* "1h30m" reads as 5400000 */
```

`cf_unit_size_get()` is the byte: `"512MiB"` is 536870912. The range, the default
and every `cf_get_int` are in the base; `explain()` shows the number and the
text as written (`timeout = 5400000 ... from "1h30m"`). A number a typed
source gives (`"timeout": 90` in JSON) is the base unit; its string
(`"timeout": "90s"`) is read as the unit, which is the one coercion a typed
source gets, because the definition asked for it. A refusal says
`"soon" is not a valid duration`, with the unit's own reason after a colon
when it has one (`"1y" is not a valid duration: is ambiguous: use days`), and
for a `CF_SENSITIVE` key says nothing but the kind's fixed wording.

The notation is case-sensitive, has no whitespace and no locale. A fraction
(`1.5h`, `0.5MB`) is read when the result is a whole number of base units,
and refused otherwise, never rounded (`"1.0005s"` is not whole in
milliseconds). A bare number is the base unit; a suffixed form has no sign.
A product or a sum that passes the largest 64-bit integer is refused as
`overflows`. A duration is a sum of terms, each suffix at most once and from
the longest to the shortest (`1h30m`; `30m1h` and `1h1h` are mistakes); a
size is one term (`512MiB`).

| Duration | Reads as | Notes |
|---|---|---|
| `w` | 7 days | |
| `d` | 24 hours | |
| `h` | hour | |
| `m`, `min` | minute | `ms` is the millisecond, never `m` and `s` |
| `s` | second | |
| `ms` | millisecond | |
| `us`, `µs` (U+00B5 or U+03BC) | microsecond | |
| `ns` | nanosecond | a whole number of base units only |
| `mo`, `y` | 30 days, 365 days | refused ("is ambiguous: use days") unless `options.calendar` |
| `PT1H30M`, `P1DT2H`, `P1W` | ISO 8601 | `Y` `M` `W` `D`, then `T` and `H` `M` `S`, in that order; `Y` and `M` as `mo` and `y` |

| Size | Reads as | Notes |
|---|---|---|
| `B` | byte | |
| `kB`, `KB` | 1000 bytes | SI |
| `MB`, `GB`, `TB`, `PB` | 1000^2 to 1000^5 bytes | SI |
| `KiB`, `MiB`, `GiB`, `TiB`, `PiB` | 1024 to 1024^5 bytes | IEC 80000-13 |
| `K`, `M`, `G`, `T` | 1024 to 1024^4 bytes | as Kubernetes and the JVM read them; SI with `options.bare_si` |

The built-in units have options a program changes on a copy
(`cf_unit mine = *cf_unit_duration_get();`): `base` (`CF_UNIT_BASE_S` or
`CF_UNIT_BASE_US` for a duration), `allow_bare` (`CF_FALSE` refuses `"30"`),
`calendar` and `bare_si`. A unit of a program's own is a `cf_unit` with its
`parse` and `format`; `cf_unit_table_read` reads one term or a sum of terms
over a table of `cf_unit_term` (an abbreviation and its factor), so the program
writes only the table; the table's `size` is `sizeof(cf_unit_table)`. The
functions came in 2.1 and are promised since 2.2, where the table reader took
its 2.2 name (D-252).

### Dates and times

A date has no type of its own: its value is a text, and `format` (above) says that
it has to be one. TOML's dates, BSON's datetime, the timestamp of MessagePack and of
Ion and a property list's date all arrive as that text, `2026-12-27T10:00:00.5+03:00`
(D-326). A text becomes numbers in one call, the same on every platform, with no
locale and no table of time zones:

```c
const char* text = cf_get_text(cfg, "job.starts", "");
cf_datetime d;
cf_i64      seconds;

if (cf_datetime_parse(text, strlen(text), &d, NULL) &&
    cf_datetime_to_unix(&d, &seconds)) {
    /* d.year, d.hour, d.offset, d.nanosecond; the seconds since 1970 */
}
```

`cf_datetime_parse` takes RFC 3339 and what TOML takes beside it: a date alone, a
time alone, and both without an offset. `d.has` says which parts there were.
`cf_datetime_to_unix` refuses a time without an offset: which instant it is, no one
can say. `cf_datetime_from_unix` and `cf_datetime_format` are the way back. A binding
gives its language's own type instead, read by that language's own reader: `datetime`
in Python, `DateTimeOffset` in .NET, `time.Time` in Go, and in Rust any type with a
`FromStr`.

What is refused: a day that the month does not have, a year past 9999, a timestamp of
Ion that is a year or a month alone or finer than a nanosecond. A binary file that has
a date is read, and not edited: the editor would write the date back as a text, so it
refuses the file by name.

## 4. Sources and precedence

Every source has a rank, and the lowest rank wins. The library's own
ranks are `CF_RANK_CLI` (0), `CF_RANK_ENV` (10), `CF_RANK_USER_FILE`
(20), `CF_RANK_SYS_FILE` (30) and `CF_RANK_DEFAULT` (40); any integer
works, so a program places a source exactly where it belongs. Within one
source, a later assignment beats an earlier one.

| Call | Source |
| ---- | ------ |
| `cf_builder_cli` | `--key=value`, `--key value`, `--no-key`, aliases; `@file` only through `cf_builder_response_files` (below) |
| `cf_builder_env` | `PREFIX_A__B`, and `PREFIX_A_B` too once a definition makes it unambiguous |
| `cf_builder_file` | a file, its format named, by extension or by content (D-73); `CF_OPTIONAL` if it may be absent |
| `cf_builder_document` | a document the program holds in memory (fetched, embedded), its format named, by name or by content |
| `cf_builder_env_document` | a whole document in one environment variable (`APP_CONFIG='{"server": {"port": 8080}}'`), opt-in per variable, its format named or taken from the content; `CF_OPTIONAL` if it may be unset |
| `cf_builder_dir` | a drop-in directory: every file in byte order, at one rank; a name with no extension is read by its content, one with an extension no format claims refused |
| `cf_builder_dotenv` | a `.env` file, read as the environment is |
| `cf_builder_secrets` | a directory of secrets, one file a key, as containers mount them |
| `cf_builder_credentials` | systemd's credentials, the directory `$CREDENTIALS_DIRECTORY` names; each value says "systemd credential <id>" |
| `cf_builder_store` | a SQLite store (`CF_WITH_SQLITE`), the one source `cf_write` can keep a change in |
| `cf_builder_registry` | a key of the Windows Registry, a subkey a section: `Server\Port` is `server.port` |
| `cf_builder_preferences` | macOS's user defaults for a domain (`CF_WITH_PREFERENCES`): `Server/Port` is `server.port` |
| `cf_builder_memory` | pairs from the program itself |
| `cf_builder_replay` | a provenance report, reproducing another process's configuration |
| `cf_builder_source` | a source you wrote; `cf_builder_file_codec` for a format you parse |

**Response files are opt-in** (1.5.0, D-79). `myapp @args.txt --port=8080`
replaces `@args.txt` by the lines of that file, one argument per line, `#`
comments and blank lines skipped, no nesting - the way round the Windows
command-line length limit. It is off: `cf_app` and `cf_app_builder` treat
`@x` as the ordinary argument it is (a positional, which the command-line
source leaves alone), so an argument the program does not trust cannot
inject options or tell, by an error, which files exist. A program that
wants the feature says so, on the builder `cf_app_builder` made:

```c
cf_builder* b = cf_app_builder("myapp", argc, argv);
cf_builder_response_files(b);               /* before create */
cfg = cf_builder_create(b, &err);           /* a file it cannot read is reported here */
```

C++ has `responseFiles()`, Python `response_files()` and Rust
`response_files()`. `cf_app` never expands; a program that relied on it
before 1.5.0 moves to the three lines above.

**A variable of a chosen name** (2.8, D-285). A platform sets `PORT`, or a
program's users have set `DATABASE_URL` for years. A key takes such a name
beside the one made from it, by its whole name and without the prefix:

```c
cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
cf_builder_env_name(b, "server.port", "PORT");       /* as often as needed */
```

`APP_SERVER_PORT` stays, and wins when both are set, since it names this
program; of several chosen names the first that was given wins. Everything
else is as for any variable: the rank, a policy that names `env`, a list by its
separator, and `cf_explain` with the variable's name. A `.env` file has the names
too. One name belongs to one key; `cf_builder_create` refuses a second. In a
schema it is `"x-env": ["PORT"]`, in a table of fields `CF_FIELD_ENV(settings,
"PORT")` behind the field, `cf::env("PORT")` among what
`CF_FIELDS` says of a member, and a call of the builder in every binding: `envName`
in C++, `EnvName` in Go and .NET, `env_name` in Python and Rust.

`examples/c/layers.c` uses all of the usual ones at once - a shipped
`app.toml`, a `conf.d/`, a `.env`, the environment and the command line -
and asks, for one key from each layer, why it has the value it has.

`cf_builder_cli`, `cf_builder_env` and `cf_builder_memory` borrow the
command line, the environment and the pairs they are given, and read them
in `cf_builder_create`: they have to stay valid until it returns, and no
longer, because the configuration keeps its own copy of what it read.
Names, paths and prefixes are copied as the call is made.

### A program's files where the platform keeps them

`cf_app` reads no file (D-09). A program that wants the user's and the
system's file from the places its platform keeps them (D-124) adds them on
the builder; it writes no XDG, `%APPDATA%` or `~/Library` code:

```c
cf_builder* b = cf_app_builder("myapp", argc, argv);
cf_builder_app_files(b, "myapp", "toml");     /* config.toml, conf.d/ */
cf_config* c = cf_builder_create(b, &err);
```

| | system | user |
| --- | --- | --- |
| POSIX | each of the first three absolute entries of `$XDG_CONFIG_DIRS`, else `/etc` | `$XDG_CONFIG_HOME`, else `$HOME/.config` |
| Windows | `%PROGRAMDATA%` | `%APPDATA%` |
| macOS | `/Library/Application Support` | `$HOME/Library/Application Support` |

Under a base the program has a directory of its own, `<base>/myapp/`, with
`config.toml` in it and, for a system base, a `conf.d/` of drop-in files. A
value that is not an absolute path is ignored (the XDG specification says so;
it also keeps a daemon from reading `./config.toml` of the directory it was
started in), and an empty one is unset.

A file that is not there is no error, and it is not silence either: each
path looked at is a source named by itself, so `cf_inspect` says
`source '<path>' supplied nothing` and the report lists it. The order,
the first of each pair winning: the user's file (rank 20); the first system
base's `conf.d` (28), then its file (30); the second base's (31, 33); the
third's (34, 36). A program that adds sources of its own with ranks from 28
to 36 shares that band with these. The environment is the builder's: the one
`cf_builder_env` was given, or the process's.

### What is not there

A required file or value that is missing stops the program, and an optional one is
silent. `cf_builder_missing` gives the levels between (2.15, D-332):

```c
cf_builder_missing(b, "user", CF_LOG_WARN);         /* a source, by name or path */
cf_builder_missing(b, "server.port", CF_LOG_INFO);  /* its default is used */
cf_builder_missing(b, NULL, CF_LOG_WARN);           /* everything else */
```

| Level | An optional source, or a key that no source gives |
| ----- | ---------- |
| `CF_MISSING_SILENT` | nothing is said, as without the call |
| `CF_LOG_DEBUG`, `CF_LOG_INFO`, `CF_LOG_WARN` | one line for `cf_builder_log`'s function, and the program starts |
| `CF_LOG_ERROR` | `cf_builder_create` fails |

`NULL` does not speak of a key that has a default; name such a key. What is
`CF_REQUIRED`, and a source without `CF_OPTIONAL`, stay errors whatever the level is.

A program that can find a required value itself is asked for it:

```c
static cf_bool prompt(void* user, const char* key, char* buf, size_t cap) {
    return read_password(key, buf, cap); /* CF_FALSE: it stays missing */
}
cf_builder_ask(b, prompt, NULL);
```

The answer is read and checked like a file's, and `cf_explain` shows that it came
from `asked`. In Python it is `Builder.ask(getpass.getpass)`. Go and .NET have
`MissingIsError` only: they have no log to tell.

### The project's file, from anywhere in it

A tool that is started somewhere in a project reads the project's file (2.9,
D-298):

```c
static const char* const files[] = {"myapp.toml", ".config/myapp.toml", NULL};

cf_builder_search_up(b, "project", CF_RANK_USER_FILE - 2, NULL, files, NULL,
                     CF_OPTIONAL);
```

The search begins in the current directory, or in the absolute one given in
place of the first `NULL`, and goes up. The nearest directory that has one of
the names gives the file, and there the first name of the list wins. It ends at
the root of the project, the nearest directory with a `.git`, or with one of the
markers given in place of the second `NULL`. Nothing above the root is read, and
in no project only the directory itself is looked in: a `/tmp/myapp.toml` of
somebody else is never the program's.

With `CF_TRUSTED_DIR` a file is refused that others than its owner could have put
there or changed, on a platform that can say so. Where no file is found, the
source is the first name in the root, so the report shows where one would be
read. In C++ and Rust it is `search_up`, in Go and .NET `SearchUp`, in Python
`Builder.search_up("project", ["myapp.toml"])`.

### Profiles

A program that called `cf_builder_app_files` also reads a file per
environment (D-120). The profile is the text key `profile`, given as
`--profile NAME`, `--profile=NAME` or `<PREFIX>PROFILE` (`MYAPP_PROFILE`), so
the command line beats the environment like any key and `explain("profile")`
says which won. For each place above the library adds `config.<profile>.<ext>`
beside the base file, ranked just above it: the user's at 19, a system's at
29 (and 32, 35 for the later `$XDG_CONFIG_DIRS` entries). Both files are read,
and the profile's wins; a profile has no `conf.d/`.

```
./myapp --profile production      # also reads config.production.toml
```

A name is 1 to 32 letters, digits, `_` or `-`; anything else (`../x`) fails the
builder with `CF_E_POLICY`, so a profile never names a path. A program that
defines the key `profile` itself keeps its definition. `cf_profile(cfg)`
returns the name (NULL for none), a derived configuration keeps it, and the
report's `"profile"` is it unless the program's own `cf_report_info.profile`
names one.

### A profile in the file itself

A profile that changes a few keys needs no second file (2.9, D-301). The program
says so before it adds its files:

```c
cf_builder_profiles(b, NULL, NULL);
cf_builder_app_files(b, "myapp", "toml");
```

```toml
port = 8080
log = "debug"

[profile.production]
port = 80
```

With `--profile production` the port is 80, and `log` is what the file says for all.
The tables of other profiles are passed over. A list in a profile's table replaces the
file's. Every format has it, and so has each file of a `conf.d/`; a file that is
included is read as it stands.

The second argument is another name for the table, the third the profile's name where
the program knows it: `""` is none, and NULL looks in the command line and the
environment that the builder has by then. In that table only tables may stand, so
`[profile]` with a key in it is refused. In C++, Python and Rust it is `profiles`, in
Go and .NET `Profiles`.

## 5. Asking why

This is the question the library exists to answer:

```c
cf_explain(cfg, "server.workers", buf, sizeof buf);
```

```text
server.workers = 12  (int)
  conf.d      12                    selected   conf.d/90-local.ini:3:1
  conf.d      8                     shadowed   conf.d/10-site.ini:3:1
  app.toml    4                     shadowed   app.toml:5:11
  default     2                     shadowed
  .env        not present
  env         not present
  cli         not present

db.url = <sensitive>  (text)
  .env        <sensitive>           selected   .env:2
  app.toml    <sensitive>           shadowed   app.toml:8:7
  default     <sensitive>           shadowed
  conf.d      not present
  env         not present
  cli         not present
```

The name of a table or a list explains each key it holds.

Every candidate, from every source, in precedence order, with the file,
line and column it came from; and every source that had nothing, which
is how somebody learns which flag they could have passed. `cf_inspect`
does the same for every key and adds a note for a source that supplied
values and won none of them - the file somebody is editing to no effect.

A common pattern is a transient `--cf.explain=<key>` definition and a
check after `cf_builder_create`, as `examples/c/tier1.c` does.

For a machine - an administration endpoint, the way Spring's
`/actuator/env` works - `cf_explain_json(cfg, key, CF_REPORT_BLIND, buf,
cap)` writes the same chain as JSON: exactly the object the provenance
report holds for that key, so whatever reads one reads the other, and
blind, so a sensitive key shows where it came from and its digest,
never its value.

### One value made from others

`${key}` in a value somebody wrote - a file, the environment, the command
line - is the value of another key:

```ini
[server]
host = web1
port = 9443
url  = https://${server.host}:${server.port}/
```

Precedence chooses every key first, so `--server.host=web2` changes the
URL too; then the references are replaced, and the result is typed by
the contract. `explain()` shows what it was made from
(`examples/c/references.c`, and its C++ twin):

```text
server.url = "https://web1:9443/"  (text)
  app.ini     "https://web1:9443/"  selected, from "https://${server.host}:${server.port}/"   app.ini:4:1
  cli         not present
  default     not present
```

`${key:-text}` is the text where the key has no value, or an empty one (2.9,
D-299), and the text may refer in its turn:

```ini
url = https://${server.host:-${fallback.host:-localhost}}/
```

A default that the program gave a key is its value, so the text is then not
used. What is not used is not asked for either.

A reference to a key with no value, a cycle, and a plain key showing a
`CF_SENSITIVE` one are refused at construction, naming the key. `$${`
is a literal `${`, and `${HOME}`, which names no key, is refused rather
than read as a directory called "${HOME}". A program's own default is
never read for references.

### One encrypted value

A file that anybody may read can have one value in it that is encrypted (2.9,
D-300). The program gives the function that decrypts it a name, and the value
says that name before its text:

```ini
[db]
user = app
password = ${vault::9f86d081884c7d65}
```

```c
static cf_bool open_vault(const char* text, size_t n, char* out, size_t cap,
                          size_t* need, void* user, char* why, size_t whycap) {
    /* Write at most `cap` bytes to `out` and set `*need` to how many there are;
       with too little room it is called once more. A reason in `why` is shown. */
}

cf_builder_decoder(b, "vault", open_vault, &keys, 0);
cf_builder_text(b, "db.password", NULL, CF_SENSITIVE);
```

```python
builder.decoder("vault", lambda text: fernet.decrypt(text.encode()))
```

The key has to be `CF_SENSITIVE`, because what is decoded is a secret;
`CF_DECODES_PLAIN` says of a decoder that it is not, base64 for one. The text
ends at the first `}`, and what the function gives is neither read for
references nor shown. The library has no cipher of its own.

## 6. Reading values

```c
cf_i64      port = cf_get_int (cfg, "server.port", 8080);   /* fallback if absent */
const char* host = cf_get_text(cfg, "server.host", "");
double      r    = cf_get_real(cfg, "ratio", 0.5);
cf_bool     tls  = cf_get_bool(cfg, "tls.enabled", CF_FALSE);
```

Once a key is defined, reading it cannot fail: the value was checked
when the configuration was built. `cf_try_int` and its siblings return a
`cf_code` for the rare caller that wants to tell "absent" from "wrong
type". `cf_has` and `cf_type_of` answer the obvious questions.

Arrays are index keys and a count: `upstream.0.host`, `upstream.1.host`,
with `cf_array_count(cfg, "upstream")` and `cf_array_key` to build a key.
The count is also where the array ends. Whichever source wins
`upstream.count` fixes the length, and an element at or past it - a
longer list in a file, under a shorter count from the command line - is
not in the configuration: it is not read, listed or written, and
`cf_explain` shows it as `truncated`, with the count that cut it. Below
the length each element is still the winner of its own key, so a source
that means to replace a list supplies its count with it. A count that is
not an integer, is negative, or is a `${...}` template fixes no length.
`cf_iter_keys(&it, cfg, "server")` walks every key under a prefix and
`cf_iter_children` the names one level down - which is how a program
discovers the plugins under an open prefix. Both go in byte order, where
`upstream.10` comes before `upstream.2`: an array is read with
`cf_array_count` and `cf_array_key`, which is in order.

### Declared scalar lists

For a list of scalars, declare the element contract once:

```c
cf_def tags;
cf_value initial;
cf_def_init(&tags, CF_TYPE_TEXT, "tags");
tags.list_mode = CF_LIST_APPEND;       /* or CF_LIST_REPLACE */
tags.list_separator = ',';
cf_value_text(&initial, "built-in", 8);
tags.has_default = CF_TRUE;
tags.list_defaults = &initial;
tags.list_default_count = 1;
cf_builder_define(b, &tags);
```

The definition and defaults are copied. Type, range, text-length limits,
allowed spellings, sensitivity and policy apply to every element.
`has_default` with a zero count declares an empty default. Read the
result with the existing `cf_array_count`, `cf_array_key` and getters;
there is no separate array value type.

`APP_TAGS=a,,b` supplies three elements, including the empty middle one,
when the environment or dotenv source uses prefix `APP_`, and so does
`tags = a,,b` in a file of a format that carries no types - INI,
`.properties` - whose values the definitions decide. A typed format keeps
its own arrays: a JSON string is a string. An empty
assignment supplies an empty list. A zero separator disables splitting;
there is no CSV quoting or trimming at the split step. Command-line
`--tags=a --tags=b` supplies two elements; aliases share the same list,
commas are literal and `--tags=` is one empty text element. Even boolean
lists take explicit values.

REPLACE uses the winning count and ordinary per-index resolution.
APPEND concatenates permitted source-local lists from lowest to highest
precedence, using the definition's policy order where present. Each
contributor supplies its own count; a source without one supplies
final-index patches instead. Count templates are refused in APPEND mode
because offsets must be known before references expand. References in
elements resolve against the final layout.

Declared lists require canonical decimal indices and a dense selected
range below their count; nested members and scalar root assignments
are refused. Undeclared arrays retain the earlier, looser rules.
Reports keep original assignments and locations, add `written_key` for
moved candidates, and mark aggregate counts `synthesized`. A declared
default's candidate says `declared_default`, which is how `configforge doctor diff`
finds a default an upgrade changed (CFD017). Images and
full Report Replay are resolved bases, so reloading one does not append
the program's defaults again.

### A list of tables

A definition with `*` where the index is holds in every table of the list
(D-270):

```c
cf_builder_text(b, "upstream.*.host", NULL, CF_REQUIRED);
cf_builder_int (b, "upstream.*.port", 80, 1, 65535, 0);
```

```toml
[[upstream]]
host = "10.0.0.1"

[[upstream]]
host = "10.0.0.2"
port = 8080
```

`cf_get_int(cfg, "upstream.0.port", 0)` is 80. A table without a host is
refused as `'upstream.1.host' is required`, and one with a `prt` as an unknown
key, near `upstream.*.port`, where unknown keys are refused. The length is
defined with the members, so `upstream.count` needs a definition only to say how
many there may be: `cf_builder_int(b, "upstream.count", 1, 1, 8, 0)`. A program
reads the tables in order with `cf_array_count` and `cf_array_key`.

Who may set the members says nothing about how many there are: where a source must
not make the list longer or shorter, give `upstream.count` the same policy.

The whole list is that of the source that has its length: a file above another
replaces the list, and no member of a table comes from the table of the same
number below. A source above that one changes one member with its key,
`--upstream.0.port=9` or `APP_UPSTREAM__0__PORT=9`. A member is one value, a
declared list of values, or in a list of tables again, as
`upstream.*.path.*.name`. In a schema the list is an array whose items are an
object, with `minItems` and `maxItems`.

A program that fills a struct of its own has the list as one of structs, each
with its defaults and what it requires:

| Language | The member | How many there may be |
| -------- | ---------- | --------------------- |
| C | `upstream up[8]; unsigned up_count;` and `CF_FIELD_TABLES` | the array's length |
| C++ | `std::vector<Upstream>` whose struct has a `CF_FIELDS` | `(upstream, cf::in(1, 8))` |
| Python | `upstream: list[Upstream]`, a dataclass | `Annotated[list[Upstream], cf.Range(1, 8)]` |
| Rust | `upstream: Vec<Upstream>` in `settings!` | `= _ in 1..=8` |
| Go | `Upstream []Upstream` | `` `cf:",min=1,max=8"` `` |
| .NET | `List<Upstream>`, an array, an `IReadOnlyList` | `[MinLength(1), MaxLength(8)]` |

C's element has a table of its own, whose keys start at the element
(`examples/c/tables.c`, D-277):

```c
static const cf_field upstream_fields[] = {
    CF_FIELD_TEXT_WITH(upstream, host, "host", NULL, CF_REQUIRED, "Where it is"),
    CF_FIELD_UINT(upstream, port, "port", 80, 1, 65535)};
static const cf_field_table upstream_table = {CF_FIELDS_OF(upstream_fields)};

CF_FIELD_TABLES(settings, up, up_count, "upstream", upstream_table),   /* in the table */
```

In C the list is empty when no source gives it, and required with
`CF_FIELD_TABLES_WITH(..., CF_REQUIRED, NULL)`. In the others such a list is
required unless it is said to be empty by itself: `cf::own`,
`field(default_factory=list)`, `=> vec![]`, `optional`, `= []`.

### Tables whose names the user picks

Where the user names the tables, a word in angle brackets stands for the name (2.8,
D-290):

```c
cf_builder_text(b, "server.<name>.host", NULL, CF_REQUIRED);
cf_builder_int (b, "server.<name>.port", 80, 1, 65535, 0);
```

```toml
[server.alpha]
host = "10.0.0.1"

[server.beta]
host = "10.0.0.2"
port = 8080
```

`cf_get_int(cfg, "server.alpha.port", 0)` is 80, and a table without a host is
refused as `'server.beta.host' is required`. The word is what the usage shows,
`--server.<name>.port`; any will do, the same for the whole map. A map that nobody
gives asks nothing.

A name says which table is meant, so two sources that have `server.alpha` give one
table, each the members that it has: `--server.alpha.port=9` changes one. No
definition stands beside the names, as `server.default.port` would, since a user may
pick that name. A list may be in such a table and a map in a list's,
`upstream.*.limit.<user>.max`, and `labels.<name>` is a value of each name.

A struct of the program's own takes them in one call (2.9, D-291). In C a field of
the element is its name; in C++ the map's key is:

```c
static const cf_field server_fields[] = {
    CF_FIELD_NAME(server, name),                       /* char name[32] */
    CF_FIELD_TEXT_WITH(server, host, "host", NULL, CF_REQUIRED, NULL),
    CF_FIELD_UINT(server, port, "port", 80, 1, 65535)};
static const cf_field_table server_table = {CF_FIELDS_OF(server_fields)};

CF_FIELD_TABLES(settings, servers, count, "server.<name>", server_table),
```

```cpp
struct Settings {
    std::map<std::string, Server>      server;   /* [server.alpha] */
    std::map<std::string, std::string> labels;   /* labels = {team = "x"} */
};
CF_FIELDS(Settings, (server), (labels))
```

For `labels.<name>` in C the element has the name and one field of the key `""`.

| Language | The member |
| -------- | ---------- |
| C++ | `std::map<std::string, Server>`, `std::unordered_map` |
| Python | `server: dict[str, Server]`, a dataclass |
| Rust | `server: BTreeMap<String, Server>`, `HashMap`, in `settings!` |
| Go | `Server map[string]Server` |
| .NET | `Dictionary<string, Server>`, `SortedDictionary`, their interfaces |

Each has a map of values too, `dict[str, int]`, whose range is the values'. A map is
empty where no source has a name, and is not told so.

A program without such a struct asks for the names:

```c
cf_iter it;

if (cf_iter_children(&it, cfg, "server")) {
    while (cf_iter_next(&it)) {
        /* it.name, of it.namelen bytes: alpha, then beta */
    }
}
```

In a schema the map is an object whose `additionalProperties` is the schema of what
each name has, which is what pydantic writes of a `dict[str, Server]`. `x-name`
beside it says the word where it is not `name`.

### Which keys the program reads

`cf_builder_track_reads(b)` makes the configuration record each key the
program asks for: through a `cf_get_*` or `cf_try_*` call, `cf_has` or
`cf_type_of`, even when the answer is the fallback. Explaining,
inspecting, iterating and reporting are not reads. It is off by default,
and then nothing about a read changes.

```c
cf_builder_track_reads(b);
cfg = cf_builder_create(b, &err);
/* ... the program runs ... */
if (!cf_was_read(cfg, "cache.size")) { /* set, and nothing uses it */ }
printf("%u of %u keys read\n", (unsigned)cf_read_count(cfg), (unsigned)cf_count(cfg));
```

Reads stay safe on any thread: each key's flag is atomic and written
once, the first time. Each snapshot records its own reads: a derived
one tracks from nothing, and a reload tracks when the builder its build
function returns asks to. A report from a tracking
configuration gives every key `"read": true` or `false`, a boolean even
in a blind report, so it shows configuration the program never used
without showing a value. A key nothing supplied and no definition names
is not in the configuration, so a read of one is not recorded. Doctor
reads it: CFD018 names each key a source set and the program never read.
The bindings have the same calls: `Builder.track_reads()`,
`Config.was_read(key)` and `Config.read_count` in Python;
`Builder::track_reads`, `Config::was_read` and `Config::read_count` in
Rust; `Builder::trackReads`, `Config::wasRead` and `Config::readCount`
in C++.

A read can also be one the contract does not have: `cf_get_int(cfg,
"server.prot", 8080)` returns 8080 without a word, and so does reading a
text key as an int. `cf_builder_track_misreads(b)` (promised since 2.2)
records each typed read of a key the contract does not define, or whose
value has another type, once per key and type asked for: sixteen at most,
claimed without a lock, with no value kept. `cf_has`, `cf_type_of` and
`cf_explain` are probes, not reads. The report lists them under
`"misreads"`, and `doctor lint` prints one CFD021 warning for each.
It is independent of `cf_builder_track_reads`.

```c
cf_builder_track_misreads(b);
/* ... the program runs ... */
for (i = 0; cf_misread_at(cfg, i, &key, &kind, &wanted, &found); ++i) { /* a typo? */ }
```

### Numbers beyond double

An integer is 64 bits and a real a binary64 `double`; a program that holds
a physical constant or a price to more digits than that hands the digits
to its own big-number or decimal library. With
`cf_number_options.keep_text` the library keeps each number's literal, as
the document spelt it (`6.62607015e-34`, TOML's `1_000`), and
`cf_get_number_text` returns it. The JSON, TOML and YAML readers keep
the literal (YAML's plain and `!!int`/`!!float` tagged numbers, and an
included file's too); every other value (a number from CBOR, BSON or TLV, a
default, a `${}` reference, a unit such as `1h30m`, a renamed key) gives
the shortest form that reads back exactly. The default keeps nothing and
costs nothing: `cf_get_number_text` returns NULL.

Three more members say what becomes of a number the two types do not hold.
Each default is what the library has always done:

| Member | Default | Asked for |
| --- | --- | --- |
| `underflow` | `CF_UNDERFLOW_ZERO`: `1e-400` reads as zero | `CF_UNDERFLOW_REFUSE`: refused, from any format |
| `nonfinite` | `CF_NONFINITE_REFUSE`: TOML's `inf` and `nan` and YAML's `.inf` and `.nan` are text, which a real refuses | `CF_NONFINITE_ACCEPT`: they are reals; a definition's bounds still hold, and none holds NaN |
| `overflow` | `CF_OVERFLOW_REFUSE`: an integer past 64 bits or a real past the largest `double` is refused (JSON's long integer is read as a real) | `CF_OVERFLOW_TEXT`: in JSON, TOML and YAML it is a text value, its literal, which `cf_get_number_text` returns too |

What is refused is refused with `CF_REASON_NUMBER_RANGE`. A key defined as an
int or a real refuses a number past its range whatever `overflow` says; a key
defined as text, or not at all, takes it. `cf_emit` writes such a number bare
to JSON, TOML and YAML, without the `+` and the underscores JSON has no place
for, and an infinity or NaN to TOML and YAML in their spellings. Where a
format has no form for the value (an infinity in JSON or INI, a 30-digit
integer in CBOR or MessagePack, TOML's hexadecimal in JSON), it fails with
`CF_E_CONVERT` and names the key. An image keeps the text and not that it was
a number.

```c
cf_number_options o;
size_t            len;
const char*       text;

cf_number_options_init(&o);
o.keep_text = CF_TRUE;
cf_builder_numbers(b, &o);
/* ... cf_builder_file(b, ...); cfg = cf_builder_create(b, &err); */
text = cf_get_number_text(cfg, "planck", &len); /* "6.62607015e-34", or NULL */
```

The bindings have it too: `Builder.numbers(keep_text=True)` and
`Config.number_text(key)` in Python; `Builder::numbers(true)` and
`Config::number_text(key)` in Rust; `Builder::numbers(true)` and
`Config::number_text(key)` in C++ (a `std::optional<std::string_view>`
under C++17, a `const char*` before it). The other members are keywords of
the same call in Python (`refuse_underflow`, `accept_nonfinite`,
`overflow_text`), `Builder::numbers_with(NumberOptions { .. })` in Rust, and
`Builder::numbers(const cf_number_options&)` in C++.

## 7. Errors

A `cf_error` is a plain struct the caller owns, filled by the call that
failed: `code` (`cf_code_name` names it), `message`, and `key` and
`source` where they are known - the key, and where it was set
(`argv[1]`, `app.ini:3:8`). No global error state, no allocation, so it
works in the fixed-arena profile where allocation is exactly what fails.

The codes: `key` (malformed or unknown key), `definition`, `convert`,
`validate`, `required`, `source` (a source could not be read),
`capability` (a source cannot do what was asked - a format this build
left out, say), `policy` and `memory`.

When a reader refuses a document, `reason` identifies the cause across
formats. Use `cf_reason_name` for its name and `cf_reason_description`
for its meaning. `cf_reason_severity` says whether the input was malformed
(`error`) or well formed and over a limit (`warning`), and
`cf_reason_weakness` names the CWE a defence answers, or an empty string;
both are experimental in 1.9. Treat a reason your program does not know as `syntax`.
`where.line` and `where.col` start at 1. A zero means that coordinate is
unavailable. The file name is in `source` and `where.file` is always NULL.
Binary readers keep the byte offset in the message.

| What the reader found | Reason names |
| --- | --- |
| Document boundaries or grammar | `empty`, `syntax`, `truncated`, `trailing` |
| Text or character encoding | `utf-8`, `encoding`, `escape`, `control-character` |
| Numeric input | `number`, `number-range` |
| Keys and document shape | `key`, `duplicate-key`, `structure`, `top-level` |
| Reader limits | `depth`, `too-long`, `budget`, `unsupported` |
| Consumer refusal or no document reason | `storage`, `none` |

For example, a program importing a Windows-1254 file can offer the
encoding by name when the default UTF-8 read fails:

```c
if (err.reason == CF_REASON_UTF8) {
    fprintf(stderr, "%s:%u:%u: try reading as %s\n", err.source,
            err.where.line, err.where.col, cf_encoding_name(CF_ENCODING_WINDOWS_1254));
} else {
    fprintf(stderr, "%s\n", err.message);
}
```

What the person running the program reads, from `examples/c/mistakes.c`,
which builds one contract from five files with one mistake each:

```text
2. a key spelt wrong
  refused: unknown key 'server.pot'; did you mean 'server.port'?

3. a number out of range
  refused: server.port: 99999 is outside 1..65535

4. a word the contract does not know
  refused: log.level: not one of debug info warn error

5. a required setting left out
  refused: 'db.url' is required and has no value
```

One key can be told to forgive: `on_invalid = CF_INVALID_FALLBACK` on a
tuning knob such as a cache size, so nonsense in the file falls back to
the next candidate down - and the refusal stays in `explain()`:

```text
cache.size = 64  (int)
  file        "lots"                rejected: "lots" is not a valid int   mistakes.ini:2:1
  default     64                    selected
```

Everything else stays strict, which is the default for a reason: a
production database address that quietly became a development default
is worse than a program that refuses to start.

### Every error, not the first

`cf_builder_create` stops at the first error. A program that would rather tell
its user everything at once asks for the others (D-209, since 2.2):

```c
static void say(const cf_error* e, int severity, void* user) {
    (void)user;
    fprintf(stderr, "%s: %s: %s\n", e->source,
            (severity >= CF_LOG_ERROR) ? "error" : "warning", e->message);
}

cf_error_options o;

cf_error_options_init(&o);
o.collect = CF_TRUE;
o.handler = say;
(void)cf_builder_errors(b, &o);
c = cf_builder_create(b, &err);
```

The build still fails when there was an error, and `err` is the first. The
handler is called for each error of one key or one source, and for each
warning a log would get. A check whose answer depends on something that was
refused is left out, so that one mistake is one line. The list is therefore
every mistake that can be told now; with those put right a reference or a list
may still have one. What makes the rest meaningless ends the build at once: no
memory, a contract that is itself wrong, a migration that fails. Without
`collect` the handler hears the one error that stopped the build, which suits
a log.

## 8. Formats

| Format | Option | Notes |
| ------ | ------ | ----- |
| INI | `CF_WITH_INI` | sections and keys; typed by the contract |
| JSON | `CF_WITH_JSON` | typed by the file |
| JSON5 and JSONC (`.json5`, `.jsonc`) | `CF_WITH_JSON` | JSON with comments, trailing commas, unquoted names, single quotes, hexadecimal, Infinity and NaN (D-66); typed by the file, Infinity and NaN by the contract; written as JSON |
| TOML | `CF_WITH_TOML` | TOML 1.1.0, all of toml-test; dates and times, inf and nan read as their text, typed by the contract (D-62) |
| YAML | `CF_WITH_YAML` | YAML 1.2, all of yaml-test-suite, through the built-in parser (D-69); libfyaml 0.9.1+ or libyaml by `CF_YAML_BACKEND` (D-62); typed by the contract (D-39) |
| XML | `CF_WITH_XML` | read and written; typed by the contract, mapped as D-23 and D-308 declare |
| HTML | `CF_WITH_HTML` | read only: the JSON scripts of a page under their ids, and its named `meta` values under `meta`; the rest of the page is passed over (D-313) |
| CSV, TSV | `CF_WITH_CSV` | read and written: a list of tables under `rows`, its first record the names; every value is a text, typed by the contract |
| JSON Lines | `CF_WITH_JSONL` | read and written: a list of tables under `rows`, one JSON object a line, typed by the file; needs `CF_WITH_JSON` |
| Java `.properties` | `CF_WITH_PROPERTIES` | read and written as java.util.Properties does it, UTF-8; typed by the contract; no arrays |
| CBOR | `CF_WITH_CBOR` | RFC 8949: maps, arrays, numbers, text, booleans and null, typed by the file; each value placed by its byte; byte strings and most tags refused by name (D-91) |
| MessagePack | `CF_WITH_MSGPACK` | the same model as CBOR; the timestamp is its text (D-326); byte strings and other extension types refused by name (D-141) |
| BSON | `CF_WITH_BSON` | the same model; a datetime is its text (D-326); ObjectId, byte strings and the other database types refused by name (D-142) |
| UBJSON | `CF_WITH_UBJSON` | the same model; the high-precision number refused by name (D-142) |
| Smile | `CF_WITH_SMILE` | the same model; shared names and texts are read; big integers, big decimals and byte strings refused by name (D-142) |
| Ion | `CF_WITH_ION` | binary Ion 1.0 with its symbol tables, read and written; a timestamp is its text (D-326); byte strings and S-expressions refused by name (D-142) |
| Bencode | `CF_WITH_BENCODE` | BEP 3, read and written, the keys in order; a string that is not UTF-8 refused by name, so a torrent with its `pieces` is (D-142) |
| Avro | `CF_WITH_AVRO` | an object container file (`.avro`) of one record, not compressed; the file carries its schema, which `cf_dom_write` and `convert --to avro` make of the document (D-340); `bytes` and `fixed` refused by name (D-148); needs `CF_WITH_JSON` |
| Protocol Buffers | `CF_WITH_PROTOBUF` | read and written by the program's descriptor set (`cf_schema_codec`); written from a document (`cf_dom_write`), not by `cf_emit` (D-339); `bytes` refused by name (D-262) |
| Thrift | `CF_WITH_THRIFT` | the binary and the compact protocol, read and written by its compiler's JSON (`cf_schema_codec`); written from a document (`cf_dom_write`) (D-339); `binary` refused by name (D-264) |
| FlatBuffers | `CF_WITH_FLATBUFFERS` | read and written by its compiler's binary schema (`cf_schema_codec`); a scalar that has the schema's default is not in the file (D-265) |
| Cap'n Proto | `CF_WITH_CAPNP` | read and written, plain or packed, by its compiled schema (`cf_schema_codec`); a number that has the schema's default is not there (D-266) |
| Property lists | `CF_WITH_PLIST` | Apple's, in XML (`plist`) and binary (`bplist`), read and written; a `.plist` file may be either; dates and data refused by name (D-143) |
| HCL | `CF_WITH_HCL` | Terraform's, Nomad's and Vault's language (`.hcl`, `.tfvars`) as far as it is values, read and written; code is refused by name (D-144) |
| HOCON | `CF_WITH_HOCON` | the JVM's `application.conf` (`.hocon`; a `.conf` by naming the format), one document of it, read and written; substitutions, includes and `+=` are refused by name (D-145) |
| KDL | `CF_WITH_KDL` | version 2, read and written: a node is a key, and its argument, its arguments as an array, or its properties and children as a table are the value; what is none of these is refused by name (D-146) |
| TLV, by a layout | `CF_WITH_TLV` | read only; tag and length widths, byte order, an end tag, BER-TLV; each tag's key and type from the program's table (D-93) |

`CF_FORMATS` chooses them in one list, `-DCF_FORMATS=text,cbor` or
`-DCF_FORMATS=json,yaml`: names and the families `text`, `binary`, `all` and
`none`, and what is not named is off (D-342). Without it, two more options take
a whole family out: `CF_WITH_TEXT_FORMATS=OFF` (INI,
TOML, YAML, XML, HTML, CSV, JSON Lines, `.properties`) and `CF_WITH_BINARY_FORMATS=OFF` (CBOR,
MessagePack, BSON, UBJSON, Smile, Ion, Bencode, property lists, Avro, Protocol
Buffers, Thrift, FlatBuffers, Cap'n Proto, TLV). JSON belongs to neither. An embedded build that reads only
CBOR says `-DCF_FORMATS=cbor`.

The format is the one you name, else the extension's, else - for a name
that gives none - the one the content reads as, decided by reading it and
never by a guess at its first bytes (D-73; `docs/Formats.md` has the
rules). A `.json` file that holds YAML is refused, and the error says the
content looks like yaml; a file with no extension is read as whichever
format reads it, or refused when none does or two loose ones read it
differently. `cf_source_file_format` says which was taken and how. A file
in a format the build left out is an error that names the option
to turn on - never a file quietly read as nothing. INI, JSON, TOML, YAML
and CBOR can also be written (section 10).

What kind of format a codec is, a program can ask. Its `caps` say text or
binary (`CF_CODEC_BINARY`), self-describing or bound to a schema
(`CF_CODEC_SCHEMA`: the bytes cannot be read without a layout the program
gives, as a TLV codec's), typed, with arrays, read, written. `cf_codec_kind`
says them in words, and `cf_codec_select` finds the built-in codecs by them
(D-97); `configforge codec formats` prints the table:

```c
const cf_codec* bin[8];
size_t n = cf_codec_select(CF_CODEC_BINARY, CF_CODEC_SCHEMA, bin, 8); /* cbor */
char kind[160];
cf_codec_kind(bin[0], kind, sizeof kind);
/* "binary, self-describing, typed, arrays, read and written" */
```

For a file source, an explicit format wins over the extension. With no
explicit format, the builder uses a recognized extension, then tries the
content if the name provides no format. An explicit unknown format is an
error, not permission to guess. C, C++ and Python pass the format through
their existing file builder. Rust's `Builder::file` uses automatic
selection; `Builder::file_as` supplies the explicit name to the same C
builder. Directory and include-specific refusal rules still apply.

For ordinary files, start with the short forms below. They add a required
user-ranked source or export the configured values (not untouched defaults).
Export does not modify a managed source through the write-back policy API.
What is exported is in the clear, a `CF_SENSITIVE` key's value and what a decoder
made of a `${name::text}` included: with such a value among them a new file has mode
0600, whatever the umask, and one that was there keeps its mode (POSIX).

| Language | Read with a Builder | Export after creating the config |
| --- | --- | --- |
| C | `cf_builder_read(b, path, NULL)` | `cf_write_file(cfg, path, NULL, &err)` |
| C++ | `builder.read(path)` | `cfg.writeFile(path)` |
| Rust | `builder.read(path)` | `cfg.write_file(path, None)` |
| Python | `builder.read(path)` | `cfg.write_file(path)` |

To override the format, pass its name where the example uses NULL/None
or as the optional second argument. In Rust use `builder.read_as(path, "json")`
for explicit reading; for writing, pass `Some("json")`. Use the full
file-source API to change the source rank, encoding or other options.

A format of your own is a `cf_codec` (`tests/support/cf_kv_codec.h` is a
complete one, reading and writing). Hand it to one file with
`cf_builder_file_codec`, or register it on the builder (D-68):

```c
cf_builder_codec(b, &my_codec);                 /* before the files it reads */
cf_builder_file(b, "file", CF_RANK_USER_FILE, "app.kv", NULL, 0);  /* by extension */
cf_builder_dir(b, "conf.d", CF_RANK_USER_FILE, "conf.d", NULL, 0);  /* and in here */
cf_emit(c, "kv", CF_EMIT_ALL, 0, buf, sizeof buf, &err);            /* by name */
```

Its extensions and its name come ahead of the built-in codecs, so a
`.conf` file it names is read through it rather than as INI. It is
registered on the builder and not for the whole process, and a second
codec of the same name is refused. To measure it against its format's
own suite, as the built-in readers are, build it into a shared library
that exports a `const cf_codec* const` and run
`scripts/check/conformance.py <conform> <suites> --codec <library> <symbol> <format>`
(docs/Conformance.md).

### A TLV layout

A device that keeps its settings as tag, length, value follows no
standard but its maker's, so you describe its layout and the library
makes the codec (D-93; `examples/c/tlv.c` runs this one):

```c
static const cf_tlv_tag dev_tags[] = {              /* ascending by tag */
    {0x0001, "name",     CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x0002, "net.port", CF_TLV_UINT, 2, 0, 0, NULL, 0, NULL},
    {0x0003, "net.dhcp", CF_TLV_BOOL, 1, 0, 0, NULL, 0, NULL},
    {0x0010, NULL, CF_TLV_RECORD, 12, 0, CF_TLV_SKIP, NULL, 0, NULL}};
static cf_tlv_layout dev = CF_TLV_LAYOUT_INIT;
static cf_codec      devcfg;

dev.name = "devcfg";                  dev.order = CF_TLV_LITTLE;
dev.tag_width = 2;                    dev.length_width = 2;
dev.flags = CF_TLV_END;               dev.end_tag = 0xFFFF;
dev.tags = dev_tags;                  dev.ntags = 4;
cf_tlv_codec(&devcfg, &dev, &err);    /* the layout checked whole */
cf_builder_codec(b, &devcfg);
cf_builder_file(b, "device", CF_RANK_USER_FILE, "dev.cfg", "devcfg", 0);
```

`explain("net.port")` then says `dev.cfg, byte 12`: the byte its tag
starts at, which is what you look for in a hex dump. Each table lists its
tags in ascending order, each once, and the codec refuses a layout that
does not. A tag the layout does not name is refused by default - a
layout out of date says so the first time the file outgrows it; with
`CF_TLV_UNKNOWN_SKIP` it is passed over; with `CF_TLV_UNKNOWN_KEEP` it is
kept under `tag-` and its digits, as hex. A nest is a table, a tag
flagged `CF_TLV_LIST` an array, and `CF_TLV_BER` reads BER-TLV as ISO/IEC
7816-4 and EMV write it; `CF_TLV_DER` on it reads only DER's shortest
forms, and `kind = CF_TLV_SIMPLE` reads ISO/IEC 7816-4's SIMPLE-TLV
(D-147).

`kind = CF_TLV_KLV` reads SMPTE's KLV, as MXF files and the metadata of a
camera's video have it. A key is 16 bytes, which an entry's `more` points
at. The key of a set says how the elements in it are written, so the
layout says only which there are: a local set's entries have the numbers
of its standard, a universal set's have keys again.

```c
static const unsigned char   uas_key[16] = {0x06, 0x0E, 0x2B, 0x34, 0x02, 0x0B, 1, 1,
                                            0x0E, 1,    3,    1,    1,    0,    0, 0};
static const cf_tlv_tag_more uas = CF_TLV_TAG_MORE_INIT(uas_key);
static const cf_tlv_tag      in_uas[] = {
    {2, "time",    CF_TLV_UINT, 8, 0, 0, NULL, 0, NULL},
    {3, "mission", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL}};
static const cf_tlv_tag tags[] = {
    {0, "uas", CF_TLV_NEST, 0, 0, 0, in_uas, 2, &uas}};
```

What devices do to save bytes a `CF_TLV_FIXED` layout can say:

| The device writes | The layout says |
|---|---|
| a tag or a length of 1 to 4 bytes | `tag_width`, `length_width` |
| the length before the tag | `field_order = CF_TLV_ORDER_LTV` |
| the length after the value | `field_order = CF_TLV_ORDER_TVL`, and a `width` in every entry |
| no length where the size is known | `CF_TLV_IMPLIED_LENGTH`: an entry with a `width` has none |
| tag and length in one byte | `tag_bits` and `length_bits`, 8 together, with the widths and `order` 0; `CF_TLV_TAG_LOW` when the tag is in the low bits |

The layout, its tables and the codec are yours
and must outlive the configurations read with them; `static` is the usual
way. A TLV codec is chosen by its name or its extensions, never from
content.

### A Protocol Buffers message

A message has no names in its bytes, so the program gives its schema: the
descriptor set that `protoc` writes. `cf_schema_codec` makes a codec of
it (D-262):

```sh
protoc --include_imports --descriptor_set_out=settings.pb settings.proto
```

```c
static cf_codec_schema s = CF_CODEC_SCHEMA_INIT;
static cf_codec        settings;

s.kind = CF_SCHEMA_PROTOBUF;          s.name = "settings";
s.bytes = set;                        s.n = set_n;     /* settings.pb */
s.message = "acme.Settings";          /* package and message */
s.extensions = ".binpb";              /* or NULL */
cf_schema_codec(&settings, &s, &err);
cf_builder_codec(b, &settings);
cf_builder_file(b, "app", CF_RANK_USER_FILE, "app.binpb", "settings", 0);
```

The keys are the names in the `.proto` file: a message in a message is a
section, `repeated` an array, a map a table, an enum its value's name.
`explain` gives the byte of a value. proto3 does not write a value that is
0, false or empty, so such a key is absent and the default of your
contract applies; declare the field `optional` where the difference
matters. A field that the schema does not have is refused by its number.
Where the writer may be newer than the schema, set
`s.unknown = CF_SCHEMA_UNKNOWN_SKIP`.

What the set declares with `extend` is such a field too, until you set
`s.extend = CF_SCHEMA_EXTEND_READ` (D-282). Its name is then
`[acme.trace]`, as protobuf's own JSON writes it. No key of a
configuration has a bracket: give the source `CF_FOLD_NAMES` and the key is
`_acme.trace_`. A document that you read yourself, or convert, keeps the
name.

The same codec writes a message from a document of any format (D-339), with
what a build without `CF_WITH_EMIT` or `CF_WITH_DOM` leaves out:

```c
cf_dom* doc = cf_dom_read(cf_codec_by_name("json"), &blob, NULL, &err);

if (doc != NULL && cf_dom_write(doc, &settings, &out, &err)) {
    /* out holds the message, as Google's protobuf writes it */
}
cf_dom_free(doc);
```

A name that the message does not have, a value of another type or past its
range, a field given twice and a missing `required` one are refused, with the
path: `settings: 'server.ports[2]': a number past 32 bits`. A null is a field
that is not there. From a source without types, YAML or INI, a text takes the
type that the schema says. `cf_emit`, which writes a configuration value by
value, does not write this format.

The set, the structure and the codec
are yours and must outlive the configurations read with them. Without a
program, `configforge codec dump --schema settings.pb --message
acme.Settings --as protobuf` shows what a file holds, and
[the others](Tools.md#by-a-schema) take the same options.

### A Thrift struct

The same function, with what Thrift's compiler writes as JSON for a schema
(D-264):

```sh
thrift --gen json:merge settings.thrift     # gen-json/settings.json
```

```c
s.kind = CF_SCHEMA_THRIFT_COMPACT;    s.name = "settings"; /* or _BINARY */
s.bytes = json;                       s.n = json_n;  /* settings.json */
s.message = "Settings";               /* the struct that a file is */
cf_schema_codec(&settings, &s, &err);
```

The file is one struct, as the serializers of Thrift's libraries write it,
and the bytes do not say in which protocol: you do. `merge` puts the types
of included files in the JSON too. The keys, a field that is absent and
one that the schema does not have are as for Protocol Buffers, and
`cf_dom_write` writes either protocol as it writes those. `--as
thrift-binary` and `thrift-compact` are the command line's names for the two.

### A FlatBuffers table

By the binary schema that FlatBuffers' compiler writes (D-265):

```sh
flatc --binary --schema settings.fbs     # settings.bfbs
```

```c
s.kind = CF_SCHEMA_FLATBUFFERS;       s.name = "settings";
s.bytes = bfbs;                       s.n = bfbs_n;
s.message = "acme.Settings";          /* the table, with its namespace */
cf_schema_codec(&settings, &s, &err);
```

A writer leaves a scalar out when it has the schema's default, so give
the same defaults in your contract, or declare the field `= null` in the
schema where the difference matters. The command line has `--as
flatbuffers`. A union is two keys, `shape_type` and
`shape`. When the schema has a `file_identifier`, a file without it is
refused.

### A Cap'n Proto message

By the schema as Cap'n Proto's compiler hands it to its plugins (D-266):

```sh
capnp compile -o- settings.capnp > settings.bin
```

```c
s.kind = CF_SCHEMA_CAPNP;             s.name = "settings";
s.bytes = compiled;                   s.n = compiled_n;
s.message = "Settings";               /* the struct; Outer.Inner for one inside */
cf_schema_codec(&settings, &s, &err);
```

`CF_SCHEMA_CAPNP_PACKED` reads packed messages by the same schema. A
number that has the schema's default is not there, as in FlatBuffers. The
member of a union that is set is a key like the others. The command line
has `--as capnp` and `--as capnp-packed`.

`cf_dom_write` writes a document by the same codec. A number that is written
with the schema's default is not there when the message is read again, so
give the same defaults in your contract.

On YAML in particular: a plain value is text until a definition types
it, and the library has one spelling of a boolean, `true` and `false`,
so `country: no` stays the text "no" whichever YAML version a reader
follows. Anchors and aliases are read, and an aliased value explains
itself at the line it was written (D-63); the core schema's tags -
`!!str`, `!!int`, `!!float`, `!!bool`, `!!null` - type a value as YAML
says. A tag of the writing application's, a second document and a key
that is not a scalar are refused by name.

#### EMV

EMV's records are BER-TLV with `00` and `FF` allowed between elements,
so a layout for them is `CF_TLV_BER` with `CF_TLV_PADDING` and needs no
code of its own. The file-control information of the payment system
directory, `6F` holding the DF name and a proprietary template:

```c
static const cf_tlv_tag pt_tags[] = {
    {0x88, "sfi", CF_TLV_UINT, 1, 0, 0, NULL, 0, NULL},
    {0x5F2D, "lang", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL}};
static const cf_tlv_tag fci_tags[] = {
    {0x84, "df_name", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0xA5, "pt", CF_TLV_NEST, 0, 0, 0, pt_tags, 2, NULL}};
static const cf_tlv_tag emv_tags[] = {
    {0x6F, "fci", CF_TLV_NEST, 0, 0, 0, fci_tags, 2, NULL}};

static cf_tlv_layout emv = CF_TLV_LAYOUT_INIT;
emv.name  = "emv";
emv.kind  = CF_TLV_BER;
emv.flags = CF_TLV_PADDING;
emv.tags  = emv_tags;
emv.ntags = 1;
```

The keys are `fci.df_name`, `fci.pt.sfi` and `fci.pt.lang`. Leave
`CF_TLV_DER` off for EMV: its two-byte tags such as `9F02` are BER's
long form for a number below 31, which DER refuses.

### A format of your own

A program that has a file format already keeps it: it supplies a `cf_codec`,
one function that says what it reads. `examples/c/directives.c` is a whole one,
for the `Port 8888`, `Syslog yes`, `Listen ::1` that many daemons read:

```c
static cf_bool read_directives(const cf_blob* in, const cf_doc_sink* out, cf_error* err);

cf_builder_codec(b, &directives_codec);          /* or cf_builder_file_codec, for one file */
cf_builder_document(b, "daemon.conf", CF_RANK_USER_FILE, text, n, "directives", 0);
```

The function calls `begin_table` for the document, `scalar` for each value
with its name, `begin_array` and `end` for a list, and `end` at last. Three
things are worth knowing:

* `at`, the last argument of `scalar`, is the line and column. With them
  `explain()` and every refusal say `daemon.conf:4`; the file's name may be
  left NULL and is then the document's.
* `textual`, the one before it, says that the format has no types and the
  contract decides. A word of the format's own, `yes`, becomes a value of the
  type here, for the contract reads `true` and `false` alone.
* What the function itself refuses it says with `cf_error_set`: the document's
  name, `in->name`, as the source, and `file:line: ` before the message, as
  every other reader has it. The format is `cf_fmt`'s, not all of printf's.

A directive given again is an element of a list, and a list is one piece: the
example looks for those lines a second time. The contract, precedence, the
suggestion for a typo and the reports need nothing of the codec.

```text
refused: unknown key 'prot'; did you mean 'port'?
  set at daemon.conf:1
refused: daemon.conf:1: syslog takes yes or no
  set at daemon.conf
```

### Reading what is almost a format

1. A dialect with a standard has its own codec, as JSON5 and JSONC do.
2. A whole format of your own uses a `cf_codec` you supply.
3. A composition gives a base codec a repair, an event filter, or both.
4. Recovery inside a lexer is out of scope because it would expose the lexer's internals.

A composition exists when your program creates it and reads a source that
explicitly names it. Content detection skips it so the same document
keeps the same interpretation unless the program asks for a repair or
filter. `CF_WITH_COMPOSE` is on by default. The planned `misra` profile
turns it off.

For `{{a:1, b:2}}`, lend JSON5 the range between the extra braces. The
repair can return a slice of the original bytes.

```c
static cf_bool braces_repair(void* ctx, const cf_blob* in, cf_blob* out,
                             cf_error* err) {
    size_t first = 0, last = in->n;
    const char* space = " \t\r\n\v\f";
    (void)ctx;
    (void)err;
    while (first < last && in->p[first] && strchr(space, in->p[first])) ++first;
    while (last > first && in->p[last - 1] && strchr(space, in->p[last - 1])) --last;
    out->p = in->p;
    out->n = in->n;
    if (last - first >= 4 && memcmp(in->p + first, "{{", 2) == 0 &&
        memcmp(in->p + last - 2, "}}", 2) == 0) {
        out->p = in->p + first + 1;
        out->n = last - first - 2;
    }
    return CF_TRUE;
}
```

```c
static cf_compose spec = CF_COMPOSE_INIT;
static cf_codec composed;
spec.name = "json5+braces";
spec.base = cf_codec_by_name("json5");
spec.repair = braces_repair;
if (cf_codec_compose(&composed, &spec, &err)) {
    cf_builder_codec(b, &composed);
    cf_builder_document(b, "x.json", CF_RANK_USER_FILE, "{{a:1, b:2}}", 12,
                        spec.name, 0);
}
```

For `{a:{2}, b:{2}}`, a `braces` codec reads each inner table as an
unnamed scalar. The `unwrap` filter postpones each inner table's start.
If it sees the unnamed scalar, it forwards that scalar with the saved
name and drops the table's closing event. It forwards both events of an
empty table. The filter and its four callbacks are in
`lib/config/tests/test_compose.c`.

```c
static cf_bool unwrap(void* ctx, const cf_doc_sink* down, cf_doc_sink* up,
                      cf_error* err) {
    unwrap_state* state = (unwrap_state*)ctx;
    (void)err;
    state->down = down;
    state->depth = 0;
    state->pending = 0;
    up->ctx = state;
    up->begin_table = unwrap_table;
    up->begin_array = unwrap_array;
    up->scalar = unwrap_scalar;
    up->end = unwrap_end;
    return CF_TRUE;
}
```

Set the description's `name` to `braces+unwrap`, `base` to `&braces`,
`filter` to `unwrap` and `filter_ctx` to the address of an
`unwrap_state`. Make and register the codec as above and pass its name
to `cf_builder_document`. The result holds `a = 2` and `b = 2`.

The repair receives the original bytes, including any byte-order mark,
and lends either a range of those bytes or its own memory until the
decode returns. If the repair or filter keeps mutable state in its
context, use that context for one load at a time. Give configurations
that may load concurrently their own codec and context. Keep the codec,
description, base, name and contexts alive as long as a configuration
uses them.

Set all four document callbacks on the filter's upstream sink and use
the downstream sink's `ctx` when passing events on. Copy any member
name or text you keep past its callback. The root table's `end` is the
end of the document and the point to flush buffered events.

`explain("a")` gives a place such as `x.json (json5+braces):1:2` and
the report gives `"format": "json5+braces"` and `"format_how": "named"`.
Line and column refer to the repaired bytes. A repair can preserve both
by replacing each unwanted brace with a space.

With a repair and a UTF-8 base codec, the composition checks UTF-8
after the repair. The source rejects `CF_ENCODING_*` flags for that
composition and leaves a UTF-16 mark to the repair. A filter-only
composition over a UTF-8 base uses the ordinary input check. Binary
bases and bases that declare their own encoding keep their own rules.

`CF_WITH_COMPOSE=OFF` leaves a stub that reports `CF_E_CAPABILITY`.
Composition is currently a C API. The C++, Rust and Python bindings
will take these callbacks when the document events become public.

### A table of a shared file

A file that several programs share has a table for each, as `pyproject.toml` has
`[tool.myapp]`. `part` reads that table alone, as if it were the file, and `under`
puts what a file has under a key (2.9, D-293):

```c
cf_file_source_options o;
cf_file_source_options_init(&o);
o.part  = "tool.myapp"; /* [tool.myapp] port = 1 is the key port */
o.under = "server";     /* and with this server.port; each works alone */
cf_builder_file_with(b, "project", CF_RANK_USER_FILE, "pyproject.toml", &o);
```

What is outside the table is passed over, so its names need not be keys. A file
without the table has no keys, and a value or an array in its place is refused. In the
other languages: `filePart` (C++), `FilePart` (Go, .NET), `file_part` (Rust), and
`file(..., part=, under=)` in Python.

### A file that a value chooses

A program that works with one of several databases can have a file for each
(2.9, D-302):

```c
cf_builder_text(b, "db", "sqlite", 0u);
cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "conf/db-*.toml", NULL);
```

```
./myapp --db mysql                # also reads conf/db-mysql.toml
```

The value takes the place of the `*`, from whichever source it comes. It is a name of
letters, digits, `_` and `-`; with no value, no file is read. The file is read after
every other source and has the rank that it is given. It may have the key that chooses
the next such file, but it cannot give its own key another value.

The last argument is that of `cf_builder_file_with`: `under = "db"` puts what the file
has under `db`, and `CF_OPTIONAL` in `flags` allows a value without a file. A derived
configuration keeps the value; to change it, load again. In C++ it is `fileBy`, in
Python and Rust `file_by`, in Go and .NET `FileBy`.

### Letters, counts and arguments

`tool -vvx -p8080 in.txt out.txt` needs three things that a key's name does not say
(2.9, D-295):

```c
cf_def d;

cf_builder_int(b, "port", 80, 1, 65535, 0u);
cf_builder_alias(b, "port", "p");        /* -p 80, -p80 and -p=80 */

cf_def_init(&d, CF_TYPE_INT, "verbose");
d.flags = CF_COUNTED;                    /* each time adds one: -vv is 2 */
cf_builder_define(b, &d);
cf_builder_alias(b, "verbose", "v");

cf_builder_text(b, "from", NULL, CF_REQUIRED);
cf_builder_text(b, "to", ".", 0u);
cf_builder_argument(b, "from");          /* the first argument without a dash */
cf_builder_argument(b, "to");            /* and the second */
```

Letters that take no value are one word, and the last of them may take one: `-vvxp 80`.
`--verbose=5` sets the number and `--no-verbose` makes it 0. What is behind `--` is an
argument also when it begins with a dash. A list as the last argument takes all that
are left.

A program that names no argument has the rest of the command line to itself, as
before. With one named, an argument more than the program takes is refused, and
`cf_usage` begins with `Usage: tool [options] <from> [<to>]`.

In a struct they stand behind the field: `CF_FIELD_ALIAS(settings, "p")`,
`CF_FIELD_ARGUMENT(settings)`, and `CF_COUNTED` among the flags. In the other languages:

| | option | counted | argument |
|---|---|---|---|
| C++ | `cf::alias("p")` | `cf::counted` | `cf::argument` |
| Python | `cf.Alias("p")` | `cf.Counted` | `cf.Argument` |
| Go | `alias=p` | `counted` | `argument` |
| .NET | `[Alias("p")]` | `[Counted]` | `[Argument]` |
| Rust | `.alias("port", "p")` | `flag::COUNTED` | `.argument("from")` |
| a schema | `"x-alias": ["p"]` | `"x-counted": true` | `"x-argument": 1` |

### Commands

`tool serve --port 80` and `tool build --release` are one program with two sets of
keys. The key that names the command has `CF_COMMAND`, and the table of each name has
that command's keys (2.9, D-296):

```c
static const char* const commands[] = { "serve", "build", NULL };
cf_def d;

cf_def_init(&d, CF_TYPE_TEXT, "command");
d.flags   = CF_COMMAND | CF_REQUIRED;
d.allowed = commands;
cf_builder_define(b, &d);

cf_builder_int(b, "serve.port", 80, 1, 65535, 0u);
cf_builder_alias(b, "serve.port", "p");
cf_builder_text(b, "serve.root", NULL, CF_REQUIRED);
cf_builder_argument(b, "serve.root");
cf_builder_text(b, "build.profile", "debug", 0u);
cf_builder_alias(b, "build.profile", "p");
```

Behind `serve`, `--port` and `-p` are `serve.port`, and an option that the command does
not have is the program's own. The whole name, `--serve.port`, works in every place.
`-p` may be one key of `serve` and another of `build`. `serve.root` is required only
when the command is `serve`, and the same holds for a rule between keys.

Each key is still a key: a file has `[serve]` with `port = 80`, and the environment
`MYAPP_SERVE__PORT`. A command may have commands: `remote.what` with `CF_COMMAND` in the
table of `remote` makes `tool remote add`.

`cf_usage` of a configuration whose command is `serve` shows the usage of
`tool serve`. The completions that `configforge gen` writes for Bash, Zsh and Fish offer
what the command has.

In a program's own structs, each command is a struct under its name, and the one that
was given is read: `cf_fields_define_under(b, "serve", ...)`, then
`cf_fields_read_under(c, "serve", ...)`. In Python:

```python
class Tool:
    command: Annotated[Literal["serve", "build"], cf.Command]

parts = {"serve": Serve, "build": Build}
b = cf.define(cf.Builder(), Tool)
for name, part in parts.items():
    cf.define(b, part, under=name)
...
tool = cf.read(cfg, Tool)
job = cf.read(cfg, parts[tool.command], under=tool.command)
```

The key is `cf::command` in C++ (an enumeration with `CF_ENUM`, or `cf::among`),
`oneof=serve|build,command` in Go, `[Command]` on an enum in .NET, `flag::COMMAND` in Rust
and `"x-command": true` beside the `enum` in a schema.

### Headings in the usage, and hidden keys

The usage is one list until a table has a text (2.9, D-303):

```c
cf_builder_describe(b, "server", "Where it listens");
cf_builder_describe(b, "serve", "Answers requests"); /* a command */
```

```
Commands:
  serve
        Answers requests
  build

Options:
  --verbose
        default false

[server] Where it listens
  --server.port <int>
        default 8080
```

The keys are defined first. The tables of a list are `peers.*`. A man page, a sample
file, a schema (`description`) and the completions of Zsh, Fish and PowerShell have the
text too.

A key with `CF_HIDDEN` is in the schema and in none of the others. It is read and checked
like any other, and it is no secret: errors and reports name it.

A section of a struct says it in place: `(server, cf::doc("Where it listens"))` in C++,
`Annotated[Server, cf.Doc("...")]` or the docstring of the class in Python,
`[Description("...")]` in .NET, the `doc` tag in Go. Hidden are `cf::hidden`,
`cf.Hidden`, `[Hidden]` and `hidden` in the `cf` tag. The text itself is
`cfg.usage("myapp", "MYAPP_")` in each of them (`Usage` in Go and .NET).

### A null in a document

A key with `CF_NULLABLE` may be `null` in a document, which then says nothing about it: a
source below counts, or the default, or the key has no value (2.9, D-304). In JSON:

```json
{"port": null, "tags": null, "server": null}
```

`"type": ["integer", "null"]` in a schema sets the flag, and so does the type of a field:
`std::optional<int>`, `int | None`, `Option<u16>`, `*int` or `optional` in Go, `int?`.
A required key that may be null has to be there, and `null` is enough.

`server: null`, and `server:` with nothing under it in YAML, is an empty table and needs
no flag. Anywhere else a null is a value of the wrong type, and an error. `cf_explain`
shows a null with the outcome `null`.

### A path relative to its file

`data = "db"` in `/etc/myapp/app.toml` reads as a path beside that file, and a program
that opens it opens one under its working directory. With `CF_FILE_RELATIVE` the
key's value has the directory in front, `/etc/myapp/db` (2.9, D-294):

```c
cf_def d;

cf_def_init(&d, CF_TYPE_TEXT, "data");
d.flags = CF_FILE_RELATIVE;  /* or among the flags of a CF_FIELD */
cf_builder_define(b, &d);
```

It is the directory of the file that has the value: of a drop-in, and of an included
file. An absolute path and an empty text stay, and so does what the environment, the
command line and the definition give, which is relative to the working directory. A
list has it for each value. `cf_explain` also shows what the file says.

In the other languages: `cf::flags(CF_FILE_RELATIVE)` (C++), `cf.FileRelative`
(Python), `file-relative` (Go), `[FileRelative]` (.NET), `flag::FILE_RELATIVE` (Rust),
and `"x-file-relative": true` in a schema.

### Files that include files

A base file with per-environment overrides, or a fragment several files share,
is one file reading another. The syntax is a plain key of each format, so every
other tool still reads the file: `"$include"` takes the whole of a document and
`"$import"` a part of it, addressed by a JSON Pointer (RFC 6901).

```toml
# app.cfx.toml
"$include" = "base.toml"            # the whole of base.toml, here
port = 9000                         # after the member: it overrides base.toml's

[db]
"$import" = "shared.yaml#/database" # the part, under [db]: db.host, not db.database.host
```

```json
{ "$include": "base.toml", "port": 9000 }
```

It is off by default, because a configuration that makes the library open files is
a security decision. A source turns it on with its options, or with its name:

```c
cf_file_source_options o;
cf_file_source_options_init(&o);
o.extensions = CF_EXT_REF | CF_EXT_INCLUDE | CF_EXT_IMPORT; /* or cf_extensions_parse("all", ...) */
cf_builder_file_with(b, "app", CF_RANK_USER_FILE, "app.toml", &o);
cf_builder_file(b, "app", CF_RANK_USER_FILE, "app.cfx.toml", NULL, 0); /* the same, by its name */
```

A file named `app.cfx.toml` (or `.json`, `.yaml`: the last extension is still the
format's, so editors keep their highlighting) includes and imports; so does a drop-in
file named that way. `cf_extensions_parse("include,import", ...)` reads the names every
binding and `gen build --extensions` use.

* **Where the keys land.** At the member's place, as if the document had been
  written there: a key after the member overrides the included one, a key before it
  loses to it. Put the member first, as above.
* **Formats mix.** The included document is read by its own name's format, else by
  its content: a TOML file can include a JSON one.
* **A file that may be absent** (2.8, D-287) has a `?` behind its name:
  `"$include" = "local.toml?"`, and for a part `"$import" = "local.toml?#/db"`. Only
  absence is forgiven: a file that is there and cannot be read is an error.
* **Each file of a directory** that fits (2.8): `"$include" = "conf.d/*.toml"`. A
  `*` stands for any bytes, in the last part of the name only; the order is that of
  the names' bytes, so the last wins, as in a drop-in directory. A name that begins
  with a dot does not fit, no file that fits is no error, and a directory that is not
  there is one, unless a `?` is behind it. All the `*` of a source take at most
  4,096 files. `$import` takes none.
* **What it may reach.** The file's own directory and below (`root` moves it), a
  depth of 16 (`max_depth`; 0 is the most there is, 256, for which a thread needs about 1 MiB of stack), and never itself: a cycle is refused
  whatever the depth. An absolute path or a `..` that leaves `root` is refused.
  In a drop-in directory read with `CF_TRUSTED_DIR` the included file and the
  directories on the way to it are held to its rules.
* **Provenance.** `explain()` names the included file and line. A change in an
  included file is seen by `cf_changed`, the watchers and `cf_live`, and so is an
  absent one that comes, and a file that comes to a `*` or goes from it.
* **Another place to read from.** `cf_include_loader` replaces the file loader: a
  function that gets the name as written and the including document's name and
  returns the bytes, from memory, an archive or a store. It gets a name without its
  `?`, and says that there is no such document by `CF_TRUE` with no name; a `*` is
  its own to read.

C++ has `Builder::fileWithOptions(name, rank, path, "include,import", root, maxDepth)`
and Rust `Builder::file_with(..., "include,import", root, max_depth)`.

### Simple expressions

With the `expr` extension on (`cf_extensions_parse("expr", ...)`, `CF_EXT_EXPR`, or a
file named `app.cfx.toml`) a string value that holds `${= expression}` is evaluated, so
the file stays valid TOML, JSON or YAML:

```toml
port = "${= 8000 + 80}"                              # the integer 8080
url  = "http://${host}:${= ${base.port} + 80}/"      # a text
```

* **What it knows.** Integers, reals, texts in single quotes (a doubled quote writes
  one), parentheses, unary `-` and `+ - * /` with the usual precedence. `+` joins two
  texts. No functions, loops or conditions: for more, use CUE, Pkl, Jsonnet or Dhall in
  front of the library.
* **Types.** int and int give int (`7 / 2` is refused, `7.0 / 2` is 3.5); an int and a
  real give a real; a text and a number are refused (`cannot add text and int`).
  A value that is only one expression is typed by the key's definition.
* **Bounds.** `expr_max_ops` (256 by default, 0 unlimited) bounds the operations of one
  expression; overflow, division by zero and a non-finite real are `CF_E_CONVERT`, with
  the reason `expression`, the key, the place and the column. A sensitive key's error
  quotes nothing.
* **Off by default.** Without the extension a `${=` is read as before: a reference to a
  key `=...`, refused by the key rules. `$${=` is a literal.

### Files in another encoding

Inside the library every text is UTF-8 (D-108). A file written in another
encoding is read when the program names it: a `CF_ENCODING_*` value in the
flags of the source, which recodes the bytes to UTF-8 as they are read and
before anything else looks at them.

```c
/* app.ini was written in Windows-1254, one byte a letter: ad=Sukru, with its Turkish letters */
cf_builder_file(b, "file", CF_RANK_USER_FILE, "app.ini", NULL, CF_ENCODING_WINDOWS_1254);
```

There are seven names, and `cf_encoding_by_name` knows each, and the
aliases, in any case of ASCII letters (`cf_encoding_name` gives the
canonical one back):

| Flag | Name | Also |
| ---- | ---- | ---- |
| `CF_ENCODING_UTF8` | `utf-8` | the default; nothing is recoded |
| `CF_ENCODING_ISO_8859_1` | `iso-8859-1` | `latin1` |
| `CF_ENCODING_WINDOWS_1252` | `windows-1252` | `cp1252` |
| `CF_ENCODING_WINDOWS_1254` | `windows-1254` | `cp1254` |
| `CF_ENCODING_ISO_8859_9` | `iso-8859-9` | `latin5` |
| `CF_ENCODING_UTF16LE` | `utf-16le` | |
| `CF_ENCODING_UTF16BE` | `utf-16be` | |

The flag goes to a file, a document the program holds
(`cf_builder_document`), an environment variable that holds one
(`cf_builder_env_document`), a `.env` file and a drop-in directory, where
it is the encoding of every file in it. A secrets or credentials
directory, the registry, a store, preferences and a replayed report take
none: an encoding given to them is refused as any flag the library does
not know is. In C++ it is the last argument of `Builder::file`
(`.file("file", rank, "app.ini", 0, 0, "windows-1254")`), in Rust the last
of `Builder::file` (`Some("windows-1254")`), in Python
`Builder.file(..., encoding="windows-1254")`; a name the library does not
know is the binding's usual error.

A byte-order mark is a declaration, not a guess. UTF-8's is skipped, as
before. UTF-16's, in either byte order, makes the file UTF-16 and it is
recoded without being named. UTF-32's is refused by name, and the refusal
says to convert the file. Nothing else is detected: a file is in the
encoding the program names, and in UTF-8 when it names none.

A byte that has no character in the encoding is refused where it stands,
with its line and column counted in the file's own units (bytes, or
two-byte code units for UTF-16): `app.ini:2:3: byte 0x81 has no character
in windows-1252`, `an unpaired UTF-16 surrogate 0xD800`, `ends in half a
UTF-16 code unit`. Nothing is replaced. XML, which declares its own
encoding, and CBOR and TLV, which have none, are left alone, and an
encoding named for a file read as one of them is refused.

A source says what its last load read: `cf_source_file_encoding` (`"utf-8"`,
`"windows-1254"`...), and the report writes it as `"encoding"` next to the
source's format, only when it is not `"utf-8"`, so the report of a UTF-8
file is what it was. A drop-in directory and a `.env` file say nothing
yet.

Converting a file for good. Naming the encoding on every run keeps a
legacy file legacy. `configforge codec recode app.ini --from windows-1254
--out app.utf8.ini` writes the same file in UTF-8, its bytes recoded and
nothing else changed, to be reviewed as a diff; `configforge codec recode
app.ini --check` lists whether a file is UTF-8 and, when it is not, says
what it may be. See "Converting a file to UTF-8" in `docs/Tools.md`.

### Bytes that are not UTF-8

A file with no encoding named is UTF-8, and bytes that are not are
refused, never replaced and never guessed at. Every text format does it -
JSON, JSON5, TOML, YAML, INI, `.properties`, `.env` - and so do the
response files (`@file`), the value of an environment variable that maps
to a key, an option's value on the command line, and the program's own
values (the memory source's pairs and a definition's defaults). The
refusal has the form every reader's has, the place of the first byte that
is not UTF-8, lines counted by LF and columns in bytes from 1:

```text
app.ini:2:6: byte 0xDE is not valid UTF-8; it may be windows-1254 (Turkish): read it with CF_ENCODING_WINDOWS_1254, or the encoding windows-1254 in the tools
```

The hint is the one place that looks at what the bytes might be. It is
made from the bytes of the whole input that are not part of a valid UTF-8
sequence, and it is only a hint: it never changes a value. If the input
also holds valid multi-byte UTF-8 it mixes encodings and gets no hint;
else a byte among 0xD0, 0xDD, 0xDE, 0xF0, 0xFD and 0xFE (Turkish letters)
names `windows-1254`; else one from 0x80 to 0x9F names `windows-1252`;
else `iso-8859-1`. The check is `cf_encoding_check`, which a program can
call on its own bytes.

A file whose format is left to its content is checked first, so it gets
this refusal and not "cannot tell the format". A variable that maps to no
key is never looked at, so an unrelated one cannot stop a start; its
message names the variable (`env APP_NAME:1:4: ...`), never the value. An
option's value is named `argument 3`, and a positional argument, which
belongs to the program, is not checked. XML is read by the encoding it
declares, and the binary formats check the text strings they hold. The
contents of a secrets or credentials directory are opaque bytes the
library never parses or prints, and are not checked.

### Reading in the caller's buffer

A program that has a JSON or CBOR document in memory, and no use for the
bytes afterwards, can let the reader work in them. `cf_codec_decode_insitu`
unescapes each JSON string over its own bytes, ends it with a NUL where its
closing quote was, and hands the sink a pointer into the buffer: no copy,
and no `reserve_text` call, so a sink with no text storage reads strings of
any length. CBOR's text strings are pointers into the buffer as well, by
their length and not ended by a NUL; one sent in chunks is gathered over its
own bytes.

```c
char*   buf = read_whole_file("state.json", &n);   /* the program's own */
cf_bool ok  = cf_codec_decode_insitu(cf_codec_by_name("json"), buf, n,
                                     "state.json", &sink, &err);
/* buf is no longer the document: the strings the sink kept point into it */
```

The strings live as long as the buffer, unchanged. After the call, read or
refused, the buffer's bytes are not the document any more: copy it first to
keep it. Other formats, JSON5 among them, refuse with `CF_E_CAPABILITY`;
so does every call in a build without `CF_WITH_INSITU`, which is on in
every profile but `minimal` (M-16, D-181).

### Compressed input

With `CF_WITH_COMPRESS` a file, a document, a drop-in directory, an included
file and an image file are read compressed as they are plain:

```c
cf_builder_file(b, "app", CF_RANK_USER_FILE, "app.toml.gz", NULL, 0);
```

The last extension names the method and the one before it the format; a file
whose name says nothing is known by its first bytes. Every place in it, in an
error or in `cf_explain`, reads `app.toml.gz (gzip):3:5`, lines counted in
the unpacked text, and the report adds `"compression": "gzip"`
(`cf_source_file_compression`). A source's flags can say more:
`CF_COMPRESSED_GZIP` and `CF_COMPRESSED_ZSTD` ask for that method and refuse
other bytes, `CF_COMPRESSED_NONE` refuses compressed ones. One layer is
unpacked; a document compressed twice is refused. An overrides file is never
compressed, and neither is a `.env` file or a variable.

`cf_write_file`, `cf_write_new_file` and `cf_emit_file` pack what they write
when the path's last extension is a method's: `cf_write_file(c,
"app.toml.gz", NULL, &err)` writes TOML, packed. The name chooses, since
neither method is the better one everywhere: every tool opens gzip, and zstd is
smaller and faster where its reader knows it. For bytes of the program's own,
an image from `cf_image_write` for one, `cf_pack` takes `cf_gzip_packer()` or
`cf_zstd_packer()`. The output holds no name and no time, so the same bytes in
are the same bytes out for one zlib or libzstd and one level (D-201), and the
fingerprint and an image's digest are of what was packed.

A codec of the program's own gets the bytes as they are, and may unpack them
itself, unless a flag names the method.

A method of the program's own, or a built-in one with other bounds, goes to
`cf_builder_unpacker` before the files it is for:

```c
static cf_unpacker small; /* outlives the configuration */

small                   = *cf_gzip_unpacker();
small.defaults.max_size = 65536;
cf_builder_unpacker(b, &small);
```

Many small files of one kind are compressed best with a zstd dictionary
made from them: `configforge codec train conf/*.toml --out conf.dict` (or
`zstd --train`), then `zstd -D conf.dict`. zstd advises samples of about a
hundred times the dictionary's size. Any file is a dictionary, too: one
document, or better the version of the file the reader already has, needs no
training. To read them, a copy of the built-in method points to its bytes:

```c
static cf_unpacker        mine;
static cf_zstd_dictionary dict; /* both outlive the configuration */

dict.size     = sizeof dict;
dict.bytes    = dictionary;
dict.n        = dictionary_n;
dict.max_size = CF_UNPACK_DICT_MAX; /* 1 MiB; 0 is any size */
mine          = *cf_zstd_unpacker();
mine.data     = &dict;
cf_builder_unpacker(b, &mine);
```

A file that names another dictionary is refused with both ids, and one that
names none is read all the same.

xz and lz4 frames are read too, with `CF_WITH_LZMA` and `CF_WITH_LZ4`, by
`cf_xz_unpacker()` and `cf_lz4_unpacker()`; neither has a flag of its own, and
neither is written: a path that ends in `.xz` is refused. liblzma may take
16 MiB while it works, which `xz -6` (its default) and below fit; for a file
made at `-7` and up, register a copy with a larger `defaults.window`.

gzip needs `CF_WITH_ZLIB` and zstd `CF_WITH_ZSTD`. Where zlib cannot be linked,
`CF_WITH_INFLATE` reads gzip with a decoder of the library's own: about 3 KB of
code, slower, and with nothing to write gzip with. Every member or frame is
read, its check values held to, under a bound that refuses a bomb: 64 bytes
out for one in, past the first 1 MiB, and 256 MiB at most, each a member of
`cf_unpack_options`. Without a source, the result is a buffer for any reader:

```c
const cf_unpacker* known[2];
const cf_unpacker* u;
cf_arena*          ar = cf_arena_new(NULL, 0);
unsigned char*     text;
size_t             n;

known[0] = cf_gzip_unpacker();
known[1] = cf_zstd_unpacker();
u        = cf_unpack_detect(known, 2, in, in_n, "app.toml.zst");
if (u != NULL && !cf_unpack(u, NULL, in, in_n, ar, &text, &n, &err)) {
    fprintf(stderr, "%s\n", err.message); /* damaged, a bomb, not built in */
}
```

A build without these options links no
compressor, and a program that has zlib of its own reads a `.toml.gz`
with the recipe above: a composition whose repair inflates. The repair
receives the compressed bytes in `in`, which are not text, and lends the
inflated text in `out` until the decode returns; the TOML codec reads it.
`examples/c/inflate.c` is the whole program, run by the suite where zlib
is found.

```c
static cf_bool gz_repair(void* ctx, const cf_blob* in, cf_blob* out,
                         cf_error* err) {
    /* inflateInit2(&zs, 16 + MAX_WBITS) reads gzip framing; inflate into
       a buffer kept in ctx, and stop with cf_error_set past your limit */
    ...
    out->p = (const char*)text;
    out->n = used;
    return CF_TRUE;
}
```

Make and register the codec as for `json5+braces`, with `base` set to
`cf_codec_by_name("toml")` and a name such as `toml+gzip`, and pass that
name to `cf_builder_document` with the file's bytes.

The limit on the inflated size is your program's: the example uses 1 MiB
because it is the program's bound, not the library's. The composed codec
is named only, so it is never chosen from content, and read only. It
shares no bound with anything else.

### Small files

A compressed file has a fixed cost. gzip puts 18 bytes around the data; a
zstd frame has a mark of 4 bytes, a header of at least 2, 3 for each block
and, as this library writes it, a checksum of 4. A file of a few dozen
bytes comes out longer than it went in.

On this repository's own 119 configuration files (2026-12-15,
[the table](research/compression.md#86-measured-on-this-repositorys-own-files-y-48)):

* Under 128 bytes gzip made the files 145.2% of the text's size and zstd
  131.6%. The same content as CBOR was 59.2%, and that packed with zstd
  92.2%.
* From 128 to 1,023 bytes gzip made them 48.0% and zstd 49.0%. CBOR alone
  was 68.4%, and packed with zstd 42.4%.
* The larger the file, the more both methods save: 26.8% and 28.8% from
  8,192 bytes on.

So a file under about 128 bytes is best left as it is, or written as CBOR
(`configforge codec convert app.toml --to cbor`) or as an image
(`cf_image_write`), and not compressed. A larger one is worth compressing
as text: gzip is what every tool opens, zstd is what a program that reads
both through this library may as well take. CBOR packed with zstd is smaller
still, but the comments and the layout of the text are gone from it.

What `convert --to cbor` writes is RFC 8949's preferred serialization
(section 4.1): each number in the shortest form that holds it. Its maps and
arrays have no length in front, and its keys are in the document's order, so
it is **not** the deterministic encoding of section 4.2. One document gives
the same bytes on every run; two with the same content and another order of
keys do not. A digest of the file is a digest of that file, and
`cf_fingerprint` is the one of the content.

### A file with names that are no keys

A key has small letters, digits, `_` and `-`. It may also have a `:` inside a
name and a `#` at the start of one, as XML's `xmlns:p` and `#text` have them.
The file of another program may have `Label` or `creation date`, and is refused.
Ask for its names to be made into keys:

```c
cf_builder_file(b, "launchd", CF_RANK_SYS_FILE, "job.plist", NULL, CF_FOLD_NAMES);
```

There is one rule: a letter A to Z is a small one, and what is no letter, digit,
`_`, `-` or dot is `_`, one for as many as stand together. `Label` is `label`,
`creation date` is `creation_date`, `Size (MB)` is `size_mb_`; `ServerPort` is
`serverport`, for where a word begins is not guessed. In XML
`xsi:schemaLocation` is `xsi_schemalocation` and `#text` is `_text`, so a Maven
`pom.xml` loads with the flag. A dot is between two tables, as it is without it.

Two names of one table that are one key are refused, with both and where each
is: `job.plist:3:5: 'Label' is the key 'label', and so is 'label' at
job.plist:9:5`. For a table the place is its first value's. The flag is for a
file, a document in memory and a drop-in directory, each for itself, and what a
file includes is read by the file's rule. An overrides file cannot have it: its
names are written back as they are.

### Reading a large file

A file source is read whole, and its bytes are given back when its keys have
been taken. On a machine with no room for the file even that long, ask for a
stream:

```c
cf_builder_file(b, "limits", CF_RANK_USER_FILE, "limits.json", NULL, CF_STREAM);
```

The file is then read a window at a time (`CF_STREAM_WINDOW`, 4096 bytes), and
what is held is the window, the longest value and the keys that are kept. The
keys, their places and the refusals are the same but for this:

* The file is read once. One that is written to meanwhile is refused with
  "changed while it was read", where the whole read tries again.
* In TOML an array of tables that is opened again after another table is
  refused; write its `[[blocks]]` together.
* A refusal does not guess at what else the file may be, or in which encoding.

Every format reads as a stream but XML, and YAML through libyaml or libfyaml.
Those files, and one that has to be seen whole for another reason - its format
is told by its content, it is compressed, it is not in UTF-8, it includes others,
or it is an overrides file - are read whole as without the flag, and so is every
file on `CF_PLATFORM=none`, which cannot say how large a file is or whether it was
written to meanwhile. The flag is never an error.

The stream readers are 7 KB of a small program. The profiles `minimal`,
`embedded-json` and `embedded-cbor` leave them out: `CF_WITH_STREAM=ON` brings
them back, and without them every file and every feed is read whole.

### A document as a tree

A configuration is keys and values; a document is what a file holds,
repeated names and order included. `cf_dom_read` reads one through any
codec into a read-only tree (`configforge/cf_dom.h`, `CF_WITH_DOM`, off
only in the minimal profile), which a program walks as often as it
likes and writes back through any encoder:

```c
cf_dom* dom = cf_dom_read(cf_codec_by_name("ini"), &blob, NULL, &err);
if (dom != NULL) {
    const cf_dom_node* s;
    for (s = cf_dom_first(cf_dom_root(dom)); s != NULL; s = cf_dom_next(s)) {
        size_t n;
        const char* name = cf_dom_name(s, &n); /* both [a] of a file with two */
        /* cf_dom_find(s, "port", 4), cf_dom_value(), cf_dom_at() ... */
    }
    cf_dom_free(dom);
}
```

The tree refuses what the reader refuses, in its words, and is never
partial. Each value keeps its place (`cf_dom_at`); a table or an array
has none, because no reader gives one for opening it. To edit a file
and keep its comments, use `cf_edit`; the tree has no setters (D-179).

### A few values of a large document

A program that wants three keys of a five-megabyte JSON document need not read the
rest. When it knows which, it asks for them at once, and the reading ends at the last:

```c
cf_pick want[2] = {{0}};
want[0].path = "server.port";
want[1].path = "hosts[2].name";     /* ["a.b"] for a name with a dot in it */
if (cf_lazy_pick(cf_codec_by_name("json"), &blob, want, 2, arena, &err) &&
    want[0].found) {
    /* want[0].value.u.i; want[1].raw is the value's own bytes */
}
```

Nothing is kept, and what lies between is passed over unchecked: 4.6 times as
fast as the index below on a mixed document of 1 MB, and at once when the values are
near the start (D-337).

To look around in a document, or in one of CBOR or JSON5, `cf_lazy_open` (`configforge/cf_lazy.h`, `CF_WITH_LAZY`, off
only in the minimal profile) finds where every value is and reads none;
`cf_lazy_value` reads the one it is given:

```c
cf_lazy* z = cf_lazy_open(cf_codec_by_name("json"), &blob, NULL, &err);
cf_lazy_ref at;
cf_value    v;
if (z != NULL && cf_lazy_member(cf_lazy_root(z), "server", 6, &at) &&
    cf_lazy_member(at, "port", 4, &at) && cf_lazy_value(at, &v, &err)) {
    /* v.u.i */
}
cf_lazy_free(z);   /* the blob is borrowed until here */
```

Three keys of a large document cost half or less of what its whole tree
costs, and an eighth of the memory (`docs/Performance.md`, "The ways to read"). What is
found out is found out when it is needed: brackets, commas, names and the ends
of strings when the document is opened, and whether a number is a number when
it is asked for. A malformed value nobody asks for is therefore never
reported: to validate a document, read it whole. A refusal is the reader's own,
with its line and column. JSON5 is read this way too; TOML, YAML, INI and the
others refuse, since their structure is only known by reading them (D-180).

## 9. Secrets

A document that cannot be read is refused with its line and column, and without the
text that was there: a password that lacks its quotes is what is there most often.

Define a key `CF_SENSITIVE` and its value never appears in a diagnostic:
`explain()`, `inspect()`, `cf_diff_text`, a validation message and a
value-blind report all show that it exists and where it was set -
`<sensitive>` - and not what it is.

A text whose name says the same is hidden too, marked or not: one that ends in
`password`, `passphrase`, `secret`, `token`, `api_key`, `access_key` or
`private_key` (2.15, D-329). `CF_NOT_SECRET` says of a definition that the name
misleads. Mark a real secret all the same: only `CF_SENSITIVE` keeps it out of a
plain key's `${...}` and out of an image.

To show one on purpose, call `cf_explain_revealed`: the same text with the values
in it. The library never does, and who reads it then is yours to answer for.

A per-key policy, `{ "env", NULL }`, says the environment is the only place it may
come from; a password someone committed to the file is then refused and
shown as refused, which is how it gets noticed (`examples/c/secrets.c`):

```text
db.password = <sensitive>  (text)
  env         <sensitive>           selected   SECRETS_DB__PASSWORD
  file        <sensitive>           rejected: policy: 'db.password' may only be set from env   secrets.ini:3:1
```

Where secrets are handed over as files - Docker and Kubernetes mount
them in a directory, systemd passes credentials in
`$CREDENTIALS_DIRECTORY` - `cf_builder_secrets` reads the directory one
file a key, so a secret never passes through the environment, where
every child process can read it. `db.password` is `db.password`, and a
file named as its variable would be (`MYAPP_DB__PASSWORD`, with the
prefix `MYAPP_`) maps as the environment's does; the trailing newline
`echo` leaves is dropped, and explain() names the file:

```c
cf_builder_secrets(b, "secrets", CF_RANK_ENV, "/run/secrets", "MYAPP_", CF_OPTIONAL);
```

A value explains itself as the file it came from, so the file must be
one nobody else could have put there (D-83). A secrets or credentials
directory that a user other than its owner and root can write to, or
that holds a file they can, is an error naming it; a group may write only
when it is the owner's own private group, as a umask of 002 makes it. A
sticky directory everybody can write to - a Kubernetes mount, with or
without a pod's `fsGroup` - is read
when each entry belongs to root, to the directory's owner or to the
program's user. Docker's `/run/secrets`, Kubernetes' mounts and systemd's
credentials pass as they are. `CF_ANY_WRITER` reads such a directory all
the same, when the program knows who can write to it and accepts that;
`CF_TRUSTED_DIR` holds a drop-in directory (`cf_builder_dir`) to the same
rule, which it is not by default. Windows cannot say who may write in
modes, so there a secrets directory is read unchecked and a drop-in
directory asking `CF_TRUSTED_DIR` is refused for it
(`cf_platform_has_trusted_dir`).

A secret's digest - what a value-blind report, a full report and the
fingerprint say of it, so that "it changed" has an answer - is an unkeyed
FNV-1a unless the program gives a key, and over a PIN that can be tested
against every guess in a moment. `cf_builder_digest_key(b, key, 16)` makes
it SipHash-2-4 under a 16-byte key, written `sip24:<key id>:<16 hex
digits>`, which cannot be tested without the key; reports made under one
key still compare, and the key's id tells two keys apart without showing
either (D-85). The key is the program's to keep, as it keeps any secret:
read it from a secrets directory or a credential store (the same
`cf_builder_secrets` and its files), not from a file in the source or the
environment, and give every instance of one deployment the same one. The
bytes are copied, wiped with the configuration and kept by a derived one.

The memory a
configuration releases is zeroed first, so a password does not survive
into the next allocation or a core dump; for a buffer you own,
`cf_arena_wipe` does the same. Doctor reports a secret passed on the
command line, where `ps` shows it to everyone (CFD007).

### systemd's credentials

A service given `LoadCredential=`, `SetCredential=` or
`ImportCredential=` finds each credential as a file in the directory
`$CREDENTIALS_DIRECTORY` names. `cf_builder_credentials` is the secrets
directory pointed there: the variable is looked up at every load, the
names map and the newline is dropped as above, and every value says it
came from systemd - `systemd credential db.password
(/run/credentials/app.service/db.password)` in explain() and in a report -
so it is never mistaken for a file somebody put in a directory. With
`CF_OPTIONAL` a program started outside systemd, where the variable is not
set, reads nothing from it; without, that is an error naming the
variable. A variable that is set must name a directory, optional or not
(D-80).

```ini
[Service]
ExecStart=/usr/bin/app
DynamicUser=yes
LoadCredential=db.password:/etc/app/db.password
SetCredential=api.region:eu-west-1
Restart=on-failure
```

```c
cf_builder_credentials(b, NULL, CF_RANK_ENV, "MYAPP_", CF_OPTIONAL);
```

### macOS's user defaults

A macOS program keeps its settings in the user defaults, a domain named
like the application (`com.example.app`) that `defaults write
com.example.app Server -dict Port -int 9443` fills. `cf_builder_preferences`
reads a domain as a document: a dictionary is a section and an array a
list, so `Server/Port` is `server.port`, and every value says where it
came from - `defaults com.example.app Server/Port` in explain() and in a
report - so it is the place a person looks with `defaults read`. The scope
read is the current user's, on any host, what `defaults read <domain>`
shows; the other scopes (this host only, any user, a managed profile) are
not read, so precedence between them stays the program's ranks. A string
is text the contract types (`defaults write` writes strings unless told
`-int`); a date or data value is refused by name. A domain with no values
is an error, and nothing with `CF_OPTIONAL`. It is built only with
`CF_WITH_PREFERENCES`, off by default because it links CoreFoundation;
without the option, or off macOS, it fails by name, `CF_OPTIONAL` or not
(D-87).

```c
cf_builder_preferences(b, NULL, CF_RANK_USER_FILE, "com.example.app", 0);
```

## 10. Changing, saving, reloading

A configuration never changes once built. Changing a value derives a new
one, under the same contract, with the change recorded as a source of
its own:

```c
static const cf_pair change[] = {{"server.port", "9000"}};
cf_config* next = cf_derive(cfg, "settings", change, 1, &err);
```

Writing what somebody configured - and not the defaults, which a later
release may want to move - is `cf_emit(cfg, "json", CF_EMIT_CONFIGURED,
0, buf, cap, &err)`. To put it in a file, use `cf_emit_file(cfg, path,
"json", CF_EMIT_CONFIGURED, 0, NULL, &err)`: the file is replaced whole or
not at all, with one sync a save by default, and a `cf_file_options` in place
of the NULL changes how it is buffered and synced. If
the format argument to `cf_emit_file` is NULL, the target file extension
chooses the format; an unrecognized or missing extension needs an
explicit format. Writing never guesses from an existing file's contents.

A file the library owns can do the saving itself. `cf_builder_overrides(b,
"user", CF_RANK_USER_FILE, "settings.json")` reads the file like any other,
missing until the first write, and once the program grants it with
`cf_builder_writable(b, "user")`, `cf_write(cfg, "user", items, n, meta,
&err)` reads the file again, applies the change, checks it against the
contract and writes the whole document back in its format: JSON, TOML, INI,
YAML or CBOR, by the file's name. Three things follow from the library
owning it. The first write of a file a person wrote loses its comments and
its layout; editing a person's file in place is a different thing, still to
come. One writer is the case it is made for: another process writing the
same file between the read and the replace makes the write start again, up
to three times, and only then is it refused. And `meta` is not kept, since
a file has no place for it; a store keeps it (D-128).

The first write makes the file with the mode the program's umask leaves or, when
it writes a sensitive key, with mode 0600 whatever the umask; every later one keeps
the mode it has. A file made without a secret that will take one later is to be
given mode 0600 beforehand. Windows gives the file its directory's access list.

A writable source cannot use include, import or expression extensions; a
whole-document rewrite cannot preserve their origin. Removing only part of
an array is refused rather than reported as a successful write. CBOR
semantic tags 0, 1 and 32 and non-finite numbers can be read but not written back:
the save is refused without changing the file. The self-described CBOR
marker (55799) is not a value type and may be dropped on rewrite. A save
does not collapse repeated assignments to an unrelated key: an earlier
value may still be used as a fallback. Explicitly setting or deleting
that key replaces or removes those assignments.
`examples/c/settings.c` is the whole cycle through such a file: read,
explain, set, save, notice the file change.

What is written is the document the keys describe, and it reads back as
the same keys. A group of keys is written as an array when it is exactly
one: the indexes 0, 1, 2 and on with none missing, as the readers write
them, and a `count` that says how many there are, and nothing else. Its
members come out in index order, whatever they are. Any other group is a
table: `pool.count` and `pool.size` are a table with a member called
`count`, and so are indexes with one missing, or a `count` that does not
match them, written as the keys they are. The flat keys cannot tell two
pairs of documents apart, and write each as the array: `{"count": 0}` and
`[]`, and `{"0": "a", "count": 1}` and `["a"]`. An element at or past the
count is not in the configuration at all, and is not written either.

INI's arrays are the ones INI files already have - PHP's `parse_ini_file`
(D-60), not a syntax of this library's:

```ini
ports[] = 80          ; one element more
ports[] = 443
ports[1] = 8443       ; the element at index 1, as C assigns one
```

The `name[]` lines of one array go together, and a second run of them
further down the section is refused, since it would overwrite the
first. An array of values is written that way; an array of tables, of
arrays, or an empty one has no such form, and is refused by name before
anything is written - but only when what is being written has one: an
array that `CF_EMIT_CONFIGURED` or `CF_EMIT_FROM_RANK` leaves out does
not count.

What a format cannot hold is refused, never written as something else:
TOML has no null; YAML takes only valid UTF-8; INI has no line break
inside a value. A value INI would read differently bare - empty, with a
space at either end, or holding `"`, `#` or `;` - is written in quotes.

JSON and TOML string values are limited by the configuration's arena,
not `CF_MESSAGE_MAX`. Their readers use a reusable workspace owned by
the flattener; a fixed arena refuses exhaustion rather than falling
back to heap allocation. A custom document sink provides `reserve_text`
for decoded strings longer than 255 bytes, advertises its size, and
copies any text it needs to retain beyond the scalar callback.

A literal `${` in a resolved text value is written as `$${`, including
one supplied by a program's default. Loading the emitted configuration
undoes that escape exactly once, preserving the value. This is a
configuration-level rule: `cf_doc_emit` and the codecs themselves write
raw document values, as provenance reports require.

A key that is both a value and a container, `a` and `a.b`, remains legal
in the flat key space but cannot be written together. Emission refuses
it as `CF_E_KEY` and names `a`, rather than writing duplicate names.
Selecting only one side with `CF_EMIT_FROM_RANK` is still writable.

These correct three round-trip limitations present in the 1.0.0 release.

A document nests as deep as a reader takes, `CF_MAX_DEPTH` levels with
the document itself the first, which is tables and arrays 31 levels
inside it by default. Every format writes all of that, and a
configuration one level deeper is refused in every format in the same
words, `CF_E_KEY` and "the document nests deeper than 32 levels": a file
nested more deeply than that could not be read back. A refused `cf_emit`
leaves an empty string in the buffer, not the front of a document.

Noticing a change is a question you ask, never a callback - the library
owns no thread. `cf_changed(cfg)` asks whether a file it read has moved
on. A program with an event loop opens a `cf_watcher` and waits on its
descriptor (`cf_watcher_fd`, or `cf_watcher_handle` on Windows); one
without calls `cf_watcher_wait(w, timeout_ms)`. Then it rebuilds from the
same recipe, logs what changed, and swaps. `examples/c/reload.c`:

```c
next = load(&err);
if (next != NULL) {
    cf_diff_text(cfg, next, changes, sizeof changes);   /* the log line */
    /* or cf_diff_json: one JSON object a change, for a log pipeline */
    cf_config_free(cfg);
    cfg = next;
}
```

```text
reloaded:
db.password: changed, <sensitive> (file reload.toml:6:12)
pool.size: 4 -> 16 (file reload.toml:4:8)
server.port: 8080 -> 9443 (file reload.toml:2:8)
```

A reload whose new file is broken fails to build, and the program keeps
the configuration it has.

A change that has to survive a restart goes to a **store**, never into a
hand-written file: hand-written files keep their comments and layout
because nothing but a person writes them. `cf_builder_store` reads a
SQLite store (`CF_WITH_SQLITE`) as a source, and `cf_write` writes typed
values to it in one transaction - every item or none - with a note of
who, when and why, shown by `explain()` as where the value was set:

```c
cf_builder_store(b, "store", CF_RANK_USER_FILE, "app.db", CF_OPTIONAL);
cf_builder_writable(b, "store");     /* every source is read only until granted */
cfg = cf_builder_create(b, &err);
...
cf_write_item item;
item.key = "log.level";
cf_value_text(&item.value, "debug", 5);
if (!cf_write(cfg, "store", &item, 1, "admin, 2026-10-24: incident 42", &err)) {
    /* not written, and err says which question said no */
}
```

Before anything is written, `cf_write` asks whether the source can be
written (only a store can), whether the program granted it, and whether
the contract would accept each value from it - the same rules that read
it back, so `"verbose"` for a level that allows `debug, info, warn` is
refused, and so is any key whose policy says it may only come from the
environment. `cf_store_set` writes a store without asking, for
provisioning one before the program runs.

A store that does not exist yet is created readable and writable by its
owner alone (mode 0600 on POSIX, a protected owner-only access control
list on Windows), whatever the umask says, because it may hold secrets.
A store that already exists keeps the mode it has.

For an APPEND list, `cf_write` and `cf_edit` address the final list:
updating `tags.2` may write `tags.0` in its contributing store. A store
without a count can instead set or delete final-index patches. Count
changes, deleting a contributing element, and patching another
contributor from a count-bearing store are explicitly refused before
any item is written. Structural changes need a complete source-local
update during provisioning; `cf_store_set` bypasses grants and
validation and is not an administration-page substitute for `cf_write`.

```text
log.level = "debug"  (text)
  store       "debug"               selected   app.db: admin, 2026-10-24: incident 42
```

A change made at run time - an operator raising the log level from an
admin page - is the same `cf_derive`. A request already in flight keeps
the snapshot it started with, the change meets the same contract a file
would (0 workers is refused, and the running configuration is left as it
was), and the next morning `explain()` says who did it and what it was
before (`examples/c/runtime.c`):

```text
log.level = "debug"  (text)
  admin       "debug"               selected
  service.ini "info"                shadowed   service.ini:2:1
  default     "warn"                shadowed
```

### Create, update, delete: one edit

`cf_write` writes a list of values. An administration page wants the
four verbs: read is the snapshot's, and `cf_edit` gathers the other
three into one change - set a key, set another, delete a third so the
file under the store supplies it again - and commits it whole:

```c
cf_edit* e = cf_edit_begin(cfg, "store", &err);
cf_edit_set_int(e, "pool.size", 32);
cf_edit_set_text(e, "log.level", "debug");
cf_edit_unset(e, "feature.beta");          /* the next source down supplies it */
if (!cf_edit_commit(e, "admin, 2026-10-30: incident 42", &err)) {
    /* nothing written; err names the key and why */
}
```

Commit asks what `cf_write` asks - can the source be written, may it,
and does every value meet the contract and its key's policy - for the
whole change, and writes it in one transaction or not at all. Under
`cf_live`, `cf_live_commit(live, e, note, &err)` commits and reloads in
one step, so the change reaches readers through the same build, check
and mode an edited file does (D-54).

### A struct written back

A program that read its settings into a struct changes the struct, and
`cf_fields_edit` puts it into an edit (2.9, D-297). What the configuration already
says stays out, so a window's new width is one key in the file and not forty:

```c
cf_edit* e = cf_edit_begin(cfg, "user", &err);

s.port = 9090;
if (cf_fields_edit(e, NULL, CF_FIELDS_OF(fields), &s, &err)) {
    /* only "port" is in the edit; the others keep the source they have */
}
if (!cf_edit_commit(e, "from the window", &err)) {
    /* nothing written; err names the key and why */
}
```

`user` is a file that the program writes, which may be missing until then:
`cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path)` and
`cf_builder_writable(b, "user")`. In the other languages one call does both:

| Language | The file | The struct |
|---|---|---|
| C++ | `b.overrides("user", rank, path)` | `contract.edit(cfg, e, s, err)`, `e.commit()` |
| Go | `b.Overrides("user", rank, path)` | `cfg.Edit("user").SetStruct(&s).Commit("")` |
| .NET | `b.Overrides("user", rank, path)` | `cfg.Edit("user").Put(s).Commit()` |
| Python | `b.overrides("user", path)` | `with cf.edit(cfg, "user") as e: e.put(s)` |
| Rust | `b.overrides("user", rank, path)` | `e.put(&s); e.commit(None)` |

A list loses the elements beyond its new length, and a map the names that the struct
no longer has. What the struct does not know of an element that stays, a newer
version's setting or a person's, stays with it, and a `${...}` stays as it is written. A pointer that is nil, `None` or
`null` unsets its key, and the next source down gives it again.

A program that has no struct sets its keys one by one and calls
`cf_edit_changes(e, 0)`, which leaves out what is as it was.

### Editing a user's file

A file a person wrote, with their comments and their order, is changed in its
own bytes. `cf_docedit` reads the file, gathers the changes and replaces it
whole or not at all:

```c
cf_docedit* e = cf_docedit_open("app.toml", NULL, NULL, &err);

cf_docedit_set_int(e, "server.port", 9090);
cf_docedit_set_text(e, "server.host", "web");   /* added at the table's end */
cf_docedit_unset(e, "server.debug");
if (!cf_docedit_commit(e, &err)) {
    /* the file is as it was; err names the key and why */
}
```

A file that another program wrote in the meantime is not overwritten: commit
says so, and the program opens it again. A NULL `e` is refused by every call, so one test at commit is enough. JSON,
JSON5, TOML, YAML, INI, `.properties`, CBOR, MessagePack, BSON, UBJSON and Smile are edited, and a
TLV document through its layout's codec. This is a file and not a
configuration: no contract types the value and no policy is asked; what is held
to one is `cf_edit`'s. `cf_docedit_bytes` does the same on bytes in memory, for
a program that keeps its documents elsewhere.

Before anything is written the new document is read back: it must be the old one
with those changes and no other.

Some readers refuse a comment. `CF_COMMENTS_DROP` in the options cuts them out,
and nothing else:

```c
cf_docedit_options o;

cf_docedit_options_init(&o);
o.comments = CF_COMMENTS_DROP;
e = cf_docedit_open("app.json5", NULL, &o, &err);
```

From a shell the same is `configforge codec set`, `unset` and `uncomment`, and
`configforge combine`, `split` and `patch` merge documents, take one apart and
make a list of changes to one; `select` and `redact` write a copy with only some
of its values, or without its secrets
([Tools.md](Tools.md)).

### Reloading, in the mode the operators chose

The loop `reload.c` writes - notice, rebuild, check, swap without a
reader seeing it half done - is `cf_live` (D-48), in one of three
modes: `CF_LIVE_MANUAL` reloads only when asked (an admin command, a
SIGHUP), `CF_LIVE_APPROVE` builds a change and holds it until
`cf_live_approve`, and `CF_LIVE_AUTO` builds, checks and swaps. A build
or a check that fails leaves the running snapshot serving, and says
why. Readers call `cf_live_get` on any thread and keep the snapshot
they got; the library owns no thread - the program's loop calls
`cf_live_poll`, or `cf_live_wait` where it has no loop.

```c
static cf_builder* build(void* user) {
    cf_builder* b = cf_build(NULL);
    cf_builder_file(b, "gateway.ini", CF_RANK_USER_FILE, "gateway.ini", NULL, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, CF_RESTART);
    cf_builder_text(b, "log.level", "info", 0);
    return b;
}

cf_live* live = cf_live_open(CF_LIVE_AUTO, build, preflight, NULL, NULL, &err);
```

A key defined `CF_RESTART` - a port with a bound socket, the size of an
allocated pool - cannot change live. Its new value does not reach
readers: the running value is kept as the top source, named
`running`, `cf_live_restarts` lists the key, and `explain()` shows
both (`examples/c/live.c`):

```text
server.port = 8080  (int)
  running     8080                  selected
  gateway.ini 9443                  shadowed   gateway.ini:2:1
  default     8080                  shadowed
```

A `CF_RESTART` scalar list is held whole when its count or any element
changes, even in APPEND mode or under a restrictive source policy.
The count and held members appear in `cf_live_restarts`; an initially
empty list stays empty. Held values retain their types and literal
reference text. Derived views preserve a held list; a fresh build after
restart accepts the newly configured list.

The check (`preflight` above) sees every snapshot before readers can,
the first included: a rule of the program's, or Doctor itself -
`cf_doctor_live_check` with a `cf_doctor_gate` lints each snapshot as
`configforge doctor lint` would and refuses it on a finding at the gate's level, so
a password moved to the command line by an edit an hour after startup
is refused as it would have been at startup:

```c
static cf_doctor_gate gate = CF_DOCTOR_GATE_INIT;
cf_live*              live;

gate.profile = "production";
live = cf_live_open(CF_LIVE_AUTO, build, cf_doctor_live_check,
                    (void*)&gate, NULL, &err);
```

The gate is a struct the program fills, so it starts from its `_INIT`
macro, which sets the `size` that lets 1.x add a member (D-51); one that
did not is refused, by name.

#### On probation, and back

A check sees values; some mistakes only show in what the program does
with them - a rate limit that is valid and far too low, a pool that is
the right size for a database that is not there. With `probation` set
in `cf_live_options`, each swap keeps the snapshot it replaced for that
many polls. `cf_live_rollback` returns readers to it, as a new
generation with a `"reload-rolled-back"` log event carrying the reason;
a `health` function in the options, asked at each of those polls, does
the same by answering false. `cf_live_confirm`, or the last poll, ends
the probation. The unit is the program's own poll interval - the
library has no clock - so ten polls a second apart is ten seconds.

```c
cf_live_options o = CF_LIVE_OPTIONS_INIT;
o.mode      = CF_LIVE_AUTO;
o.build     = build;
o.probation = 3;
live = cf_live_open_with(&o, &err);
...
if (errors_doubled())
    cf_live_rollback(live, "errors doubled after the change", &err);
```

The file a rollback came from still says what it said, so a poll that
rebuilds it finds the values it rolled back from and stays where it is
until the file says something else; `cf_live_reload`, being asked for,
is a retry. A second swap within a probation keeps the snapshot that
was last confirmed, so a rollback never lands on one that never was.
Scene 4 of `examples/c/live.c` - and its C++ and Rust twins - runs it:

```text
4. reload on probation: swapped
serving on :8080, log info, 6 requests a minute
rolled back: errors doubled
serving on :8080, log info, 600 requests a minute
the same file again: unchanged
```

#### Letting a change settle

An editor's save and a deploy copying files one by one are several
writes, and a poll between two of them would read the configuration
half-way. `o.settle = 2;` reads a change two polls after it is first
seen, whatever else is written meanwhile, so the burst is read once, as
it was left. 0, the default, reads a change at the poll that sees it.

`rollback()` and `confirm()` in C++, Rust and Python; Python takes
`probation=` and `health=` (an exception's text is the reason), Rust
`LiveOptions::new().probation(n).health(..)`.

#### Which configuration was it?

An incident starts at 14:02; was that the reload at 14:01? A diff of
files cannot say, and a log of values must not. `cf_fingerprint(cfg)`
identifies the configuration a program runs on - FNV-1a over every key,
its type and its value, a secret counting only by the digest a
value-blind report shows - and `cf_fingerprint_format` writes it as
`fnv1a:` and sixteen hex digits. It is in every report as
`"fingerprint"`, in `cf_live`'s log events as `previous` and
`fingerprint` (the snapshot before and after; a reload's log line names
it too), and anywhere else the program puts it:

```c
char fp[24];
cf_fingerprint_format(cf_fingerprint(cfg), fp, sizeof fp);
log_info("serving config=%s", fp);                       /* a log field     */
otel_resource_set("configforge.fingerprint", fp);        /* a trace's resource */
```

With OpenTelemetry the attribute rides on every span the service
exports, so a trace view answers "which configuration served this
request" by itself; the library depends on no tracing SDK for it. It is
not cryptographic: it tells configurations apart and proves nothing,
and through it a guess at a secret can be checked no better than through
a blind report. `cf_digest`, which quiet swaps use, hashes values
themselves and is not for publishing. `fingerprint` in C++, Rust and
Python; Python's log records carry `cf_previous` and `cf_fingerprint`.

A fingerprint that decides something - a configuration approved, let
through a gate - needs one whose collisions cannot be made on purpose.
`cf_builder_fingerprint(b, CF_FP_SHA256)` makes `cf_fingerprint_text`
and the report's `"fingerprint"` SHA-256 over the same selected entries
with explicit field lengths, `sha256:` and 64 hex digits (D-184).
`cf_fingerprint` retains the original FNV-1a representation.
Doctor compares two reports' fingerprints only when they are of one
kind. A secret still enters by its digest: without a digest key
(`cf_builder_digest_key`, D-85) that digest is FNV-1a, so a SHA-256
fingerprint is as guessable for that secret as before.

**Approving a configuration by its fingerprint.** A gate is a comparison:
someone reviews a configuration and writes its fingerprint down, and the
program refuses to start under any other. `examples/c/fingerprint_gate.c`:

```c
cf_builder_fingerprint(b, CF_FP_SHA256);
cfg = cf_builder_create(b, &err);

char now[72]; /* "sha256:", 64 digits and the NUL */
cf_fingerprint_text(cfg, now, sizeof now);
if (strcmp(now, approved) != 0) {
    return 3; /* not the one that was approved */
}
```

Run without an argument it prints the fingerprint to approve, which is the
same on every platform. `strcmp` will do, since the fingerprint is no
secret. FNV-1a tells that something changed; only SHA-256 may decide. When
the gate covers a secret with few possible values, give a digest key too.

**A digest function of the program's own**, for a rule that names one
(HMAC-SHA-256) or a chip that hashes in hardware (D-185):

```c
cf_digest_fn fn;
fn.size    = sizeof fn;
fn.name    = "hmac-sha256"; /* what stands before the digits */
fn.out_len = 32;
fn.init    = hmac_init;     /* (ctx)         */
fn.update  = hmac_update;   /* (ctx, p, n)   */
fn.final   = hmac_final;    /* (ctx, out)    */
fn.ctx     = &hmac;         /* the program's; outlives the configuration */
cf_builder_digest_fn(b, &fn);
```

It is given the bytes SHA-256 would be and runs once for each configuration
created, never when one is read. Doctor compares two such reports and cannot
recompute one, so its CFD019 is silent for them.

A health page asks `cf_live_status_get`, from any thread: the
generation serving, how many rebuilds were tried and failed, what the
last one did, whether a change waits for approval, and why the last
failure failed - "generation 7; the last edit was refused: CFD007 ..."
- without the program keeping a copy of its own. `status()` in C++ and
Rust, `live.status` in Python.

A Kubernetes ConfigMap mounted as a volume is updated the kubelet's
way - a new directory, and one rename of the `..data` link over the
old - and the file a program opens is a link that is never written.
`cf_live` sees it: the stamp it compares is the file's, through the
links, and the watcher's directory sees the rename (`test_live`). In C++
it is `cf::Live`, whose build under C++11 can be a lambda returning a
`cf::Builder`.

### The rest of a setting's life

Reading a value is the first half. `examples/c/settings.c` is the second:
change one, save it, and notice the file moving underneath you.

```
$ settings
0.0.0.0:8080  log=info tls=off

$ settings --set=server.port=9000
saved settings.json
0.0.0.0:9000  log=info tls=off

$ cat settings.json
{
  "server": {
    "port": 9000
  }
}
```

The file holds what somebody configured and nothing else, so a later
release can still move a default the user never touched.

```
$ settings --explain=server.port
server.port = 9000  (int)
  settings    9000                  selected   settings.json:3:13
  default     8080                  shadowed
  cli         not present
  env         not present

$ settings --set=server.port=99999
settings: server.port: 99999 is outside 1..65535
```

Changing a setting derives a new configuration rather than altering the
old one, and the contract travels with it — so a value the original
would have refused is refused before anything is written. The old
snapshot stays valid, which is what lets another thread go on reading
it without a lock.

```
$ settings --watch
watching 1 file(s)
  settings.json
changed: no
after an edit, changed: yes
reloaded, changed: no
```

Change notification is a question you ask, never a callback: a library
that owns a thread and calls you back has made a threading decision that
belongs to you. Every line above is produced by the test suite, so none
of it can drift from the code.

A program that already has an event loop can wait instead of polling:

```c
cf_watcher* w = cf_watcher_open(cfg, NULL, &err);
/* add cf_watcher_fd(w) - or cf_watcher_handle(w) on Windows - to the loop */

cf_watcher_drain(w);            /* when it is ready */
if (cf_changed(cfg)) { /* rebuild, swap, reopen the watcher */ }
```

It watches each file's directory, because editors save by renaming a
new file over the old one, so a wake-up means "ask now" and `cf_changed`
stays the answer. inotify on Linux, kqueue on macOS and the BSDs, one
event HANDLE on Windows; anywhere else opening it says so, and polling
works as before.

## 11. The editor, the report and Doctor

**The editor.** `cf_schema(cfg, "myapp", buf, cap)` writes the contract
as a JSON Schema. A settings file that names it - `"$schema":
"./myapp.schema.json"` - gets completion, descriptions and validation in
most editors with no plugin. `examples/c/schema.c`.

**The report.** `cf_report` writes everything the configuration knows:
every key, every candidate, where each came from, which won and why. Its
`cf_report_info` - the profile, the application, the time - starts from
`CF_REPORT_INFO_INIT`, or is `NULL` for a report that names nothing; one
that did not is refused, and nothing is written (D-51). A value-blind
report (the default) carries the presence, length and digest
of a sensitive value and never the value; a full one can be replayed
with `cf_builder_replay` to reproduce, on a developer's machine, exactly
what a production process was running.

**From a running program.** [`examples/c/serve.c`](https://github.com/develooper1994/configforge/blob/6b0728a1baf37ae4eef5089713e458a6171f6586/examples/c/serve.c)
accepts a Unix socket connection in its `poll` loop and calls `cf_serve_report`.
Run `configforge doctor pull unix:/run/myapp.sock > report.json`
to collect the value-blind report on POSIX. For a service on a trusted
loopback or private network, use `configforge doctor pull http://127.0.0.1:8080/report`
or `configforge doctor pull tcp:127.0.0.1:8080`. Both request `/report`
by default; `http://` allows another path and defaults to port 80,
while `tcp:` requires an explicit port. Put `--timeout <seconds>`
and `--max-size <bytes>` before any target, including `unix:`, to
change the default 10-second socket wait and 16 MiB response cap
(including headers). A value of `0` disables the corresponding limit.
Host resolution happens before the socket timer starts. See [Doctor's
address and transport limits](Doctor.md).

**Doctor** (`tools/doctor`) reads reports and finds the mistakes no
single process can see: a value set twice in one file, a source that
never wins, a secret on the command line, two environments that drifted
apart. `configforge doctor lint`, `configforge doctor diff`, `configforge doctor explain`; SARIF for code
scanning; a severity file and a baseline so a project can adopt it
without fixing everything on day one; and a GitHub Action. See
[`Doctor.md`](Doctor.md).

**As a library.** The rules are `libconfigforge_doctor` (`cf_doctor.h`,
`ConfigForge::configforge_doctor`), of which `configforge doctor` is the command
line. A service can lint its own configuration before it serves - and
refuse to start in production with a password that came from the
command line - and a test can assert there are no findings, in process
and with no report on disk:

```c
cf_doctor* d = cf_doctor_new();
cf_doctor_lint(d, cfg, "production", &err);
if (cf_doctor_count_at(d, "error") > 0) {
    const cf_finding* f = cf_doctor_finding(d, 0);
    fprintf(stderr, "%s %s: %s\n", f->rule, f->key, f->message);
    return 1;
}
cf_doctor_free(d);
```

Baselines, severities, `cf_doctor_diff` and the rule catalogue are
there too. It is a library of its own, and static, so a device that only
reads configuration carries none of it.

### Checking files before they ship

The examples in `examples/recipes/` share a checked-in `app.schema.json`.
For a real program, export its reviewed contract with `cf_schema` and
use that JSON Schema in the editor and in CI. To reproduce this example's
draft from the sample:

```sh
cd examples/recipes
configforge gen schema --from app.toml --title "Example worker pool" --out app.schema.json
configforge gen check --schema app.schema.json app.toml
configforge gen check --schema app.schema.json app.yaml
```

To ship one checked file instead of several, compile them: `configforge gen
build --schema app.schema.json --source app.yaml=sys-file --source
app.toml=user-file --target image --out app.cfgb` (Tools.md, D-205).

Open these files with the [YAML language server](https://github.com/redhat-developer/yaml-language-server)
or [Taplo](https://taplo.tamasfe.dev/configuration/using-schemas.html).
Their respective comments, `# yaml-language-server: $schema=app.schema.json`
and `#:schema ./app.schema.json`, resolve the schema beside the file.
`.taplo.toml` also associates it with matching TOML files. With Taplo
installed, `taplo lint --config .taplo.toml app.toml` succeeds and the
same command with `bad.toml` reports that `pool.max` is not an integer.
`bad.yaml` gets the corresponding diagnostic in the YAML editor.

To see, on hover, where a key's value came from in production as well as
what the contract says of it, point the editor at a schema written from a
report (D-219):

```sh
configforge gen hover --schema app.schema.json --report production.json --out app.hover.json
```

and name `app.hover.json` in the same comment or `.taplo.toml`. Each key's
hover text then ends with the source and place that set it and what it was
set over; no value from the report is shown.

The schema checks individual types; a relation between two values can
be a CI policy. Here `pool.max` must be at least `pool.min`:

```sh
configforge gen check --schema app.schema.json --report predicted.json policy-bad.toml
jq -f policy-input.jq predicted.json > policy-input.json
conftest test --policy policy.rego policy-input.json
```

The last command denies `policy-bad.toml` at line 4, column 7. Substitute
`app.toml` in the first command for the passing case. The report is
predicted, not observed at runtime. A value-blind report can still
contain non-sensitive values; the jq recipe forwards only the two
explicitly non-sensitive keys used by this policy and gives every
forwarded candidate an `_loc` from its `at` field. The policy checks
the selected values and rejects missing or ambiguous inputs. A Rego
expression that evaluates to undefined can produce no denial, so keep
a known-denied fixture as well as a passing one.

Run `ctest --preset default -R recipes -V` to check the schema and the
examples. External checks use the YAML language server, Taplo, jq and
[Conftest](https://www.conftest.dev/) when installed; absent tools are
reported as skipped.

### A language in front of ConfigForge

CUE, Pkl, Jsonnet, Dhall, Nickel and KCL compute a configuration and write
it as JSON. ConfigForge reads JSON, so each of them can stand in front of
`gen build`: the language exports one file, and that file is a source like
any other. `examples/frontends/` has one small file in each language, all
with the same three keys (`server.port`, `log.level` and `db.host`), and a
contract for them in `app.schema.json`. Export one of them:

```sh
cd examples/frontends
cue export app.cue > out.json                    # CUE
pkl eval -f json app.pkl > out.json              # Pkl
jsonnet app.jsonnet > out.json                   # Jsonnet
dhall-to-json --file app.dhall > out.json        # Dhall
nickel export app.ncl > out.json                 # Nickel
kcl run app.k --format json > out.json           # KCL
```

Then take it from there:

```sh
configforge gen build --schema app.schema.json \
  --source out.json=user-file --target toml
```

All six give the same TOML:

```toml
[db]
host = "db.example.com"

[log]
level = "info"

[server]
port = 8080
```

The other targets, `image` for one, work the same way
([Tools](Tools.md#configforge-gen)). The export can stand beside other files:
with `--source site.toml=sys-file` added, a key that both files give is taken
from `out.json`, because `user-file` is the stronger rank.

What ConfigForge does not do:

- It has no templates.
- It has no configuration language of its own, and it does not run these
  tools. Run the export before `gen build`, in your build or CI step.
- What these languages call unification, merging or overriding happens
  inside the tool, before the export. It is not a rank of ConfigForge's: the
  whole export is one source, at the one rank `--source` gives it.
- A place that ConfigForge records for a value is in the exported file, not
  in the `.cue`, `.pkl` or other file it was made from.

The contract is still checked: an export with `server.port` at 99999 is
refused with `server.port: 99999 is outside 1..65535`.

The commands above were run with CUE 0.18.1, Pkl 0.33.2, go-jsonnet 0.22.0,
dhall-to-json 1.7.11, Nickel 1.18.0 and KCL 0.13.3. For the languages see
[CUE](https://cuelang.org/docs/reference/command/cue-help-export/),
[Pkl](https://pkl-lang.org/main/current/language-reference/index.html),
[Jsonnet](https://jsonnet.org/),
[Dhall](https://github.com/dhall-lang/dhall-lang/blob/master/README.md),
[Nickel](https://nickel-lang.org/user-manual/merging) and
[KCL](https://www.kcl-lang.io/docs/user_docs/getting-started/intro).

`ctest --preset default -R frontends -V` runs each tool that is on the PATH
through `gen build` and compares the result with `golden.toml`; a tool that
is not found is reported as skipped.

### Query across sources

A question about a document and a database together - which of the
services a file configures are missing from the inventory, or registered
on another port - is one statement with `configforge query`, built with
`CF_WITH_SQLITE` (D-246). The same SQL runs over `services.yaml`,
`services.toml` or `services.cbor`, each read by its own reader:

```sh
configforge query query.sql \
  --source 'docs.services=services.yaml#services' \
  --source 'inventory.registrations=sqlite:inventory.db/registrations'
```

`#services` makes each member of the `services` array a row with its
keys as columns. The statement may only read, and every limit is finite.
Where the inventory is a PostgreSQL server's, the SQL stays as it is and
the entry names a connection profile, in a build with `CF_WITH_PQ`:
`inventory.registrations=postgres:stock/inventory.registrations`. The
profile is a file that names the server and where the password is, and
[Tools](Tools.md#postgresql) shows one.

A statement can also name a document itself, as the table of its nodes:

```sh
configforge query "SELECT d.path, d.value
    FROM source('services.yaml#services') AS d ORDER BY d.path"
```

`source()` reads only inside the directory the tool runs in. To take a
question to another engine, `--emit-sql standard` writes it as portable
SQL with a manifest that says which file, table and columns each name
stands for. [Tools](Tools.md#configforge-query) has the rest, and the
subset of SQL the tool takes.

### Recipes

Three joints of a setup belong to another tool, and the library has no code
for them: the [fingerprint](#which-configuration-was-it) as a resource
attribute, a reload as a log record, a rule about a report. These are the
lines that join them, each run by the suite.

**A reload as an OpenTelemetry log record.** `cf_live` gives every reload's
events to a function of the program's. `otel_log_emit` stands for the call of
your SDK (`examples/c/recipe_otel.c` prints the record as JSON):

<!-- from examples/c/recipe_otel.c start:1 -->
```c
/* DEBUG, INFO, WARN and ERROR of OpenTelemetry's severity numbers. */
static int severity_of(cf_log_level level) {
    switch (level) {
    case CF_LOG_DEBUG:
        return 5;
    case CF_LOG_INFO:
        return 9;
    case CF_LOG_WARN:
        return 13;
    case CF_LOG_ERROR:
    default:
        return 17;
    }
}

static void to_otel(void* user, const cf_log_event* e) {
    attribute a[5];
    char      fingerprint[32];
    unsigned  n = 0;

    (void)user;
    a[n].key     = "configforge.event";
    a[n++].value = e->event;
    if (e->key != NULL) {
        a[n].key     = "configforge.key";
        a[n++].value = e->key;
    }
    if (e->source != NULL) {
        a[n].key     = "configforge.source";
        a[n++].value = e->source;
    }
    if (e->code != CF_OK) {
        a[n].key     = "configforge.code";
        a[n++].value = cf_code_name(e->code);
    }
    if (e->fingerprint != 0) { /* the snapshot readers have now */
        cf_fingerprint_format(e->fingerprint, fingerprint, sizeof fingerprint);
        a[n].key     = "configforge.fingerprint";
        a[n++].value = fingerprint;
    }
    otel_log_emit(severity_of(e->level), e->message, a, n);
}

static cf_live* open_live(cf_live_build_fn build, cf_error* err) {
    cf_live_options o = CF_LIVE_OPTIONS_INIT;

    o.mode    = CF_LIVE_AUTO;
    o.build   = build;
    o.log     = to_otel;
    o.log_min = CF_LOG_DEBUG; /* a record for each key that changed too */
    return cf_live_open_with(&o, err);
}
```

A value is in none of them: the message of a key that changed is "changed",
and a refused value is shown only for a key that is not sensitive. Keep
`log_min` at `CF_LOG_INFO` for one record a reload.

**A rule about production, on a report.** Where each value came from is in
the report, so a rule about it needs nothing of the program: a value-blind
report (`cf_report`, `CF_REPORT_BLIND`) goes to the policy engine that holds
the other rules. `examples/c/recipe_report.c` writes one. In Rego, for OPA:

<!-- from examples/recipes/report.rego start:1 -->
```rego
package configforge

# A source by the name a key's report gives it.
kind(name) := k if {
	some s in input.sources
	s.name == name
	k := s.kind
}

# The candidate that won, of a key that has a value.
winner(entry) := c if {
	some c in entry.candidates
	c.present
	c.source == entry.selected.source
}

deny contains msg if {
	some key, entry in input.keys
	entry.definition.sensitive
	kind(entry.selected.source) in {"file", "document"}
	msg := sprintf("%s: a secret set in a file, at %s", [key, winner(entry).at])
}

deny contains msg if {
	input.profile == "prod"
	port := winner(input.keys["server.port"]).value
	port < 1024
	msg := sprintf("server.port: %d needs root", [port])
}

deny contains msg if {
	input.profile == "prod"
	some key, entry in input.keys
	kind(entry.selected.source) == "cli"
	msg := sprintf("%s: set on the command line, at %s", [key, winner(entry).at])
}

# A report this policy cannot read is not a report it allows.
deny contains "not a configuration report of schema 1" if {
	object.get(input, "configforge_report", null) != 1
}

deny contains "server.port: no value to judge" if {
	not winner(input.keys["server.port"]).value
}
```

```sh
opa eval --format raw --input report.json --data report.rego data.configforge.deny
```

The same three rules in CUE:

<!-- from examples/recipes/report.cue start:1 -->
```cue
package configforge

#Report: {
	configforge_report: 1
	profile:            string
	sources:            [...{name!: string, kind!: string, ...}]
	keys: "server.port": _
	keys: [string]: {
		definition: {sensitive: bool, ...}
		candidates: [...]
		selected:   {source: string, ...} | null
		...
	}

	// The kind of a source by the name a key's report gives it.
	let kinds = {for s in sources {(s.name): s.kind}}

	keys: {
		for key, entry in keys if entry.selected != null {
			let kind = kinds[entry.selected.source]
			if entry.definition.sensitive if kind == "file" || kind == "document" {
				(key): error("a secret set in a file")
			}
			if profile == "prod" if kind == "cli" {
				(key): error("set on the command line")
			}
			if profile == "prod" if key == "server.port" {
				for c in entry.candidates if c.present if c.source == entry.selected.source if c.value < 1024 {
					(key): error("needs root")
				}
			}
		}
	}
	...
}
```

```sh
cue vet -c -d '#Report' report.cue report.json
```

Both name every key that breaks a rule. A rule about files that are not
running yet reads a predicted report (`configforge gen check --report`,
above). `ctest -R recipes` tries the rules with `opa` and `cue` where they are
installed.

## 12. Small targets

Everything above works with no heap. Hand the builder a buffer:

```c
static char buf[16384];
cf_arena*   arena = cf_arena_fixed(buf, sizeof buf);
cf_builder* b     = cf_build_in(arena);
```

and every allocation comes out of it, or fails with `memory` and a
message. With no filesystem, resolve the configuration at build time and
ship it as a binary snapshot image - `cf_image_write` on the build
machine, a const array in the firmware, `cf_source_image_mem` on the
device - which is read in place, without parsing, and still explains
itself, down to the line on the build machine:

```text
radio.channel = 11  (int)
  firmware    11                    selected   release.ini:2:1
  default     1                     shadowed
```

`examples/c/embedded.c` is both halves.

### A configuration baked into the program

When nothing is to be decided on the device, the configuration can be code.
`configforge gen build` ([Tools](Tools.md#configforge-gen)) writes it in two
ways. As plain C, which needs no library at all:

```sh
configforge gen build --schema app.schema.json --source base.yaml=sys-file \
  --source release.toml=user-file --target c --out app_config.h
```

After `#include "app_config.h"` a value is a member, `APP_CONFIG.server.port`,
and a misspelt name does not compile. A list is an array with its count beside
it, and an array of tables one of structs: `APP_CONFIG.upstream[i].host` for `i`
below `APP_CONFIG.upstream_count`.

Or as tables, with `--target c-baked`, for a program that looks keys up by
name or has to say where a value came from. It links `configforge_baked`,
which has no parser and allocates nothing (since 2.2). The file
defines `const cf_baked baked_config`; `cf_baked_get_int(&baked_config,
"server.port", &port)` reads a key, and `cf_baked_explain` answers for it:

```text
server.port = 9000  (int)
  user-file   9000                  selected   release.toml:2:8 (baked at build time)
```

For such a target:

* choose the sources in one list, `-DCF_SOURCES=env,cli`: what it does not name
  is off, and files and documents are always in (D-343). `all` and `none` stand
  for all and none of the others;
* turn off what it does not use - `CF_WITH_ENV`, `CF_WITH_CLI`, `CF_WITH_SECRETS`,
  `CF_WITH_REGISTRY`, `CF_WITH_SEARCH`, `CF_WITH_DIR`, `CF_WITH_DOTENV`,
  `CF_WITH_EMIT`, `CF_WITH_REPORT`, even `CF_WITH_REAL` - and each part
  you leave out refuses by name if something still asks for it. Six
  options take out whole parts: `CF_WITH_DOCEDIT` (`cf_docedit`),
  `CF_WITH_SCHEMA` (a JSON Schema as the contract), `CF_WITH_INCLUDE`
  (`$include`, `$import` and expressions), `CF_WITH_LIVE` (`cf_live`),
  `CF_WITH_MEMBERS` (a contract for the tables of a list or a map, `hosts.*.name`)
  and `CF_WITH_STREAM` (documents read a window at a time);
* shorten the limits (`CF_KEY_MAX`, `CF_MESSAGE_MAX`, `CF_PATH_MAX`,
  `CF_MAX_DEPTH`) and set `CF_STACK_BUDGET`: the build measures every
  function's frame and says which ones do not fit and what to turn off;
  the `minimal` preset holds the library to a kilobyte per function;
* `CF_PLATFORM=none` for a target with no operating system (a `Generic`
  CMake system, a bare-metal toolchain, chooses it by itself), and
  `CF_SINGLE_THREADED` where there are no threads (or no atomics);
* `CF_NO_STDIO` and `CF_NO_STDLIB` where there is no C library either:
  a file source answers `capability` (`this build has no files to read`,
  `cf_platform_has_files()` is false), and `cf_default_allocator()` is NULL,
  so every call takes an arena or an allocator (`cf_build_in`, above). The
  presets `none` (the whole suite on `none`) and `none-bare` (these two
  options, and one program, `tests/platform/freestanding.c`) build and run it.

What each platform (`posix`, `win32`, `none`) can and cannot do, feature by
feature, is one table: [Features by platform](Architecture.md#features-by-platform).

## 13. C++

The shortest way: a struct, its members named once beside it, and one
call (C++11, `examples/cpp/settings.cpp`; D-256):

```cpp
enum class Level { debug, info, warn };
CF_ENUM(Level, (debug), (info), (warn, "warning"))

struct Server { std::string host; std::uint16_t port; std::chrono::seconds timeout; };
CF_FIELDS(Server, (host, "0.0.0.0"), (port, 8080, 1, 65535),
          (timeout, std::chrono::seconds(30)))

struct Settings { std::string token; Server server; Level log; std::vector<int> peers; };
CF_FIELDS(Settings, (token, cf::secret), (server), (log, Level::info),
          (peers, cf::list(1, 2)))

Settings s = cf::load<Settings>("myapp", argc, argv);   // --server.port=9000, MYAPP_SERVER__PORT
```

A member's name is its key, and a member whose struct has a `CF_FIELDS`
is a section. After the name come the default and the range, then, in
any order, what else there is to say:

| In the parentheses | Says |
| ------------------ | ---- |
| `8080` | the default; a member without one is required, a `std::optional` empty |
| `8080, 1, 65535` | the default and the range |
| `cf::in(1, 65535)` | the range alone |
| `cf::own` | the default is the struct's own (`int port = 8080;`) |
| `cf::list(80, 443)` | a `std::vector`'s default |
| `cf::among("r", "w")` | the only texts it can be |
| `cf::secret`, `cf::flags(CF_RESTART)` | the flags of the key |
| `cf::key("a.b")`, `cf::doc("...")` | another key; its text in `--help` and the schema |

A member is a bool, any integer (at least its type's range holds), a
float or a double, a `std::string`, an enumeration with `CF_ENUM`, a
`std::chrono::duration`, a type made from a `std::string` as
`std::filesystem::path` is - what its constructor throws is the refusal,
with the file and the line - or a `std::vector` or `std::optional` of one,
or a `std::vector` of a struct, which is a list of tables. A `std::map` or
`std::unordered_map` from `std::string`, of a struct or of a value, has the
names that the user picks (2.9).

`load` throws `cf::Refused`, which is a `cf::Error` and a
`std::exception`. `cf::try_load(s, err, "myapp", argc, argv)` is false
instead, needs no exceptions, and leaves `s` as it was; under C++23
`cf::try_load<Settings>(...)` is a `std::expected`. Each also takes a
`cf::Builder&`, for files and other sources. A program that keeps its
`Config` uses the two halves: `Builder::define(cf::Contract<Settings>())`
and `Contract::read`.

With C++26's reflection (GCC 16, `-freflection`) neither macro is needed:
the public members are the fields, their initializers the defaults, and
`[[=cf::secret]]` or `[[=cf::in(1, 65535)]]` before a member says the rest.

`<configforge/configforge.hpp>` is one header over the same library,
from C++98 to C++23 (D-47): a `Builder` with chained calls, a
reference-counted `Config`, `get<T>`, ranges over keys and children, `explain()`, `emit()`,
`changesSince()`, `derive()` and `write()` for changing and keeping a
value, `define()` for a full `cf_def`, and a `Watcher`. Twelve of the
examples are in `examples/cpp` as well as `examples/c`, the same
programs saying the same lines. `examples/cpp/tier1.cpp`:

```cpp
cf::Config cfg = cf::Builder("myapp", argc, argv)
                     .defineInt("server.port", 8080, 1, 65535)
                     .unknown(CF_UNKNOWN_REJECT)
                     .create();
if (!cfg) { std::fputs(cfg.error().message(), stderr); return 1; }
int port = cfg.get<int>("server.port", 8080);
```

That writes the default twice, once in the contract and once at the
read. Three forms write it once (D-46). A declared key is both:

```cpp
static const cf::Key<int> port("server.port", 8080, 1, 65535);
cf::Config cfg = cf::Builder("myapp", argc, argv).define(port).create();
int p = cfg[port];
```

From C++11 a Key of a number or a bool can be a constant, and then the
compiler checks it by the library's rule (D-75): a name the library
would refuse, a range upside down or a default outside its range does
not compile, and the error names which. C++20's `constinit` asks the
same; `cf::key_is_valid` is the rule itself, in every standard:

```cpp
constexpr cf::Key<int> port("Server.Port", 8080, 1, 65535);
// error: call to non-'constexpr' function '... configforge::detail::
//        not_a_canonical_key_dotted_lowercase_ascii(const char*)'
static_assert(cf::key_is_valid("server.port"), "a canonical key");
```

A Key that is not a constant, a `Setting` and a `Binding` are checked
at `create`, as every key is in every standard.

A key by name, a part at a time, typed where it is converted; a
defined key has its default, so there is no fallback to pass, and
`exists()` tells a missing key from a zero:

```cpp
int         p    = cfg["server"]["port"];
std::string host = cfg["server.host"];
if (cfg["tls"]["enabled"]) { /* ... */ }
```

And the program's own struct, whose field list is the contract:

```cpp
struct Server   { std::string host; int port; };
struct Settings { Server server; bool tls; };

cf::Binding<Settings> bind;
bind.field("server.host", &Settings::server, &Server::host, "0.0.0.0")
    .field("server.port", &Settings::server, &Server::port, 8080, 1, 65535)
    .field("tls.enabled", &Settings::tls, false);
cf::Config cfg      = cf::Builder("myapp", argc, argv).define(bind).create();
Settings   settings = bind.read(cfg);   /* settings.server.port */
```

`cfg.server.port` on the configuration itself is not possible in
standard C++: that would need generated code, and code generated into
`cf::Config` gives one type two meanings in two programs. The dot in
`settings.server.port` belongs to the program, which is where C++
allows it.

### One header, every standard

`configforge.hpp` is the whole C++ interface, from C++98 to the newest
standard. The compiler's standard decides what it offers (D-47); a
program includes the one header and never says which. Support is
cumulative (D-72): C++98 is the floor and stays, and each standard adds
to the one before without changing it. `CF_CXX_LEVEL` says which layer
the program has: 98, 11, 17, 20 or 23.

| Standard | Adds |
| -------- | ---- |
| C++98 | everything above |
| C++11 | `cf::load` and `CF_FIELDS`, move, `explicit operator bool`, `derive("admin", {{"k", "v"}})`, `cf::Live` with lambdas |
| C++17 | `cf::find<T>` as `std::optional`, `cf::value` as a `std::variant`, `cf::items` for structured bindings, `cf::fields` over member pointers |
| C++20 | the `cf::readable` concept, `cf::Items` as a view, `std::format` of a `cf::Setting`, a `std::span` of pairs |
| C++23 | `cf::lookup<T>` as `std::expected` |

```cpp
#include <configforge/configforge.hpp>

std::optional<int> port = cf::find<int>(cfg, "server.port"); // nullopt, not a fallback
for (auto [key, value] : cf::items(cfg, "server") | std::views::take(3)) { /* ... */ }
std::puts(std::format("listening on {}", cfg["server.port"]).c_str());

inline const auto fields = cf::fields(
    cf::field<&Settings::server, &Server::port>("server.port", 8080, 1, 65535),
    cf::field<&Settings::tls>("tls.enabled", false));
auto settings = fields.read<Settings>(cf::Builder("myapp", argc, argv).define(fields).create());
```

The C++17 and C++20 parts turn on by what the standard library has,
not only by `__cplusplus`: a compiler that says C++20 with a library
that has no `<format>` (GCC 12) gets the C++17 part and still compiles.
`CF_CPP11`, `CF_CPP17`, `CF_CPP20` and `CF_CPP_EXPECTED` say which are
on. `find<T>` returns nothing for an integer `T` cannot hold, never a
truncated one. The header gate compiles the header standalone under
every standard the compiler knows.

### Rust

`bindings/rust` is a crate over the same library, built by cargo alone:
its `build.rs` compiles libconfigforge's C sources with the `cc` crate
and links them (D-70), so `cargo build` needs a C compiler and no
CMake. A `Builder` that
consumes itself into a `Result<Config, Error>`, reads that cannot fail,
`explain()`, `derive()`, and `Def` for a full definition. A `Config` is
`Send + Sync` - an immutable snapshot (section 14) - so a request can
hold one in an `Arc` while the next is derived.

Values are read as the type the program wants, and a default is written
once (D-46): `cfg.get::<u16>("server.port")` is `None` for a value a
`u16` cannot hold, never a truncated one, and a `Key` is a constant that
defines and reads. `settings!` declares the program's own struct, whose
field list is the contract, and `load` fills it in one call (D-256):

```rust
configforge::settings! {
    #[derive(Debug)]
    struct Settings {
        token: configforge::Secret,              // no default: required
        server: Server,                          // server.port, MYAPP_SERVER__PORT
        level: Level => Level::Info,
        workers: Option<u32> = _ in 1..=64,      // None when unset
        hosts: Vec<String> => vec!["localhost"],
    }
    #[derive(Debug)]
    struct Server {
        /// The port to listen on.               // the key's description
        port: u16 = _ in 1..=65535 => 8080,
        timeout: Duration => Duration::from_secs(30),   // "1m30s"
        listen: Text<SocketAddr> => "127.0.0.1:80",     // any FromStr
    }
    #[derive(Debug, Clone, Copy)]
    enum Level { Debug = "debug", Info = "info" }
}

let settings: Settings = configforge::load("myapp").unwrap_or_else(|e| e.exit());
```

A field's name is its key and a nested struct a section; `= "key"` gives
it another. `load_from(builder)` takes a builder, with the program's files.
The feature `serde` adds `cfg.deserialize::<T>()`, which fills any type
serde can from a configuration and names the key and the place of a value
the type does not take. To keep the `Config`, for `explain()` or `Live`,
the struct has `define` and `read` of its own:

```rust
const PORT: configforge::Key<u16> = configforge::Key::new("server.port", 8080).range(1, 65535);

configforge::settings! {
    struct Gateway {
        port: u16 = "server.port" in 1..=65535 with flag::RESTART => 8080,
        level: String = "log.level" => "info",
    }
}

let mut live = Live::open(Mode::Auto, || Gateway::define(Builder::new().file(/* ... */)))?;
let reader = live.reader();            // Send + Sync + Clone, for the workers
let gateway = Gateway::read(&reader.get());
live.poll()?;                          // in the loop that drives reloads
```

A contract that is already a JSON Schema is read by `Builder::schema(text,
name)` or `Builder::schema_file(path)` - every key it defines, as the schema
file would be read - and `configforge gen --schema app.schema.json --lang rust`
writes a module that embeds the schema, with a `Key` constant for each key and
a `settings!` struct (D-95, `docs/Tools.md`).

`Live` is `cf_live`: a reader keeps the snapshot it took, even past the
`Live`; a build that panics is a failed build, not an unwound C frame.
Seven of the examples are in `examples/rust`, the C programs saying the
same lines; `-DCF_RUST=ON` has the suite run them and `cargo test`.
systemd's credentials are `Builder::credentials(None, rank::ENV, None,
OPTIONAL)`: the directory `$CREDENTIALS_DIRECTORY` names, as above.

`cmake -DWORK=<new-directory> -P scripts/release/package_rust.cmake` makes a
standalone crate containing the native C sources and those examples,
then verifies and tests the unpacked package offline. The `.crate` is
under `WORK/target/package/`; nothing is published. Native copies are
made only for packaging, never maintained as another source tree.

### Python

`bindings/python` is a package over the shared library (D-49): ctypes,
the standard library and nothing else, typed (`py.typed`), packaged by
the root `pyproject.toml`. `python -m pip install .` builds and installs
a wheel with the shared library inside; `python -m build` creates a
source distribution and builds the wheel from that isolated source.
Both need CMake and a C compiler when building, neither when installing
an already-built wheel. A value is read the way Python reads - in Python,
unlike C++, `cfg.server.port` is possible:

```python
import dataclasses
import configforge as cf

cfg = (cf.Builder.app("myapp")
       .file("app.ini", cf.rank.USER_FILE, "app.ini", flags=cf.OPTIONAL)
       .define("server.port", 8080, min=1, max=65535)  # an int, from 8080
       .define("tls.ca", type=str)    # no default: the type is named
       .create())
cfg.server.port                 # attributes; a table is a node
cfg["server.port"]              # KeyError when absent
cfg.get("server.port", type=int)  # None when absent or another type

@dataclasses.dataclass
class Settings:
    port: int = cf.setting("server.port", 8080, range=(1, 65535), flags=cf.flag.RESTART)
    debug: bool = cf.setting("app.debug", False)

settings = cf.read(cf.define(cf.Builder.app("myapp"), Settings).create(), Settings)
```

A plain dataclass is enough, and `cf.load` is the one call (D-256):

```python
@dataclass
class Server:
    port: Annotated[int, cf.Range(1, 65535), cf.Doc("The port to listen on.")] = 8080
    timeout: datetime.timedelta = datetime.timedelta(seconds=30)

@dataclass
class Settings:
    token: Annotated[str, cf.Secret]            # no default: required
    server: Server = field(default_factory=Server)
    log: Literal["debug", "info", "warn"] = "info"
    workers: int | None = None

settings = cf.load(Settings, app="myapp")       # settings.server.port
```

`cf.Check(fn)` beside the `Range` is a rule of the program's own, given the
value as the field has it: it raises `ValueError` with the reason, or returns
`False`, and the refusal has the key and the place.

A field's name is its key, its default the default, and a nested dataclass
a section (`server.port`). A field without a default is required, and an
`Optional` one is `None` when unset. A field is a `bool`, `int`, `float` or
`str`; a `Literal` of texts or an `Enum` (its values when they are texts,
its members' names otherwise); a `pathlib.Path`; a `datetime.timedelta`,
written `1h30m`; a `datetime.datetime`, a `date` or a `time`, read by Python's
own `fromisoformat` (2.14); or a `list` of one of them, or of a dataclass, which is a
list of tables; or a `dict[str, T]` of the same, whose names the user picks (2.9).
The library checks all of it,
so a refusal has the key and the place it always had, and a type the
contract cannot hold is a `TypeError` that names the field. `load` reads
the command line, the environment and the defaults, and refuses a key the
dataclass does not have; `cf.load(Settings, builder=b)` takes a builder of
the program's own instead, with its files. A `Config` is a context manager:
its snapshot, secrets with it, is gone when the block ends.
`examples/python/settings.py` is the whole program.

`define` is one spelling for every scalar type (D-74): the type is the
default's, or the one named with `type=`, and the library checks the
rest, through `cf_builder_key`: a default of another type is refused at
`create`. A `str` default is a text whatever it reads like (`"007"`,
`"true"`). An integer too wide for its C parameter - a default, a bound, a
rank, flags, a value set in an edit - is an `OverflowError`, never cut.
`define_int`, `define_text`, `define_bool` and `define_real`
stay and mean the same.

A contract that is already a JSON Schema is read by `Builder.schema(text,
name)` or `Builder.schema_file(path)` - every key it defines, as the schema
file would be read - and `configforge gen --schema app.schema.json --lang
python` writes a module that embeds the schema, with a dataclass of
`cf.setting` fields to read it through: `cf.read(cfg, app_contract.Settings)`,
without `cf.define` (D-95, `docs/Tools.md`).

systemd's credentials are `Builder.credentials(None, cf.rank.ENV,
flags=cf.OPTIONAL)`: the directory `$CREDENTIALS_DIRECTORY` names, one
file a key (section 9). A library older than this source refuses the
call by name, as `response_files` does.

A refusal raises `cf.Error` with the key, the source and the message;
`cf.Live` reloads, and a build that raises is reported with its own
exception as the `Error`'s cause. The library is found as
`$CONFIGFORGE_LIB`, beside the package, or on the library path; its
tests run against a shared build (`verify` with `EXTRA=shared`).
When the selected library lacks the read-tracking symbols, the rest of the
binding remains usable: `Builder.track_reads()` reports that limitation,
and the read-status queries return false or zero.
`configforge_doctor`, in the same package, drives a separately installed
Doctor (section 11). `python -I tests/python/test_package.py` checks an
installed wheel and runs the binding suite against its bundled library,
without importing from the source checkout.

### Go

`bindings/go` is the C library compiled into a package by cgo. A struct
is the contract, and one call fills it (D-256):

```go
import configforge "github.com/develooper1994/configforge/bindings/go"

type Settings struct {
	Token   string        `cf:",secret"` // no default: required
	Server  Server        // a section: server.port
	Level   string        `cf:"log_level,oneof=debug|info" default:"info"`
	Timeout time.Duration `default:"30s"`
	Workers *int          `cf:",min=1,max=64"` // nil when unset
}
type Server struct {
	Port uint16 `cf:",min=1" default:"8080" doc:"where to listen"`
}

var s Settings
if err := configforge.Load(&s, "myapp"); err != nil { // --server.port=9000, MYAPP_SERVER__PORT
	log.Fatal(err)
}
```

The key is the field's name in lower case, its words joined by an
underscore (`HTTPPort` is `http_port`), or the first part of the `cf`
tag; `cf:"-"` leaves a field out. The options after it are `min=`,
`max=`, `oneof=a|b`, `secret`, `restart` and `optional`. The default is
the `default` tag's, or the value the struct already has when that is
not zero; a field with neither is required, a pointer is nil and an
`optional` one stays as it is. A field is a bool, a number (at least its
type's range holds), a string, a `time.Duration`, a type with
`UnmarshalText`, or a slice of one or of a struct (a list of tables), or a
map from string of the same, whose names the user picks (2.9).

`LoadFrom(&s, builder)` takes files and other sources.
`builder.DefineStruct(&s)` and `cfg.Fill(&s)` are its two halves, for a
program that keeps its `Config`. `configforge.Get[int](cfg, key)` reads one
value and `GetOr` has a fallback; `errors.Is(err, configforge.ErrMissing)`
tells an absent key from a wrong one, and `cfg.Where(key)` is where the
value was set. The rest is in `bindings/go/README.md`.

### .NET

`bindings/dotnet` calls the library's shared build. A class or a record
is the contract, and one call fills it (D-256):

```csharp
using ConfigForge;

public sealed class Settings
{
    [Secret] public required string Token { get; set; }
    public Server Server { get; set; } = new();          // a section: server.port
    public Level LogLevel { get; set; } = Level.Info;    // log_level: debug, info
    public TimeSpan Timeout { get; set; } = TimeSpan.FromSeconds(30);
    [Range(1, 64)] public int? Workers { get; set; }     // null when unset
}
public sealed record Server([Range(1, 65535)] ushort Port = 8080, string Host = "0.0.0.0");

Settings s = Config.Load<Settings>("myapp", args);       // --server.port=9000, MYAPP_SERVER__PORT
```

A key is the property's name in lower case, its words joined by an
underscore, or `[ConfigKey("...")]`'s. The default is the property's
initial value or the record parameter's; a property that is `required`,
has `[Required]`, or starts as null without being nullable must be set.
`[Range]`, `[AllowedValues]`, `[StringLength]` and `[Description]` are
.NET's own; `[Secret]` and `[Restart]` the library's. A property is a
bool, a number (at least its type's range holds), a string, an
enumeration, a `TimeSpan`, a `Uri`, a type with a static `Parse`, or a
list of one.

`new Builder()....Load<Settings>()` takes files and other sources;
`Builder.Define<T>()` and `Config.Read<T>()` are its two halves.
`cfg.Get<int>(key)`, `cfg.TryGet<T>(key, out T value)` and `cfg[key]` read
one value, and `cfg.Where(key)` is where it was set.

`ConfigForge.Extensions.Configuration`, an assembly of its own, puts it
under `Microsoft.Extensions.Configuration`:

```csharp
builder.Configuration.AddConfigForge<Settings>("myapp", args);
builder.Services.Configure<Settings>(builder.Configuration);   // IOptions<Settings>
```

`AddConfigForge(() => new Builder()..., s => s.ReloadEvery = ...)` takes any
builder; a key `a.b` is `a:b`. A reload that is refused keeps the values and
tells `OnRefused`. .NET's binder adds a list's items to those the property
starts with, so a list bound that way starts empty in the class.

### In C11 and later

A program compiled as C11 has one `cf_get`, typed by where the value
goes, and told apart from absent and wrong-typed by its result:

```c
int port;          /* CF_E_CONVERT for 5000000000: refused, not truncated */
bool tls;
const char* host;
if (cf_get(cfg, "server.port", &port) != CF_OK) { /* ... */ }
cf_get(cfg, "tls.enabled", &tls);
cf_get(cfg, "server.host", &host);
```

Under C23 (and C++17) the calls whose result is the only sign of
failure are `[[nodiscard]]`; a `(void)` cast says a result is ignored
on purpose. Nothing changes for a C89 program (D-53).

### What is worth a log line

An error stops a configuration; some things deserve a line in the
program's log without stopping anything. `cf_builder_log` gives the
library a function to call for them (`cf_log.h`): a key nobody defined,
under `CF_UNKNOWN_WARN`; a deprecated key still in use; a value refused
and fallen back from; what is not there, as loud as `cf_builder_missing`
makes it; and, through `cf_live_options.log`, each reload's
result and every key waiting for a restart. Each event has a level, a
stable name a log pipeline can match on (`"unknown-key"`, `"fallback"`,
`"reload-failed"`...), the key, the source, the error code where there
is one, and a sentence for a person. The library writes nowhere by
itself, and a secret's value is never in a message.

```c
static void to_log(void* user, const cf_log_event* e) {
    fprintf(stderr, "%s configforge %s %s: %s\n", cf_log_level_name(e->level),
            e->event, e->key ? e->key : "-", e->message);
}
cf_builder_log(b, to_log, NULL, CF_LOG_INFO);
```

In Python the levels are `logging`'s own numbers, so `Builder.log()`
and `Live(..., logger=...)` hand each event to a `logging.Logger` (the
`configforge` one by default) with `cf_event`, `cf_key`, `cf_source` and
`cf_code` on the record. Rust has `Builder::log(Level, closure)` and
`Live::open_logged`; C++ `Builder::log`.

## 14. Threads

A configuration is immutable once built, so any number of threads read
it without a lock. `cf_config_ref` and `cf_config_free` count
references atomically, so a reload can swap in a new snapshot while
readers finish with the old one; the last reader's `cf_config_free`
releases it. Change notification and reload are the program's to
schedule - the library starts no thread and calls nobody back. D-14 has
the full contract. Read tracking (`cf_builder_track_reads`, section 6)
keeps it: the one write a read makes is an atomic flag, set once.

### At the same time

Three questions, three answers.

**Several threads, one program.** Reading is guarded, by being
immutable: a built configuration is a snapshot that nothing changes, so
any number of threads read it with no lock, and a thread that reads
while another reloads sees the old snapshot or the new one, never a
mixture. A change is a new snapshot (`cf_derive`), and a reload through
`cf_live` swaps the pointer under a lock held for a pointer copy and a
count. `cf_live_get`, `cf_live_status_get` and `cf_live_last_error` may
be called on any thread, and readers keep what they got.
Not guarded: building and releasing (the program's to order), and the
other `cf_live_*` calls, which belong to the one thread that drives the
reloads. Two threads that both call `cf_live_poll` or `cf_live_reload`
are outside the contract.

**Several programs, one file.** Not guarded today, because the library
writes no configuration file in a format of its own yet; when it does
(wave 6 of the Roadmap: a file written back in its own format), it is
replaced whole or not at all, so that a reader never sees half of it.
What stays the program's: another program that edits the same file;
a file on a network filesystem, whose locks and renames each
filesystem keeps in its own way (the library does not detect it); and
a program that needs several keys to change together, which puts them
in one file or in the store.

**A reader and a file being written.** A reader of a file written by
the library opens a whole file, the old or the new. A reader of a file
written by anything else (an editor, a deployment tool that writes in
place) can read it half written; a reload that fails to read or to
build keeps the running snapshot and tries at the next change, and
`settle` waits for a burst of writes to end before reading.

The store (SQLite) keeps its own locks: two writers do not corrupt it,
and a second one that finds it locked is refused at once, `CF_E_BUSY`.

**When the program asks.** Two programs that write one overrides file lose
no key to each other: a write that finds the file changed is applied again
to what is there now. To take turns instead, give the file a lock, and say
how long a write may wait for it:

```c
cf_file_source_options o;

cf_file_source_options_init(&o);
o.flags    = CF_OPTIONAL;
o.writable = CF_TRUE;
o.lock     = cf_lock_sidecar(); /* cf_lock.h */
cf_builder_file_with(b, "user", CF_RANK_USER_FILE, "user.toml", &o);
cf_builder_writable(b, "user");
cf_builder_write_wait(b, 2000); /* milliseconds, for a store as well */
```

A write that still finds the lock or the store held after that is
`CF_E_BUSY` and has changed nothing: say that another program is saving, or
try later. `o.wait_ms` is one file's own wait. The lock is advisory, so a
writer that does not take it, an editor for one, is not stopped; its file
(`.user.toml.cf-lock`) is kept, not removed. A program may fill in a
`cf_locker` of its own, which must outlive the configuration.

## 15. Threads and processes

These four POSIX recipes use only published interfaces. Configuration is
a snapshot, not a service that starts threads or processes for you.

### One snapshot per request

In `threads_requests.c`, four threads read while the owner replaces the
configuration. Take one reference per request; do not fetch the handle
again for the next key of the same request.

```c
cf_config* cfg = cf_live_get(r->live);
cf_i64 port = cf_get_int(cfg, "server.port", 0);
const char* level = cf_get_text(cfg, "log.level", "");
/* Use both values before releasing the snapshot. */
cf_config_free(cfg);
```

Only the owner calls `cf_live_reload`. The port and log level vary
together so the example checks that a reader never sees a mixture. A
reader may finish with an older snapshot; a value borrowed from it must
not outlive that snapshot.

### Reload on SIGHUP

In `sighup_reload.c`, a single-threaded event loop handles a file edit.
The signal handler does one thing:

```c
static void request_reload(int signo) {
    (void)signo;
    reload_requested = 1;
}
```

The loop blocks SIGHUP while it reads and clears the
`volatile sig_atomic_t` flag. It restores the mask and calls `cf_live_reload`
outside the handler: reload allocates memory, opens files and takes a
lock. Signals can coalesce; this flag means "reload the current file,"
not "one reload per signal." A threaded service should route signals to
one owning thread (for example, block SIGHUP before creating workers,
then have the owner consume it with `sigwait`).

### Fork before starting threads

In `fork_child.c`, build the snapshot before the first thread exists.
The single-threaded process forks, and parent and child can independently
read that same initial snapshot. Later changes are not shared. The child
ends with `_exit` rather than running inherited cleanup callbacks.

```c
child = fork();
if (child == 0) {
    _exit(expected(cfg) ? 0 : 1);
}
```

Do not use an inherited `cf_live` handle: a vanished thread could have
held a lock, and the underlying watcher may be shared with the parent.
When forking an already multithreaded process, do not call ConfigForge
in the child before exec; restrict that interval to async-signal-safe
operations. Start a new handle after exec if the child needs reloads.

### Give an exec'd child a private image

In `image_child.c`, the parent serializes non-secret values from its
snapshot and writes them to an owner-only file made with `mkstemp` in a
private temporary directory. It closes the file before starting the child. It passes the filename as an
argument, not through a shell, and removes the file after the child
exits. The child registers an image source and supplies its own
definitions:

```c
cf_source_image_file(&src, "handoff", CF_RANK_USER_FILE, path, state, cap);
cf_builder_source(b, &src);
```

The image carries values, not the child's contract. The child's
definitions determine policies such as `CF_RESTART` and sensitivity.
This handoff is a copy, not shared pages or a live link. Use trusted
paths and non-secret values; do not treat an image as encryption.

### Share the image with a child, without a copy

With `CF_WITH_IMAGE_SHARE` (off by default, on in the `server` and
`full` profiles), the parent puts its configuration's image in an
object nobody can change and hands the child its number instead of a
path (`configforge/cf_image_share.h`, D-195):

```c
cf_image_share s = CF_IMAGE_SHARE_INIT;
if (cf_image_share_create(cfg, 0, &s, &err)) {
    /* hand s.handle to the child: an environment variable, SCM_RIGHTS,
       or PROC_THREAD_ATTRIBUTE_HANDLE_LIST on Windows */
}
/* in the child */
cf_image_share_map(&s, handle, &err);
cf_image_share_source(&src, "shared", CF_RANK_USER_FILE, &s, state, cap);
cf_builder_source(b, &src);
```

On Linux and FreeBSD the object is a memfd with all four seals, and the
child refuses one without them; on macOS and the other BSDs it is a
read-only shared memory descriptor whose name is already gone; on
Windows a section handle with read access only. The descriptor is
close-on-exec: clear the flag on that one descriptor before an exec.
The child still supplies its own definitions, as above. Where none of
this exists, the create refuses and points back to the private file.

### Tell workers of a swap

Set `swapped` (and `swapped_user`) in `cf_live_options`. The library calls
it on the driving thread after every swap and rollback, with the new
generation and both snapshots, so the program can post a closure to each
of its workers. The two snapshots are lent for the call only: a worker
that reads the configuration later takes its own with `cf_live_get` and
frees it with `cf_config_free`. Inside the function the program may call
`cf_live_get` and `cf_live_generation`. A driving call is refused:
`cf_live_poll`, `cf_live_wait`, `cf_live_reload`, `cf_live_approve`,
`cf_live_rollback` and `cf_live_commit` with `CF_LIVE_FAILED` and
`CF_E_POLICY`; `cf_live_reject` does nothing; `cf_live_confirm` returns
`CF_FALSE`. `cf_live_close`, `cf_live_status_get` and any other call into
the same handle must not be made from it, and are not checked. A worker
that needs the very snapshot it was told of takes its reference with
`cf_live_get` inside the function and posts that; one taken later may be
of a newer generation.

### Give each worker a reader

`cf_live_get` takes the lock and a reference on every call, and those
shared writes stop scaling at two threads (`docs/Performance.md`,
"Readers under threads"). A worker that reads the configuration on every
request can open its own `cf_live_reader` instead (2.7, D-193):

```c
cf_live_reader* r = cf_live_reader_open(live, &err);  /* once, per worker */
for (;;) {
    const cf_config* cfg = cf_live_reader_get(r);      /* borrowed */
    handle(next_request(), cf_get_int(cfg, "server.port", 8080));
}
cf_live_reader_close(r);                                /* before cf_live_close */
```

While nothing was swapped, `cf_live_reader_get` returns the snapshot it
holds after one atomic load, and writes nothing shared. The pointer is
borrowed until the reader's next call; do not free it, and do not hand
it to another thread (take a reference with `cf_live_get` for that). One
thread uses a reader at a time. An idle reader pins the snapshot it last
saw, so call `cf_live_reader_release` when a worker goes idle. Close
every reader before `cf_live_close`. C++ has `cf::LiveReader` (from
C++11 `live.reader()`), Rust `Live::local_reader()` and
`LiveReader::local()`.

The application still owns when requests take snapshots, when to reload,
which settings need a worker restart, and which files or handles reach a
child. The library does not schedule those choices.
