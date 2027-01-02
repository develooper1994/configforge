# API reference

Generated from the public headers by `scripts/generate/apiref.cmake`, and
checked against them by `gate.apiref`: edit the comment in the
header, then run the script. Every function is listed with the
comment written above it, under the section of the header it is
in; the types are in the headers themselves. Implementation links
open the source on `main`, with platform variants listed together.

## What 1.x promises

Three tiers. **Promised**: every function not marked otherwise
below; semantic versioning holds it (D-56) - within 1.x a program
built against an earlier release links and runs against a later
one. **Experimental**: marked so, with the release it came in;
exported, and outside the promise until the next minor release,
which makes it promised or removes it (D-89). **Internal**: marked
so; declared only where `CF_INTERNAL_API` is 1, the library's own
build, Doctor's and the tests' (D-51, D-88); free to change in any
release. The flags a definition takes are bits 0-15 and a source's
bits 16 and up; an unknown bit is refused by name.

A struct the caller fills and the library reads - `cf_error`,
`cf_def`, `cf_live_options`, `cf_live_status`, `cf_log_event`,
`cf_report_info` and Doctor's `cf_doctor_gate` - begins with
`size`, so 1.x can append a member (D-51): start from
`CF_ERROR_INIT`, `cf_def_init`, `CF_LIVE_OPTIONS_INIT`,
`CF_REPORT_INFO_INIT` or `CF_DOCTOR_GATE_INIT`, or set `size` to
`sizeof` the struct. Their members are in the headers.

In C11 and later `configforge.h` also has `cf_get(cfg, key, &out)`,
a macro typed by `out` - `int`, `long`, `long long`, `_Bool`,
`const char*`, and `double` where `CF_WITH_REAL` is on - that calls
the matching `cf_get_*` below; C++ has `get<T>` instead.

**The serialization library**, `configforge_serialize`, is made of
the headers `cf_port.h`, `cf_error.h`, `cf_numeric.h`, `cf_value.h`,
`cf_alloc.h`, `cf_platform_file.h`, `cf_serialize.h` and
`cf_serialize_version.h`, and holds their functions to the same three
tiers; `libconfigforge` carries every one of them, so a program links
one library or the other, never both.

Every error carries one of these codes, stable from 1.0;
`cf_code_name` and `cf_code_description` give the last two columns.

| Code | Name | Meaning |
| ---- | ---- | ------- |
| `CF_OK` | `ok` | no error |
| `CF_E_KEY` | `key` | malformed or unknown key |
| `CF_E_DEFINITION` | `definition` | a definition contradicts itself |
| `CF_E_CONVERT` | `convert` | text does not denote that type |
| `CF_E_VALIDATE` | `validate` | outside a range, or not permitted |
| `CF_E_REQUIRED` | `required` | a required parameter has no value |
| `CF_E_SOURCE` | `source` | a source could not be read |
| `CF_E_CAPABILITY` | `capability` | a source cannot do what was asked |
| `CF_E_POLICY` | `policy` | policy conflict |
| `CF_E_MEMORY` | `memory` | allocation refused or arena full |
| `CF_E_BUSY` | `busy` | another writer holds it; try again |

Document refusals also carry a reason and, where known, a line and column.

| Reason | Name | Meaning |
| ------ | ---- | ------- |
| `CF_REASON_NONE` | `none` | no document refusal |
| `CF_REASON_SYNTAX` | `syntax` | the bytes break the format's grammar |
| `CF_REASON_UTF8` | `utf-8` | bytes that are not UTF-8 |
| `CF_REASON_ENCODING` | `encoding` | invalid or inapplicable source encoding |
| `CF_REASON_TRUNCATED` | `truncated` | the input ends inside a construct |
| `CF_REASON_TRAILING` | `trailing` | text or bytes after the document |
| `CF_REASON_EMPTY` | `empty` | no document where one is required |
| `CF_REASON_TOP_LEVEL` | `top-level` | the document is not a table at its top |
| `CF_REASON_DEPTH` | `depth` | nesting deeper than the limit |
| `CF_REASON_TOO_LONG` | `too-long` | a key, string, name or length over a library limit |
| `CF_REASON_BUDGET` | `budget` | a document over the reader's size budget |
| `CF_REASON_ESCAPE` | `escape` | a malformed, unknown or invalid escape |
| `CF_REASON_CONTROL` | `control-character` | a control character where the format forbids it |
| `CF_REASON_NUMBER` | `number` | a malformed number, date or time |
| `CF_REASON_NUMBER_RANGE` | `number-range` | a number the library's types cannot hold |
| `CF_REASON_DUPLICATE_KEY` | `duplicate-key` | a key, table or attribute defined twice |
| `CF_REASON_KEY` | `key` | a name or value that cannot be a key |
| `CF_REASON_STRUCTURE` | `structure` | a shape the key space cannot hold |
| `CF_REASON_UNSUPPORTED` | `unsupported` | a construct this library does not read |
| `CF_REASON_STORAGE` | `storage` | the consumer or its workspace refused |
| `CF_REASON_EXPRESSION` | `expression` | an expression that cannot be evaluated |
| `CF_REASON_UNPACK_BOMB` | `unpack-bomb` | a compressed document that makes more than its bound |
| `CF_REASON_UNPACK_CORRUPT` | `unpack-corrupt` | a compressed document that does not decompress |
| `CF_REASON_NESTED` | `nested-compression` | compressed bytes inside compressed bytes |
| `CF_REASON_DECODER` | `decoder` | a text that the program's decoder does not decode |

- [`configforge.h`](#configforgeh) - 130
- [`cf_alloc.h`](#cf_alloch) - 12
- [`cf_baked.h`](#cf_bakedh) - 6
- [`cf_compress.h`](#cf_compressh) - 20
- [`cf_contract.h`](#cf_contracth) - 17
- [`cf_define.h`](#cf_defineh) - 47
- [`cf_docedit.h`](#cf_docedith) - 12
- [`cf_docedit_engine.h`](#cf_docedit_engineh) - 7
- [`cf_doctor.h`](#cf_doctorh) - 42
- [`cf_dom.h`](#cf_domh) - 15
- [`cf_edit.h`](#cf_edith) - 12
- [`cf_emit.h`](#cf_emith) - 4
- [`cf_encoding.h`](#cf_encodingh) - 5
- [`cf_entry.h`](#cf_entryh) - 14
- [`cf_error.h`](#cf_errorh) - 13
- [`cf_explain.h`](#cf_explainh) - 4
- [`cf_fields.h`](#cf_fieldsh) - 6
- [`cf_file.h`](#cf_fileh) - 10
- [`cf_flatten.h`](#cf_flattenh) - 10
- [`cf_image.h`](#cf_imageh) - 14
- [`cf_image_share.h`](#cf_image_shareh) - 4
- [`cf_iterate.h`](#cf_iterateh) - 7
- [`cf_keyspace.h`](#cf_keyspaceh) - 44
- [`cf_lazy.h`](#cf_lazyh) - 11
- [`cf_live.h`](#cf_liveh) - 23
- [`cf_lock.h`](#cf_lockh) - 2
- [`cf_log.h`](#cf_logh) - 1
- [`cf_numeric.h`](#cf_numerich) - 22
- [`cf_platform.h`](#cf_platformh) - 38
- [`cf_platform_file.h`](#cf_platform_fileh) - 13
- [`cf_port.h`](#cf_porth) - 14
- [`cf_provenance.h`](#cf_provenanceh) - 6
- [`cf_report.h`](#cf_reporth) - 7
- [`cf_serialize.h`](#cf_serializeh) - 60
- [`cf_serialize_version.h`](#cf_serialize_versionh) - 2
- [`cf_source.h`](#cf_sourceh) - 52
- [`cf_text.h`](#cf_texth) - 32
- [`cf_value.h`](#cf_valueh) - 12
- [`cf_version.h`](#cf_versionh) - 8

## configforge.h

configforge.h - the public interface.

One include. Everything below is reachable from here, and nothing
above Tier 0 has to be learned to use Tier 0.

    cf_error    err = CF_ERROR_INIT;
    cf_config*  cfg;
    cf_i64      port;

    cfg = cf_app("myapp", argc, argv, &err);
    if (cfg == NULL) { fputs(err.message, stderr); return 1; }
    port = cf_get_int(cfg, "server.port", 8080);
    cf_config_free(cfg);

### Tier 0

The conventional sources and the conventional precedence for a named
application:

    command line  >  environment (NAME_)  >  built-in default

cf_app reads no file. For files, start from cf_app_builder, which
holds the same two sources, and add cf_builder_file at
CF_RANK_USER_FILE or CF_RANK_SYS_FILE, or call cf_builder_app_files,
which reads the platform's places. Both take the command line as
UTF-8. Neither expands response files (@file): an argument that starts
with @ is an ordinary argument, so an untrusted one cannot inject
options or tell which files exist. Expansion is opt-in, on a builder:
cf_builder_response_files.

```c
CF_NODISCARD CF_API cf_config* cf_app(const char* name, int argc, char* const* argv, cf_error* err);
```

Implementation: [`cf_app` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4027).

Guarantee: strong. Nothing of the caller's changes; NULL, with `err` set, when no
configuration can be made.

### Tier 1 and 2

The builder owns an arena; the configuration inherits it. A builder
is consumed by cf_builder_create whether that succeeds or fails, so
there is exactly one way to release it and no path that leaks.
Abandoning one without creating is cf_builder_abort.

The per-call error is deferred rather than returned: a definition
block reads as a block, and the first failure is reported once by
cf_builder_create. Adding a check after every line would be the
ceremony this design exists to remove.

```c
CF_NODISCARD CF_API cf_builder* cf_build(const cf_allocator* alloc);
```

Implementation: [`cf_build` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L495).

Guarantee: strong. Nothing exists to change; NULL when the allocator fails.

```c
CF_NODISCARD CF_API cf_builder* cf_build_in(cf_arena* arena);
```

Implementation: [`cf_build_in` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L499).

Build inside a buffer the caller owns.

This is the freestanding path, and it was missing: cf_arena_fixed
existed and nothing in the builder accepted an arena, so the claim
that a target with no heap can hand over a buffer had no way to be
true. Found by writing the test for it.

The arena is borrowed, not owned: cf_config_free releases the
configuration's hold on it and never frees the caller's buffer.
Everything the configuration points at lives in that buffer, so it
has to outlive the configuration - which on the target this exists
for is a static array, and outlives everything.
 Guarantee: strong. Nothing exists to change; NULL when the arena cannot hold a builder,
 and the arena is then as it was.

```c
CF_NODISCARD CF_API cf_builder* cf_app_builder(const char* name, int argc, char* const* argv);
```

Implementation: [`cf_app_builder` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L577).

cf_app's builder, before create: the command line (CF_RANK_CLI) and
the NAME_ environment (CF_RANK_ENV), for adding files and definitions
to.
Guarantee: strong. Nothing exists to change; NULL when no builder can be made. A
source that cannot be added is held for cf_builder_create.

```c
CF_API cf_bool cf_builder_response_files(cf_builder* b);
```

Implementation: [`cf_builder_response_files` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L600).

Turns response files on for a builder made by cf_app_builder (1.5):
an argument `@path` past argv[0] (and before a `--`) is replaced by the
lines of that file, one argument per line (cf_cli_expand). Off by
default, because the command line may carry arguments the program does
not trust.

Call it before cf_builder_create. A response file that cannot be read
fails the builder, and cf_builder_create reports it; the call itself
returns CF_FALSE then, and for a builder with no command line (one from
cf_build). Calling it twice is harmless.

A program that relied on the old default - cf_app expanding @file -
starts from cf_app_builder, calls this, and then cf_builder_create.
cf_app itself never expands.
 Guarantee: basic. the builder stays valid; a response file that cannot be read is held
 for cf_builder_create. CF_FALSE with nothing held for a NULL builder or one with no
 command line.

```c
CF_NODISCARD CF_API cf_bool cf_builder_app_files(cf_builder* b, const char* name, const char* format);
```

Implementation: [`cf_builder_app_files` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L908).

Adds a program's files from where its platform keeps them (2.1, D-124), as
ordinary optional file sources, each named by its path, so that a path
looked at and empty is in cf_inspect and the report. `name` is the
program's directory name: 1 to 64 of A-Z a-z 0-9 . _ - , not "." or "..";
`format` is a name a codec of this build knows, and the extension: the
file is config.&lt;format>. The environment is the builder's (the one
cf_builder_env was given, else the process's).

  POSIX    system: each of the first three absolute entries of
           $XDG_CONFIG_DIRS, else /etc; user: $XDG_CONFIG_HOME, else
           $HOME/.config
  Windows  %PROGRAMDATA% and %APPDATA%
  macOS    /Library/Application Support and ~/Library/Application Support

under &lt;base>/&lt;name>/: config.&lt;format>, and for a system base conf.d/. A
value that is not an absolute path is ignored. The k-th system file is
rank CF_RANK_SYS_FILE + 3k, its conf.d CF_RANK_SYS_DROPIN + 3k; the
user's file is CF_RANK_USER_FILE. A program that adds sources of its own
between 28 and 36 shares that band. cf_app is unchanged.
Guarantee: basic. A refused name or format fails the builder (CF_E_POLICY),
which cf_builder_create reports; CF_FALSE for a NULL or failed builder.

```c
CF_API cf_bool cf_builder_search_up(cf_builder* b, const char* name, int rank, const char* from, const char* const* files, const char* const* roots, unsigned flags);
```

Implementation: [`cf_builder_search_up` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L925).

A file looked for from the directory `from` up to the root of the project it is
in (2.9, D-298), then added as cf_builder_file does with a NULL format. `files`
and `roots` are lists that NULL ends:

    static const char* const files[] = {"myapp.toml", ".config/myapp.toml", NULL};
    cf_builder_search_up(b, "project", CF_RANK_USER_FILE, NULL, files, NULL,
                         CF_OPTIONAL);

The nearest directory with one of `files` gives the file, in it the first of the
list; the rest are not read. The root is the nearest directory with one of
`roots`, a file or a directory: NULL is ".git". Nothing above it is looked at,
and where there is no root, `from` alone is: a file in a parent that is nobody's
project, `/tmp/myapp.toml`, is not the program's. `from` is absolute and has no
`..`; NULL is the current directory.

With none there, the source is the first of `files` in the root, which
CF_OPTIONAL lets be missing: the report names it. `name` NULL names the source by
its path. CF_TRUSTED_DIR refuses a file that somebody else could have put there:
the root, the file and each directory between them are held to D-83, where the
platform can say.
Guarantee: basic. A refusal fails the builder, which cf_builder_create reports;
CF_FALSE for a NULL or failed builder.

```c
CF_API cf_bool cf_builder_profiles(cf_builder* b, const char* table, const char* active);
```

Implementation: [`cf_builder_profiles` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L849).

A file's settings for one profile, in the file itself (D-301): in every file,
directory and document that is added after this call, the table `table` (NULL:
"profile") has one table for each profile. The active one's is read as if its keys
stood in the file, over those that do; the others are passed over.

    port = 8080                      cf_builder_profiles(b, NULL, NULL);
    [profile.production]             cf_builder_app_files(b, "myapp", "toml");
    port = 80                        ./myapp --profile production

`active` is the profile's name, "" for none; NULL finds it as cf_builder_app_files
does, in the command line and the environment that the builder has by now, and
cf_builder_app_files goes by it. cf_profile says which it was. A list of
the profile's replaces the file's. A file that the program writes to is read whole,
that table too, and so is one that a file includes. (2.9)
Guarantee: basic. the builder holds the first failure, a name that is none
(CF_E_POLICY) or a build without CF_WITH_INCLUDE (CF_E_CAPABILITY), and
cf_builder_create reports it.

```c
CF_API const char* cf_profile(const cf_config* c);
```

Implementation: [`cf_profile` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L581).

The configuration profile the program ran under (D-120): the text key
`profile`, given as `--profile NAME`, `--profile=NAME` or `&lt;PREFIX>PROFILE`
when cf_builder_app_files was called, which then also reads
config.&lt;profile>.&lt;format> beside each base file, ranked just above it (the
user's at CF_RANK_USER_PROFILE, a system's at 29 + 3k). A name is 1 to 32
bytes of letters, digits, '_' and '-'; another text fails the builder
(CF_E_POLICY). The report's `profile` is this unless the caller's
cf_report_info names one. NULL for none or a NULL `c`; owned by `c`.
Guarantee: nothrow. A read; the pointer lives as long as `c`.

```c
CF_API void cf_builder_abort(cf_builder* b);
```

Implementation: [`cf_builder_abort` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L506).

Frees a builder that will not be created; a cf_build_in arena is the
caller's and is left alone.
Guarantee: nothrow. A NULL builder is accepted; the builder is consumed.

```c
CF_API cf_bool cf_builder_memory(cf_builder* b, const char* name, int rank, const cf_pair* pairs, size_t count);
CF_API cf_bool cf_builder_env(cf_builder* b, const char* name, int rank, const char* prefix, char* const* environment);
CF_API cf_bool cf_builder_cli(cf_builder* b, const char* name, int rank, int argc, char* const* argv);
```

Implementation: [`cf_builder_memory` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1080), [`cf_builder_env` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1090), [`cf_builder_cli` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1102).

The pairs, the environment and the command line are borrowed: the
builder keeps the pointer, not a copy, and reads it when
cf_builder_create runs, so what it points at has to stay valid until
that returns - an argument vector filled in an inner block is gone by
then. What the configuration holds is its own copy, so none of the
three has to outlive it. The name and the prefix are copied at once.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_file(cf_builder* b, const char* name, int rank, const char* path, const char* format, unsigned flags);
```

Implementation: [`cf_builder_file` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1310).

The format is the one named, else the extension's, else - when the name
gives none - the one the content turns out to be (D-73; cf_codec_detect
says how). A name's format that cannot read the file is an error that
adds the format the content looks like, as a hint. A file whose format
this build left out is an error that says which option to turn on;
CF_OPTIONAL makes a *missing* file acceptable, and never makes an
unreadable one acceptable.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API void cf_file_source_options_init(cf_file_source_options* o);
```

Implementation: [`cf_file_source_options_init` (lib/config/src/bridge/include.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/include.c#L1380).

The legacy function symbol initializes only the original 2.1 fields.
The macro below passes the size known to the caller.
Guarantee: nothrow. A NULL `o` is ignored.

```c
CF_API void cf_file_source_options_init_sized(cf_file_source_options* o, size_t size);
```

Implementation: [`cf_file_source_options_init_sized` (lib/config/src/bridge/include.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/include.c#L1384).

Set the defaults within the supplied extent, bounded by the library's
known size. NULL and extents smaller than the 2.1 layout are ignored.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_builder_file_with( cf_builder* b, const char* name, int rank, const char* path, const cf_file_source_options* o);
```

Implementation: [`cf_builder_file_with` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1426).

A file as a source, with options. `o` NULL is cf_builder_file(b, name, rank, path,
NULL, 0); cf_builder_file is this call over the matching options. A path whose last
two extensions are `.cfx.` and a format's (`app.cfx.toml`) also turns CF_EXT_INCLUDE,
CF_EXT_IMPORT and CF_EXT_EXPR on, in either call. With include and import on, a table that holds
`"$include": "base.toml"` (the whole document) or `"$import": "shared.yaml#/db"` (a
part, by RFC 6901) reads that document at the member's place, from the file's own
directory and below (`root`), `max_depth` deep, a cycle always refused; a changed
included file is noticed by cf_changed and the watchers. An `extensions` that clears
CF_EXT_REF is refused (CF_E_CAPABILITY), as is an options `size`
that does not reach `flags` (a member is read only where `size` reaches it).
Guarantee: basic. the failure is held by the builder; cf_builder_create reports it.

```c
CF_API cf_bool cf_builder_file_by(cf_builder* b, const char* name, int rank, const char* key, const char* pattern, const cf_file_source_options* o);
```

Implementation: [`cf_builder_file_by` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1443).

The file that a key's value chooses (D-302): `pattern` with the value in place of its
one `*`, read after every other source, at `rank` like any.

    cf_builder_text(b, "db", "sqlite", 0u);
    cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "conf/db-*.toml", NULL);
    ./myapp --db mysql               reads conf/db-mysql.toml

The value is the one that `key` has from every source and its default, and is a name:
1 to 32 letters, digits, `_` and `-`, so that it leads out of no directory. A key with
no value, or an empty one, chooses none. The files are read in the order in which they
were added, so one may set the key that chooses the next, but not its own key to
something else, nor may a derived configuration (CF_E_POLICY). `name` NULL is the
key's; `o` as in cf_builder_file_with, but not `writable`. (2.9)
Guarantee: basic. the builder holds the first failure and cf_builder_create reports
it.

```c
CF_NODISCARD CF_API cf_bool cf_builder_overrides(cf_builder* b, const char* name, int rank, const char* path);
```

Implementation: [`cf_builder_overrides` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1493).

An overrides file: cf_builder_file_with with CF_OPTIONAL and `writable`
set, the file's name choosing its format. Read like any file, the file
may be missing until the first write; writing stays off until the
program grants it (cf_builder_writable). A file the reader refuses is
never replaced, and a write that cannot keep the document whole writes
nothing (D-128).
Guarantee: basic. the failure is held by the builder; cf_builder_create
reports it.

```c
CF_NODISCARD CF_API cf_bool cf_extensions_parse(const char* text, unsigned* bits, cf_error* err);
```

Implementation: [`cf_extensions_parse` (lib/config/src/bridge/include.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/include.c#L1396).

The extensions a text names, as the bits of cf_file_source_options.extensions:
"include,import" is CF_EXT_REF plus those two (`ref` adds nothing, `all` is include
and import; lowercase, separated by commas, spaces ignored). An unknown name is
CF_E_DEFINITION, listing the four; `expr` adds CF_EXT_EXPR. The
one place the names are read, for `configforge gen build --extensions` and every
binding.
Guarantee: strong. `*bits` is written only on success.

```c
CF_API cf_bool cf_builder_document(cf_builder* b, const char* name, int rank, const char* bytes, size_t n, const char* format, unsigned flags);
```

Implementation: [`cf_builder_document` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1573).

A document the program holds in memory - fetched from a server,
embedded in the binary, read from a database - as a source (D-73).
`format` is named, or NULL for the name's extension and then the
content, as for a file. Its places in explain() are `name` and the
line. The `n` bytes are copied: the builder does not borrow them past
the call, so a buffer freed afterwards is never read, and the document
is read again on every reload.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_env_document(cf_builder* b, const char* name, int rank, const char* variable, const char* format, unsigned flags);
```

Implementation: [`cf_builder_env_document` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1579).

A whole document in one environment variable (`APP_CONFIG='{"server":
{"port": 8080}}'`), opt-in per variable, read as a document is: the
format named, or NULL for the content to decide (D-73). The variable
is looked up at every load, so a reload sees what it holds then. Its
places in explain() are the variable's name and the line; `name` is the
source's (NULL: the variable). A variable that is not set is an error,
and nothing with CF_OPTIONAL. The sources of pairs - cf_builder_env -
are another thing: there is no format in `APP_PORT=80`.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_file_codec(cf_builder* b, const char* name, int rank, const char* path, const struct cf_codec* codec, unsigned flags);
```

Implementation: [`cf_builder_file_codec` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1586).

A file read by a codec the caller supplies, for a format this library
does not have; see cf_source_file_codec. The codec must outlive the
configuration.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_codec(cf_builder* b, const struct cf_codec* codec);
```

Implementation: [`cf_builder_codec` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1810).

Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_unpacker(cf_builder* b, const struct cf_unpacker* u);
```

Implementation: [`cf_builder_unpacker` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1835).

A decompression method of one's own for the whole builder (cf_compress.h;
D-200): its extensions and its first bytes find it in the files,
documents and directories added after this call, ahead of gzip and zstd.
A copy of cf_gzip_unpacker() with other `defaults` is also how a program
sets its own bounds. Borrowed: the method must outlive the
configuration. As many as there is memory for. Refused, the reason held
for create: a method with no size, name or way to unpack, a second one
of the same name, and any in a build without CF_WITH_COMPRESS. (2.3)
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API const struct cf_codec* cf_config_codec(const cf_config* c, const char* format);
```

Implementation: [`cf_config_codec` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1876).

The codec a configuration reads and writes `format` with: one its
builder was given, else the built-in one, else NULL.
Guarantee: nothrow. NULL when no codec of that name is known.

```c
CF_API cf_bool cf_builder_dotenv(cf_builder* b, const char* name, int rank, const char* path, const char* prefix, unsigned flags);
```

Implementation: [`cf_builder_dotenv` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1620).

A .env file, read with the environment's key mapping: a .env file is
an environment written down, so the escape and the natural spelling
behave identically in both.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_dir(cf_builder* b, const char* name, int rank, const char* path, const char* format, unsigned flags);
```

Implementation: [`cf_builder_dir` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1748).

A drop-in directory: every file in byte order, all at one rank, so
10-base losing to 90-site is precedence rather than a merge rule and
explain() names the file that won.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_secrets(cf_builder* b, const char* name, int rank, const char* path, const char* prefix, unsigned flags);
```

Implementation: [`cf_builder_secrets` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1642).

A directory of secrets, one file a key, as containers mount them and
systemd passes credentials (cf_source_secrets says how names map).
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_credentials(cf_builder* b, const char* name, int rank, const char* prefix, unsigned flags);
```

Implementation: [`cf_builder_credentials` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1664).

systemd's credentials (LoadCredential=, SetCredential=,
ImportCredential=): the directory $CREDENTIALS_DIRECTORY names, looked
up at every load, read as cf_builder_secrets reads one - a credential's
id is its key, or is mapped as an environment variable's name with
`prefix`; the one trailing newline is dropped; CF_SENSITIVE is the
contract's to give. Every value's place in explain() and in a report is
"systemd credential &lt;id> (&lt;file>)"; `name` is the source's (NULL:
"credentials"). The variable unset or empty is an error that names it,
and nothing with CF_OPTIONAL; set, it must name a directory that can be
read whole, optional or not (D-78, D-80). Not Linux only: the variable
is read wherever it is set. Under CF_WITH_DIR, as the secrets
directory is.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_registry(cf_builder* b, const char* name, int rank, const char* root, unsigned flags);
```

Implementation: [`cf_builder_registry` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1685).

A key of the Windows Registry and its subkeys (cf_source_registry
says how names and types map). Windows only; elsewhere it fails by
name, CF_OPTIONAL or not.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_preferences(cf_builder* b, const char* name, int rank, const char* domain, unsigned flags);
```

Implementation: [`cf_builder_preferences` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1706).

macOS's user defaults (CFPreferences) for one domain, as `defaults
read &lt;domain>` shows them: the current user's, on any host. A
dictionary is a section and an array a list, as in a JSON file:
Server = { Port = 9443; } is server.port. Names are lowered and a
name no key can carry is an error naming it; a string is text the
contract types (`defaults write` writes strings unless told -int),
a number is an int or a real, a boolean a bool, and a date or data
is refused by name. Each value's place in explain() and a report is
"defaults &lt;domain> &lt;path>", Server/Port. `name` is the source's
(NULL: the domain). A domain with no values is an error, and nothing
with CF_OPTIONAL. macOS only, under CF_WITH_PREFERENCES (off by
default: it links CoreFoundation); elsewhere it fails by name,
CF_OPTIONAL or not. Not watched: cf_changed does not see a change to
it, as it does not for the Registry. The other scopes (this host
only, any user, managed) are not read (D-87).
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_store(cf_builder* b, const char* name, int rank, const char* path, unsigned flags);
```

Implementation: [`cf_builder_store` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1727).

A SQLite store (CF_WITH_SQLITE): typed values, each with what its
writer said about it. cf_write writes one, when it is granted.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_writable(cf_builder* b, const char* source_name);
```

Implementation: [`cf_builder_writable` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L3028).

Allow cf_write to write the source of this name - the program's
permission, as against the source's capability. Every source is read
only until granted. A grant to a source that cannot be written, or to
no source of that name, fails cf_builder_create, before anything is
read. A derived configuration keeps the grants of the one it came
from.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_write_wait(cf_builder* b, unsigned long wait_ms);
```

Implementation: [`cf_builder_write_wait` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L3046).

How long a write waits for another writer of the same file or store, in
milliseconds, before it is refused with CF_E_BUSY: for a store, and for an
overrides file with a `lock` whose own `wait_ms` is 0. 0, the default: not set.
Guarantee: strong. CF_FALSE for a NULL builder, which is all that fails.

```c
CF_API cf_bool cf_builder_source(cf_builder* b, const cf_source* s);
```

Implementation: [`cf_builder_source` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1907).

Register a source the caller built itself. The source object is
copied, so the caller's may be on the stack; any state it points at
must outlive the configuration.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_define(cf_builder* b, const cf_def* d);
```

Implementation: [`cf_builder_define` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2104).

Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_schema(cf_builder* b, const char* text, size_t n, const char* name);
CF_API cf_bool cf_builder_schema_file(cf_builder* b, const char* path);
```

Implementation: [`cf_builder_schema` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2078), [`cf_builder_schema_file` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2091).

The contract from a JSON Schema - the text, or a file - as
cf_defset_schema reads one: the definitions cf_schema would write
back. A keyword it does not read is refused by name and place, and
cf_builder_create reports it. (1.2)
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_NODISCARD CF_API cf_bool cf_builder_relation(cf_builder* b, cf_relation kind, const char*        key, const char* const* others, size_t n, const char* value, cf_error* err);
```

Implementation: [`cf_builder_relation` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1935).

A rule across keys, checked when the configuration is made, after every
key's own (D-211): `key`, given, requires every one of the `n` `others`
(CF_REL_REQUIRES); its number is at least others[0]'s (CF_REL_AT_LEAST,
two integers or two reals); exactly one of `key` and `others` is given
(CF_REL_ONE_OF), or at most one (CF_REL_AT_MOST_ONE, 2.8); or, when its value is
`value`, read as the key's type, every one of `others` is given (CF_REL_IF_EQUALS);
or its text matches the pattern `value` (CF_REL_MATCHES, 2.3, a key of text and one
for a key, `others` NULL and `n` 0, a build with CF_WITH_PATTERN: the schema's
`pattern`, D-218). `value` is NULL for the other kinds. A source gives a key; its
default does not, but is a value that CF_REL_AT_LEAST, CF_REL_IF_EQUALS and
CF_REL_MATCHES see. Keys of a list's tables or a map's, "peers.*.key" and
"peers.*.cert", are related within each table (2.9, D-305): all of them are then in
that table, and the innermost "*" or "&lt;name>" says which. A configuration that breaks
one is refused with CF_E_VALIDATE, the keys and their places, no value. The keys are
defined first: an unknown one or kind, and a type the kind does not take, is
CF_E_DEFINITION here, in `err` (may be NULL). A write (cf_set) is checked key by key,
and a relation it breaks at the next load.

Guarantee: basic. the builder stays valid and holds its first failure, this one too;
cf_builder_create reports it.

```c
CF_NODISCARD CF_API cf_bool cf_builder_pattern_budget(cf_builder* b, unsigned long steps);
```

Implementation: [`cf_builder_pattern_budget` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1955).

The most steps one match of a CF_REL_MATCHES pattern may take before the value
is refused with CF_E_VALIDATE: 1,000,000 by default, 0 is unlimited. The steps
a match needs grow with the text's length times the pattern's, never faster.
Guarantee: strong. CF_FALSE for a NULL builder, which is all that fails.

```c
CF_API cf_bool cf_builder_open(cf_builder* b, const char* prefix);
```

Implementation: [`cf_builder_open` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1963).

Exempt a prefix from unknown-key rejection, for a key space the
program cannot know in advance: a plugin's settings are not in the
contract because the plugin is not either.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_env_name(cf_builder* b, const char* key, const char* name);
```

Implementation: [`cf_builder_env_name` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2002).

An environment variable that also gives `key`, by its whole name, without the
prefix: cf_builder_env_name(b, "server.port", "PORT") (D-285). Every source of
the environment has it, and every .env file. The name made from the key,
APP_SERVER_PORT, stays and wins over it; of two names for one key the one that
was given first wins. The key is defined before. Refused are a key that is not
defined or is a member of a list's tables, a name that is empty or has a '=',
and one that another key has. (2.8)
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_describe(cf_builder* b, const char* table, const char* text);
```

Implementation: [`cf_builder_describe` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2015).

What a table of keys is for, or a command: cf_builder_describe(b, "server", "Where
it listens") (D-303). The usage puts the keys of the table under a line with its
name and the text, and what a command does behind its name; a man page, a sample
file and a schema have the text too. The innermost table that has a text is a key's.
The keys are defined before. A list's tables are "servers.*". A second text of one
table is the one that stays. Refused are a name that no key is under and that is no
command, and an empty text. (2.9)
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_alias(cf_builder* b, const char* key, const char* name);
```

Implementation: [`cf_builder_alias` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1976).

One more name for `key` on the command line, without its dashes:
cf_builder_alias(b, "server.port", "p") takes -p 80, -p80 and -p=80, and a longer
name --port 80 (D-295). Several flags of one letter are one word, -xvf. The key is
defined before, and is no member of a list's tables; a name is one key's. It is
cf_def.aliases for a definition that is made by a shorthand. (2.9)
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_argument(cf_builder* b, const char* key);
```

Implementation: [`cf_builder_argument` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1989).

The next argument without a dash gives `key`: after
    cf_builder_argument(b, "from");
    cf_builder_argument(b, "to");
`copy a b` is --from=a --to=b (D-295). What is behind a "--" is an argument too,
and "-" is one. A list takes all that are left, so it is the last. With one of these
calls an argument more than the program takes is refused; without any, arguments
are the program's own and are passed over. A key that has to be given is
CF_REQUIRED. The key is defined before. (2.9)
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API void cf_limit_options_init(cf_limit_options* o);
```

Implementation: [`cf_limit_options_init` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2070).

Guarantee: nothrow.

```c
CF_API cf_bool cf_builder_limits(cf_builder* b, const cf_limit_options* o);
```

Implementation: [`cf_builder_limits` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2028).

Sets the limits of `b`, before or between its calls to cf_builder_open.
CF_FALSE for a NULL `b`, or an `o` whose `size` does not reach
`max_open_prefixes`; and, with the failure held for cf_builder_create as
the builder's others are (CF_E_DEFINITION, "more than N open
prefixes"), when `b` already holds more prefixes than the new limit. A
derived configuration (cf_derive) and a write keep the limit.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_NODISCARD CF_API cf_bool cf_builder_document_limits(cf_builder* b, size_t max_depth, size_t max_decode_bytes);
```

Implementation: [`cf_builder_document_limits` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2052).

Tighten this builder's document limits without changing its build.
max_depth counts the document as level 1; 0 uses CF_MAX_DEPTH.
max_decode_bytes is a ceiling on the D-82 charge for keys and values
in each flattened document, including its expanded includes. It does
not measure total RAM; 0 uses the normal budget.
A depth past CF_MAX_DEPTH raises it for these documents, up to
CF_DEPTH_CEILING; the room then comes from the builder's allocator
(D-331). Applies at create to document sources, including files.
False for a NULL builder or a depth above CF_DEPTH_CEILING. Separate
builders may choose different limits.
Guarantee: strong. Neither limit changes on refusal.

```c
CF_NODISCARD CF_API cf_bool cf_builder_document_write_depth(cf_builder* b, size_t      max_depth);
```

Implementation: [`cf_builder_document_write_depth` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2062).

The most levels of a document that is written from this configuration (cf_emit, a
save), the document the first. 0, the default, is the number the readers have:
cf_builder_document_limits' when it was set, so that what is written can be read
again, and CF_MAX_DEPTH otherwise. False for a NULL builder or a depth above
CF_DEPTH_CEILING. (2.15, D-330, D-331)
Guarantee: strong. The limit does not change on refusal.

```c
CF_API cf_bool cf_builder_bool(cf_builder* b, const char* key, cf_bool dflt, unsigned flags);
```

Implementation: [`cf_builder_bool` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2116).

Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_int(cf_builder* b, const char* key, cf_i64 dflt, cf_i64 min, cf_i64 max, unsigned flags);
```

Implementation: [`cf_builder_int` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2127).

Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_text(cf_builder* b, const char* key, const char* dflt, unsigned flags);
```

Implementation: [`cf_builder_text` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2139).

Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_real(cf_builder* b, const char* key, double dflt, double min, double max, unsigned flags);
```

Implementation: [`cf_builder_real` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2152).

Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API cf_bool cf_builder_key(cf_builder* b, const char* key, cf_type type, const char* dflt, const char* min, const char* max, unsigned flags);
```

Implementation: [`cf_builder_key` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2206).

One spelling for every scalar type (D-74), and the one every binding
passes through. The default and the bounds are text, read by the
rules a file's value is; `type` names the type, or is CF_TYPE_NULL
for "the default decides": "true" a bool, "8080" an int, "0.5" a
real, anything else text. `min` and `max` bound an int or a real and
are NULL for no range. A default or a bound that does not read as the
type is refused, a range on a bool or text is refused, and so is a
key with neither a type nor a default. (1.3)
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API void cf_builder_unknown(cf_builder* b, cf_unknown_policy policy);
```

Implementation: [`cf_builder_unknown` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2255).

Guarantee: nothrow.

```c
CF_API void cf_builder_on_invalid(cf_builder* b, cf_on_invalid mode);
```

Implementation: [`cf_builder_on_invalid` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2261).

Guarantee: nothrow.

```c
CF_API void cf_builder_log(cf_builder* b, cf_log_fn fn, void* user, cf_log_level min);
```

Implementation: [`cf_builder_log` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2631).

Where what deserves a log line and is not an error goes (cf_log.h):
unknown keys under CF_UNKNOWN_WARN, deprecated keys in use, values
refused and fallen back from. Events below `min` are not made. A
configuration derived from this one logs to the same place.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_builder_missing(cf_builder* b, const char* what, int level);
```

Implementation: [`cf_builder_missing` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2689).

How loud it is that `what` is not there (2.15, D-332): an optional source, by its
name or its path, or a defined key that no source gives. CF_MISSING_SILENT says
nothing; CF_LOG_DEBUG to CF_LOG_WARN tell cf_builder_log's function, as
"missing-source" or "missing-value"; CF_LOG_ERROR fails cf_builder_create. NULL is
every optional source, and every key that is left with no value: one whose default
is used only when it is named. What is named wins over NULL, and the later of two
calls for one name over the earlier. Nothing makes a key that is CF_REQUIRED, or a
source without CF_OPTIONAL, less than an error. A name that is neither a source nor
a key fails cf_builder_create; so does the member of a list or a table, which is
asked of the whole. A source that names no path - the environment, a variable's
document - is never told. Asked at each build: a reload tells again. A derived
configuration tells nothing. False for a NULL builder, another level, no room.
Guarantee: strong.

```c
CF_NODISCARD CF_API cf_bool cf_builder_ask(cf_builder* b, cf_ask_fn fn, void* user);
```

Implementation: [`cf_builder_ask` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2884).

Ask `fn` for them, a prompt for one (2.15, D-332), once a key and a build: a reload
that builds with it asks again. Not for a list, a member of one, or a key of
another command. Calls back during cf_builder_create, on its thread. False for a
NULL builder or `fn`, a second call, or no room for a source.
Guarantee: strong.

```c
CF_API void cf_error_options_init(cf_error_options* o);
```

Implementation: [`cf_error_options_init` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2583).

Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_builder_errors(cf_builder* b, const cf_error_options* o);
```

Implementation: [`cf_builder_errors` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2597).

How this build treats its errors (D-209). The options are copied; NULL takes
them back. With `collect` the build still fails when there was an error, and
returns the first; a check is left out when what it reads was itself refused,
or may be in a source that could not be read, so no error is only another's
echo. No message has a sensitive key's value. The handler must not touch the
builder. A derived configuration does not have it. CF_FALSE for a NULL `b`,
options of another layout, or no memory, which cf_builder_create then says.
Guarantee: basic. the builder stays valid and is destroyed only by create or abort.

```c
CF_API void cf_builder_track_reads(cf_builder* b);
```

Implementation: [`cf_builder_track_reads` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2271).

Record which keys the program reads, for finding configuration
nothing uses. Off by default, and nothing changes for a read when it
is off. On, a key counts as read the first time cf_get_*, cf_try_*,
cf_has or cf_type_of asks for it through this snapshot; listing or
reporting is not a read. Reads stay safe concurrently (D-14): the
flag is atomic and written once. A configuration derived from this
one tracks too, from nothing. cf_was_read and cf_read_count answer;
cf_report adds "read" to every key, a boolean, so a blind report
still carries no value.
Guarantee: nothrow.

```c
CF_API void cf_builder_track_misreads(cf_builder* b);
```

Implementation: [`cf_builder_track_misreads` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2333).

Record the reads the contract does not have (D-121): a typed read
(cf_get_*, cf_try_*) of a key the contract does not define and that is
under no open prefix, or whose value, or definition when it has no
value, has another type than the read asked for. cf_has, cf_type_of
and cf_explain ask what is there, and are not reads. Off by default;
independent of cf_builder_track_reads. A configuration derived from
this one tracks too, from nothing. Sixteen distinct (key, kind,
wanted) are kept, claimed without a lock; the rest are lost. No value
is recorded. cf_misreads and cf_misread_at answer, and cf_report adds
a "misreads" array.
Guarantee: nothrow.

```c
CF_API cf_bool cf_builder_digest_key(cf_builder* b, const unsigned char* key, size_t n);
```

Implementation: [`cf_builder_digest_key` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2339).

Digest every sensitive value under this key (D-85): SipHash-2-4,
written "sip24:&lt;id>:&lt;16 hex digits>", in place of the unkeyed
FNV-1a digest, wherever a value-blind report, a full one or the
fingerprint stands a digest for a secret. Without a key a digest
can be tested against guesses - a PIN in a moment; with one it
cannot, and reports made under one key still compare. `id` is the
key's own digest, so two keys are told apart without either being
shown. `n` must be 16; the bytes are copied and wiped with the
configuration, and a derived configuration keeps them.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API void cf_sizing_options_init(cf_sizing_options* o);
```

Implementation: [`cf_sizing_options_init` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2522).

Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_builder_sizing(cf_builder* b, const cf_sizing_options* o);
```

Implementation: [`cf_builder_sizing` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2531).

Sets the sizing mode of what this builder creates; the last call wins,
and once cf_builder_create has run the mode is fixed. NULL options are
the defaults, CF_SIZING_MANUAL. CF_FALSE, with the error held for
cf_builder_create, for a NULL builder, options too small to hold a cap,
an unknown mode, SEMI with a cap of 0 (CF_E_POLICY), or a mode other than
MANUAL in a build with fixed limits (CF_E_CAPABILITY). A derived
configuration keeps its original's mode.
Guarantee: basic. the builder stays valid and holds its first failure; the mode and
the cap are as they were when the options are refused.

```c
CF_NODISCARD CF_API cf_bool cf_config_sizing(const cf_config* c, cf_sizing_options* o);
```

Implementation: [`cf_config_sizing` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2573).

Fills `o` (its `size` is read first and kept) with the mode and cap this
configuration was built with. CF_FALSE for a NULL argument or options
too small to hold a cap.
Guarantee: strong. A query; `o` is not written when it returns CF_FALSE.

```c
CF_API void cf_number_options_init(cf_number_options* o);
```

Implementation: [`cf_number_options_init` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2277).

Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_builder_numbers(cf_builder* b, const cf_number_options* o);
```

Implementation: [`cf_builder_numbers` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2288).

Sets how what this builder creates reads numbers; the last call wins.
NULL options are the defaults. CF_FALSE, with the error held for
cf_builder_create, for a NULL builder, options too small to hold
`nonfinite` or a value no macro above names (CF_E_POLICY). A derived
configuration keeps its original's options.
Guarantee: basic. the builder stays valid and holds its first failure; the
options are as they were when they are refused.

```c
CF_NODISCARD CF_API cf_config* cf_builder_create(cf_builder* b, cf_error* err);
```

Implementation: [`cf_builder_create` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L3616).

Guarantee: strong. The configuration is made apart and published at the end. The
builder is consumed whether this succeeds or fails, and the failure is in `err`; no
half-made configuration exists.

```c
CF_NODISCARD CF_API cf_bool cf_builder_predict(cf_builder* b, unsigned what);
```

Implementation: [`cf_builder_predict` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4005).

Makes what cf_builder_create gives a prediction, `what` one or both of the above;
a program does not run on one. False for a NULL builder and for a bit that is none of
them (CF_E_POLICY). (2.18)
Guarantee: basic. The builder stays valid and holds its first failure.

### Reading

These do not fail. Everything that can go wrong was detected while
the configuration was being built and reported once, there.

A read of the wrong type returns the fallback rather than coercing:
with a definition present that is a programming error, and coercing
would hide it. cf_try_* distinguishes absent from wrong-type for
callers who want to know, and cf_type_of answers directly.

```c
CF_API cf_bool cf_get_bool(const cf_config* c, const char* key, cf_bool fallback);
CF_API cf_i64 cf_get_int(const cf_config* c, const char* key, cf_i64 fallback);
CF_API const char* cf_get_text(const cf_config* c, const char* key, const char* fallback);
```

Implementation: [`cf_get_bool` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4983), [`cf_get_int` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4988), [`cf_get_text` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4993).

Guarantee: nothrow. The fallback for an absent key or another type.
Thread: safe.
Signal: safe.
Alloc: none.

```c
CF_API double cf_get_real(const cf_config* c, const char* key, double fallback);
```

Implementation: [`cf_get_real` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5049).

Guarantee: nothrow. The fallback for an absent key or another type.
Thread: safe.
Signal: safe.
Alloc: none.

```c
CF_API const char* cf_get_text_n(const cf_config* c, const char* key, size_t* len, const char* fallback);
```

Implementation: [`cf_get_text_n` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4998).

Pointer and length, for text that may contain anything. The stored
value is NUL-terminated as well, so cf_get_text stays free.
Guarantee: nothrow. The fallback for an absent key or another type.
Thread: safe.
Signal: safe.
Alloc: none.

```c
CF_API const char* cf_get_number_text(const cf_config* c, const char* key, size_t* len);
```

Implementation: [`cf_get_number_text` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5014).

An int's or a real's literal as its document spelt it (sign, digits,
   point, exponent, TOML's underscores), NUL-terminated, its length in
len when `len` is not NULL; for a value with no literal (a binary
   format's, a default, a reference's result, a unit's) the shortest text
   that reads back exactly. NULL when the key is absent, its value is no
   number, or the builder did not set cf_number_options.keep_text (D-241).
   The text lives as long as the configuration.
   Guarantee: strong. A query; `len` is not written when it returns NULL.
   Thread: safe.
   Signal: safe.
   Alloc: none.

```c
CF_NODISCARD CF_API cf_code cf_try_bool(const cf_config* c, const char* key, cf_bool* out);
CF_NODISCARD CF_API cf_code cf_try_int(const cf_config* c, const char* key, cf_i64* out);
CF_NODISCARD CF_API cf_code cf_try_text(const cf_config* c, const char* key, const char** out, size_t* len);
```

Implementation: [`cf_try_bool` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5069), [`cf_try_int` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5078), [`cf_try_text` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5087).

CF_OK, CF_E_KEY when absent, CF_E_CONVERT on a type mismatch.
Guarantee: strong. A read; the configuration is untouched and `out` is unspecified
unless the result is CF_OK.
Thread: safe.
Signal: safe.
Alloc: none.

```c
CF_NODISCARD CF_API cf_code cf_try_real(const cf_config* c, const char* key, double* out);
```

Implementation: [`cf_try_real` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5103).

Guarantee: strong. A read; the configuration is untouched and `out` is unspecified
unless the result is CF_OK.
Thread: safe.
Signal: safe.
Alloc: none.

```c
CF_API cf_type cf_type_of(const cf_config* c, const char* key);
```

Implementation: [`cf_type_of` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5113).

CF_TYPE_NULL when the key is absent.
Guarantee: nothrow. CF_TYPE_NULL for an absent key.

```c
CF_NODISCARD CF_API cf_bool cf_has(const cf_config* c, const char* key);
```

Implementation: [`cf_has` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5118).

Guarantee: strong. A query; it changes nothing.

```c
CF_NODISCARD CF_API cf_bool cf_tracks_reads(const cf_config* c);
CF_NODISCARD CF_API cf_bool cf_was_read(const cf_config* c, const char* key);
```

Implementation: [`cf_tracks_reads` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5156), [`cf_was_read` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5160).

Read coverage (cf_builder_track_reads). CF_FALSE and 0 for a
configuration that does not track. cf_read_count counts keys, not
reads; neither of these is itself a read.
Guarantee: strong. A query; it changes nothing.

```c
CF_API size_t cf_read_count(const cf_config* c);
```

Implementation: [`cf_read_count` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5172).

Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_tracks_misreads(const cf_config* c);
```

Implementation: [`cf_tracks_misreads` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5122).

Misreads (cf_builder_track_misreads). cf_misreads is the number of
distinct (key, kind, wanted) recorded, 0 for a configuration that does
not track or NULL. cf_misread_at gives the i-th in the order first
recorded: CF_FALSE past the end or when not tracking; any out pointer
may be NULL; `*key` is owned by the configuration and valid until it
is freed (cut at CF_KEY_MAX - 1 bytes). `found` is CF_TYPE_NULL for an
undefined key. Neither is itself a read.
Guarantee: strong. A query; it changes nothing.

```c
CF_API size_t cf_misreads(const cf_config* c);
```

Implementation: [`cf_misreads` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5126).

Guarantee: strong. A query; it changes nothing.

```c
CF_NODISCARD CF_API cf_bool cf_misread_at(const cf_config* c, size_t i, const char** key, cf_misread_kind* kind, cf_type* wanted, cf_type* found);
```

Implementation: [`cf_misread_at` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5130).

Guarantee: strong. A query; it changes nothing.

### Diagnostics

No setup, no flag, no build option. The provenance chain is what
get() reads, so printing it costs nothing that was not already paid.

A key defined CF_SENSITIVE, or named like a secret - password, token,
api_key - and not CF_NOT_SECRET, has its chain shown in full and its
values shown as "&lt;sensitive>": which source won and where it was set is
the question, and it is not the secret.

The name of a list or a table explains each key it holds, a blank line
between them (2.4). A key that nothing gives says so, and a name that
nothing defines either names the nearest that is defined (2.15).

```c
CF_API size_t cf_explain(const cf_config* c, const char* key, char* buf, size_t cap);
```

Implementation: [`cf_explain` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5241).

Guarantee: strong. The configuration is untouched; the size needed is returned and
`buf` is the caller's.

```c
CF_API size_t cf_explain_revealed(const cf_config* c, const char* key, char* buf, size_t cap);
```

Implementation: [`cf_explain_revealed` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5245).

cf_explain with every secret shown (2.15, D-329). Nothing in this library calls it:
where the text goes, and who reads it there, is the caller's to answer for.
Guarantee: strong. As cf_explain.

```c
CF_API const char* cf_where(const cf_config* c, const char* key);
```

Implementation: [`cf_where` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5249).

Where the value `key` has was set, as every message of this library says it:
"app.toml:3:8", "MYAPP_PORT", or the source's name when it has no places of
its own. For a program's own refusal of a value it converts itself. NULL when
the key has no value; the text is the configuration's and lives as long.
Guarantee: nothrow.

```c
CF_API size_t cf_explain_json(const cf_config* c, const char* key, cf_report_mode mode, char* buf, size_t cap);
```

Implementation: [`cf_explain_json` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5369).

The same chain as JSON, for an administration endpoint or a tool:
cf_report_key_write says what it holds. CF_REPORT_BLIND is what an
endpoint wants - presence, origin, length and digest for a sensitive
key, never its value.
Guarantee: strong. As cf_explain.

```c
CF_API size_t cf_inspect(const cf_config* c, char* buf, size_t cap);
```

Implementation: [`cf_inspect` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5266).

Guarantee: strong. As cf_explain.

```c
CF_API size_t cf_diff(const cf_config* before, const cf_config* after, cf_diff_fn fn, void* ctx);
```

Implementation: [`cf_diff` (lib/config/src/diag/diff.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/diff.c#L35).

The number of changed keys; `fn` may be NULL to only count them.
Guarantee: nothrow. Neither configuration is touched; `fn` may stop it.

```c
CF_API size_t cf_diff_text(const cf_config* before, const cf_config* after, char* buf, size_t cap);
```

Implementation: [`cf_diff_text` (lib/config/src/diag/diff.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/diff.c#L286).

One line per change, with where each new value came from, and the
values of CF_SENSITIVE keys redacted as explain() redacts them:

  server.port: 8080 -> 9443 (file app.ini:2:8)
  log.level: added, "debug" (cli)
  cache.size: 64, now from file app.ini:7:14, was from default
  db.password: changed, &lt;sensitive> (env)

Measure-or-write, like every renderer here.
Guarantee: strong. Neither configuration is touched; the size needed is returned and
`buf` is the caller's.

```c
CF_API size_t cf_diff_json(const cf_config* before, const cf_config* after, char* buf, size_t cap);
```

Implementation: [`cf_diff_json` (lib/config/src/diag/diff.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/diff.c#L274).

The same changes as JSON Lines, one object a line, for a log pipeline:

  {"key": "server.port", "change": "value", "before": 8080,
   "after": 9443, "from": {"source": "file", "at": "app.ini:2:8"}}

"change" is added, removed, value or origin; "from" is where the
new value is, "was_from" where the old one was when that differs. A
CF_SENSITIVE key has "sensitive": true and no values. Measure-or-write.
Guarantee: strong. Neither configuration is touched; the size needed is returned and
`buf` is the caller's.

```c
CF_API cf_u64 cf_digest(const cf_config* c);
```

Implementation: [`cf_digest` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5290).

Order-independent over the resolved configuration, identical on
every platform and in both portability modes.
Guarantee: nothrow.

```c
CF_API cf_u64 cf_fingerprint(const cf_config* c);
```

Implementation: [`cf_fingerprint` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5294).

What identifies this configuration where operators look - a log line,
a trace, a report's "fingerprint": as cf_digest, except that a secret
counts by the digest a value-blind report shows for it, never by its
value, so the fingerprint can be published wherever a blind report
could. Two configurations with the same values and secrets have the
same one, on every platform. Not cryptographic: it tells changes
apart, and proves nothing. FNV-1a whatever cf_builder_fingerprint
chose; cf_fingerprint_text writes the chosen kind. (1.1)
Guarantee: nothrow.

```c
CF_API size_t cf_fingerprint_format(cf_u64 fp, char* buf, size_t cap);
```

Implementation: [`cf_fingerprint_format` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5299).

`fp` as reports and logs write it, "fnv1a:" and sixteen hex digits,
in `buf` as far as `cap` allows; the length it needs, 22. (1.1)
Guarantee: nothrow. `buf` is the caller's; the length needed is returned.

```c
CF_NODISCARD CF_API cf_bool cf_builder_fingerprint(cf_builder* b, cf_fp_kind kind);
```

Implementation: [`cf_builder_fingerprint` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2375).

The kind (cf_fp_kind, cf_define.h) of fingerprint that
cf_fingerprint_text and the report's "fingerprint" give: both kinds
cover the same entries (SHA-256 frames each field with its length,
D-184), and a secret still enters by its digest text,
keyed when a digest key was given (D-85). A derived configuration
keeps the kind; cf_fingerprint stays FNV-1a. False, and the builder
holds the failure, for any other kind.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it.

```c
CF_NODISCARD CF_API cf_bool cf_builder_digest_fn(cf_builder* b, const cf_digest_fn* fn);
```

Implementation: [`cf_builder_digest_fn` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2461).

The program's own digest function (cf_digest_fn, cf_define.h) for
cf_fingerprint_text and the report's "fingerprint": `name`, a colon and
two hex digits a byte, over the bytes SHA-256 would be given (D-184).
The struct and its name are copied; `ctx` is the program's, and lives as
long as the configuration and every one derived from it. The function
runs once in cf_builder_create - so also at each reload and derivation -
and nowhere else; the text is kept. A program that builds two
configurations at once on two threads gives each its own `ctx`.
False, and the builder holds the failure (CF_E_POLICY), for a name or a
length out of range, a NULL function, an unknown `size`, or a builder
told CF_FP_SHA256 as well, in either order: a fingerprint has one kind.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it.

```c
CF_API cf_bool cf_builder_decoder(cf_builder* b, const char* name, cf_decode_fn fn, void* user, unsigned flags);
```

Implementation: [`cf_builder_decoder` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L2416).

A function that reads "${name::text}" in a value: `fn` gets the text, and what it
gives stands in the value (D-300). A file that anybody may read then has one
secret in it, "password = ${vault::2b7e1516...}", and the key to it is the
program's. The key of such a value must be CF_SENSITIVE unless `flags` has
CF_DECODES_PLAIN. `name` is copied and is as one segment of a key; `user` is
borrowed until the configuration, and each one derived from it, is freed.
False, and the builder holds the failure (CF_E_POLICY), for a name that is no such
segment or that is taken, no function, or another flag.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it.

```c
CF_API size_t cf_fingerprint_text(const cf_config* c, char* buf, size_t cap);
```

Implementation: [`cf_fingerprint_text` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5303).

The fingerprint of the kind the builder chose: "fnv1a:" and 16 hex
digits (22) or "sha256:" and 64 (71), in `buf` as far as `cap`
allows, always terminated when `cap` is not 0; the length it needs.
With cf_builder_digest_fn its name and digits, 145 at most.
NULL is the FNV-1a length, 22.
Guarantee: nothrow. `buf` is the caller's; the length needed is returned.

```c
CF_API size_t cf_report(const cf_config* c, const cf_report_info* info, char* buf, size_t cap);
```

Implementation: [`cf_report` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5381).

The provenance report: the whole key space with every candidate,
serialised. Doctor compares two of them; the library can read one
back with cf_builder_replay. Measure-or-write. `info` starts from
CF_REPORT_INFO_INIT, or is NULL for a blind report that names
nothing; one that did not start there is refused, as cf_report_write
says, and nothing is written.

A full report contains every value and is therefore a
credential-bearing artifact. The blind form keeps presence, origin,
length and a digest, which is everything an audit needs and nothing
a leak would want.
Guarantee: strong. The configuration is untouched; an `info` that did not start from
CF_REPORT_INFO_INIT writes nothing; the size needed is returned and `buf` is the
caller's.

```c
CF_API void cf_serve_options_init(cf_serve_options* o);
```

Implementation: [`cf_serve_options_init` (lib/config/src/diag/serve.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/serve.c#L232).

The defaults above. A NULL pointer is accepted and left alone.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_serve_report(const cf_config* c, int fd, const cf_serve_options* opt, cf_error* err);
```

Implementation: [`cf_serve_report` (lib/config/src/diag/serve.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/serve.c#L241).

A running program answers one request for its report (D-123). `fd` is a
connected stream socket (AF_UNIX or AF_INET) the program's own loop
accepted; it is made non-blocking for the call, restored before return and
never closed, and the library accepts, listens, binds and keeps nothing:
no thread, no state. On Windows 10 and later the int holds the SOCKET (a
program passes (int)s and has called WSAStartup), and the socket's mode is
left as it is: each wait is bounded all the same, on a socket with the
overlapped attribute (socket(), accept(), or WSASocket with
WSA_FLAG_OVERLAPPED; not bounded on one without it); after a timeout
there the program closes the socket, whose state Winsock calls
indeterminate.
One HTTP/1.0 request is
read (the headers, at most 4096 bytes, each wait at most `timeout_ms`) and
one answer written:
`GET /report` is 200 with the value-blind report (always blind: an
`opt->info` asking for CF_REPORT_FULL is refused with CF_E_POLICY), another
target 404, another method 405, a malformed request 400, a build without
CF_WITH_REPORT 501. Any of these is an answer and CF_TRUE. CF_FALSE with
`err` (CF_E_SOURCE) when nothing could be answered: a timeout, the peer
closing first, an I/O error, a descriptor that is not a socket. `opt` that
did not start from CF_SERVE_OPTIONS_INIT: CF_FALSE, CF_E_CAPABILITY. A build
without descriptor I/O (the none platform, wasi): CF_FALSE, CF_E_CAPABILITY.
Guarantee: basic. The configuration is untouched; the descriptor stays open
and the program's, and a failed call may have written part of an answer.
Thread: safe.
Signal: unsafe.
Alloc: may.

```c
CF_API size_t cf_schema(const cf_config* c, const char* title, char* buf, size_t cap);
```

Implementation: [`cf_schema` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5276).

The configuration's contract as a JSON Schema, closed when it rejects
unknown keys (CF_UNKNOWN_REJECT). See cf_schema_write.
Guarantee: strong. The configuration is untouched; the size needed is returned and
`buf` is the caller's.

```c
CF_API size_t cf_usage(const cf_config* c, const char* program, const char* env_prefix, char* buf, size_t cap);
```

Implementation: [`cf_usage` (lib/config/src/diag/usage.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/usage.c#L327).

The --help text of a program, from its contract: for each definition
its flags (its aliases, then --key), value, description, and one line
of what the contract knows - required, default, range, length,
repeatable, environment name, deprecated, sensitive. A sensitive
key's default is not shown, and a CF_HIDDEN key not at all. A table
with a text (cf_builder_describe) has its keys under a line of its own. `env_prefix`
is the one given to cf_builder_env ("MYAPP_" for cf_app); NULL leaves the environment
name out. `program` NULL is "program". Measure-or-write: the length
of the whole text, without the NUL; NULL `buf` only measures, and a
short one gets the prefix that fits. It does not intercept --help:
a program declares a bool and calls this. (1.8)
Guarantee: strong. The configuration is untouched; the size needed is returned and
`buf` is the caller's.

```c
CF_API cf_bool cf_builder_replay(cf_builder* b, const char* name, int rank, const char* path, unsigned flags);
```

Implementation: [`cf_builder_replay` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L1886).

Load a full report as a source. Reproduces exactly the configuration
a process was running, rather than a reconstruction from files that
may have changed since. `flags` is a source's: CF_OPTIONAL, or 0.
Guarantee: basic. the builder stays valid and holds its first failure;
cf_builder_create reports it (nowhere to hold it for a NULL builder).

```c
CF_API size_t cf_count(const cf_config* c);
CF_API const cf_apply_report* cf_apply_stats(const cf_config* c);
CF_API const cf_keyspace* cf_keys(const cf_config* c);
CF_API const cf_source_view* cf_sources(const cf_config* c);
CF_API const cf_defset* cf_defs(const cf_config* c);
```

Implementation: [`cf_count` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5308), [`cf_apply_stats` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5357), [`cf_keys` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5412), [`cf_sources` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5361), [`cf_defs` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5365).

How many keys the configuration knows. A key is known once anything
supplied it, so one that has no value is counted too: every candidate
for it was refused, or it is an element beyond the end of its array.
cf_has says which keys have one.
Guarantee: nothrow.

### Ownership and threads

The contract, decision D-14:

  Reads are safe concurrently. Building and releasing are the
  caller's to synchronise.

Concurrent reads are the entire point of an immutable snapshot;
locking the read path would contradict the performance model and buy
nothing, because there is nothing to protect. An unstated threading
contract is assumed to be full internal locking by users and nothing
at all by implementers, which is why this is written down rather than
left to be inferred.

A snapshot is reference counted, so a reader can keep using one while
another is built. The count is atomic; everything it protects is
immutable.

### Changing a value

A snapshot is immutable, so setting one means deriving another. The
original stays valid and unchanged, which is the point: a reader
holding it keeps seeing a configuration that does not move underneath
it, and a thread reading while another sets needs no lock because
nothing is being written.

The derived configuration is independent - it copies what it needs -
so neither has to outlive the other. That costs a pass over the key
space, which is microseconds for a configuration and buys the caller
one less lifetime to reason about.

Provenance survives. The new value arrives from a source of its own,
above the command line because the user just did it deliberately, and
the value it displaced is still in the chain. explain() afterwards
says "set at run time, and before that it came from the file", which
is the question people actually ask after changing a setting.

```c
CF_NODISCARD CF_API cf_config* cf_derive(const cf_config* base, const char* source_name, const cf_pair* pairs, size_t count, cf_error* err);
```

Implementation: [`cf_derive` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4299).

Guarantee: strong. The derived configuration is made apart; on failure `base` is as
it was and nothing is left behind.

```c
CF_NODISCARD CF_API cf_config* cf_derive_in(const cf_config* base, cf_arena* arena, const char*    source_name, const cf_pair* pairs, size_t count, cf_error* err);
```

Implementation: [`cf_derive_in` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4321).

The same, inside an arena the caller owns. A configuration built with
cf_build_in has no allocator to borrow, so it must use this one.
Guarantee: strong. As cf_derive; the caller's arena is used only for what the derived
configuration holds.

### Keeping a change

Deriving changes a snapshot; nothing outlives the process. To keep a
change, write it to a source - which asks three questions first, and
any "no" refuses every item before one is written:

  capability     can that source be written at all? Only a store can
                 (Design.md, section 39).
  permission     did the program grant it (cf_builder_writable)?
  authorization  would the contract accept each value from that
                 source? The read side's own rules decide - type,
                 range, allowed spellings, unknown keys, and a key's
                 policy (D-33): a key that may only be set from the
                 environment is not written to a store, because
                 writing past an operator's lock would lift it. A
                 command (CF_TRANSIENT) is never written.

`meta` - who, when, why - goes with each value, and is what explain()
shows as where it was set once the store is read again. The
configuration does not change: it is a snapshot. Rebuild, or derive,
to see the write.

Declared APPEND lists use final indices here. Setting an existing
element owned by the target translates to its source-local index;
a target without a list count may set or remove final-index patches.
Changing a count, deleting a contributing element, or addressing
another contributor's element is CF_E_CAPABILITY before any write.
Such structural edits need a complete source-local list update, not
an ambiguous change to the aggregate count. REPLACE lists keep their
ordinary index keys. The source's write callback sees local keys.

```c
CF_NODISCARD CF_API cf_bool cf_write(const cf_config* c, const char* target, const cf_write_item* items, size_t count, const char* meta, cf_error* err);
```

Implementation: [`cf_write` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4756).

Guarantee: strong. The configuration (the read snapshot) never changes; every item is
checked before one is written, and a store writes them in one transaction that is
rolled back on failure.

### Change notification

Pollable, never a callback: a library that owns a thread and calls
you back has made a threading decision that belongs to you.

    if (cf_changed(cfg)) {
        cf_config* next = rebuild();
        cf_config_free(cfg);
        cfg = next;
    }

The old snapshot stays valid while anything holds it, so reloading
changes no contract: cf_get_text's pointer is valid until *that*
configuration is released, watched or not.

What is compared is modification time and size. That is cheap,
portable and pollable, and it misses a file rewritten inside one
clock tick at the same length. Treat a true as worth acting on, not
as a guarantee; the exact answer is to rebuild and compare digests,
which costs the re-read you were about to do anyway.

```c
CF_NODISCARD CF_API cf_bool cf_changed(const cf_config* c);
```

Implementation: [`cf_changed` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4846).

Guarantee: strong. A query; it changes nothing.

```c
CF_API size_t cf_watch_count(const cf_config* c);
```

Implementation: [`cf_watch_count` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4835).

Guarantee: nothrow.

```c
CF_API const char* cf_watch_path(const cf_config* c, size_t i);
```

Implementation: [`cf_watch_path` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4839).

Guarantee: nothrow. NULL for an index past the end.

### A handle an event loop can wait on

For a program that already has a loop and would rather wait than
poll. Still not a callback and still no thread: the library hands
over something to wait on, and the waiting is the caller's.

    cf_watcher* w = cf_watcher_open(cfg, NULL, &err);

    add cf_watcher_fd(w) (POSIX) or cf_watcher_handle(w) (Windows)
    to the loop, and when it is ready:

    cf_watcher_drain(w);
    if (cf_changed(cfg)) {
        rebuild and swap, then close w and open one on the new
        configuration, whose files may not be the same ones
    }

With no loop at all, cf_watcher_wait(w, timeout_ms) waits and drains
in one call, on whichever thread the caller gives it.

A wake-up means "ask now", never "it changed". What is watched is
each file's directory - editors save by renaming a new file over the
old one - so a neighbour can wake it, and cf_changed is the answer.
Drain before asking: the other order can consume a wake-up for a
change that arrived after the question.

The watcher copies what it needs, so the configuration it was opened
on may be released first. It is the caller's to use from one thread
at a time; the configuration's own threading contract is unchanged.

Linux (inotify), macOS and the BSDs (kqueue), and Windows. Elsewhere
cf_watcher_open fails with CF_E_CAPABILITY and says so, and
cf_changed works as before.

```c
CF_NODISCARD CF_API cf_watcher* cf_watcher_open(const cf_config* c, const cf_allocator* a, cf_error* err);
```

Implementation: [`cf_watcher_open` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4869).

`a` NULL means the default allocator. Fails when the configuration
read no file, since there would be nothing to wake it.
Guarantee: strong. Nothing exists to change; NULL, with `err` set, when no watcher
can be made.

```c
CF_API int cf_watcher_fd(const cf_watcher* w);
```

Implementation: [`cf_watcher_fd` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4890).

-1 where it is not a descriptor.
Guarantee: nothrow.

```c
CF_API void* cf_watcher_handle(const cf_watcher* w);
```

Implementation: [`cf_watcher_handle` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4894).

NULL where it is not a HANDLE.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_watcher_drain(cf_watcher* w);
```

Implementation: [`cf_watcher_drain` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4898).

Guarantee: strong. A failed drain leaves the watcher valid, to be asked again.

```c
CF_API int cf_watcher_wait(cf_watcher* w, long timeout_ms);
```

Implementation: [`cf_watcher_wait` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4902).

1 woken (and drained), 0 timed out, -1 failed. Negative: no limit.
Guarantee: basic. A failure (-1) leaves the watcher valid, but wake-ups may have been
consumed.

```c
CF_API void cf_watcher_close(cf_watcher* w);
```

Implementation: [`cf_watcher_close` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4906).

Guarantee: nothrow. A NULL watcher is accepted.

```c
CF_API void cf_config_ref(cf_config* c);
```

Implementation: [`cf_config_ref` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4910).

Guarantee: nothrow.

```c
CF_API void cf_config_free(cf_config* c);
```

Implementation: [`cf_config_free` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L4916).

Guarantee: nothrow. A NULL configuration is accepted.

## cf_alloc.h

cf_alloc.h - allocation interface and arena.

Every allocation in the library passes through a cf_allocator, so a
caller can supply their own, and so the fixed-capacity profile can
refuse to allocate at all rather than growing silently.

Snapshots are immutable and are freed whole, which is exactly what
an arena is for: allocation is a pointer bump and release is one
call, with no per-object bookkeeping anywhere.

```c
CF_API const cf_allocator* cf_default_allocator(void);
```

Implementation: [`cf_default_allocator` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L33).

malloc and free. NULL on targets built with CF_NO_STDLIB.
Guarantee: nothrow. NULL on a target built with CF_NO_STDLIB.

### Arena

Two flavours. A growing arena takes blocks from an allocator; a
fixed arena works inside a buffer the caller supplies and fails
cleanly when it is exhausted, which is the freestanding profile.

```c
CF_NODISCARD CF_API cf_arena* cf_arena_new(const cf_allocator* a, size_t block_size);
```

Implementation: [`cf_arena_new` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L100).

`block_size` is a hint: anything below 1 KiB is replaced by a sensible
default, because an arena that takes sixty-four bytes at a time is a
malloc wrapper with extra steps. Said out loud because a silently
ignored parameter is how a test ends up measuring the default three
times and reporting it as three results.
Guarantee: strong. Nothing exists to change; NULL when the allocator fails.

```c
CF_API cf_arena* cf_arena_fixed(void* buffer, size_t size);
```

Implementation: [`cf_arena_fixed` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L132).

Guarantee: strong. Nothing exists to change; NULL when the buffer is NULL or too
small.

```c
CF_API void cf_arena_free(cf_arena* ar);
```

Implementation: [`cf_arena_free` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L223).

Release the arena, zeroing every byte it handed out first. A
configuration's arena holds its values - passwords and tokens among
them - and the text of every file it read, and memory handed back to
an allocator is memory the next allocation, a core dump or a swap
file can show to someone else. A fixed arena is zeroed and not
released: the buffer is the caller's.
Guarantee: nothrow.

```c
CF_API void cf_arena_wipe(cf_arena* ar);
```

Implementation: [`cf_arena_wipe` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L212).

Zero every byte the arena has handed out, without releasing it. For a
caller who owns the arena - cf_build_in - and is done with what lived
in it: nothing allocated from it may be used afterwards.
Guarantee: nothrow.

```c
CF_API const cf_allocator* cf_arena_allocator(const cf_arena* ar);
```

Implementation: [`cf_arena_allocator` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L192).

The allocator this arena takes blocks from, or NULL for a fixed one.
Needed so that deriving a configuration keeps using the allocator the
caller supplied rather than quietly falling back to malloc.
Guarantee: nothrow.

```c
CF_API void* cf_arena_alloc(cf_arena* ar, size_t n);
```

Implementation: [`cf_arena_alloc` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L299).

Guarantee: strong. NULL when a fixed arena is exhausted or the allocator refuses; the
arena is as it was.

```c
CF_API void* cf_arena_calloc(cf_arena* ar, size_t n);
```

Implementation: [`cf_arena_calloc` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L307).

Guarantee: strong. As cf_arena_alloc; the bytes are zeroed only once the request is
served.

```c
CF_NODISCARD CF_API char* cf_arena_dup(cf_arena* ar, const char* s, size_t len);
```

Implementation: [`cf_arena_dup` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L315).

Copy len bytes and terminate. Stored text is NUL-terminated in
addition to carrying a length, so the convenience accessors are
free and an embedded NUL is detectable by the caller.
Guarantee: strong. As cf_arena_alloc; NULL also for a NULL `s`.

```c
CF_API size_t cf_arena_used(const cf_arena* ar);
```

Implementation: [`cf_arena_used` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L332).

Guarantee: nothrow.

```c
CF_API size_t cf_arena_capacity(const cf_arena* ar);
```

Implementation: [`cf_arena_capacity` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L336).

Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_arena_is_fixed(const cf_arena* ar);
```

Implementation: [`cf_arena_is_fixed` (lib/base/src/alloc.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/alloc.c#L340).

Guarantee: strong. A query; it changes nothing, and a NULL arena is not fixed.

## cf_baked.h

cf_baked.h - a configuration resolved when the program was built (D-208).

`configforge gen build --target c-baked` writes a file of constant tables;
these functions read them. They allocate nothing and call no other part of
the library: a program links the generated file and configforge_baked, and
holds no parser. (2.2)

```c
CF_API const cf_baked_entry* cf_baked_find(const cf_baked* b, const char* key);
```

Implementation: [`cf_baked_find` (lib/baked/src/baked.c)](https://github.com/develooper1994/configforge/blob/main/lib/baked/src/baked.c#L17).

The key's entry, or NULL when the configuration does not have it, or was
written for another version of this header. A list is its elements,
`ports.0`, and their number, `ports.count`.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_baked_get_int(const cf_baked* b, const char* key, cf_i64* out);
```

Implementation: [`cf_baked_get_int` (lib/baked/src/baked.c)](https://github.com/develooper1994/configforge/blob/main/lib/baked/src/baked.c#L49).

The value of a key of that type. CF_FALSE, and nothing written, for any
other: a name misspelt and a type mistaken look the same.
Guarantee: strong. The tables are only read; `out` is written on CF_TRUE.

```c
CF_NODISCARD CF_API cf_bool cf_baked_get_bool(const cf_baked* b, const char* key, cf_bool* out);
```

Implementation: [`cf_baked_get_bool` (lib/baked/src/baked.c)](https://github.com/develooper1994/configforge/blob/main/lib/baked/src/baked.c#L60).

Guarantee: strong. As cf_baked_get_int.

```c
CF_NODISCARD CF_API cf_bool cf_baked_get_real(const cf_baked* b, const char* key, double* out);
```

Implementation: [`cf_baked_get_real` (lib/baked/src/baked.c)](https://github.com/develooper1994/configforge/blob/main/lib/baked/src/baked.c#L72).

Guarantee: strong. As cf_baked_get_int.

```c
CF_NODISCARD CF_API cf_bool cf_baked_get_text(const cf_baked* b, const char* key, const char** out);
```

Implementation: [`cf_baked_get_text` (lib/baked/src/baked.c)](https://github.com/develooper1994/configforge/blob/main/lib/baked/src/baked.c#L84).

`out` lives as long as the program.
Guarantee: strong. As cf_baked_get_int.

```c
CF_API size_t cf_baked_explain(const cf_baked* b, const char* key, char* buf, size_t cap);
```

Implementation: [`cf_baked_explain` (lib/baked/src/baked.c)](https://github.com/develooper1994/configforge/blob/main/lib/baked/src/baked.c#L167).

Where the key's value came from, the two lines cf_explain has for the
source that won, ending "(baked at build time)"; a sensitive key's value
is "&lt;sensitive>" there, as in cf_explain. Measure-or-write: the
length is returned, and what fits is written with a NUL; 0 for no key.
Guarantee: nothrow.

## cf_compress.h

cf_compress.h - compression's two interfaces and their bounds (D-196,
D-197, D-221).

Bytes in, bytes out. A method - gzip, zstd, a program's own - is a value
that fills a cf_unpacker, a cf_packer or both; adding one fills a struct
and touches no other file. Each carries its own default options, which a
caller overrides member by member; nothing here is a fixed limit, 0 is
unlimited when chosen, and the bound against a bomb is on by default.

The component is optional and off by default (CF_WITH_COMPRESS): it
knows nothing of serialization, codecs or configuration, and builds
alone (`cmake -S lib/compress`).

```c
CF_API void cf_unpack_options_init(cf_unpack_options* o);
```

Implementation: [`cf_unpack_options_init` (lib/compress/src/compress.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/compress.c#L84).

`size` set, every other member CF_COMPRESS_DEFAULT: the method decides.
Guarantee: nothrow. A NULL `o` is ignored.

```c
CF_API void cf_pack_options_init(cf_pack_options* o);
```

Implementation: [`cf_pack_options_init` (lib/compress/src/compress.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/compress.c#L95).

`size` set, the level CF_COMPRESS_LEVEL_DEFAULT, the others
CF_COMPRESS_DEFAULT.
Guarantee: nothrow. A NULL `o` is ignored.

```c
CF_API size_t cf_unpack_limit(const cf_unpacker* u, const cf_unpack_options* o, size_t n);
```

Implementation: [`cf_unpack_limit` (lib/compress/src/compress.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/compress.c#L105).

The most `u` may make of `n` input bytes under `o`, each member the
caller's where `o` reaches it and it is not CF_COMPRESS_DEFAULT, else the
method's: max_size and max_ratio both 0 is SIZE_MAX; max_ratio 0 is
max_size; max_size 0 is max_ratio * n + min_floor; else the smaller of
the two. The arithmetic saturates at SIZE_MAX. For a chain it is what the
first layer, which reads them, may make, not what all of them may.
Guarantee: nothrow. A NULL `u` is 0.

```c
CF_NODISCARD CF_API cf_bool cf_unpack(const cf_unpacker* u, const cf_unpack_options* o, const unsigned char* in, size_t n, cf_arena* ar, unsigned char** out, size_t* out_n, cf_error* err);
```

Implementation: [`cf_unpack` (lib/compress/src/compress.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/compress.c#L160).

`n` bytes at `in` unpacked by `u` into `ar`: `*out` and `*out_n` the
result. Refused, with CF_REASON_UNPACK_BOMB, when the method makes more
than cf_unpack_limit allows (a method is not trusted to count); with
CF_REASON_UNPACK_CORRUPT when the method refuses the bytes; CF_E_MEMORY
when `ar` has no room; CF_E_CAPABILITY when `u` cannot unpack, or says
itself that this build or machine cannot.
Guarantee: strong. `*out` and `*out_n` are unspecified on failure; what
the method allocated stays in `ar` until the arena goes.

```c
CF_NODISCARD CF_API cf_bool cf_pack(const cf_packer* p, const cf_pack_options* o, const unsigned char* in, size_t n, cf_arena* ar, unsigned char** out, size_t* out_n, cf_error* err);
```

Implementation: [`cf_pack` (lib/compress/src/compress.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/compress.c#L199).

`n` bytes at `in` packed by `p` into `ar`, its options resolved as
cf_unpack resolves its own. CF_E_VALIDATE when the output is longer
than max_size; CF_E_SOURCE when the method refuses; CF_E_MEMORY and
CF_E_CAPABILITY as cf_unpack.
Guarantee: strong. As cf_unpack.

### Streams: the same methods, without the whole input and output in memory

(Y-15b)

```c
CF_NODISCARD CF_API cf_unpack_stream* cf_unpack_open( const cf_unpacker* u, const cf_unpack_options* o, cf_read_fn src, void* src_ctx, const cf_allocator* a, cf_error* err);
```

Implementation: [`cf_unpack_open` (lib/compress/src/stream.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/stream.c#L230).

`u` opened over the bytes `src` gives, under `o` as cf_unpack resolves it.
Memory comes from `a`; NULL is cf_default_allocator(), and with none of
either it is CF_E_CAPABILITY. A method with only the one-call form is served
all the same, but not in constant memory: its whole input is read and
unpacked here. `u`, `src_ctx` and `a` must stay until cf_unpack_close.
Guarantee: strong. NULL with `err` set as cf_unpack sets it; bytes may
have been taken from `src`.

```c
CF_NODISCARD CF_API long cf_unpack_read(cf_unpack_stream* s, unsigned char* buf, size_t cap, cf_error* err);
```

Implementation: [`cf_unpack_read` (lib/compress/src/stream.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/stream.c#L316).

The next bytes, at most `cap`: how many, 0 at the end, -1 refused. The
input's length is not known, so the bound is cf_unpack_limit for the bytes
taken from `src` so far, checked before each piece is handed on. A failure
of `src` keeps its code, reason and words, after the method's name.
Guarantee: basic. The stream is valid: the bytes handed on stay handed on,
and after a failure each read fails with the same error.

```c
CF_API void cf_unpack_close(cf_unpack_stream* s);
```

Implementation: [`cf_unpack_close` (lib/compress/src/stream.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/stream.c#L354).

Guarantee: nothrow. NULL is ignored.

```c
CF_NODISCARD CF_API cf_pack_stream* cf_pack_open(const cf_packer* p, const cf_pack_options* o, cf_write_fn dst, void* dst_ctx, const cf_allocator* a, cf_error* err);
```

Implementation: [`cf_pack_open` (lib/compress/src/stream.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/stream.c#L430).

`p` opened over the sink `dst`, as cf_unpack_open. A method with only the
one-call form keeps the whole input until cf_pack_finish.
Guarantee: strong. NULL with `err` set as cf_pack sets it; bytes may have
been given to `dst`.

```c
CF_NODISCARD CF_API cf_bool cf_pack_write(cf_pack_stream* s, const unsigned char* p, size_t n, cf_error* err);
```

Implementation: [`cf_pack_write` (lib/compress/src/stream.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/stream.c#L492).

`n` more bytes to pack. Output past max_size is CF_E_VALIDATE and not
written.
Guarantee: basic. The stream is valid: the bytes already written stay
written, and after a failure each call fails with the same error.

```c
CF_NODISCARD CF_API cf_bool cf_pack_finish(cf_pack_stream* s, cf_error* err);
```

Implementation: [`cf_pack_finish` (lib/compress/src/stream.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/stream.c#L524).

The end of the input: what is held is written. The output is whole only
after this; nothing can be written, or finished, again.
Guarantee: basic. As cf_pack_write.

```c
CF_API void cf_pack_close(cf_pack_stream* s);
```

Implementation: [`cf_pack_close` (lib/compress/src/stream.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/stream.c#L542).

Finishes nothing.
Guarantee: nothrow. NULL is ignored.

```c
CF_NODISCARD CF_API cf_bool cf_unpack_chain_init(cf_unpack_chain* c, const cf_unpacker* const* list, size_t count, cf_error* err);
```

Implementation: [`cf_unpack_chain_init` (lib/compress/src/stream.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/stream.c#L743).

`list[0]` reads the outer bytes and each next one what the one before it
makes. Each layer enforces its own options against its own input: the ratio
therefore compounds across the layers, and max_size bounds each layer's
output. An option given for the chain is given to every layer. `c` holds its
own address and `list`: neither may move while it is used.
Guarantee: strong. CF_E_DEFINITION for no method, or a NULL one.

```c
CF_API const cf_unpacker* cf_unpack_detect(const cf_unpacker* const* list, size_t count, const unsigned char* in, size_t n, const char* path);
```

Implementation: [`cf_unpack_detect` (lib/compress/src/compress.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/compress.c#L270).

The method of `list` that `path` or the bytes name: first the last
'.'-suffix of `path` against each method's extensions (';' between them,
ASCII case ignored; a NULL `path` skips this), then each method's magic
against the first bytes. The first of `list` that matches wins; NULL when
none does. No registry: a program that wants one keeps its own array.
Guarantee: nothrow. A query; NULL entries of `list` are skipped.

```c
CF_API const cf_unpacker* cf_gzip_unpacker(void);
```

Implementation: [`cf_gzip_unpacker` (lib/compress/src/gzip.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/gzip.c#L604).

gzip, through zlib 1.2.13 or later: every member of the input, its CRC-32
and its length checked, and bytes after the last one refused. The bounds
are CF_UNPACK_DEFAULT_*, over all the members together. Always there: in a
build without CF_WITH_ZLIB it is still detected, and unpacking with it is
CF_E_CAPABILITY, saying so (Y-16, D-198).
Guarantee: nothrow. A constant, never NULL.

```c
CF_API const cf_unpacker* cf_zstd_unpacker(void);
```

Implementation: [`cf_zstd_unpacker` (lib/compress/src/zstd.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/zstd.c#L436).

zstd, through libzstd 1.5.0 or later: every frame of the input, the
skippable ones passed over, and bytes after the last one refused. The
bounds are CF_UNPACK_DEFAULT_* and a window of 8 MiB, past which a frame
is refused as a bomb; a frame that is one segment has no window. A frame
that names a dictionary is refused with its id: give a cf_zstd_dictionary.
Without CF_WITH_ZSTD as cf_gzip_unpacker (Y-17, D-199).
Guarantee: nothrow. A constant, never NULL.

```c
CF_API const cf_unpacker* cf_xz_unpacker(void);
```

Implementation: [`cf_xz_unpacker` (lib/compress/src/xz.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/xz.c#L254).

xz, through liblzma 5.2.0 or later, never 5.6.0 or 5.6.1 (CVE-2024-3094):
every stream of the input, its check verified, and bytes after the last one
refused. The bounds are CF_UNPACK_DEFAULT_* and a `window` of 16 MiB, which
is what liblzma may use: enough for `xz -6`, the default, and not for -7 and
up. A file that needs more is refused as a bomb, saying how much. That memory
comes from the arena's allocator and is given back before cf_unpack returns.
Read only. Without CF_WITH_LZMA as cf_gzip_unpacker (Y-22-m, D-203).
Guarantee: nothrow. A constant, never NULL.

```c
CF_API const cf_unpacker* cf_lz4_unpacker(void);
```

Implementation: [`cf_lz4_unpacker` (lib/compress/src/lz4.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/lz4.c#L251).

lz4, through liblz4 1.9.4 or later: every frame of the input, the skippable
ones passed over, their hashes verified, and bytes after the last one
refused. The bounds are CF_UNPACK_DEFAULT_* and a `window` of 4 MiB, the
largest block there is. No dictionary, and no frame of the format before
1.4. Read only. Without CF_WITH_LZ4 as cf_gzip_unpacker (Y-22-m, D-203).
Guarantee: nothrow. A constant, never NULL.

```c
CF_API const cf_packer* cf_gzip_packer(void);
```

Implementation: [`cf_gzip_packer` (lib/compress/src/gzip.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/gzip.c#L623).

gzip, written through zlib: one member with no name, no time and OS 255, at
a level of 1 to 9 (6 when none is given), so that the same bytes, level and
zlib make the same output on every run and machine; another zlib, zlib-ng for
one, may make other bytes of the same content. Without CF_WITH_ZLIB as
cf_gzip_unpacker (Y-20, D-201).
Guarantee: nothrow. A constant, never NULL.

```c
CF_API const cf_packer* cf_zstd_packer(void);
```

Implementation: [`cf_zstd_packer` (lib/compress/src/zstd.c)](https://github.com/develooper1994/configforge/blob/main/lib/compress/src/zstd.c#L455).

zstd, written through libzstd: one frame that says its content's size and
ends with its checksum, at a level of 1 to 19 (3 when none is given), with no
dictionary and no threads. `window`, where it is given, is the largest window
in bytes. The same bytes, options and libzstd make the same output. Without
CF_WITH_ZSTD as cf_zstd_unpacker (Y-20, D-201).
Guarantee: nothrow. A constant, never NULL.

## cf_contract.h

cf_contract.h - a contract by itself, with no configuration loaded.

A program that reads its own settings gives its contract to a builder and
asks the configuration. A program about settings - an editor, a linter, a
comparison of two files - has a schema and a value in hand and wants to know
what the one says of the other. That is this header: the definitions of a
JSON Schema, found by key and asked of a value.

    cf_error     err = CF_ERROR_INIT;
    cf_contract* ct  = cf_contract_new(NULL);

    if ((ct != NULL) && cf_contract_schema_file(ct, "app.schema.json", &err)) {
        const cf_def* d = cf_contract_find(ct, "server.port", 11);
        ... cf_def_refusal(d, &value) == CF_REFUSAL_NONE ...
    }
    cf_contract_free(ct);

```c
CF_NODISCARD CF_API cf_contract* cf_contract_new(const cf_allocator* a);
```

Implementation: [`cf_contract_new` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L17).

An empty contract, its memory from `a`, or from malloc for NULL. NULL for no
memory. Free it with cf_contract_free. (2.18)
Guarantee: strong.

```c
CF_API void cf_contract_free(cf_contract* ct);
```

Implementation: [`cf_contract_free` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L31).

Frees the contract and every definition that came from it. NULL is nothing.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_contract_schema(cf_contract* ct, const char* text, size_t n, const char* name, cf_error* err);
```

Implementation: [`cf_contract_schema` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L37).

Adds the definitions of a JSON Schema, as cf_builder_schema reads one: `name` is
what errors call the text. A key that the contract has already is refused.
CF_E_CAPABILITY in a build without CF_WITH_SCHEMA. (2.18)

Guarantee: basic. After a refusal the contract is only to be freed.

```c
CF_NODISCARD CF_API cf_bool cf_contract_schema_file(cf_contract* ct, const char* path, cf_error* err);
```

Implementation: [`cf_contract_schema_file` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L46).

The same, from a file. (2.18)
Guarantee: basic. After a refusal the contract is only to be freed.

```c
CF_NODISCARD CF_API cf_bool cf_contract_define(cf_contract* ct, const cf_def* d, cf_error* err);
```

Implementation: [`cf_contract_define` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L54).

Adds a definition, as cf_builder_define does for a program's own; its texts stay the
caller's for as long as the contract. cf_def_init makes one. (2.18)
Guarantee: strong. A refused definition is not added.

```c
CF_NODISCARD CF_API cf_bool cf_contract_describe(cf_contract* ct, size_t i, const char* text);
```

Implementation: [`cf_contract_describe` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L62).

Gives the definition at `i` another description, copied into the contract, which
what cf_contract_write writes then has. False, with the old one kept, for an `i` past
the last and for no memory. (2.18)
Guarantee: strong.

```c
CF_API size_t cf_contract_write(const cf_contract* ct, const char* title, cf_bool closed, const char* const* markdown, char* buf, size_t cap, cf_error* err);
```

Implementation: [`cf_contract_write` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L74).

The contract as a JSON Schema, which cf_contract_schema reads back as the same
definitions; cf_schema_write says what it holds and what it never does. `closed` is
whether a key that the contract does not know is an error. `markdown`, or NULL, has
for each definition a "markdownDescription" that an editor shows, or NULL for none.
Measure-or-write: the length, whatever `cap` is; 0 with `err` set when it cannot be
written. (2.18)
Guarantee: strong. A refusal leaves an empty `buf`.

```c
CF_API size_t cf_contract_count(const cf_contract* ct);
CF_API const cf_def* cf_contract_at(const cf_contract* ct, size_t i);
```

Implementation: [`cf_contract_count` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L88), [`cf_contract_at` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L92).

How many definitions the contract has, and the one at `i`, from 0, in the order
they were read; NULL past the last. (2.18)
Guarantee: nothrow. Reads the contract, which owns the definition.

```c
CF_API const cf_def* cf_contract_find(const cf_contract* ct, const char* key, size_t n);
```

Implementation: [`cf_contract_find` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L96).

The definition of the key[0..n), or NULL. An element of a declared list, as
"hosts.0", has one too, whose key is the list's. It stays valid until the
contract is freed or is given another schema; cf_def_refusal asks it of a value.
(2.18)

Guarantee: nothrow. Reads the contract, which owns the definition.

```c
CF_API void cf_contract_seal(cf_contract* ct);
```

Implementation: [`cf_contract_seal` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L100).

Puts the definitions in the order of their keys, gives a deprecated key the
CF_SENSITIVE of the one that replaced it, and takes no more: what a loaded
configuration's contract is. NULL is nothing. (2.18)
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_contract_next(const cf_contract* ct, cf_contract_part   part, cf_contract_fact*  f);
```

Implementation: [`cf_contract_next` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L114).

The next fact of `part`, in the order of the contract, from a fact that starts as
CF_CONTRACT_FACT_INIT; false after the last. (2.18)
Guarantee: strong. After the last the fact is as it was.

```c
CF_API const char* cf_contract_told(const cf_contract* ct, const char* name, size_t n);
CF_API const char* cf_contract_table_of(const cf_contract* ct, const char* key);
```

Implementation: [`cf_contract_told` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L188), [`cf_contract_table_of` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L195).

What the table or the command name[0..n) is for, or NULL; and the nearest table
over `key` that has such a text, or NULL. (2.18)
Guarantee: nothrow.

```c
CF_API const cf_def* cf_contract_command(const cf_contract* ct, const char* scope);
CF_API const char* cf_contract_typed(const cf_contract* ct, const char* scope, const char* key);
```

Implementation: [`cf_contract_command` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L202), [`cf_contract_typed` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L207).

A program with commands: after the words of `scope`, "" or "remote.add.", the
definition whose `allowed` are the commands that may follow, or NULL; and how `key`
is typed there, "force" for remote.add.force, or NULL for a key that has no meaning
there. Without commands every key is typed whole. (2.18)
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_contract_is_length(const cf_contract* ct, const char*        key);
```

Implementation: [`cf_contract_is_length` (lib/config/src/core/contract.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/contract.c#L216).

Whether `key` is the length of a list of tables, "peers.count" or
"peers.0.ports.count", which a file says by its tables and not by name. (2.18)
Guarantee: strong.

## cf_define.h

cf_define.h - definitions, the typed contract.

A definition is what turns configuration from a bag of strings into
a contract. With one present, the definition decides the type and no
inference happens at all; without one, Tier 0 inference applies and
is deliberately timid.

Definitions are also what make the useful diagnostics possible: typo
detection needs the set of legal keys, required-parameter checking
needs to know what is required, and redaction needs to know what is
sensitive. None of that can be recovered from the values alone.

```c
CF_API void cf_def_init_sized(cf_def* d, size_t size, cf_type type, const char* key);
```

Implementation: [`cf_def_init_sized` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L33).

Initialise a descriptor: every field zero, `size` the caller's
sizeof(cf_def), so a library from a later 1.x writes no further than
the caller's struct reaches (D-51). Call it as cf_def_init, which
passes that size; cf_def_init_sized is for a binding that lays out
cf_def itself.
Guarantee: nothrow. A NULL `d` is ignored; a `size` below 1.0's writes only
`d->size`, which cf_builder_define then refuses by name.

### Definition set

```c
CF_NODISCARD CF_API cf_bool cf_defset_init(cf_defset* ds, cf_arena* arena, size_t hint);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_init` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L47).

```c
CF_NODISCARD CF_API cf_bool cf_define(cf_defset* ds, const cf_def* d, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_define` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L703).

Copies the descriptor. Rejects a definition that contradicts itself:
a default outside its own range, an empty enum, a range on a type
that has none. Those are programming errors and are worth refusing
at the point they are written.

```c
CF_NODISCARD CF_API cf_bool cf_def_bool(cf_defset* ds, const char* key, cf_bool dflt, unsigned flags, cf_error* err);
CF_NODISCARD CF_API cf_bool cf_def_int(cf_defset* ds, const char* key, cf_i64 dflt, cf_i64 min, cf_i64 max, unsigned flags, cf_error* err);
CF_NODISCARD CF_API cf_bool cf_def_text(cf_defset* ds, const char* key, const char* dflt, unsigned flags, cf_error* err);
CF_NODISCARD CF_API cf_bool cf_def_real(cf_defset* ds, const char* key, double dflt, double min, double max, unsigned flags, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_def_bool` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1165), [`cf_def_int` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1177), [`cf_def_text` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1194), [`cf_def_real` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1207).

```c
CF_API void cf_defset_seal(cf_defset* ds);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_seal` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1362).

Sorts for binary lookup; calling twice is harmless.

```c
CF_NODISCARD CF_API cf_bool cf_defset_open(cf_defset* ds, const char* prefix, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_open` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1254).

Exempt a prefix from unknown-key rejection.

```c
CF_NODISCARD CF_API cf_bool cf_defset_unit(cf_defset* ds, const struct cf_unit* unit);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_unit` (lib/config/src/bridge/schema.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/schema.c#L95).

Register a named unit before reading a schema. The descriptor and its name
stay valid for the lifetime of definitions that use it. Duplicate names,
including duration and size, are refused.
Guarantee: strong. A refusal leaves the registrations unchanged.

```c
CF_NODISCARD CF_API cf_bool cf_defset_schema(cf_defset* ds, const char* text, size_t n, const char* name, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_schema` (lib/config/src/bridge/schema.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/schema.c#L2570).

Definitions from a JSON Schema (draft 2020-12 or 2019-09), the reverse
of cf_schema_write: an object's properties are keys, a leaf's type,
range, length, enum, default, x-unit, x-sources (its policy, 2.2), deprecated
and writeOnly (sensitive) its definition, "required" CF_REQUIRED, an array of scalars
a list, and additionalProperties true an open prefix, or with a schema in it what
every name there has, "&lt;key>.&lt;name>" (2.8, D-290). An object's dependentRequired,
`if` and `then`, `oneOf` of required names, x-configforge-atleast and an allOf of
these are relations between keys (D-211). `$ref` names a part of the same document,
which is read in its place, and what is beside null in an anyOf is optional (2.8,
D-289). A keyword this library does not read - patternProperties, $anchor, another
anyOf and the rest - is refused by name and place rather than dropped: a constraint
the program believes in and the library does not enforce is worse than an error. Read
by the JSON reader, so CF_E_CAPABILITY in a build without CF_WITH_JSON. `name` is
what errors call the text. (1.2)

```c
CF_NODISCARD CF_API cf_bool cf_defset_schema_file(cf_defset* ds, const char* path, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_schema_file` (lib/config/src/bridge/schema.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/schema.c#L2633).

The same, from a file. (1.2)

```c
CF_NODISCARD CF_API cf_bool cf_defset_is_open(const cf_defset* ds, const char* key, size_t keylen);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_is_open` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1316).

Is this key under an exempt prefix? Matches at a segment boundary
only, so opening "plugins" does not open "pluginsomething".

```c
CF_API const cf_def* cf_defset_find(const cf_defset* ds, const char* key, size_t keylen);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_find` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1528).

Authored descriptors are returned for exact keys. A declared list's
count and canonical decimal indices return immutable scalar
projections; an item projection's key is the list root. Enumeration
still returns only authored descriptors.

```c
CF_API const cf_def* cf_defset_list(const cf_defset* ds, const char* key, size_t keylen);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_list` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1579).

The declared list containing a key, including its root. Unlike find,
this also finds a list whose caller supplied an invalid member name,
so the apply pass can refuse that member instead of treating it as
an unrelated, undefined setting.

```c
CF_API cf_u64 cf_defset_fingerprint(const cf_defset* ds, const cf_keyspace* ks);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_fingerprint` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L2178).

The fingerprint of `ks` under these definitions (cf_fingerprint): as
cf_ks_digest, except that a key defined CF_SENSITIVE enters by its
cf_ks_value_digest text, as a value-blind report shows it, rather
than by its value. `ds` may be NULL: nothing is sensitive.

```c
CF_API void cf_fp_begin(cf_fp_state* s, int kind);
CF_API void cf_fp_entry(cf_fp_state* s, const char* key, size_t keylen, const char* type, const char* text, size_t n);
CF_API size_t cf_fp_text(cf_fp_state* s, char* buf, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_fp_begin` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L2079), [`cf_fp_entry` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L2092), [`cf_fp_text` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L2108).

```c
CF_API size_t cf_defset_fingerprint_text(const cf_defset* ds, const cf_keyspace* ks, char* buf, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_fingerprint_text` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L2185).

The fingerprint of `ks` as text, of the kind `ds` was given
(cf_builder_fingerprint; FNV-1a when `ds` is NULL). With a function of
the program's own, the text stored when the configuration was created.

```c
CF_API cf_u64 cf_fingerprint_seed(void);
CF_API cf_u64 cf_fingerprint_step(cf_u64 h, const char* key, size_t keylen, const char* type, const char* text, size_t n);
```

Implementation: [`cf_fingerprint_seed` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L2033), [`cf_fingerprint_step` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L2039).

The fingerprint a step at a time, for a reader that holds keys as text -
Doctor, recomputing a report's - and not as a key space: start from the
seed, then give each selected entry in key order its key, the type name
(cf_type_name) and the value's text, or for a secret the text of its
cf_ks_value_digest. cf_defset_fingerprint is these steps over a key
space, so the two cannot disagree.
Guarantee: nothrow. A hash of what is given; a NULL key, type or text is empty.

```c
CF_API cf_refusal cf_def_refusal(const cf_def* d, const cf_value* v);
```

Implementation: [`cf_def_refusal` (lib/config/src/core/validate.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/validate.c#L165).

Whether `v`, a value of the definition's own type, is one the definition
permits: CF_REFUSAL_NONE when it is, else the kind (range, allowed
spelling, length). A value of another type is CF_REFUSAL_NONE. The
library's own test, with no message and no bound (D-115). A NULL is
CF_REFUSAL_NONE. (2.18)
Guarantee: nothrow. Reads the definition and the value.

```c
CF_API const char* cf_def_range_text(const cf_def* d, char* buf, size_t cap);
```

Implementation: [`cf_def_range_text` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L305).

```c
CF_API const char* cf_text_format_name(cf_text_format f);
```

Implementation: [`cf_text_format_name` (lib/config/src/core/textformat.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/textformat.c#L28).

The name that JSON Schema's `format` has for it, "date-time"; NULL for
CF_FORMAT_NONE and what is no format. (2.18)
Guarantee: nothrow.

```c
CF_API size_t cf_defset_count(const cf_defset* ds);
CF_API const cf_def* cf_defset_at(const cf_defset* ds, size_t i);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_count` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1624), [`cf_defset_at` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1628).

```c
CF_API const cf_def* cf_defset_nearest(const cf_defset* ds, const char* key, size_t keylen, size_t* distance);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_defset_nearest` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1974).

Nearest defined key by edit distance, or NULL when nothing is close.
This is what turns "unknown key server.pot" into "did you mean
server.port", and it is available only because the definition set is
a contract rather than documentation.

```c
CF_API const struct cf_source* cfi_cand_source(const struct cf_source_view* sv, const cf_candidate*          c);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_cand_source` (lib/config/src/diag/explain.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/explain.c#L33).

### Applying the contract

Run after cf_ks_resolve. Converts every textual candidate to the
type its definition names, validates it, and marks failures as
rejected with a reason rather than discarding them. Re-selects
afterwards, so a rejected winner hands over to the next candidate
down the chain only when that is what the definition asked for.

```c
CF_API void cf_policy_text(const char* const* policy, char* buf, size_t cap);
```

Implementation: [`cf_policy_text` (lib/config/src/core/validate.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/validate.c#L1468).

Renders a policy list as the specification writes it: "env > local".
Shared because both the rejection message and the coherence check
below want the same spelling, and two renderings of one thing drift.
Guarantee: nothrow. Measure-or-write as cf_fmt: the text is cut where `cap` ends,
a NULL `buf` stores nothing, and a NULL or empty policy gives "".

```c
CF_NODISCARD CF_API cf_bool cf_defs_apply(cf_keyspace* ks, const cf_defset* ds, const cf_rank_names* names, cf_unknown_policy    unknown, cf_apply_report* report, cf_error* err);
```

Implementation: [`cf_defs_apply` (lib/config/src/core/validate.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/validate.c#L2471).

Applies the definitions to the key space: types, defaults, policy, lists, arrays.
Guarantee: basic. `ks` stays valid but may be applied up to the key that failed
(the caller drops it, as the builder does); `ds` is untouched, `report` is zeroed
first, and a NULL `ks` or `ds` fails with `err` set before anything is touched.

```c
CF_API const cf_def* cfi_command_at(const cf_defset* ds, const char* scope, size_t n);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_command_at` (lib/config/src/core/command.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/command.c#L60).

The key that names the command in scope[0, n), or NULL; whether a name is one of its
commands; and the scope that the values have.

```c
CF_API cfi_command_place cfi_command_in(const cf_defset* ds, const char* scope, const char* key);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_command_in` (lib/config/src/core/command.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/command.c#L90).

```c
CF_NODISCARD CF_API cf_bool cfi_command_never(const cf_defset* ds, const char* a, const char* b);
CF_API const char* cfi_command_short(const cf_defset* ds, const char* scope, const char* key);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_command_never` (lib/config/src/core/command.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/command.c#L114), [`cfi_command_short` (lib/config/src/core/command.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/command.c#L125).

Whether the keys are of two commands of which one is given; and a key as it is typed
in a scope.

```c
CF_API const cf_table_text* cfi_table_text(const cf_defset* ds, const char* name, size_t n);
CF_API const cf_table_text* cfi_table_of(const cf_defset* ds, const char* key);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_table_text` (lib/config/src/core/command.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/command.c#L166), [`cfi_table_of` (lib/config/src/core/command.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/command.c#L175).

The text of the table name[0, n), and of the innermost one that has a text and the
key in it; or NULL.

```c
CF_NODISCARD CF_API cf_bool cfi_commands_told(const cf_defset* ds, const char* scope);
CF_NODISCARD CF_API cf_bool cfi_command_named(const cf_defset* ds, const char* scope, const char* name);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_commands_told` (lib/config/src/core/command.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/command.c#L198), [`cfi_command_named` (lib/config/src/core/command.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/command.c#L188).

Whether a command of the scope has a text; and whether `name` is one of them.

```c
CF_API const cf_env_name* cfi_env_next(const cf_defset* ds, const char* key, const cf_env_name* from);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_env_next` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1089).

The next name of `key` after `from`, the first for NULL; or NULL.

```c
CF_NODISCARD CF_API size_t cfi_defset_length(const cf_defset* ds, const char* key, size_t n);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_defset_length` (lib/config/src/core/define.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/define.c#L1601).

The bytes of the list that the key is the length of, by the contract: 5 for
"ports.count"; 0 where it is no length.

```c
CF_NODISCARD CF_API cf_bool cfi_table_length(const cf_defset* ds, const cf_def* d);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_table_length` (lib/config/src/core/members.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/members.c#L592).

Whether d is the length of a list of tables: "upstream.count".

```c
CF_NODISCARD CF_API cf_bool cf_source_defaults(struct cf_source* s, const char* name, int rank, const cf_defset* ds);
```

Implementation: [`cf_source_defaults` (lib/config/src/sources/defaults.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/defaults.c#L118).

Definition defaults, as an ordinary source. Declared here because
it is the one source that reads a definition set; it is implemented
with the others.

A default is a value from the lowest-precedence source rather than a
separate mechanism, which is why explain() shows one losing to a
file with no special case anywhere - and why it has a name to print
rather than a question mark.
Guarantee: strong. A NULL `s` fails before anything is touched; otherwise `s` is
set whole. The definitions are only referred to.

```c
CF_API void cf_source_env_defs(struct cf_source* s, const cf_defset* ds);
```

Implementation: [`cf_source_env_defs` (lib/config/src/sources/env.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/env.c#L141).

Give the environment source the key list, so it accepts the natural
single-underscore spelling as well as the escaped one. Without a
contract only the escaped spelling can be enumerated unambiguously;
with one, both work and nobody has to type the escape.
Guarantee: nothrow. Stores the pointer; a NULL `s` is ignored.

```c
CF_API void cf_source_dotenv_defs(struct cf_source* s, const cf_defset* ds);
```

Implementation: [`cf_source_dotenv_defs` (lib/config/src/bridge/dotenv.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/dotenv.c#L184).

Give a .env file the same natural names and list separators.
Guarantee: nothrow. As cf_source_env_defs.

```c
CF_API void cf_source_file_defs(struct cf_source* s, const cf_defset* ds);
```

Implementation: [`cf_source_file_defs` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1674).

Give a file, or a directory of them, the list separators, for a format
that carries no types (cf_flatten_lists): a declared list splits an
INI value as it splits the environment's. (1.2)
Guarantee: nothrow. As cf_source_env_defs.

```c
CF_API void cf_source_cli_defs(struct cf_source* s, const cf_defset* ds);
```

Implementation: [`cf_source_cli_defs` (lib/config/src/sources/cli.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/cli.c#L326).

Give the command-line source the key list, which is what unlocks
--key value, --no-key and aliases. Without it only the = form carries
a value, because nothing else can be parsed correctly.
Guarantee: nothrow. As cf_source_env_defs.

## cf_docedit.h

cf_docedit.h - a value of a document set or removed in the document's own
bytes (D-129, D-130, D-226): every comment, blank line, quote and line
ending around it stays as it was.

    cf_docedit* e = cf_docedit_open("app.toml", NULL, NULL, &err);

    cf_docedit_set_int(e, "server.port", 9090);
    cf_docedit_set_text(e, "server.host", "web");
    cf_docedit_unset(e, "server.debug");
    if (!cf_docedit_commit(e, &err)) { ... }

This is a file and not a configuration: no contract, no policy and no
layers. A change that is held to a contract is cf_edit's (cf_edit.h).

JSON, JSON5, TOML, YAML, INI, .properties, CBOR and MessagePack are edited,
and TLV through its layout's codec. A key is the names joined by '.', and an
array's element is its index from 0 (`ports.0`). YAML's editor is the
built-in parser's: a build with libyaml or libfyaml has none for it.

Refused, and nothing changed: a key that is a table or an array, one inside a
value, one the document has twice (CF_E_KEY); an array made longer or
shorter, a value the format cannot hold, a format with no editor
(CF_E_CAPABILITY); a document that does not read, and a result that does not
read back as the document with those changes and no other (CF_E_SOURCE).

```c
CF_API void cf_docedit_options_init(cf_docedit_options* o);
```

Implementation: [`cf_docedit_options_init` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L19).

Every member's default, and `size`. NULL options in the calls below are these.
Guarantee: nothrow. A NULL `o` does nothing.

```c
CF_NODISCARD CF_API cf_bool cf_docedit_bytes(const char* format, const char* in, size_t n, const cf_doc_change* ch, size_t count, char** out, size_t* outn, const cf_docedit_options* o, cf_error*                 err);
```

Implementation: [`cf_docedit_bytes` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L88).

`count` changes made one after another in the `n` bytes at `in`, a document in
the format called `format` ("toml"); the new bytes in *out, a NUL after them,
and their number in *outn. Free them with cf_docedit_free, or with the options'
own allocator where one was given. No file is touched,
and `in` is not. With no change and CF_COMMENTS_DROP only the comments go.
Guarantee: strong. *out is NULL and nothing is allocated on failure.

```c
CF_API void cf_docedit_free(char* out);
```

Implementation: [`cf_docedit_free` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L131).

What cf_docedit_bytes gave, released.
Guarantee: nothrow. NULL does nothing.

```c
CF_NODISCARD CF_API cf_docedit* cf_docedit_open(const char* path, const char* format, const cf_docedit_options* o, cf_error*                 err);
```

Implementation: [`cf_docedit_open` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L135).

`path` read, and read through its codec, so that a file that is no document is
refused here. `format` NULL: told by the name and then by the content.
Guarantee: strong. NULL with `err` set, and nothing is left.

```c
CF_NODISCARD CF_API cf_bool cf_docedit_set_text(cf_docedit* e, const char* key, const char* value);
CF_NODISCARD CF_API cf_bool cf_docedit_set_int(cf_docedit* e, const char* key, cf_i64 value);
CF_NODISCARD CF_API cf_bool cf_docedit_set_bool(cf_docedit* e, const char* key, cf_bool value);
CF_NODISCARD CF_API cf_bool cf_docedit_set_real(cf_docedit* e, const char* key, double value);
```

Implementation: [`cf_docedit_set_text` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L247), [`cf_docedit_set_int` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L259), [`cf_docedit_set_bool` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L266), [`cf_docedit_set_real` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L274).

A value of that type set, whatever type was there. Strings are copied. CF_FALSE
for a NULL argument or no memory, which commit reports.
Guarantee: basic. The changes before it stay.

```c
CF_NODISCARD CF_API cf_bool cf_docedit_unset(cf_docedit* e, const char* key);
```

Implementation: [`cf_docedit_unset` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L282).

The key removed.
Guarantee: basic. As cf_docedit_set_text.

```c
CF_API size_t cf_docedit_count(const cf_docedit* e);
```

Implementation: [`cf_docedit_count` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L286).

How many changes are gathered.
Guarantee: nothrow. 0 for NULL.

```c
CF_NODISCARD CF_API cf_bool cf_docedit_commit(cf_docedit* e, cf_error* err);
```

Implementation: [`cf_docedit_commit` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L290).

Every change made and the file replaced whole (as cf_file_replace does, with
what it refuses: a symbolic link is one). A document that comes out as it was is
not written. A file another program wrote since cf_docedit_open is left as that
program left it, CF_E_SOURCE: open it again. `e` is freed either way.
Guarantee: strong. The file is as it was on failure.

```c
CF_API void cf_docedit_abort(cf_docedit* e);
```

Implementation: [`cf_docedit_abort` (lib/serialize/src/docedit_api.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit_api.c#L313).

The changes dropped and `e` freed; nothing is written.
Guarantee: nothrow. NULL does nothing.

## cf_docedit_engine.h

cf_docedit_engine.h - a document changed in its own bytes (wave 6, F-3a,
D-129, D-130). Internal: every function is under CF_INTERNAL_API.

A change is spliced into the document by its format's editor, which
starts at the place the reader gave the value and touches nothing else,
so comments, spacing and line endings stay. An editor is not trusted: the
result is read back after each change, and is given to the caller only
when it holds the document as it was with that change and no other.

CBOR and MessagePack have no layout to keep and no editor: they are
written again through their encoder, and checked the same way.

Each change reads the document once: O(size times changes).

```c
CF_API const cf_doc_editor* cfi_doc_editor(const char* format);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_doc_editor` (lib/serialize/src/docedit.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit.c#L29).

The editor of the format called `format`, NULL when it has none.
Guarantee: nothrow.

```c
CF_API const cf_doc_editor* cfi_doc_editor_for(const cf_codec* codec);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_doc_editor_for` (lib/serialize/src/docedit.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit.c#L57).

The editor of what `codec` reads: a codec of the library by its name, one
cf_tlv_codec made by its layout; NULL for any other of a program's.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cfi_doc_splice(cf_doc_text* t, size_t from, size_t to, const char* bytes, size_t n);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_doc_splice` (lib/serialize/src/docedit.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit.c#L107).

The bytes from..to (to not among them) replaced by the `n` at `bytes`,
which are not the text's own. CF_FALSE, and t->failed, for a pair out of
range or reversed, an editor's fault, and for no room.
Guarantee: strong. The text is as it was on CF_FALSE.

```c
CF_API size_t cfi_doc_find(const cf_doc_pos* pos, size_t npos, const char* key);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_doc_find` (lib/serialize/src/docedit.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit.c#L77).

The index of the value at `key`, or 0, the document's own, for none.
Guarantee: nothrow.

```c
CF_API size_t cfi_doc_home(const cf_doc_pos* pos, size_t npos, const char* key, const char** rest);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_doc_home` (lib/serialize/src/docedit.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit.c#L90).

The index of the innermost table a value at `key`, which is not there, goes
into, and *rest what is left of the key inside it.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cfi_docedit(const cf_codec* codec, const cf_doc_editor* ed, const cf_blob* in, const cf_doc_change* ch, size_t count, const cf_allocator* alloc, char** out, size_t* n, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_docedit` (lib/serialize/src/docedit.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit.c#L1206).

`count` changes made one after another in the document `in`, read through
`codec`: the new bytes in *out, from `alloc` (NULL: cf_default_allocator())
and the caller's to release, a NUL after them, and their number in *n.
`ed` NULL is a format with no editor. Removing a value that is not there
and setting one to what it is change nothing.
Refused, CF_E_KEY: a key that is a table or an array, one inside a value,
one given more than once. CF_E_CAPABILITY: a format that cannot be edited
or cannot hold the value, and an array's length changed. CF_E_SOURCE: a
document the reader refuses, and an edit the check refuses.
Guarantee: strong. *out is NULL and nothing is allocated on CF_FALSE.

```c
CF_NODISCARD CF_API cf_bool cfi_docedit_bare(const cf_codec* codec, const cf_doc_editor* ed, const cf_blob* in, const cf_doc_change* ch, size_t count, const cf_allocator* alloc, char** out, size_t* n, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_docedit_bare` (lib/serialize/src/docedit.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/docedit.c#L1212).

cfi_docedit, and every comment cut out of the result (CF_COMMENTS_DROP), which
is held against the document before the cut: nothing but comments is gone.
Guarantee: strong. As cfi_docedit.

## cf_doctor.h

cf_doctor.h - ConfigForge Doctor's rules, as a library.

The `doctor` program is this library with a command line around it.
A program can run the same rules on itself - at startup, before it
serves, a service can refuse a production configuration whose
password came from the command line - and a test can assert that a
configuration has no findings, without starting a process or writing
a report to disk.

    cf_doctor* d = cf_doctor_new();
    cf_doctor_lint(d, cfg, "production", &err);
    for (i = 0; i &lt; cf_doctor_count(d); ++i) {
        const cf_finding* f = cf_doctor_finding(d, i);
        fprintf(stderr, "%s %s %s: %s\n", f->rule, f->level, f->key, f->message);
    }
    cf_doctor_free(d);

Doctor reads provenance reports and never resolves configuration
itself (Doctor.md): linting a cf_config writes its report in memory
and reads that, so the rules see exactly what `doctor lint` sees.
Findings accumulate across calls on one context until it is freed;
a context is used by one thread at a time.

A separate library, libconfigforge_doctor, static, and not part of
the configuration library: a device that reads configuration does not
carry the rules that audit it.

```c
CF_DOCTOR_API cf_doctor* cf_doctor_new(void);
CF_DOCTOR_API void cf_doctor_free(cf_doctor* d);
```

Implementation: [`cf_doctor_new` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2714), [`cf_doctor_free` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2724).

A context, or NULL when there is no memory for one.

```c
CF_DOCTOR_API cf_bool cf_doctor_accept(cf_doctor* d, const char* rule, const char* key);
CF_DOCTOR_API cf_bool cf_doctor_baseline(cf_doctor* d, const char* path, cf_error* err);
```

Implementation: [`cf_doctor_accept` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2804), [`cf_doctor_baseline` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2816).

A finding already accepted - "CFD001", "server.port" - so it is
counted and not reported. cf_doctor_baseline reads them from a file,
one per line, as `doctor --baseline` does; a missing file is an empty
baseline.

```c
CF_DOCTOR_API cf_bool cf_doctor_severity(cf_doctor* d, const char* rule, const char* level, const char* profile, cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_severity_file(cf_doctor* d, const char* path, cf_error* err);
```

Implementation: [`cf_doctor_severity` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2824), [`cf_doctor_severity_file` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2847).

Where a project disagrees with a rule's default: `level` is "error",
"warning", "info" or "off", for every profile or only `profile`.
cf_doctor_severity_file reads a `doctor --severity` file. Neither
takes effect for findings already recorded.

```c
CF_DOCTOR_API cf_bool cf_doctor_lint(cf_doctor* d, const cf_config* c, const char* profile, cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_lint_report(cf_doctor* d, const char* json, size_t n, const char* name, cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_lint_file(cf_doctor* d, const char* path, cf_error* err);
```

Implementation: [`cf_doctor_lint` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2925), [`cf_doctor_lint_report` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2894), [`cf_doctor_lint_file` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2910).

Lint one configuration. A cf_config is reported in memory, with every
value, so the type and range rules can run; `profile` is the one the
report states, which some severities depend on, and may be NULL. A
report - text, or a file - is linted as `doctor lint` lints it, with
the profile it carries. False with `err` set when the input cannot be
read; true otherwise, whatever was found.

```c
CF_DOCTOR_API cf_bool cf_doctor_only_changed_file(cf_doctor* d, const char* path, cf_error* err);
CF_DOCTOR_API size_t cf_doctor_unchanged_count(const cf_doctor* d);
```

Implementation: [`cf_doctor_only_changed_file` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2762), [`cf_doctor_unchanged_count` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2788).

`doctor lint --base B --only-changed`: from now on a lint reports only
what a change touched - the keys whose candidates differ from the
report in `path`, or that only one of the two has, and the sources
those came from - so a large configuration can adopt Doctor one change
at a time. The rest are counted (cf_doctor_unchanged_count), not
recorded. A later call replaces the base. (1.2)

```c
CF_DOCTOR_API cf_bool cf_doctor_contract_file(cf_doctor* d, const char* path, cf_error* err);
```

Implementation: [`cf_doctor_contract_file` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2739).

`doctor lint --schema F`: from now on every report is held to the contract in
`path` too, a JSON Schema as cf_schema_write and `configforge gen schema` write
it. CFD012 then says which required keys and which with a default a report
lacks, which of its keys the contract has no name for, and which the contract
has and the program that wrote the report does not define; a comparison of two
says of a key that one lacks whether the contract has it. No value is checked:
the program did, and CFD006 has what it refused. A later call replaces the
contract. False with `err` set when the file is none. (2.8)

```c
CF_DOCTOR_API void cf_doctor_redact_all(cf_doctor* d, cf_bool on);
```

Implementation: [`cf_doctor_redact_all` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2792).

From now on, nothing this context reports shows the value of any
key, as if each were sensitive: a finding says that a value
changed, was refused or came from somewhere, not what it is.
Comparisons still use the values a full report carries. For
output that goes where the configuration should not, such as a
pull-request comment.

```c
CF_DOCTOR_API void cf_doctor_drift_by_source(cf_doctor* d, cf_bool on);
```

Implementation: [`cf_doctor_drift_by_source` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2798).

Compare and show the kind of source of each value in drift findings.
Guarantee: nothrow. A null context is allowed.

```c
CF_DOCTOR_API cf_bool cf_doctor_diff(cf_doctor* d, const cf_config* a, const cf_config* b, cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_diff_report(cf_doctor* d, const char* a, size_t an, const char* aname, const char* b, size_t bn, const char* bname, cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_diff_files(cf_doctor* d, const char* a, const char* b, cf_error* err);
```

Implementation: [`cf_doctor_diff` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2979), [`cf_doctor_diff_report` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2941), [`cf_doctor_diff_files` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2961).

Compare two: what one has and the other lacks, values from sources
of different kinds, overrides in one and not the other, and every
value that differs - `doctor diff`.

```c
CF_DOCTOR_API cf_bool cf_doctor_history_files(cf_doctor* d, const char* const* paths, size_t n, const char* key, cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_blame_files(cf_doctor* d, const char* const* paths, size_t n, const char* key, cf_error* err);
```

Implementation: [`cf_doctor_history_files` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3053), [`cf_doctor_blame_files` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3073).

A sequence of reports, oldest first - one service's report from each
deployment - in the order given; a report's own date is not trusted
to order it. cf_doctor_history_files adds an info finding, rule
"HISTORY", for each change from one report to the next: a key added
or removed, now set or no longer set, a value that changed, a value
that came from another source, and a step that cannot be settled
because one report has only a digest the other cannot match. `key`
limits it to one key, NULL for every key. cf_doctor_blame_files adds
one, rule "BLAME": the report since which `key` has been as the last
report has it, and what changed there, placed where that report says
the value was set. Neither puts a value in a message.
False with `err` set, and nothing found, when a report cannot be
read, `key` is in none of them, or there is no memory to record the
result.

```c
CF_DOCTOR_API cf_bool cf_doctor_drift_files(cf_doctor* d, const char* const* paths, size_t n, const char* key, cf_error* err);
```

Implementation: [`cf_doctor_drift_files` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3311).

A set of reports, in no order - one host's report each (1.9.0). For
each key on which they do not all agree, cf_doctor_drift_files adds a
warning finding, rule "DRIFT", whose message groups the reports by
what they hold: the values, or only "value 1", "value 2" for a secret
or under cf_doctor_redact_all, and "absent from" the reports that lack
the key. A set whose reports cannot all be compared for a key, a digest
on one side and none of its kind on the other, gets an info finding,
rule "CFD020", for that key instead. The source of a value is not
compared. `key` limits it to one key, NULL for every key. False with
`err` set, and nothing found, when a report cannot be read, there are
fewer than two reports or more than 1024, `key` is in none of them, or
there is no memory to record the result.

```c
CF_DOCTOR_API void cf_doctor_drift_min_reports(cf_doctor* d, size_t n);
```

Implementation: [`cf_doctor_drift_min_reports` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3209).

CFD023, a key that no program of a set reads, needs this many reports of it: 0 is
the default, 3. (2.18)
Guarantee: nothrow.

```c
CF_DOCTOR_API const char* cf_doctor_note(const cf_doctor* d);
```

Implementation: [`cf_doctor_note` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3215).

Why the last cf_doctor_drift_files left CFD023 undecided, or NULL. (2.18)
Guarantee: nothrow.

```c
CF_DOCTOR_API size_t cf_doctor_count(const cf_doctor* d);
CF_DOCTOR_API const cf_finding* cf_doctor_finding(cf_doctor* d, size_t i);
```

Implementation: [`cf_doctor_count` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3219), [`cf_doctor_finding` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3223).

The findings so far, in the order they were found.

```c
CF_DOCTOR_API size_t cf_doctor_count_at(const cf_doctor* d, const char* level);
```

Implementation: [`cf_doctor_count_at` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3238).

How many at a level - "error", "warning", "info" - or "accepted", for
the ones the baseline accepted.

```c
CF_DOCTOR_API int cf_doctor_level_rank(const char* level);
```

Implementation: [`cf_doctor_level_rank` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L794).

A level as a threshold: 3 for "error", 2 "warning", 1 "info", 0 "off" and "never",
-1 for a word that is no level. (2.18)
Guarantee: nothrow.

```c
CF_DOCTOR_API cf_bool cf_doctor_place(const char* at, size_t* len, long* line, long* column);
```

Implementation: [`cf_doctor_place` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L562).

Where a finding's or a value's `at` points: the length of its origin in `*len`, and
the line and column, 0 for none. "app.ini:14:3" is app.ini, 14 and 3; "argv[3]" is
argv and 3. False for an origin with no position in it; `column` may be NULL. (2.18)
Guarantee: nothrow.

```c
CF_DOCTOR_API size_t cf_doctor_stale_count(const cf_doctor* d);
CF_DOCTOR_API cf_bool cf_doctor_stale(const cf_doctor* d, size_t i, const char** rule, const char** key);
```

Implementation: [`cf_doctor_stale_count` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3257), [`cf_doctor_stale` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3271).

Baseline entries that matched nothing: a fix worth noticing, or a
rule that quietly stopped working.

### Reading a report (2.18)

What `doctor dump` and `doctor explain` show, for a program that shows it its own
way. Every text is the report's and lives until the report is closed. A sensitive
key's value is never among them, nor any value under cf_doctor_redact_all.

```c
CF_DOCTOR_API cf_doctor_report* cf_doctor_report_open(cf_doctor* d, const char* path, cf_error* err);
```

Implementation: [`cf_doctor_report_open` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3105).

The report in `path`, whose findings go to `d`; `path` is kept and not copied, and
`d` outlives the report. NULL with `err` set for a file that is none.
Guarantee: strong.

```c
CF_DOCTOR_API void cf_doctor_report_close(cf_doctor_report* r);
```

Implementation: [`cf_doctor_report_close` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3124).

Guarantee: nothrow.

```c
CF_DOCTOR_API cf_bool cf_doctor_report_lint(const cf_doctor_report* r);
CF_DOCTOR_API cf_bool cf_doctor_report_diff(const cf_doctor_report* a, const cf_doctor_report* b);
```

Implementation: [`cf_doctor_report_lint` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3131), [`cf_doctor_report_diff` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3139).

cf_doctor_lint_file and cf_doctor_diff_files of reports that are open. False for a
NULL report.
Guarantee: basic.

```c
CF_DOCTOR_API cf_bool cf_doctor_report_about(const cf_doctor_report* r, cf_doctor_about*        out);
CF_DOCTOR_API cf_bool cf_doctor_report_key(const cf_doctor_report* r, size_t i, cf_doctor_key* out);
CF_DOCTOR_API cf_bool cf_doctor_report_find(const cf_doctor_report* r, const char* key, size_t n, cf_doctor_key* out);
CF_DOCTOR_API cf_bool cf_doctor_report_value(const cf_doctor_report* r, const cf_doctor_key* k, size_t j, cf_doctor_value* out);
```

Implementation: [`cf_doctor_report_about` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3147), [`cf_doctor_report_key` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3160), [`cf_doctor_report_find` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3176), [`cf_doctor_report_value` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3184).

What it says of itself; its i-th key; the key of that name; and a key's j-th value,
the one that ranks highest first. False, and `*out` as it was, for a NULL argument
and for what is not there.
Guarantee: nothrow.

### Doctor as the gate a reload passes through

The preflight a service runs at startup, run again on every snapshot
cf_live is about to hand out, so an edit an hour later is refused as
the same mistake would have been at startup - before a reader sees
it, with the running configuration left serving:

    static cf_doctor_gate gate = CF_DOCTOR_GATE_INIT;
    cf_live_options       o    = CF_LIVE_OPTIONS_INIT;
    gate.profile = "production";
    o.mode       = CF_LIVE_AUTO;
    o.build      = build;      o.build_user = &app;
    o.check      = cf_doctor_live_check;
    o.check_user = &gate;
    cf_live* live = cf_live_open_with(&o, &err);

```c
CF_DOCTOR_API cf_bool cf_doctor_live_check(void* user, const cf_config* running, const cf_config* next, cf_error* err);
```

Implementation: [`cf_doctor_live_check` (doctor/src/gate.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/gate.c#L35).

A cf_live_check_fn: `user` is a cf_doctor_gate, or NULL for the
defaults. Refuses `next` when a finding reaches `fail_on`, the first
such finding in `err` - "CFD007 error db.password: ..." with where it
was set as the error's source. A gate that did not start from
CF_DOCTOR_GATE_INIT - its size is below 1.0's - refuses every
snapshot, saying so.

```c
CF_DOCTOR_API size_t cf_doctor_rule_count(void);
CF_DOCTOR_API const char* cf_doctor_rule_id(size_t i);
CF_DOCTOR_API const char* cf_doctor_rule_text(const char* id);
```

Implementation: [`cf_doctor_rule_count` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3292), [`cf_doctor_rule_id` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3296), [`cf_doctor_rule_text` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L3300).

The rule catalogue (Doctor.md): each rule's id and what it finds.

```c
CF_DOCTOR_API const char* cf_doctor_predicted_rule(size_t i);
```

Implementation: [`cf_doctor_predicted_rule` (doctor/src/engine.c)](https://github.com/develooper1994/configforge/blob/main/doctor/src/engine.c#L2133).

The i-th rule that a predicted report turns off, since nothing was observed, or
NULL after the last. (2.18)
Guarantee: nothrow.

## cf_dom.h

cf_dom.h - a document read once into a tree and walked many times
(M-14, D-179).

A reader of the serialization layer gives events (cf_doc_sink); a tree
keeps them: one node for each table, array and value, with its name and
its place, in document order. A table keeps two members of one name, as
XML and an INI file with a section given twice have them: this is a
document, not a configuration, which would keep the later one. The tree
is read-only (editing a file is cf_edit's, which keeps its layout) and
is written back through any encoder as the same events, in the order
TOML and INI need them (cf_dom_write).

Every node, name and text is in one arena the tree owns, taken from the
allocator given to cf_dom_read; cf_dom_free zeroes it and gives it back.
The tree is read whole and is refused whole: what a reader refuses is
refused here with the reader's own words, and no partial tree is
returned.

Compiled out by CF_WITH_DOM (off in the minimal profile): cf_dom_read and
cf_dom_write then refuse with CF_E_CAPABILITY and name the option.

```c
CF_NODISCARD CF_API cf_dom* cf_dom_read(const cf_codec* c, const cf_blob* in, const cf_allocator* alloc, cf_error* err);
```

Implementation: [`cf_dom_read` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L1147).

The document `in` read through `c` into a tree in an arena from `alloc`
(NULL: cf_default_allocator()). NULL with `err` set when the codec
refuses the bytes, in the words cf_codec_decode gives them, or when the
allocator has no room (CF_E_MEMORY); nothing is left allocated then.
Guarantee: strong. NULL and nothing allocated on failure; `in` is not
changed.

```c
CF_NODISCARD CF_API cf_dom* cf_dom_read_within(const cf_codec* c, const cf_blob* in, size_t              max_depth, const cf_allocator* alloc, cf_error*           err);
```

Implementation: [`cf_dom_read_within` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L336).

cf_dom_read of a document of at most `max_depth` levels, itself the first;
0 is the build's CF_MAX_DEPTH, and a larger number raises it up to
CF_DEPTH_CEILING (D-331). A
deeper one is refused with CF_REASON_DEPTH. (2.15, D-330)
Guarantee: strong. As cf_dom_read.

```c
CF_API void cf_dom_free(cf_dom* dom);
```

Implementation: [`cf_dom_free` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L398).

The tree's arena zeroed and given back. NULL does nothing.
Guarantee: nothrow.

```c
CF_API const cf_dom_node* cf_dom_root(const cf_dom* dom);
```

Implementation: [`cf_dom_root` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L404).

The document's table: the one node with no parent and no name. NULL for
NULL.
Guarantee: nothrow.

```c
CF_API cf_dom_node_kind cf_dom_kind(const cf_dom_node* n);
```

Implementation: [`cf_dom_kind` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L408).

What `n` is. CF_DOM_SCALAR for NULL.
Guarantee: nothrow.

```c
CF_API const char* cf_dom_name(const cf_dom_node* n, size_t* len);
```

Implementation: [`cf_dom_name` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L412).

The member's name and its length in *n, which may be NULL. NULL and 0
for the root and for an element of an array, whose place is its name.
The name is NUL-terminated as well and lives as long as the tree.
Guarantee: nothrow.

```c
CF_API const cf_dom_node* cf_dom_first(const cf_dom_node* n);
```

Implementation: [`cf_dom_first` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L419).

The first member of a table or element of an array, and the one after
`n` in its table or array; NULL past the last, for a value and for
NULL.
Guarantee: nothrow.

```c
CF_API const cf_dom_node* cf_dom_next(const cf_dom_node* n);
```

Implementation: [`cf_dom_next` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L423).

Guarantee: nothrow.

```c
CF_API const cf_dom_node* cf_dom_find(const cf_dom_node* table, const char* name, size_t n);
```

Implementation: [`cf_dom_find` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L427).

The first member of `table` called `name` (n bytes): a table may hold
several of one name, and cf_dom_next walks to the others. NULL when
none is, when `table` is not a table, and for NULL. Linear in the
table's members.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_dom_value(const cf_dom_node* n, cf_value* v);
```

Implementation: [`cf_dom_value` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L441).

A value's value in *v: a text points into the tree, NUL-terminated as
well. CF_FALSE, *v untouched, for a table, an array and NULL.
Guarantee: strong. *v is written only on success.

```c
CF_API cf_loc cf_dom_at(const cf_dom_node* n);
```

Implementation: [`cf_dom_at` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L449).

Where a value was in its document: the reader's place, its file name
copied into the tree. A table, an array and NULL have none: a zeroed
cf_loc (no reader gives a place for opening one).
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_dom_write(const cf_dom* dom, const cf_codec* c, cf_sink* out, cf_error* err);
```

Implementation: [`cf_dom_write` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L1152).

The tree through `c`'s encoder into `out`, the events in the tree's
order: the bytes are those the encoder writes when the decoder's events
go to it directly. For the codecs named "toml" and "ini", whose headers
cover what follows them, a table's values and arrays go before its
tables where a header would take them (TOML: at the top; INI: in every
table), and TOML gets the tables of one name
as one and refuses a value or an array whose name came before; for "xml" a
table's "#text" goes first and its "xmlns" and "xmlns:p" next, and a name
given twice is refused, for its reader would have a list. `out`
counts what would have been written past its
room, as cf_sink does, so a call with no room measures. CF_FALSE with
`err` set when `c` does not write (CF_E_CAPABILITY) or its encoder
refuses an event (CF_E_SOURCE): `out` may then hold part of the
document.
Guarantee: basic. The tree is not changed; `out` may hold a part.

```c
CF_NODISCARD CF_API cf_bool cf_dom_write_within(const cf_dom* dom, const cf_codec* c, size_t max_depth, cf_sink* out, cf_error* err);
```

Implementation: [`cf_dom_write_within` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L1001).

cf_dom_write of at most `max_depth` levels, the document the first: 0 is the
build's CF_MAX_DEPTH, which is the readers' too; a larger number raises it up
to CF_DEPTH_CEILING (D-331), and 0 writes a tree as deep as it was read. A
deeper tree is refused with CF_REASON_DEPTH. (2.15, D-330)
Guarantee: basic. As cf_dom_write.

```c
CF_NODISCARD CF_API cf_bool cf_dom_textual(const cf_dom_node* n);
```

Implementation: [`cf_dom_textual` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L461).

Whether a text may stand for something else, as its reader says: the format has no
types, or the document has this one without quotes, as YAML's `8080` and TOML's
dates are. CF_FALSE for a quoted text, a table, an array and NULL. (2.18)
Guarantee: strong. Reads the node and changes nothing.

```c
CF_API void cfi_dom_path(const cf_dom_node* n, char* to, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_dom_path` (lib/serialize/src/dom.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/dom.c#L476).

Where `n` is in its document, "a.b[2].c", cut to `cap` bytes with the
terminator; "" for the document itself.

## cf_edit.h

cf_edit.h - creating, changing and deleting settings, as one change.

Reading is the snapshot's (cf_get_*, explain). Writing goes to a
source that can be written - a store (cf_builder_store) the program
granted with cf_builder_writable - and an edit gathers a change to it
before anything is written:

    cf_edit* e = cf_edit_begin(cfg, "store", &err);
    cf_edit_set_int(e, "pool.size", 32);
    cf_edit_set_text(e, "log.level", "debug");
    cf_edit_unset(e, "feature.beta");            -- the next source down supplies it
    if (!cf_edit_commit(e, "admin, 2026-10-30: incident 42", &err)) { ... }

Commit holds the whole change to the contract - the types, ranges and
spellings, and each key's policy (D-33) - and writes it in one
transaction, its note beside every value, or writes nothing and says
why. The snapshot does not change: rebuild, or under cf_live call
cf_live_commit, which commits and reloads in one step.

An edit is used by one thread. Its strings are copied, so the caller's
may go as soon as each call returns.

```c
CF_NODISCARD CF_API cf_edit* cf_edit_begin(struct cf_config* c, const char* target, cf_error* err);
```

Implementation: [`cf_edit_begin` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L38).

A change to `target`, a source of `c` by name. The edit keeps its own
reference to `c`. NULL, with `err` saying why, when `c` or `target`
is NULL or there is no memory - an edit allocates from the allocator the
configuration was built with, and from the default one for a
configuration built in a fixed buffer, which has none. Whether the
source exists, can be written and may be, is asked at commit with the
rest, so every refusal comes from one place.
Guarantee: strong. The checks come before anything is made: on NULL, `c` is
untouched and no edit exists; on success `c` gains one reference, which
commit or abort gives back.

```c
CF_NODISCARD CF_API cf_bool cf_edit_set_text(cf_edit* e, const char* key, const char* value);
CF_NODISCARD CF_API cf_bool cf_edit_set_int(cf_edit* e, const char* key, cf_i64 value);
CF_NODISCARD CF_API cf_bool cf_edit_set_bool(cf_edit* e, const char* key, cf_bool value);
CF_NODISCARD CF_API cf_bool cf_edit_set_real(cf_edit* e, const char* key, double value);
```

Implementation: [`cf_edit_set_text` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L130), [`cf_edit_set_int` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L150), [`cf_edit_set_bool` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L160), [`cf_edit_set_real` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L171).

Set a key: as text, which the contract types as it types a file's, or
already typed. A key set twice keeps the second. False for no memory
or a key that is not one, which commit then reports.
Guarantee: basic. The edit stays valid: the first refusal is held for commit, the
keys set before it stay set, and cf_edit_abort drops it. The target is not read
or written until commit.

```c
CF_NODISCARD CF_API cf_bool cf_edit_unset(cf_edit* e, const char* key);
```

Implementation: [`cf_edit_unset` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L182).

Delete a key from the target, so that the next source down - a file,
the defaults - supplies it again.
Guarantee: basic. As cf_edit_set_text.

```c
CF_NODISCARD CF_API cf_bool cf_edit_changes(cf_edit* e, size_t from);
```

Implementation: [`cf_edit_changes` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L934).

Only what changes (2.9, D-297): of what was set and unset since the edit had `from`
keys (cf_edit_count, 0 for all), whatever the configuration already says goes out
of the edit again. A program can then set every key that it has - of a window with
settings, of a struct - and write the few that the user touched; the others keep
the source they have. With its length, "ports.count", set, the elements of a list
are those that were set, and the ones it had beyond them are unset: in the source
that has the list, with each element at its place, only what changed is written, and
else the whole list, what a file has as "${...}" as that and not as its value.
A member of an element that was not set is one that the program does not know: it
stays, and goes with its element. A key that the edit had already counts too when it
was set again, and what the edit had under a table unset or behind a list's length
goes as the configuration's does: the struct written last is what is written.
CF_E_CAPABILITY where nothing says with which. A
key unset stands for all that is under it, but for what was set there: "site" unset
and "site.blog.root" set leaves the site "blog".
Guarantee: basic. As cf_edit_set_text.

```c
CF_API size_t cf_edit_count(const cf_edit* e);
```

Implementation: [`cf_edit_count` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L980).

How many keys the edit changes.
Guarantee: nothrow. 0 for a NULL edit.

```c
CF_NODISCARD CF_API cf_bool cf_edit_commit(cf_edit* e, const char* note, cf_error* err);
```

Implementation: [`cf_edit_commit` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L992).

Check and write the whole change, `note` (who, when, why) beside each
value. Consumes the edit either way.
Guarantee: strong. Nothing is written until the whole document is made; a
failure leaves the target as it was and the error is the first refusal, or
the check's. A NULL edit fails with `err` set.

```c
CF_API const struct cf_config* cfi_edit_config(const cf_edit* e);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_edit_config` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L192).

The configuration that the edit was begun from.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cfi_edit_refuse(cf_edit* e, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_edit_refuse` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L196).

The edit refused with `err`, which commit then reports; CF_FALSE. One that was
refused before keeps its error, and `err` is that one.
Guarantee: nothrow.

```c
CF_API void cf_edit_abort(cf_edit* e);
```

Implementation: [`cf_edit_abort` (lib/config/src/core/edit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/edit.c#L984).

Drop the edit; nothing is written.
Guarantee: nothrow. A NULL edit is accepted; the edit is consumed.

## cf_emit.h

cf_emit.h - writing a configuration out.

Restricted, on purpose, to a file ConfigForge owns and rewrites in
full. Editing a hand-written file in place means preserving its
comments, its ordering and its whitespace: the parser would have to
keep a concrete syntax tree that every codec then maintains, and
getting it slightly wrong silently destroys something a person wrote.

What "save settings" actually needs is an overrides file, which is
what git config, systemd drop-ins and sudoers.d all are.

```c
CF_API size_t cf_emit(const struct cf_config* c, const char* format, cf_emit_what what, int rank, char* buf, size_t cap, cf_error* err);
```

Implementation: [`cf_emit` (lib/config/src/bridge/emit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/emit.c#L444).

Measure-or-write, like everything else that renders: with a NULL
buffer nothing is stored and the length still accumulates.
`rank` is read only for CF_EMIT_FROM_RANK.
Refuses rather than truncates: a format with no array syntax meeting
an array it would have to write is an error before anything is
written, not a surprise halfway through a file. An array that `what`
leaves out is not one it would have to write.
A configuration nested deeper than CF_MAX_DEPTH (cf_build_options.h), or
than the number its builder was given (cf_builder_document_write_depth),
is refused as CF_E_KEY: a file past that could not be read back.
A selected key that is both a value and a container is also CF_E_KEY.
Literal ${ in a text value is written as $${ so construction from
the emitted file preserves it, rather than expanding it again.
The lower-level cf_doc_emit does not interpret or escape references.
Whatever the reason, a refusal returns 0 with `err` set, and a buffer
that was given holds an empty string - not the front of a document
that the walk had written before it came to the reason.
Guarantee: strong. The configuration is untouched; a refusal returns 0 with
`err` set and an empty `buf`, and the size needed is returned otherwise.

```c
CF_NODISCARD CF_API cf_bool cf_emit_file(const struct cf_config* c, const char* path, const char* format, cf_emit_what what, int rank, const cf_file_options* o, cf_error* err);
```

Implementation: [`cf_emit_file` (lib/config/src/bridge/emit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/emit.c#L614).

cf_emit, then cf_file_replace: `path` holds the whole document or keeps its
old bytes. `format` NULL: cf_format_of_path(path), and a name it cannot tell
is CF_E_CAPABILITY. `o` NULL: the defaults of cf_file_replace (CF_SYNC_COMMIT,
one sync a save). A refusal of cf_emit keeps its own message and writes
nothing; a failed write is cf_file_replace's `cannot write '%s': &lt;reason>`.
With CF_WITH_COMPRESS a path whose last extension is gzip's or zstd's
(`app.toml.gz`) is written packed, its format told by the name without it
(D-201); a method this build left out is refused.
A document with the value of a CF_SENSITIVE key makes a new file with mode 0600,
whatever the umask; one that is there keeps its mode (POSIX).
Returns CF_TRUE when the file holds the document.
Guarantee: strong. A failure leaves `path` as it was and `c` untouched; it
returns CF_FALSE with `err` set.

```c
CF_NODISCARD CF_API cf_bool cf_write_new_file(const struct cf_config* c, const char* path, const char* format, cf_error* err);
```

Implementation: [`cf_write_new_file` (lib/config/src/bridge/emit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/emit.c#L620).

As cf_write_file, but atomically refuses to replace any existing entry.
When the filesystem cannot publish without replacement, fail rather
than fall back to an overwriting save.
Guarantee: basic. An existing entry is never replaced; a post-publication
sync failure may leave the new file in place.

```c
CF_API size_t cfi_emit_keyspace(const cf_keyspace* ks, const cf_codec* codec, const char* const* drop, size_t ndrop, char* buf, size_t cap, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_emit_keyspace` (lib/config/src/bridge/emit.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/emit.c#L483).

cf_emit over a key space of one's own: every key it selects (CF_EMIT_ALL),
no definitions, and the `ndrop` keys of `drop`, which are in strcmp order,
left out, through `codec`. What an overrides file writes (F-2a): the
file's document with the change applied. The texts are written as the key
space holds them, a document's own: a reference is kept and nothing is
doubled, so a caller adding a value of its own writes each "${" in it as
"$${" first. The same refusals as cf_emit, `codec`'s name in them.
Guarantee: strong, as cf_emit's.

## cf_encoding.h

cf_encoding.h - another encoding, read only by name (D-108).

Every text inside the library is UTF-8. A file in another encoding is
read when the program names the encoding: a CF_ENCODING_* value in the
flags of its source, or its name in the tools and the bindings. The
bytes are recoded to UTF-8 as they are read. A byte-order mark is a
declaration, not a guess: UTF-16's, in either order, makes the file
UTF-16.

Public, so that the serialization library's own program reaches it as
the configuration library does.

```c
CF_NODISCARD CF_API cf_bool cf_encoding_by_name(const char* name, unsigned* flags);
```

Implementation: [`cf_encoding_by_name` (lib/text/src/encoding.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/encoding.c#L137).

CF_TRUE and *flags the encoding's value for one of: "utf-8",
"iso-8859-1" or "latin1", "windows-1252" or "cp1252",
"windows-1254" or "cp1254", "iso-8859-9" or "latin5",
"utf-16le", "utf-16be"; ASCII case ignored. CF_FALSE otherwise.
Guarantee: strong. `flags` is written only when the name is known.

```c
CF_API const char* cf_encoding_name(unsigned flags);
```

Implementation: [`cf_encoding_name` (lib/text/src/encoding.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/encoding.c#L152).

The canonical name ("windows-1254") of the encoding in `flags`,
or NULL for a value above CF_ENCODING_LAST.
Guarantee: nothrow. NULL for a value above CF_ENCODING_LAST.

```c
CF_API size_t cf_encoding_recode(unsigned from, const char* in, size_t n, char* out, size_t cap, size_t* bad);
```

Implementation: [`cf_encoding_recode` (lib/text/src/encoding.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/encoding.c#L246).

Recodes n bytes of `from` (any value but CF_ENCODING_UTF8) into
UTF-8 at out, which holds cap bytes. Returns the bytes written, or
(size_t)-1 with *bad the offset of the first byte of what has no
character: Windows-1252's 0x81, 0x8D, 0x8F, 0x90, 0x9D;
Windows-1254's those and 0x8E, 0x9E; an unpaired UTF-16
surrogate; a last half code unit. Enough room: 3 * n for the
single-byte encodings (0x80 to 0x9F of the Windows pages are
mostly U+20xx, three bytes), 3 * (n / 2) for UTF-16. With less
room it returns (size_t)-1 with *bad == n, an offset no byte has,
having written nothing past cap.
Guarantee: strong. Only `out` and `*bad` are written; `out` is unspecified after a
failure, and nothing is written past `cap`.

```c
CF_NODISCARD CF_API cf_bool cf_encoding_mark(const char* p, size_t n, unsigned* enc, size_t* skip);
```

Implementation: [`cf_encoding_mark` (lib/text/src/encoding.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/encoding.c#L115).

What the byte-order mark at the start of the n bytes at p says: *enc is
CF_ENCODING_UTF16LE or CF_ENCODING_UTF16BE and *skip the mark's 2 bytes, or
CF_ENCODING_UTF8 and 0 for anything else, UTF-8's own mark with it. CF_FALSE for
the mark of UTF-32, which the library does not read. (2.18)
Guarantee: strong. Only `enc` and `skip` are written, and on CF_FALSE they say
CF_ENCODING_UTF8 and 0.

```c
CF_NODISCARD CF_API cf_bool cf_encoding_check(const char* origin, const char* p, size_t n, cf_error* err);
```

Implementation: [`cf_encoding_check` (lib/text/src/encoding.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/encoding.c#L351).

CF_TRUE when the n bytes at p are UTF-8. Otherwise CF_FALSE, and
err set (CF_E_SOURCE) to
"&lt;origin>:&lt;line>:&lt;column>: byte 0x&lt;XX> is not valid UTF-8&lt;hint>",
the place of the first byte that is not, counted as every reader
counts (lines by LF, columns in bytes from 1). The hint, when the bytes
that are not part of a valid sequence look like another encoding and
the input has no multi-byte UTF-8 of its own, says which and how to
read it so: "; it may be windows-1254 (Turkish): read it with
CF_ENCODING_WINDOWS_1254, or the encoding windows-1254 in the tools".
It never changes a value. A NULL origin is "input". (D-108)
Guarantee: strong. The input is never changed; on a refusal only `err` is written.

## cf_entry.h

cf_entry.h - flat entry producers, and how a source spells a key.

Sources divide by what they have to do with the bytes.

  flat        env, command line, .env files, a registry
              already key-and-value; the work is lexing and naming
  hierarchical  JSON, TOML, XML, INI
              a document; the work is parsing, and the flattener
              turns the events into keys
  direct      memory pairs, defaults, a replayed report
              no bytes to read at all

The middle group already had a seam: a parser is an event producer
and never touches a key space. The first group did not, and each of
its sources reached into the key space itself. That made every lexer
need an arena and a key space to be tested at all, and it put the
decision "what does a candidate look like" in three files.

A lexer now produces entries into a sink. Recording them into a key
space is one implementation of that sink; a test's implementation is
an array.

### Key mapping

Each flat source spells a key its own way, and the spelling is a
separate concern from the lexing. Keeping them apart is what makes
the direction that matters possible: given a definition, a source
can be asked what *it* would call that key, which is how the
environment gains its natural single-underscore spelling once a
contract exists.

```c
CF_API void cf_keymap_init(cf_keymap* m, cf_keymap_kind kind, const char* prefix);
```

Implementation: [`cf_keymap_init` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L205).

Guarantee: nothrow. A NULL map is ignored.

```c
CF_API size_t cf_keymap_to_key(const cf_keymap* m, const char* raw, size_t n, char* out, size_t cap);
```

Implementation: [`cf_keymap_to_key` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L240).

Source spelling to canonical. Returns the length written, or 0 when
the name does not belong to this source or does not derive a valid
key. Skipped rather than repaired: PATH and HOME land here.
Guarantee: nothrow. 0 for a NULL argument, a name that does not belong or derives
no valid key, or a `cap` too small; `out` is the caller's.

```c
CF_API size_t cf_keymap_from_key(const cf_keymap* m, const char* key, size_t n, cf_bool escaped, char* out, size_t cap);
```

Implementation: [`cf_keymap_from_key` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L282).

Canonical to source spelling. `escaped` selects between the form the
mapping can read back unaided and the natural one a person writes:

  server.tls_min_version
    escaped -> MYAPP_SERVER__TLS_MIN_VERSION   enumerable
    natural -> MYAPP_SERVER_TLS_MIN_VERSION    ambiguous alone,
                                               unambiguous with a
                                               definition to match
Both are accepted when a contract exists, which is the whole gain:
the escape is what enumeration needs, and nobody has to type it.
Guarantee: nothrow. 0 for a NULL argument or a `cap` too small; `out` is the
caller's.

### Entry sink

```c
CF_NODISCARD CF_API cf_bool cf_keysink_init(cf_keysink* k, cf_keyspace* ks, int rank);
```

Implementation: [`cf_keysink_init` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L355).

Guarantee: strong. A NULL sink or key space fails with the key space as it was.

```c
CF_API const cf_entry_sink* cf_keysink_of(cf_keysink* k);
```

Implementation: [`cf_keysink_of` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L369).

Guarantee: nothrow. NULL for a NULL sink.

```c
CF_NODISCARD CF_API cf_bool cf_listsink_init(cf_listsink* out, cf_keyspace* ks, int rank, const struct cf_defset* defs, cf_bool repeated);
```

Implementation: [`cf_listsink_init` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L166).

Guarantee: strong. A NULL `out` or key space fails with the key space as it was;
`out` is then empty.

```c
CF_API const cf_entry_sink* cf_listsink_of(cf_listsink* out);
```

Implementation: [`cf_listsink_of` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L183).

Guarantee: nothrow. NULL for a NULL sink.

```c
CF_NODISCARD CF_API cf_bool cf_listsink_finish(cf_listsink* out);
```

Implementation: [`cf_listsink_finish` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L187).

Guarantee: basic. The sink and the key space stay valid; the counts of some lists
may be recorded, so the caller drops them. False for a NULL sink or one that
already failed.

### Lexers

No arena, no key space, no source object. Everything these need is
an argument, which is what makes them testable against an array.

```c
CF_NODISCARD CF_API cf_bool cf_lex_env(char* const* environment, const cf_keymap* map, const cf_entry_sink* out, cf_error* err);
```

Implementation: [`cf_lex_env` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L379).

Entries that do not belong to this prefix, or do not derive a valid
key, are skipped. An environment is shared with every other program
on the machine, so refusing it would be refusing the machine.
Guarantee: basic. `err` is set and the sink stays valid; the entries read before
the failure stay recorded in it, so the caller drops what it records into.

```c
CF_API const char* cf_env_value(char* const* environment, const char* name, size_t* n);
```

Implementation: [`cf_env_value` (lib/config/src/sources/env.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/env.c#L100).

One variable's value, borrowed from the environment, and its length in
`n` (which may be NULL); NULL when it is not set - an empty value is
"" and set. The first of two with one name, as getenv takes it.
Guarantee: nothrow. NULL for a NULL environment or name, and for a variable that is
not set.

### Command line

--key=value        everywhere
  --key              true, when the key is a flag or undeclared
  --key value        when a declaration says the key takes one
  --no-key           false, when the key is a declared flag
  -k value           when a declaration names the alias
  -kvalue            the same
  -abc               -a -b -c, when each is the alias of one letter
  --                 stop

The forms below the first two need to know whether an option takes a
value, which is the one thing a command line cannot be parsed
correctly without. A parser that guesses eats positional arguments,
and getopt takes a spec for exactly this reason.

So the lexer asks. Tier 0 passes no spec and gets the two forms that
need no knowledge; Tier 1 passes one built from the definitions and
gets the rest. Same shape as the environment's two spellings: a
contract buys capability, and its absence buys predictability rather
than guesswork.

```c
CF_NODISCARD CF_API cf_bool cf_lex_cli(int argc, char* const* argv, const cf_keymap* map, const cf_cli_spec* spec, const cf_entry_sink* out, cf_error* err);
```

Implementation: [`cf_lex_cli` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L662).

`spec` may be NULL, which is Tier 0.

A malformed option is rejected rather than skipped. A command line
belongs to this program alone, so an unparsable option is the user's
typo, and ignoring it is how a misspelled flag becomes an hour of
confusion.

Guarantee: basic. `err` is set and the sink stays valid; the entries read before
the failure stay recorded in it, so the caller drops what it records into.

### Response files

myapp @args.txt --port=8080

One argument per line, `#` comments, blank lines skipped. Accepted
because the Windows command-line length limit is real and this is the
universal way around it.

Nothing runs this on its own: cf_app and cf_app_builder leave an
argument that starts with @ alone, and a program turns expansion on
with cf_builder_response_files (D-79).

Expansion is a separate pass rather than something the lexer does, so
the lexer keeps needing nothing but its arguments. Nesting is
refused: a response file that includes another is a command line
nobody can follow from the one they typed, and one that includes
itself is a loop.

```c
CF_NODISCARD CF_API cf_bool cf_cli_expand(int argc, char* const* argv, cf_arena* arena, int* out_argc, char*** out_argv, cf_error* err);
```

Implementation: [`cf_cli_expand` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L753).

Guarantee: basic. The arena stays valid and keeps the copies made so far until it
is released; `*out_argc` and `*out_argv` are then unspecified and `err` is set.

### The command line in UTF-8

The real portability problem with a command line is not syntax. On
Windows `main`'s argv arrives in the active ANSI code page, so a
value containing any non-ASCII character is wrong before any parser
sees it - and what the code page dropped cannot be converted back,
which is why the Windows path reads GetCommandLineW rather than
converting argv. Only for the process's own arguments, or the last of
them (a script's, without its interpreter): any other argv is returned
as it is, and has to be in UTF-8.

Identity everywhere else, so a caller writes the same two lines on
every platform and only one of them needed them.

```c
CF_API char* const* cf_cli_args(int argc, char* const* argv, cf_arena* arena, int* out_argc);
```

Implementation: [`cf_cli_args` (lib/config/src/sources/compat.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/compat.c#L28).

Guarantee: basic. The arena may keep the arguments converted so far until it is
released; when the command line cannot be converted the result is `argv` and
`*out_argc` is `argc`. `out_argc` must not be NULL.

### A .env file

# comment
  KEY=value
  export KEY=value        the shell convention, accepted and ignored
  KEY="quoted value"

The same shape as the environment, which is the point: a .env file is
an environment written down. It takes the same key mapping, so the
escape and the natural spelling behave identically in both.

```c
CF_NODISCARD CF_API cf_bool cf_lex_dotenv(const char* text, size_t n, const char* origin, const cf_keymap* map, const cf_entry_sink* out, cf_error* err);
```

Implementation: [`cf_lex_dotenv` (lib/config/src/sources/entry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/entry.c#L885).

Guarantee: basic. `err` is set and the sink stays valid; the entries read before
the failure stay recorded in it, so the caller drops what it records into.

## cf_error.h

cf_error.h - the error model.

Errors are concentrated at construction rather than spread across
every read. Once a configuration exists, reading is infallible for
any key with a default or a definition, so almost everything here is
a construction-time condition.

The error is a caller-supplied struct. Not a thread-local
last-error, because global error state contradicts a stated
principle; not an allocation, because the failure path has to work
in the fixed-capacity profile, which is exactly where allocation
fails.

### Keys

Canonical form is dotted, lowercase ASCII, and at most CF_KEY_MAX - 1
bytes: letters, digits, '_' and '-' in each segment, a ':' between two of
the first three, and a '#' before a segment's first (D-310), so that a key and its
terminator fit the buffers sized by the limit. Comparison is byte-wise and
case-sensitive: case-insensitive keys are Viper's most-reported defect, because they
silently collapse two distinct parameters. Derivation to MYAPP_SERVER_PORT and
--server-port belongs to the source that needs it, not here.

```c
CF_NODISCARD CF_API cf_bool cf_key_valid(const char* key, size_t len);
```

Implementation: [`cf_key_valid` (lib/base/src/key.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/key.c#L37).

Guarantee: strong. A pure check; CF_FALSE says the key is not canonical.
Thread: safe.
Signal: safe.
Alloc: none.

```c
CF_API void cf_error_clear(cf_error* e);
```

Implementation: [`cf_error_clear` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L255).

Empties `e`: code CF_OK, key, source, message, place and reason empty, and
frees a long text it owned. `size` is kept, so a cleared error can be
reused. NULL is ignored.
Guarantee: nothrow.

```c
CF_API void cf_error_copy(cf_error* dst, const cf_error* src);
```

Implementation: [`cf_error_copy` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L266).

What `src` says, copied into `dst`: 1.0's fields always, a later field
where dst->size covers it. The texts are copied into `dst`'s own store
(a long one into a block `dst` owns), never pointed at in `src`. If
src->size does not cover a later field, that field is cleared. dst->size
is kept. Safe with NULL on either side.
Guarantee: nothrow. A text that needs a block and gets none is cut to the
old array's size; a NULL side is ignored.

```c
CF_API cf_bool cf_error_set(cf_error* e, cf_code code, const char* key, const char* source, const char* fmt, ...);
```

Implementation: [`cf_error_set` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L298).

Set code, key, source and a formatted message, clearing place and reason.
Safe with a NULL
error, so every call site can report unconditionally instead of
guarding. Returns CF_FALSE so a caller can write
`return cf_error_set(err, ...);`
The format is cf_fmt's and not all of printf's: %s %c %d %u %ld %lu %zu
%x %%, with no width, precision or flag.
The key is cut at CF_KEY_MAX - 1 bytes, the source at CF_SOURCE_MAX - 1
and the message at CF_MESSAGE_MAX - 1, whatever the sizing mode: what
cf_error_set writes is what it always wrote. cf_error_set_long is the
call that keeps more.
Guarantee: nothrow. The texts are cut to fit; a NULL `e` is ignored.

```c
CF_API cf_bool cf_error_set_long(cf_error* e, cf_code code, const char* key, const char* source, size_t cap, const char* fmt, ...);
```

Implementation: [`cf_error_set_long` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L331).

As cf_error_set, with each of the three texts allowed `cap` bytes; 0 means
no cap (the sizing mode's cap, from cf_config_sizing, when the caller knows
one). A text past the old array's size goes to a block the error owns. A
build with CF_FIXED_LIMITS never allocates, and when an allocation fails the
text is cut, as cf_error_set cuts it. Returns CF_FALSE.
Guarantee: nothrow. The texts are cut to `cap` and to what can be
allocated; a NULL `e` is ignored.

```c
CF_API const char* cf_code_name(cf_code c);
```

Implementation: [`cf_code_name` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L20).

Guarantee: nothrow. "?" for an unknown code.

```c
CF_API const char* cf_code_description(cf_code c);
```

Implementation: [`cf_code_description` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L32).

Guarantee: nothrow. "unknown" for an unknown code.

```c
CF_API const char* cf_reason_name(int reason);
```

Implementation: [`cf_reason_name` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L44).

The name ("number-range") and description of a reason. Returns "?" and
"unknown", respectively, for an unknown value.
Guarantee: nothrow.

```c
CF_API const char* cf_reason_description(int reason);
```

Implementation: [`cf_reason_description` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L91).

Guarantee: nothrow.

```c
CF_API const char* cf_reason_severity(int reason);
```

Implementation: [`cf_reason_severity` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L77).

Whether a refusal is "error" (the input is malformed by its format's own
rules), "warning" (well formed, refused for a limit or a policy) or "none";
and the CWE it defends, such as "CWE-674", or "" for none. "?" and "" for
an unknown value. Promoted in 2.0.
Guarantee: nothrow.

```c
CF_API const char* cf_reason_weakness(int reason);
```

Implementation: [`cf_reason_weakness` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L84).

Guarantee: nothrow.

```c
CF_API void cf_error_place(cf_error* e, int reason, unsigned int line, unsigned int col);
```

Implementation: [`cf_error_place` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L116).

Sets where (file NULL, line, col) and reason on an error whose message
is already set, where e->size reaches them. NULL is ignored.
Guarantee: nothrow.

```c
CF_API void cf_error_place_at(cf_error* e, int reason, unsigned int line, unsigned int col, size_t offset);
```

Implementation: [`cf_error_place_at` (lib/base/src/error.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/error.c#L103).

As cf_error_place, and the byte offset of the cause in the input (the
index of the byte, from 0) where e->size reaches it; (size_t)-1 says the
reader has none. cf_error_place leaves it (size_t)-1. Promised since 2.1
(experimental in 2.0, D-89).
Guarantee: nothrow.

## cf_explain.h

cf_explain.h - the feature the library exists for.

explain() is not a debugging extra bolted onto a resolver. It is the
provenance chain printed, and the chain is what get() reads. That
ordering is the reason this works at all: a resolver that selected a
winner and discarded the rest could not explain itself afterwards,
and retrofitting the chain would mean rewriting the resolver.

```c
CF_API size_t cf_ks_explain(const cf_keyspace* ks, const cf_source_view* sv, const char* key, size_t keylen, char* buf, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_explain` (lib/config/src/diag/explain.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/explain.c#L188).

The low-level renderers. The public API in configforge.h wraps
these; these take a key space and a source list directly, which is
what the tests and the Doctor tool need.

```c
CF_API size_t cf_ks_inspect(const cf_keyspace* ks, const cf_source_view* sv, char* buf, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_inspect` (lib/config/src/diag/explain.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/explain.c#L193).

Render every key. Sources that never win appear in the trailing
summary, which is what makes a dead source visible.

```c
CF_API size_t cf_ks_explain_redacted(const cf_keyspace* ks, const cf_source_view* sv, const cf_defset* ds, const char* key, size_t keylen, char* buf, size_t cap);
CF_API size_t cf_ks_inspect_redacted(const cf_keyspace* ks, const cf_source_view* sv, const cf_defset* ds, char* buf, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_explain_redacted` (lib/config/src/diag/explain.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/explain.c#L198), [`cf_ks_inspect_redacted` (lib/config/src/diag/explain.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/explain.c#L221).

The same two, with every value of a key that is a secret in `ds`
(cfi_entry_secret) shown as "&lt;sensitive>". The chain - which source
won, which lost, and where each was set - is shown in full, because
that is the question and it is not the secret.

cf_explain and cf_inspect pass the configuration's own definitions. A
diagnostic is where a secret is most often pasted: into a ticket, a
chat, a log somebody else reads. The two above are the raw renderers
for a key space with no definitions.

## cf_fields.h

cf_fields.h - a program's own struct, filled from one table (D-256).

    typedef struct settings {
        char           host[64];
        unsigned short port;
        cf_i64         timeout_ms;
        cf_bool        tls;
        char           token[80];
    } settings;

    static const cf_field fields[] = {
        CF_FIELD_TEXT(settings, host, "server.host", "0.0.0.0"),
        CF_FIELD_UINT(settings, port, "server.port", 8080, 1, 65535),
        CF_FIELD_DURATION(settings, timeout_ms, "server.timeout", 30000, 1, 3600000),
        CF_FIELD_BOOL(settings, tls, "tls", 0),
        CF_FIELD_TEXT_WITH(settings, token, "token", NULL, CF_REQUIRED |
CF_SENSITIVE, "The access token")
    };

    settings s;
    cf_error err = CF_ERROR_INIT;
    if (!cf_load("myapp", argc, argv, CF_FIELDS_OF(fields), &s, &err)) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }

Nothing is left to free, and no member points anywhere: a text is copied
into its array, and one that is longer is refused, never cut. The table is
a constant, so it can lie in flash. Each entry is one key of the contract;
its key is written out, since C has no name of a member at run time.

A member can be in a struct inside the struct:
CF_FIELD_UINT(settings, server.port, "server.port", 8080, 1, 65535).

Two entries say more of the field before them (2.8, D-276): that it is a list,
and that a function of the program's has to take its value.

    unsigned short ports[8];
    unsigned       ports_count;

    static const cf_field_rule local = {is_local, NULL};

    CF_FIELD_UINT(settings, ports[0], "ports", 0, 1, 65535),
    CF_FIELD_LIST(settings, ports, ports_count),
    CF_FIELD_RULE(settings, local),

An entry CF_FIELD_ENV(settings, "PORT") behind a field names an environment
variable that gives it too, by its whole name (2.8, D-285); there can be more
than one, and the first that is set wins. CF_FIELD_FORMAT(settings,
CF_FORMAT_URI) behind a text says what it has to be (2.8, D-288), and
CF_FIELD_STEP(settings, 512) behind a whole number what it is a multiple of
(2.8, D-289).

CF_FIELD_ALIAS(settings, "p") behind a field is one more name of its option, -p,
and CF_FIELD_ARGUMENT(settings) says that the next argument without a dash gives
it (2.9, D-295).

And one entry is a list of structs, each filled from a table of its own (2.8,
D-277); a build without CF_WITH_MEMBERS refuses it.

    upstream up[8];
    unsigned up_count;

    static const cf_field_table upstream_table = {CF_FIELDS_OF(upstream_fields)};

    CF_FIELD_TABLES(settings, up, up_count, "upstream", upstream_table),

```c
CF_NODISCARD CF_API cf_bool cf_load(const char* name, int argc, char* const* argv, const cf_field* fields, size_t count, size_t each, void* out, cf_error* err);
```

Implementation: [`cf_load` (lib/config/src/core/fields.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/fields.c#L1420).

The struct from the command line, the environment and the defaults, the
sources of cf_app; a key the table does not have is refused. For files and
other sources, the two functions below around a builder of one's own.
Guarantee: strong. `out` is written only when every field was read; CF_FALSE,
with `err` set, otherwise.

```c
CF_API cf_bool cf_fields_define(struct cf_builder* b, const cf_field* fields, size_t count, size_t each);
```

Implementation: [`cf_fields_define` (lib/config/src/core/fields.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/fields.c#L587).

A definition for each field. CF_FALSE for an entry that contradicts itself -
a range its member cannot hold, a default with no name - which
cf_builder_create then says, as of any definition.
Guarantee: basic. The fields before the wrong one are defined.

```c
CF_NODISCARD CF_API cf_bool cf_fields_read(const struct cf_config* c, const cf_field* fields, size_t count, size_t each, void* out, cf_error* err);
```

Implementation: [`cf_fields_read` (lib/config/src/core/fields.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/fields.c#L1042).

Each field from a configuration.
Guarantee: strong. `out` is written only when every field was read; CF_FALSE,
with `err` naming the key and where its value was set, otherwise.

```c
CF_API cf_bool cf_fields_define_under(struct cf_builder* b, const char* under, const cf_field* fields, size_t count, size_t each);
```

Implementation: [`cf_fields_define_under` (lib/config/src/core/fields.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/fields.c#L592).

The two above with every key of the table under `under`, NULL for none: one table
for the structs of "cache.a" and "cache.b" (2.9, D-292). A variable that a
CF_FIELD_ENV names is that one variable wherever the table is.
Guarantee: basic. As cf_fields_define.

```c
CF_NODISCARD CF_API cf_bool cf_fields_read_under(const struct cf_config* c, const char*             under, const cf_field* fields, size_t count, size_t each, void* out, cf_error* err);
```

Implementation: [`cf_fields_read_under` (lib/config/src/core/fields.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/fields.c#L1047).

Guarantee: strong. As cf_fields_read.

```c
CF_API cf_bool cf_fields_edit(struct cf_edit* e, const char* under, const cf_field* fields, size_t count, size_t each, const void* in, cf_error* err);
```

Implementation: [`cf_fields_edit` (lib/config/src/core/fields.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/fields.c#L1390).

The struct `in` written back (2.9, D-297): each field whose value is not the one of
the configuration that `e` was begun from is set in `e`, and cf_edit_commit writes
them. A field that did not change stays out, so it keeps the source it has. Of a
list that changed every element is set, with those it no longer has unset; an empty
text where the key has no value is no change. A member that cannot be a value - a
text with no NUL in it, a count beyond the array, an index past a choice's names,
a map's name that is no part of a key - is refused, and the range, the rules and
the policy are cf_edit_commit's to ask, as of every edit.
Guarantee: basic. After a refusal `e` holds what it was given before and
cf_edit_commit refuses it with the same error.

## cf_file.h

cf_file.h - the file layer: a file replaced whole or not at all, and a
writer for a program that writes continuously (D-224, D-127).

It knows nothing of configuration and any program can use it alone:
a write that goes through here is never half a file that the next
start reads. Three layers, each usable without the one above:

  cf_file_options  how a file is written: buffering, durability, and the
                   wait of a rename on Windows. Every setting has a
                   default, and a NULL `options` anywhere below is those
                   defaults.
  cf_file_writer   streaming, in place, no temporary: records, logs.
  cf_file_replace  a file made to hold exactly the bytes given, by a
                   temporary in the same directory, synced once and put
                   in place by one rename.

(The third, cf_emit_file, writes a configuration and is cf_emit.h's.)

Buffering is C's setvbuf, and durability is the platform's own sync
(fsync, FlushFileBuffers). Paths are UTF-8 everywhere (D-15). A build
for the `none` platform has no files to write: every call but
cf_file_options_init fails with CF_E_CAPABILITY, `this build has no
files to write`, and a program built for it still links.

```c
CF_API void cf_file_options_init(cf_file_options* o);
```

Implementation: [`cf_file_options_init` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L30).

Sets every member to its default and `size`. A NULL `o` does nothing, and
a NULL `options` in any call below is these defaults. A `size` below the
members above is CF_E_SOURCE, `file options of an unknown size`.
`sync_ms` needs a clock: a platform with none refuses a writer that asks
for CF_SYNC_EVERY with sync_ms != 0 (CF_E_CAPABILITY, `this platform has
no clock for sync_ms`). A writer, and its `buffer_size` above 0, are taken
from `allocator` (default: cf_default_allocator()) and released at the
close; a build with no allocator refuses it (CF_E_CAPABILITY).
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_file_sync_directory(const char* dir, cf_error* err);
```

Implementation: [`cf_file_sync_directory` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L74).

The directory `dir` made durable: its entries, a rename into it among
them. What cf_file_replace does after its rename, for a batch of
replaces made with cf_file_replace_deferred (F-7). POSIX: fsync of the
directory. Windows: nothing to do, since a replace's rename is written
through (MOVEFILE_WRITE_THROUGH), and true for a directory that exists.
A directory that cannot be opened or synced is CF_E_SOURCE, `cannot sync
'%s': &lt;reason>`, source = dir; a build with no files, CF_E_CAPABILITY.
Guarantee: strong. Nothing is changed but the directory's durability.

### The writer: streaming, in place

cf_file_writer_open opens `path` for writing (truncated, or appended
to with options->append) - no temporary: a crash leaves what was
written. A failure of any call is CF_E_SOURCE, `cannot write '%s':
&lt;reason>`, source = path. One writer, one thread (D-128).

```c
CF_NODISCARD CF_API cf_file_writer* cf_file_writer_open(const char* path, const cf_file_options* o, cf_error* err);
```

Implementation: [`cf_file_writer_open` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L279).

Guarantee: basic. On failure no writer exists and nothing leaks; the file may
have been created or truncated.

```c
CF_NODISCARD CF_API cf_bool cf_file_writer_write(cf_file_writer* w, const void* data, size_t size, cf_error* err);
```

Implementation: [`cf_file_writer_write` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L287).

Guarantee: basic. The writer stays valid; some of the bytes may be on disk.

```c
CF_NODISCARD CF_API cf_bool cf_file_writer_flush(cf_file_writer* w, cf_error* err);
```

Implementation: [`cf_file_writer_flush` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L296).

To the system, not forced to the device.
Guarantee: basic. The writer stays valid; bytes may be on disk.

```c
CF_NODISCARD CF_API cf_bool cf_file_writer_sync(cf_file_writer* w, cf_error* err);
```

Implementation: [`cf_file_writer_sync` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L302).

Flush, then forced to the device.
Guarantee: basic. The writer stays valid; bytes may be on disk.

```c
CF_NODISCARD CF_API cf_bool cf_file_writer_close(cf_file_writer* w, cf_error* err);
```

Implementation: [`cf_file_writer_close` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L308).

The last flush, the sync the policy asks for, the close. Always frees
`w`, whether it returns true or not; NULL is fine.
Guarantee: basic. `w` is released whether it fails or not; bytes may be on disk.

### The replace: a file whole or not at all

True when `path` holds exactly `size` bytes of `data`; false with `err`
set (CF_E_SOURCE, source = path) and the old file, or its absence, as it
was, and no temporary left. The temporary is `.&lt;name>.cf-tmp-&lt;k>` in the
same directory, written, synced (by default: see CF_SYNC_DEFAULT) and put
in place by one rename. On Windows a rename fails while another handle
holds the target without delete sharing, and is retried for `retry_ms`.

A symbolic link is refused (name the file it points to), as is a path
that is not a regular file and, on Windows, a read-only one. The mode of
the file replaced is kept on POSIX, and its owner and group where the
program may give a file away; where it may not, the group's permissions
go when the group is another, and set-user-ID when the owner is; on Windows no
attribute or ACL is copied and the new file takes the directory's.

```c
CF_NODISCARD CF_API cf_bool cf_file_replace(const char* path, const void* data, size_t size, const cf_file_options* o, cf_error* err);
```

Implementation: [`cf_file_replace` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L198).

Guarantee: strong. On failure the target is as it was and no temporary is left.

```c
CF_NODISCARD CF_API cf_bool cf_file_replace_if(const char* path, const void* data, size_t size, const void* expect, size_t expect_size, cf_bool* changed, const cf_file_options* o, cf_error* err);
```

Implementation: [`cf_file_replace_if` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L262).

cf_file_replace, if `path` still holds the `expect_size` bytes of `expect`, which
the program read from it: what another program wrote since stays, and the call is
refused, CF_E_SOURCE "'%s' changed while it was written", with *changed CF_TRUE for
a program that reads the file again and tries once more. NULL and 0 for a file that
was not there. `changed` may be NULL; it is CF_FALSE after any other failure. (2.18)
Guarantee: strong. On failure the target is as it was and no temporary is left.

```c
CF_NODISCARD CF_API cf_bool cf_file_replace_deferred( const char* path, const void* data, size_t size, const cf_file_options* o, cf_error* err);
```

Implementation: [`cf_file_replace_deferred` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L205).

Like cf_file_replace, except that POSIX defers the final directory sync.
Use cf_file_sync_directory on the same directory after the batch. Names
may not survive a crash until that call; the file-data policy is unchanged.
Windows keeps the normal write-through rename; no-files builds refuse it.
Guarantee: strong. On failure the target is as it was and no temporary is left.

## cf_flatten.h

cf_flatten.h - document events to and from the flat key space.

INTERNAL (D-51): exported for ConfigForge Doctor and the tests, and
outside the 1.x promise - a minor release may change it. Its functions
are declared only under CF_INTERNAL_API (D-51, D-88). A program uses
the configforge.h functions instead.

The bridge between the serialization layer and the configuration
model. It lives on this side of the boundary on purpose: the
serialization layer may use the leaf types and may not touch a key
space, which is what keeps extracting it later a directory move.

```c
CF_NODISCARD CF_API cf_bool cf_flatten_init(cf_flatten* f, cf_keyspace* ks, int rank);
CF_API const cf_doc_sink* cf_flatten_sink(cf_flatten* f);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_flatten_init` (lib/config/src/bridge/flatten.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/flatten.c#L770), [`cf_flatten_sink` (lib/config/src/bridge/flatten.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/flatten.c#L806).

```c
CF_API void cf_flatten_lists(cf_flatten* f, const struct cf_defset* ds);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_flatten_lists` (lib/config/src/bridge/flatten.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/flatten.c#L846).

For a format that carries no types - INI, .properties - whose values
the definitions decide: a declared list with a separator splits its
text value, `ports = 80,443` the elements 80 and 443. (1.2)

```c
CF_API size_t cf_decode_budget(size_t n);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_decode_budget` (lib/config/src/bridge/flatten.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/flatten.c#L852).

CF_DECODE_FACTOR times n, and CF_DECODE_FLOOR more, saturated at
SIZE_MAX rather than wrapped.

```c
CF_API void cf_flatten_budget(cf_flatten* f, size_t bytes);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_flatten_budget` (lib/config/src/bridge/flatten.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/flatten.c#L859).

Bound what the flattener adds from now on to `bytes`, counted as
D-82 counts them; 0 is no bound.

```c
CF_NODISCARD CF_API cf_bool cf_flatten_decode(cf_flatten* f, const cf_codec* codec, const cf_blob* blob, const char* path, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_flatten_decode` (lib/config/src/bridge/flatten.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/flatten.c#L1339).

`blob` through `codec` into the flattener's key space, bounded by
cf_decode_budget(blob->n) unless a budget is set already. False
with `err` set: the codec's reason, or, when the budget refused a
key, the budget's, naming `path` - whatever the codec said, since
a refusal from the sink reads to it as a key it could not add.

```c
CF_NODISCARD CF_API cf_bool cf_source_read_blob(const struct cf_source* s, cf_keyspace* ks, const cf_codec* codec, const cf_blob* blob, const char* path, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_source_read_blob` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L135).

A document's bytes through a codec into the key space, at the source's
rank, the source's definitions deciding lists for a format without
types: what the file and directory sources do with each file, for a
source of one's own that has bytes to read. False with `err` set.

```c
CF_API const cf_codec* cf_source_by_content(const cf_codec* const* own, size_t n, const cf_blob* blob, const char* path, cf_arena* scratch, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_source_by_content` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L365).

The codec the content of `blob` says (D-73; cf_codec_detect), `own`
(n of them) a program's codecs looked at first; NULL with `err` set,
naming `path`, when the bytes are empty, read by no format, or read
differently by two loose ones. `scratch` is the trial readers' work
space (cf_blob_arena). What the file and directory sources do for a
file whose name gives no format.

```c
CF_NODISCARD CF_API cf_bool cf_doc_emit(const cf_keyspace* ks, const cf_doc_sink* out, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_doc_emit` (lib/config/src/bridge/flatten.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/flatten.c#L2116).

Walk a resolved key space, emitting the document it describes.
Structure is reconstructed from the sorted keys with nothing built:
the keys under one prefix are a contiguous run, so the sort is
already the tree.

A group of keys is an array when it is exactly the one a reader
records: the indexes 0 to n - 1 as a reader writes them, none missing,
and a `count` of n, and nothing else. Any other group is a table, with
its indexes and `count` as members, so that what is written reads back
as the same keys; a table with a member called `count` is a table. The
members of an array come out in index order, whatever they are, and
carry no name; in a table the scalars come first, then the arrays,
then the tables, because a format that has written a sub-table's
header cannot go back to its parent. A selected key that is both a
scalar and a container prefix is refused as CF_E_KEY, naming the key,
rather than written as two members with the same name.

```c
CF_NODISCARD CF_API cf_bool cf_doc_emit_where(const cf_keyspace* ks, const cf_doc_sink* out, cf_emit_pred pred, const void* ctx, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_doc_emit_where` (lib/config/src/bridge/flatten.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/flatten.c#L2144).

## cf_image.h

cf_image.h - the binary snapshot image.

The one thing a binary form does that no text format can: load
without parsing and without allocating. That is what a target with
no filesystem, no heap and a boot-time budget needs, and it is the
artifact the freestanding profile was missing - build-time
configuration was described as a source and had nothing to be.

Not a codec. The key space is already a sorted array plus a string
arena, so the image is a picture of that rather than a document, and
routing it through the document event model would mean inventing a
shape that happens to match the layout. See decision D-28.

    magic     "CFGB", major, minor
    layout    header | key index | values | strings
    order     little endian, always
    integrity the determinism digest, checked on load

Optionally the whole candidate chain travels with it, so a device
with no filesystem can still answer why a value is what it is.

```c
CF_API size_t cf_image_write(const cf_keyspace* ks, const cf_source_view* sv, unsigned flags, char* buf, size_t cap);
```

Implementation: [`cf_image_write` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L218).

Write the image. Measure-or-write, like everything else that renders:
with a NULL buffer nothing is stored and the length still
accumulates.
Guarantee: strong. The key space is only read; the size needed is returned
(0 for a NULL one) and `buf` is the caller's.

```c
CF_API void cf_image_options_init(cf_image_options* o);
```

Implementation: [`cf_image_options_init` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L211).

Guarantee: nothrow. No flags and no manifest.

```c
CF_API size_t cf_image_write_with(const cf_keyspace* ks, const cf_source_view* sv, const cf_image_options* o, char* buf, size_t cap);
```

Implementation: [`cf_image_write_with` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L227).

cf_image_write with options; `o` NULL is the defaults. 0 as well for an `o`
whose size is not cf_image_options_init's or later, and for a manifest with
CF_IMAGE_V1, whose header has no place for one.
Guarantee: strong. As cf_image_write's.

### Reading

The image is used in place. Nothing is copied, nothing is allocated,
and the buffer must outlive the view - which is exactly the point on
a target where the buffer is a `const char[]` in flash.

```c
CF_NODISCARD CF_API cf_bool cf_image_open(cf_image* img, const char* buf, size_t n, cf_error* err);
```

Implementation: [`cf_image_open` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L429).

Validates the header and the bounds. Refuses rather than
guesses: a truncated image and a corrupt one look the same from
inside, and neither should produce a configuration. A value whose bytes
changed inside the bounds is not seen here, which reads no key: that is
cf_image_verify's, and cf_image_load's.
Guarantee: basic. `img` is always valid: a refusal leaves it zeroed, an empty
image, so a caller that ignores the result iterates nothing; `err` says why.

```c
CF_NODISCARD CF_API cf_bool cf_image_verify(const cf_image* img, cf_error* err);
```

Implementation: [`cf_image_verify` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L769).

Holds the image's keys and values to the digest it was written with: one
pass over it, no allocation. For a program that reads the image in place;
cf_image_load does it itself. It finds an accident (a partial write, a
changed flash page) and is no proof of who made the image. An image that
holds a real and was made by another build is taken without it, since the
text of a real, which the digest is over, may differ between builds.
Guarantee: strong. The image is only read; CF_FALSE with `err` set.

```c
CF_NODISCARD CF_API cf_bool cf_image_manifest(const cf_image* img, const char** json, size_t* n);
```

Implementation: [`cf_image_manifest` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L550).

The manifest the image carries: `*json` points at its `*n` bytes inside the
image, with no NUL after them. CF_FALSE when it carries none.
Guarantee: strong. The image is only read; the outputs are written on CF_TRUE.

```c
CF_API size_t cf_image_count(const cf_image* img);
```

Implementation: [`cf_image_count` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L561).

Guarantee: nothrow. 0 for a NULL image.

```c
CF_NODISCARD CF_API cf_bool cf_image_at(const cf_image* img, size_t i, const char** key, size_t* klen, cf_value* v);
CF_NODISCARD CF_API cf_bool cf_image_get(const cf_image* img, const char* key, size_t klen, cf_value* v);
```

Implementation: [`cf_image_at` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L609), [`cf_image_get` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L644).

Guarantee: strong. A read of the image; false for an index past the end, a NULL
image or a record that points outside it, and then `key`, `klen` and `v` are
unspecified.

```c
CF_NODISCARD CF_API cf_bool cf_image_load(const cf_image* img, cf_keyspace* ks, int rank, cf_error* err);
```

Implementation: [`cf_image_load` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L810).

Load an image into a key space at a rank, which is what a source
does, once cf_image_verify finds nothing wrong. Text values point into
the image, so it must outlive the configuration.
Guarantee: basic. The key space stays valid and may hold the keys added before
a refusal; the image is only read, and `err` says why.

### As a source

```c
CF_API size_t cf_source_image_state_size(void);
```

Implementation: [`cf_source_image_state_size` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L972).

Guarantee: nothrow. A size.

```c
CF_NODISCARD CF_API cf_bool cf_source_image_mem(cf_source* s, const char* name, int rank, const char* buf, size_t n, void* state, size_t state_size);
```

Implementation: [`cf_source_image_mem` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L992).

From memory: a build-time image linked into the program. No file, no
parser, no allocation - the freestanding path.
Guarantee: strong. The arguments are checked before `s` or `state` is touched;
CF_FALSE leaves both as they were. The image is read at load, not here.

```c
CF_NODISCARD CF_API cf_bool cf_source_image_file(cf_source* s, const char* name, int rank, const char* path, void* state, size_t state_size);
```

Implementation: [`cf_source_image_file` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L1005).

From a file, for hosted targets.
Guarantee: strong. As cf_source_image_mem.

```c
CF_API const cf_error* cf_source_image_error(const cf_source* s);
```

Implementation: [`cf_source_image_error` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L1014).

Guarantee: nothrow. The load's error, or NULL when it did not fail (or `s` is not
an image source).

## cf_image_share.h

cf_image_share.h - a configuration's image shared with a child process
(Y-13-m, D-195).

The parent writes its configuration's image (cf_image.h) into an
anonymous object nobody can change and hands the child its number; the
child maps it read-only and reads it in place as a source, with no copy
and no file. How the number reaches the child is the program's (an
environment variable, as LISTEN_FDS does; SCM_RIGHTS; on Windows
PROC_THREAD_ATTRIBUTE_HANDLE_LIST in its own CreateProcess): the
library starts no process. The child must be built with the same
definitions, as for any image: the image does not carry the contract.

Linux and FreeBSD seal the object (write, shrink, grow, seal) and the
child refuses one without all four seals: a read-only descriptor alone
can be reopened for writing through /proc. macOS and the other BSDs
hand over a read-only descriptor of a shared memory object whose name
is already gone, and Windows a section handle duplicated with read
access only; the child refuses one that could write. The descriptor is
close-on-exec (D-190): a program that execs the child clears the flag
on that one descriptor first.

Behind CF_WITH_IMAGE_SHARE, off by default (on in the server and full
profiles). Without it, and on a platform with none of these, the
functions stay and refuse with CF_E_CAPABILITY, saying what to do
instead: the Guide's recipe 4, the image in a private file.

```c
CF_NODISCARD CF_API cf_bool cf_image_share_create(const struct cf_config* c, unsigned flags, cf_image_share* out, cf_error* err);
```

Implementation: [`cf_image_share_create` (lib/config/src/bridge/image_share.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image_share.c#L22).

Parent: the image of `c` in a sealed, read-only shared object; its
number in out->handle, for the program to hand to the child and then
close with cf_image_share_close. `flags` is 0 (CF_E_CAPABILITY,
"unknown flags 0x..", otherwise).
Guarantee: strong. `out` is written only on success; nothing is left
open on failure.

```c
CF_NODISCARD CF_API cf_bool cf_image_share_map(cf_image_share* s, long handle, cf_error* err);
```

Implementation: [`cf_image_share_map` (lib/config/src/bridge/image_share.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image_share.c#L67).

Child: map `handle` read-only, refusing it unsealed or writable, and
check the image as cf_image_open does. s->base and s->n then hold the
mapping, until cf_image_share_close.
Guarantee: strong. `s` is written only on success; nothing is left
mapped on failure, and the handle stays the caller's.

```c
CF_API void cf_image_share_close(cf_image_share* s);
```

Implementation: [`cf_image_share_close` (lib/config/src/bridge/image_share.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image_share.c#L91).

The mapping undone and the handle closed; `s` back to
CF_IMAGE_SHARE_INIT's values. NULL does nothing.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_image_share_source(cf_source* src, const char* name, int rank, const cf_image_share* s, void* state, size_t state_size);
```

Implementation: [`cf_image_share_source` (lib/config/src/bridge/image_share.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image_share.c#L106).

A source over a mapped share, as cf_source_image_mem's over memory: the
share must stay mapped while any configuration read from it lives.
`state` holds cf_source_image_state_size() bytes.
Guarantee: strong. The arguments are checked before `src` or `state` is
touched; CF_FALSE leaves both as they were.

## cf_iterate.h

cf_iterate.h - walking a prefix.

The questions a program actually asks of a configuration are rarely
"what is server.port", which a plain get answers. They are "what are
the elements of this array" and "which plugins are configured", and
both needed the caller to build keys by hand and guess where to stop.

Both are a scan from one binary search, because the key space is
sorted. Nothing is allocated: the iterator is the caller's.

```c
CF_NODISCARD CF_API cf_bool cf_iter_keys(cf_iter* it, const struct cf_config* c, const char* prefix);
```

Implementation: [`cf_iter_keys` (lib/config/src/core/iterate.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/iterate.c#L62).

Every key under `prefix`, in key order. That is byte order, not the
order a document had it: under an array "upstream.10" comes before
"upstream.2", so an array is read with cf_array_count and cf_array_key
below. A prefix matches at a segment boundary only, so "server" does
not match "servername" - the bug every hand-written prefix check has.
An empty or NULL prefix walks the whole configuration.
Guarantee: strong. Reads a finished configuration and changes nothing but `it`;
false for a NULL `it` or a configuration with no key space, with `it` then
empty, so cf_iter_next is false too.

```c
CF_NODISCARD CF_API cf_bool cf_iter_children(cf_iter* it, const struct cf_config* c, const char* prefix);
```

Implementation: [`cf_iter_children` (lib/config/src/core/iterate.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/iterate.c#L66).

Each distinct immediate child of `prefix`, once, in key order:

    plugins.auth.enabled     -> auth
    plugins.auth.timeout
    plugins.cache.size       -> cache

This is how a program discovers what is configured rather than being
told in advance, which is what plugin and per-tenant configuration
both need.

Guarantee: strong. As cf_iter_keys.

```c
CF_NODISCARD CF_API cf_bool cf_iter_next(cf_iter* it);
```

Implementation: [`cf_iter_next` (lib/config/src/core/iterate.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/iterate.c#L70).

Guarantee: strong. Changes nothing but `it`; false when the walk is done, and for
a NULL or empty `it`.

### Arrays

```c
CF_API size_t cf_array_count(const struct cf_config* c, const char* key);
```

Implementation: [`cf_array_count` (lib/config/src/core/iterate.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/iterate.c#L124).

The recorded length, which is not the same as the number of index
keys present: an element below it may be missing. The length is also
where the array ends - the source that wins "&lt;key>.count" fixes it,
and an element at or past it, from any source, is not in the
configuration: it is not read, listed or written, and explain() shows
it as a "truncated" candidate. A count that is not an integer, or is
negative, fixes nothing, and nor does one that is a template.
Guarantee: nothrow. 0 for a NULL key and for a configuration with no length
recorded.

```c
CF_API size_t cf_array_key(char* buf, size_t cap, const char* key, size_t index);
```

Implementation: [`cf_array_key` (lib/config/src/core/iterate.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/iterate.c#L145).

Builds "&lt;key>.&lt;index>", so a loop does not have to. Measure-or-write
like everything else that renders.
Guarantee: nothrow. Measure-or-write, as cf_fmt: the text is cut where `cap` ends.

```c
CF_NODISCARD CF_API cf_bool cf_is_array_length(const struct cf_config* c, const char*             key);
```

Implementation: [`cf_is_array_length` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5346).

Whether `key` is the length of an array, "hosts.count": what is below "hosts" is
the elements 0 to n-1 and a count of n, and nothing else, which is what every writer
asks before it writes one. A table with a member called `count` is none. Always false
in a build without CF_WITH_EMIT. (2.18)
Guarantee: strong. Reads the configuration and changes nothing.

### A key and where its value is from

```c
CF_NODISCARD CF_API cf_bool cf_key_info_at(const struct cf_config* c, size_t i, cf_key_info* k);
```

Implementation: [`cf_key_info_at` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5312).

What the configuration knows of its key number `i`, from 0 to cf_count(c) - 1 in key
order: what a program that writes a configuration in a form of its own needs. The
texts live as long as the configuration. A secret's value is here, for a program to
keep to itself. (2.18)
Guarantee: strong. False, and `k` as it was, past the last and for NULL.

## cf_keyspace.h

cf_keyspace.h - the flat key space and the provenance chain.

The 1.x promise (D-51) covers what a source written by a program uses:
cf_key_valid, cf_ks_arena and the cf_ks_add* functions, called from a
source's load. The cf_keyspace struct's members, and every other
cf_ks_ function, are INTERNAL - exported for ConfigForge Doctor and the
tests, and free to change in a minor release. Those functions are
declared only under CF_INTERNAL_API (D-51, D-88).

This is the core data structure, and the ordering of the design
depends on it: the chain is not a diagnostic that was added later,
it is what get() reads. A resolver that selected a winner and threw
the rest away could not explain itself afterwards.

### Keys

Canonical form is dotted, lowercase ASCII, and at most CF_KEY_MAX - 1
bytes, so that a key and its terminator fit the buffers sized by the
limit. Comparison is byte-wise and case-sensitive: case-insensitive
keys are Viper's most-reported defect, because they silently collapse
two distinct parameters. Derivation to MYAPP_SERVER_PORT and
--server-port belongs to the source that needs it, not here.

```c
CF_API size_t cf_key_segments(const char* key, size_t len);
```

Implementation: [`cf_key_segments` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L30).

Number of dot-separated segments, 0 when the key is invalid.
Guarantee: nothrow. 0 for an invalid key.

```c
CF_API int cf_key_cmp(const char* a, size_t alen, const char* b, size_t blen);
```

Implementation: [`cf_key_cmp` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L45).

Byte-wise, never strcoll: a reproducible snapshot hash depends on a
reproducible order.
Guarantee: nothrow.

### Provenance

```c
CF_API const char* cf_outcome_name(cf_outcome o);
```

Implementation: [`cf_outcome_name` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L49).

Guarantee: nothrow. "?" for a value that is no outcome.

```c
CF_NODISCARD CF_API cf_bool cf_outcome_can_win(cf_outcome o);
```

Implementation: [`cf_outcome_can_win` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L96).

Whether a candidate with this outcome may still be selected. The
resolver asks this instead of listing the losing outcomes, so a new
one cannot be added and forgotten in the one place it matters.
Guarantee: strong. A pure check; it changes nothing, and false is also the
answer for a value that is no outcome.

```c
CF_API const char* cf_refusal_name(cf_refusal k);
CF_API const char* cf_refusal_text(cf_refusal k);
```

Implementation: [`cf_refusal_name` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L84), [`cf_refusal_text` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L90).

The kind's short name ("range"), as the report writes it, and the fixed
wording a sensitive key's reason takes ("out of range"). "" and "" for
CF_REFUSAL_NONE.
Guarantee: nothrow. "" for a value that is no refusal kind; the comment covers
cf_refusal_text, which falls back the same way.

### Key space

```c
CF_NODISCARD CF_API cf_bool cf_ks_init(cf_keyspace* ks, cf_arena* arena, size_t hint);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_init` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L131).

```c
CF_API cf_arena* cf_ks_arena(const cf_keyspace* ks);
```

Implementation: [`cf_ks_arena` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L210).

The arena everything in this space lives in. Sources that have to
read a document into memory borrow it, so a configuration remains
one arena and one release.
Guarantee: nothrow. NULL for a NULL space.

```c
CF_NODISCARD CF_API cf_bool cf_ks_add(cf_keyspace* ks, const char* key, size_t keylen, int source, const cf_value* value, const char* at);
```

Implementation: [`cf_ks_add` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L488).

Record a candidate. Keys and text are copied into the arena, so the
caller's buffers need not outlive the call. Candidates may arrive in
any order; the chain is kept ordered by precedence.
Guarantee: basic. The space stays valid and holds what was added before; a failed
call adds no candidate, and the arena keeps the copies it made until it is
released. False for a NULL or resolved space, an invalid key, or no room.

```c
CF_NODISCARD CF_API cf_bool cf_ks_add_text(cf_keyspace* ks, const char* key, size_t keylen, int source, const char* text, size_t textlen, const char* at);
```

Implementation: [`cf_ks_add_text` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L499).

Record a candidate as written, leaving its type to be decided.
Guarantee: basic. As cf_ks_add.

```c
CF_NODISCARD CF_API cf_bool cf_ks_add_authored(cf_keyspace* ks, const char* key, size_t keylen, int source, const cf_value* value, const char* at);
```

Implementation: [`cf_ks_add_authored` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L554).

Record a typed candidate that somebody wrote - a JSON string, say -
so the reserved syntax applies to it as it does to raw text.
Guarantee: basic. As cf_ks_add.

```c
CF_NODISCARD CF_API cf_bool cf_ks_add_resolved(cf_keyspace* ks, const char* key, size_t keylen, int source, const cf_value* value, const char* at);
```

Implementation: [`cf_ks_add_resolved` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L718).

Guarantee: basic. As cf_ks_add.

```c
CF_NODISCARD CF_API cf_bool cf_ks_add_default(cf_keyspace* ks, const char* key, size_t keylen, int source, const cf_value* value);
```

Implementation: [`cf_ks_add_default` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L560).

Record a definition's default (CF_CAND_DEFAULT).
Guarantee: basic. As cf_ks_add.

```c
CF_NODISCARD CF_API cf_bool cf_ks_rename(cf_keyspace* ks, const char* from, size_t fromlen, const char* to, size_t tolen);
CF_NODISCARD CF_API cf_bool cf_ks_rename_list(cf_keyspace* ks, const char* from, size_t fromlen, const char* to, size_t tolen);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_rename` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L668), [`cf_ks_rename_list` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L679).

Before resolution: every candidate of `from` offered to `to` as well,
CF_CAND_RENAMED. The old key keeps its own, for code that still reads
it. False when there is no room.

```c
CF_NODISCARD CF_API cf_bool cf_ks_rename_with(cf_keyspace* ks, const char* from, size_t fromlen, const char* to, size_t tolen, cf_ks_convert_fn conv, void* ctx);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_rename_with` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L673).

As cf_ks_rename, with `conv` (or NULL) called on each copy; a converted
copy's place says "(from &lt;old>, converted)". False on no room and on a FAIL
of the hook, which the caller tells apart by the error it set in `ctx`.

```c
CF_NODISCARD CF_API cf_bool cf_ks_add_candidate(cf_keyspace* ks, const char* key, size_t keylen, const cf_candidate* c);
```

Implementation: [`cf_ks_add_candidate` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L684).

Record a copy of another key space's candidate, at its rank, with what
it was - textual, a default, the template it was made from - and not
what it was waiting for: it is not read for references again, unless it
was refused for them, and then it is refused again.
Guarantee: strong. The candidate is added with its `written` text or not at all;
false leaves the key space as it was.

```c
CF_NODISCARD CF_API cf_bool cf_ks_replay(cf_keyspace* ks, const cf_keyspace* base);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_replay` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L814).

Internal snapshot replay, in original insertion order and at the
source-local keys of appended lists. Derived counts are not replayed.

```c
CF_NODISCARD CF_API cf_bool cf_ks_append_list(cf_keyspace* ks, const char* key, size_t keylen, const cf_list_part* parts, size_t count, const cf_candidate* result, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_append_list` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L882).

Internal: plans are collected before this changes the key index.
Resolve once after applying all plans.

```c
CF_API const char* cf_ks_original_key(const cf_keyspace* ks, const cf_candidate* c);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_original_key` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L730).

The source-local key before remapping, or NULL if it never moved.
c must be an owned candidate of this space, not a copied descriptor.

```c
CF_NODISCARD CF_API cf_bool cf_ks_reject(cf_keyspace* ks, const char* key, size_t keylen, int source, const cf_value* value, const char* at, const char* reason);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_reject` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L969).

Record a candidate that failed conversion or validation. It never
wins, and it is never erased: explain() has to be able to say that
the environment did supply a value and why it was refused.

```c
CF_NODISCARD CF_API cf_bool cf_ks_resolve(cf_keyspace* ks);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_resolve` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1182).

Sorts and groups the candidates. Returns false when there was no room
to do it, which is not the same as an empty configuration: the caller
must distinguish, or a target out of memory gets a snapshot with no
keys and nothing to say why.

```c
CF_API size_t cf_ks_candidate_count(const cf_keyspace* ks);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_candidate_count` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1178).

Candidates appended so far, which is what an out-of-room message
should name: the caller sized a buffer, not a key count.

```c
CF_API void cf_ks_infer_untyped(cf_keyspace* ks);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_infer_untyped` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1424).

Tier 0 typing. Every textual candidate that no definition claimed
gets a type by inference, which is deliberately timid: see D-24.

This is a separate pass rather than something the sources do,
because a source cannot know whether a definition exists for the key
it just read. Running it before the definitions were applied would
mean inferring first and overriding afterwards, which is how a
declared type ends up losing to a guess.

```c
CF_API cf_entry* cf_ks_at_mut(cf_keyspace* ks, size_t i);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_at_mut` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1445).

Mutable access, for the passes that legitimately change outcomes:
applying definitions marks candidates rejected. Casting away const
at the call site would work and would also hide which passes write,
so the write path is named instead.

```c
CF_API void cf_ks_reselect(cf_keyspace* ks);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_reselect` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1452).

Recompute the selected candidate of every entry. Needed after
anything that changes an outcome, which in practice means after the
definitions have been applied and some winners have been refused.

```c
CF_API const cf_entry* cf_ks_find(const cf_keyspace* ks, const char* key, size_t keylen);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_find` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1561).

Binary search over the resolved entries. NULL when absent, and NULL
before cf_ks_resolve: a half-built space has no answer to give, and
returning a provisional one would be worse than returning none.

```c
CF_NODISCARD CF_API cf_bool cfi_ks_take_defaults(cf_keyspace* ks, size_t first, const cf_cand_rec* was);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_ks_take_defaults` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1358).

Resolves again a key space whose candidates from `first` on are defaults added since
it was resolved, with ks->resolved cleared by hand and `was` its ks->cands from
before: where they are in the order of their keys each goes into its place, and
nothing is sorted. Otherwise as cf_ks_resolve, and as that it fails for memory.

```c
CF_API const cf_entry* cfi_ks_near(const cf_keyspace* ks, const char* key, size_t keylen, size_t* walk);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_ks_near` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1550).

cf_ks_find by that.

```c
CF_API size_t cf_ks_lower_bound(const cf_keyspace* ks, const char* key, size_t keylen);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_lower_bound` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1493).

Index of the first key that is not less than `key`, which is where a
prefix scan starts. Returns cf_ks_count when every key sorts before
it. The space is sorted, so this is a binary search and a prefix scan
costs O(log n) plus the matches rather than a walk.

```c
CF_NODISCARD CF_API cf_bool cfi_ks_is_array(const cf_keyspace* ks, const char* group, size_t glen);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_ks_is_array` (lib/config/src/bridge/flatten.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/flatten.c#L1705).

Whether the keys below the first `glen` bytes of `group`, whose next byte is
the '.', are an array, as every writer decides it: 0 to n-1, a `count` of n
and nothing else. A table that only has a `count` is none. Internal:
`gen build`.

```c
CF_API const cf_value* cf_ks_get(const cf_keyspace* ks, const char* key, size_t keylen);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_get` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1585).

The selected value, or NULL when the key is absent or every
candidate was rejected.

```c
CF_API size_t cf_ks_count(const cf_keyspace* ks);
CF_API const cf_entry* cf_ks_at(const cf_keyspace* ks, size_t i);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_count` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1593), [`cf_ks_at` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1597).

```c
CF_NODISCARD CF_API cf_bool cf_ks_is_sorted(const cf_keyspace* ks);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_is_sorted` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1478).

Verifies the ordering invariant the design depends on.

```c
CF_API cf_u64 cf_ks_digest(const cf_keyspace* ks);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_digest` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1819).

Order-independent digest over the resolved space. Two runs that
produce the same configuration produce the same digest, on every
platform and in both portability modes. This is the determinism
requirement made checkable.

```c
CF_API cf_u64 cf_ks_value_digest(const cf_value* v);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_value_digest` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1638).

FNV-1a over one value's canonical text: what a value-blind report
says of a secret, so that "did it change" has an answer and "what is
it" has none. Not cryptographic, and not presented as one.

```c
CF_API size_t cf_ks_digest_text(cf_u64 h, char* buf, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_digest_text` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1648).

A digest as a report writes it, "fnv1a:" and sixteen hex digits, in
`buf` as far as `cap` allows; the length it needs, 22.

```c
CF_API cf_u64 cf_siphash24(const unsigned char* key, const void* p, size_t n);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_siphash24` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1711).

SipHash-2-4 of `n` bytes under the 16-byte `key` (D-85). INTERNAL:
exported for the tests' vectors.

```c
CF_API void cfi_sha256_init(cfi_sha256* s);
CF_API void cfi_sha256_update(cfi_sha256* s, const void* data, size_t n);
CF_API void cfi_sha256_final(cfi_sha256* s, unsigned char out[32]);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_sha256_init` (lib/config/src/core/sha256.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/sha256.c#L95), [`cfi_sha256_update` (lib/config/src/core/sha256.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/sha256.c#L108), [`cfi_sha256_final` (lib/config/src/core/sha256.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/sha256.c#L133).

```c
CF_API void cf_sha256(const void* p, size_t n, unsigned char out[32]);
```

Implementation: [`cf_sha256` (lib/config/src/core/sha256.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/sha256.c#L156).

The SHA-256 of the `n` bytes at `p`, as its 32 bytes: what names the exact content of
a file or of a configuration that was written. (2.18)
Guarantee: nothrow.

```c
CF_API size_t cf_ks_secret_digest_text(const cf_value* v, const unsigned char* key, char* buf, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ks_secret_digest_text` (lib/config/src/core/keyspace.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/keyspace.c#L1759).

The digest a report and the fingerprint stand for a secret's value:
cf_ks_digest_text(cf_ks_value_digest(v)) when `key` is NULL, else
"sip24:&lt;id>:&lt;16 hex digits>" (D-85). Into `buf` as far as `cap`
allows; the length it needs, at most 31.

## cf_lazy.h

cf_lazy.h - a few values of a large document, without reading the others
(M-15, D-180).

cf_lazy_open finds where every table, array, name and value of a JSON,
JSON5 or CBOR document begins and ends, and reads no value; cf_lazy_value
reads the one it is asked for. For a program that wants three keys of a
five-megabyte document: cf_dom reads all of it, and the configuration
loader is for documents that are wanted whole.

What the index needs is checked when the document is opened, and refused
in the reader's own words and place: brackets, commas and colons, names,
where a string ends, nesting, the bytes being UTF-8. A value is checked
when it is asked for. So a lazy read accepts a document that the reader
refuses, as long as the malformed value is not asked for: cf_codec_decode
is the validator, not this.

The document is borrowed: its bytes must stay as they are until
cf_lazy_free. A text without escapes is a slice of them, with no NUL after
it; one with escapes, or in CBOR's chunks, is decoded into memory that
cf_lazy_free gives back, each time it is asked for. For that a cf_lazy is
one thread's at a time.

The other formats refuse with CF_E_CAPABILITY: where their structure is,
is only found by reading them. Compiled out by CF_WITH_LAZY (off in the
minimal profile): cf_lazy_open then refuses and names the option.

```c
CF_NODISCARD CF_API cf_lazy* cf_lazy_open(const cf_codec* c, const cf_blob* in, const cf_allocator* alloc, cf_error* err);
```

Implementation: [`cf_lazy_open` (lib/serialize/src/lazy.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/lazy.c#L197).

The structure of the document `in`, which is borrowed. `c` is the built-in
codec of JSON, JSON5 or CBOR. The index takes 8 bytes for each table, array,
name and value, from `alloc` (NULL: cf_default_allocator()), and as much
again while it grows. NULL with `err` set when the structure is refused,
for another codec (CF_E_CAPABILITY), for a document of 4 GiB or more and for
no room (CF_E_MEMORY).
Guarantee: strong. NULL and nothing allocated on failure.

```c
CF_API void cf_lazy_free(cf_lazy* z);
```

Implementation: [`cf_lazy_free` (lib/serialize/src/lazy.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/lazy.c#L255).

The index and the decoded texts given back, the texts zeroed. NULL does
nothing.
Guarantee: nothrow.

```c
CF_API cf_lazy_ref cf_lazy_root(const cf_lazy* z);
```

Implementation: [`cf_lazy_root` (lib/serialize/src/lazy.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/lazy.c#L281).

The document's table; no place for NULL.
Guarantee: nothrow.

```c
CF_API cf_dom_node_kind cf_lazy_kind(cf_lazy_ref r);
```

Implementation: [`cf_lazy_kind` (lib/serialize/src/lazy.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/lazy.c#L290).

What is at `r`: CF_DOM_SCALAR for no place, as cf_dom_kind.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_lazy_member(cf_lazy_ref table, const char* name, size_t n, cf_lazy_ref* out);
```

Implementation: [`cf_lazy_member` (lib/serialize/src/lazy.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/lazy.c#L328).

The first member of `table` called `name` (n bytes), as cf_dom_find: *out,
or CF_FALSE with *out untouched when there is none and when `table` is not
a table. Linear in the table's members; what is in them is stepped over.
Guarantee: strong. *out is written only on success.

```c
CF_NODISCARD CF_API cf_bool cf_lazy_element(cf_lazy_ref r, size_t i, cf_lazy_ref* out);
```

Implementation: [`cf_lazy_element` (lib/serialize/src/lazy.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/lazy.c#L345).

Element `i`, from 0, of an array, or member `i` of a table; CF_FALSE with
out untouched past the last. Linear in `i`: cf_lazy_next walks.
   Guarantee: strong. *out is written only on success.

```c
CF_NODISCARD CF_API cf_bool cf_lazy_next(cf_lazy_ref r, cf_lazy_ref* out);
```

Implementation: [`cf_lazy_next` (lib/serialize/src/lazy.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/lazy.c#L364).

The element or member after `r` in its array or table; `out` may be `r`'s.
CF_FALSE with *out untouched after the last.
Guarantee: strong. *out is written only on success.

```c
CF_API size_t cf_lazy_name(cf_lazy_ref r, char* buf, size_t cap);
```

Implementation: [`cf_lazy_name` (lib/serialize/src/lazy.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/lazy.c#L371).

The name of the member `r`, decoded into `buf` with a NUL when its length,
which is what is returned, is below `cap`; else `buf` is untouched. 0 for
what has no name: the root, an element, no place.
Guarantee: nothrow.

```c
CF_API size_t cf_lazy_count(cf_lazy_ref r);
```

Implementation: [`cf_lazy_count` (lib/serialize/src/lazy.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/lazy.c#L397).

How many members or elements `r` has; 0 for a value. Linear in them.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_lazy_value(cf_lazy_ref r, cf_value* v, cf_error* err);
```

Implementation: [`cf_lazy_value` (lib/serialize/src/lazy.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/lazy.c#L413).

The value at `r` read into *v, as the reader reads it: a malformed one is
refused here, in the reader's words and with its line and column (which are
counted from the document's start, on a refusal alone). A text is `n` bytes
that may have no NUL after them; see above for whose they are. CF_FALSE
with `err` set for a table, an array and no place (CF_E_CONVERT).
Guarantee: strong. *v is written only on success.

```c
CF_NODISCARD CF_API cf_bool cf_lazy_pick(const cf_codec* c, const cf_blob* in, cf_pick* picks, size_t n, cf_arena* ar, cf_error* err);
```

Implementation: [`cf_lazy_pick` (lib/serialize/src/lazy_pick.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/lazy_pick.c#L530).

The values at `n` paths of the JSON document `in`, in one pass that keeps no index
and ends at the last of them (2.16, D-337). Where cf_lazy_open reads the whole
document's structure, this reads that of the tables and arrays on the way alone. Any
other value is stepped over by its quotes and brackets, and what is behind the last
one found is not looked at: neither is checked, not even for being UTF-8.
cf_codec_decode is the validator. Of members of one name the first is meant, as in
cf_lazy_member. A text without escapes is a slice of the document with no NUL after
it; one with escapes is decoded into `ar`. A path that leads nowhere is no error:
`found` is CF_FALSE. CF_FALSE with `err` set for a path that is none (CF_E_CONVERT),
for another codec than "json" (CF_E_CAPABILITY), and for what is malformed on the way
or in a value that was asked for.
Guarantee: basic. On failure some of `picks` may be filled.

## cf_live.h

cf_live.h - a configuration that reloads, under a mode the program
chooses.

cf_changed and cf_watcher say a file moved on; what to do then is a
rebuild, a check and a swap that readers on other threads must not
see half done. cf_live is that, once, so every program does not write
it again:

    static cf_builder* build(void* user) {
        cf_builder* b = cf_app_builder("myapp", 0, NULL);
        cf_builder_int(b, "server.port", 8080, 1, 65535, CF_RESTART);
        cf_builder_text(b, "log.level", "info", 0);
        return b;
    }

    cf_live* live = cf_live_open(CF_LIVE_AUTO, build, NULL, NULL, NULL, &err);

    on any thread, for each request:
        cf_config* cfg = cf_live_get(live);
        ... read cfg ...
        cf_config_free(cfg);

    on one thread, in the event loop or a timer:
        cf_live_poll(live, &err);

Three modes:

  CF_LIVE_MANUAL   nothing reloads until cf_live_reload is called -
                   an admin command, a SIGHUP.
  CF_LIVE_APPROVE  a change is noticed and built, then waits:
                   cf_live_pending shows it, cf_live_approve swaps it
                   in, cf_live_reject drops it. An operator, or a
                   Doctor preflight in `check`, decides.
  CF_LIVE_AUTO     a change is noticed, built, checked and swapped.

Still no thread and no callback from a thread of the library's: the
caller's loop calls cf_live_poll, or cf_live_wait where it has none.
A build or a check that fails leaves the running snapshot in place,
and the error says why - a reload never makes a program worse.

A key defined CF_RESTART cannot change while the program runs: the
port it listens on, the size of a pool it allocated. Its new value
does not reach readers; the running one is kept as the top source,
named "running", so explain() shows both - the file's new value
shadowed, the running one selected - and cf_live_restarts lists the
keys waiting for a restart.
A declared scalar list is held as a whole, including its count, when
any member changes. Its resolved values are not appended or expanded
again. The held members remain pinned in derived views of that
snapshot; a fresh build after restart reads the new list normally.

Probation: a swap a program cannot vouch for until it has run on it -
a pool that connects, a route that answers. With `probation` set in
cf_live_options, the snapshot a swap replaced is kept, and for that
many polls the new one is on probation: cf_live_rollback returns
readers to the kept one, a `health` function asked at each of those
polls does it by answering CF_FALSE, and cf_live_confirm, or the last
of the polls, releases it. The library has no clock - C89 has none
worth the name - so the program's own poll interval is the unit: ten
polls a second apart is ten seconds. A swap during probation keeps the
snapshot that was last confirmed, not the one under suspicion, and
starts the count again. The files that were rolled back from still say
what they said, so the values they build to are not swapped in again:
a poll rebuilds them, finds the rejected values and stays where it is,
until a file says something else. cf_live_reload is asked for, so it is
a retry and may swap them in again.

cf_live_get may be called from any thread, at any time - in a build
with threads: a CF_SINGLE_THREADED build (cf_has_feature reports
"single-threaded") has one. The others belong to one thread at a
time, the one that drives the reloads. A second one at the same
moment is refused with CF_LIVE_FAILED and CF_E_POLICY, and changes
nothing.

```c
CF_API void cf_live_options_init(cf_live_options* o);
```

Implementation: [`cf_live_options_init` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L22).

The same, as a call a binding can make: `size`, and every member at
its default - what the macro sets. A NULL `o` does nothing.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_live* cf_live_open_with(const cf_live_options* o, cf_error* err);
```

Implementation: [`cf_live_open_with` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L850).

Builds and checks the first snapshot, and fails as that does. A size
below 1.0's is refused; NULL options are refused too, since `build` is
required (docs/Architecture.md, "Options with defaults").
Guarantee: strong. The options are checked before anything is made; a refusal
or a failed first build leaves nothing behind but `err`.

```c
CF_NODISCARD CF_API cf_live* cf_live_open(cf_live_mode mode, cf_live_build_fn build, cf_live_check_fn check, void* user, const cf_allocator* a, cf_error* err);
```

Implementation: [`cf_live_open` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L817).

The shorthand: one `user` for both functions. `check` may be NULL; `a`
NULL is the default allocator.
Guarantee: strong. As cf_live_open_with.

```c
CF_API void cf_live_close(cf_live* l);
```

Implementation: [`cf_live_close` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L936).

Stops the reloads and frees them with the snapshots they hold; a reader's own
reference to a snapshot outlives it.
Guarantee: nothrow. A NULL `l` is accepted; `l` is consumed.

```c
CF_API struct cf_config* cf_live_get(cf_live* l);
```

Implementation: [`cf_live_get` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L951).

The current snapshot, with a reference the caller releases with
cf_config_free. Any thread. A reader keeps the snapshot it got for as
long as it holds it, so one request sees one configuration.
Guarantee: nothrow. NULL for a NULL `l`; the reference is the caller's.

```c
CF_API cf_live_result cf_live_poll(cf_live* l, cf_error* err);
```

Implementation: [`cf_live_poll` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1216).

Under APPROVE and AUTO: if a file of the running snapshot (or of the
one pending) has changed, rebuild. MANUAL: CF_LIVE_UNCHANGED.
Guarantee: strong. A failed rebuild keeps serving the snapshot readers had:
CF_LIVE_FAILED, `err` set, the failure counted in the status.

```c
CF_API cf_live_result cf_live_reload(cf_live* l, cf_error* err);
```

Implementation: [`cf_live_reload` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1220).

Rebuild now, in any mode, as if a file had changed: SWAPPED, PENDING
under APPROVE, or UNCHANGED when the rebuild found the same values
(the file stamps are refreshed, and no new generation counted).
Guarantee: strong. As cf_live_poll: a failed reload keeps serving the snapshot it
had.

```c
CF_API cf_live_result cf_live_wait(cf_live* l, long timeout_ms, cf_error* err);
```

Implementation: [`cf_live_wait` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1224).

cf_live_poll after waiting up to `timeout_ms` for a file to change,
on a watcher cf_live keeps open on the running snapshot's files. For
a program with no loop of its own, on a thread it gives to this.
Where the platform has no watcher, or the snapshot read no file, it
polls at once: C89 has no portable way to sleep. Under MANUAL there
is nothing to wait for and it returns UNCHANGED at once, so a thread
looping on it spins: use cf_live_reload there.
Guarantee: strong. As cf_live_poll.

```c
CF_NODISCARD CF_API cf_live_result cf_live_commit(cf_live* l, struct cf_edit* e, const char* note, cf_error* err);
```

Implementation: [`cf_live_commit` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1250).

Commit `e` (cf_edit.h) and reload, in one step: the change an
administrator made reaches readers the way an edit to a file does,
through the build, the check and the mode - under APPROVE it waits to
be approved. CF_LIVE_FAILED, with `err` saying why, when the commit
was refused, and nothing was written: the log has an "edit-refused"
event, and the status is not touched, since nothing was reloaded. An
edit that commits and then fails the build or the check is a failed
reload like any other. Consumes the edit.
Guarantee: strong. A refused commit writes nothing and touches no snapshot; one
that commits and then fails the build or the check keeps serving the snapshot
readers had, as cf_live_reload.

```c
CF_API const struct cf_config* cf_live_pending(const cf_live* l);
```

Implementation: [`cf_live_pending` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1092).

The snapshot waiting for approval, or NULL; it stays the cf_live's.
Guarantee: nothrow. NULL for a NULL `l`.

```c
CF_API cf_live_result cf_live_approve(cf_live* l, cf_error* err);
```

Implementation: [`cf_live_approve` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1228).

Makes the pending snapshot the one readers get; CF_LIVE_UNCHANGED when none waits.
Guarantee: strong. Nothing waiting, or a NULL `l` (FAILED, `err` set), changes
nothing; otherwise the swap is whole.

```c
CF_API void cf_live_reject(cf_live* l);
```

Implementation: [`cf_live_reject` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1232).

Drops the pending snapshot; the running one is untouched.
Refused while another call drives: does nothing.
Guarantee: nothrow. A NULL `l` is accepted.

```c
CF_API cf_live_result cf_live_rollback(cf_live* l, const char* reason, cf_error* err);
```

Implementation: [`cf_live_rollback` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1236).

Readers get the snapshot the probationary swap replaced, and the
probation ends: CF_LIVE_ROLLED_BACK, the generation one more, a
"reload-rolled-back" event with `reason`. CF_LIVE_FAILED, with `err`
saying so and nothing else touched, when no swap is on probation.
`reason` may be NULL. (1.1)
Guarantee: strong. With no swap on probation nothing is touched; otherwise the
old snapshot is back whole.

```c
CF_NODISCARD CF_API cf_bool cf_live_confirm(cf_live* l);
```

Implementation: [`cf_live_confirm` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1240).

Ends the probation: the snapshot readers have is the one to keep, and
the one before it is released. False when none was on probation. A
"reload-confirmed" event. (1.1) Refused while another call drives:
does nothing and returns CF_FALSE.
Guarantee: strong. False changes nothing.

```c
CF_API cf_u64 cf_live_generation(cf_live* l);
```

Implementation: [`cf_live_generation` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1295).

How many snapshots readers have been given: 1 after open, one more a
swap. A reader can tell that what it holds is no longer current.
Reads an atomic and takes no lock; compare it for equality: it counts
swaps modulo 2^32.
Guarantee: nothrow. 0 for a NULL `l`.

```c
CF_NODISCARD CF_API cf_live_reader* cf_live_reader_open(cf_live* l, cf_error* err);
```

Implementation: [`cf_live_reader_open` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L986).

```c
CF_API void cf_live_reader_close(cf_live_reader* r);
```

Implementation: [`cf_live_reader_close` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1037).

Releases the held snapshot and frees the reader.
Guarantee: nothrow. A NULL `r` is accepted.

```c
CF_API const struct cf_config* cf_live_reader_get(cf_live_reader* r);
```

Implementation: [`cf_live_reader_get` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1006).

The current snapshot, borrowed: valid until the next call on this
reader, cf_live_reader_release or cf_live_reader_close; do not free it.
When no swap or rollback happened since the last call it is the same
pointer, read with one atomic load and no write.
Guarantee: nothrow. NULL for a NULL `r`.

```c
CF_API cf_u64 cf_live_reader_generation(const cf_live_reader* r);
```

Implementation: [`cf_live_reader_generation` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1024).

The generation of the snapshot the reader holds, as cf_live_status
counts it; 0 before the first get and after a release.
Guarantee: nothrow. 0 for a NULL `r`.

```c
CF_API void cf_live_reader_release(cf_live_reader* r);
```

Implementation: [`cf_live_reader_release` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1028).

Drops the held snapshot, for a worker going idle: a reader that is not
called pins the snapshot it last saw, however many swaps come after.
The next get takes the current one.
Guarantee: nothrow. A NULL `r` is accepted.

```c
CF_API size_t cf_live_restarts(const cf_live* l, char* buf, size_t cap);
```

Implementation: [`cf_live_restarts` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1302).

The CF_RESTART keys whose new value waits for a restart, one a line,
in `buf` as far as `cap` allows; the length it needs, 0 for none.
Guarantee: nothrow. Measure-or-write: the text is cut where `cap` ends and is
terminated; a NULL `buf` stores nothing.

```c
CF_NODISCARD CF_API cf_bool cf_live_status_get(cf_live* l, cf_live_status* out);
```

Implementation: [`cf_live_status_get` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1262).

Copies the status into `out`, whose `size` the caller sets, as far as
it reaches (D-51): a caller built against a later, larger struct gets
what this library has, one built against an earlier gets what it
asked for. False for a NULL, or a size smaller than 1.0's.
Guarantee: strong. False writes nothing to `out`; the live is only read.

```c
CF_NODISCARD CF_API cf_bool cf_live_last_error(cf_live* l, cf_error* err);
```

Implementation: [`cf_live_last_error` (lib/config/src/core/live.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/live.c#L1277).

The last failure's error, copied into `err` (cf_error_copy); false,
and `err` cleared, when no reload has failed. Any thread.
Guarantee: strong. The live is only read; the copy is the caller's.

## cf_lock.h

cf_lock.h - a lock that plugs in (D-227, D-220).

A write may exclude another writer, and what does it is the program's
choice: `cf_lock_none()` takes nothing (the default), `cf_lock_sidecar()`
takes a kernel lock on a file kept beside the one written, and a program
may fill a `cf_locker` of its own (a service it asks, a database lock, an
embedded mutex), as it fills a `cf_packer`. The locker knows nothing of
configuration; it is given a path and a wait.

```c
CF_API const cf_locker* cf_lock_none(void);
```

Implementation: [`cf_lock_none` (lib/platform/src/lock.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/lock.c#L47).

The built-in lockers, as functions (no data is exported from the
library): the default, which takes nothing and always succeeds, and the
kernel lock on the file `&lt;dir>/.&lt;base>.cf-lock` beside `path`, which is
kept and never removed. A `cf_lock_sidecar()` on the `none` platform
returns a locker whose `take` fails CF_E_CAPABILITY, `this build has no
files to lock`.
Guarantee: nothrow. A constant; nothing is taken.

```c
CF_API const cf_locker* cf_lock_sidecar(void);
```

Implementation: [`cf_lock_sidecar` (lib/platform/src/lock.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/lock.c#L53).

Guarantee: nothrow. A constant; nothing is taken until the locker is used.

## cf_log.h

cf_log.h - what the library has to say that is not an error.

An error stops a configuration and comes back in a cf_error. Some
things deserve a line in the program's log without stopping anything:
a key nobody defined, under CF_UNKNOWN_WARN; a deprecated key still in
use; a value the contract refused and fell back from; each reload, and
the keys waiting for a restart. Each is an event with a level, a
stable name a log pipeline can match on, and the key and source it is
about, handed to a function the program gives:

    static void to_syslog(void* user, const cf_log_event* e) {
        syslog(e->level >= CF_LOG_WARN ? LOG_WARNING : LOG_INFO,
               "configforge %s %s: %s", e->event, e->key ? e->key : "-",
               e->message);
    }
    cf_builder_log(b, to_syslog, NULL, CF_LOG_INFO);

The library never writes to stderr or anywhere else by itself. An
event's strings belong to the library and are valid during the call.
The function is called on the thread that creates the configuration,
or that drives a cf_live's reloads.

```c
CF_API const char* cf_log_level_name(cf_log_level level);
```

Implementation: [`cf_log_level_name` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L5416).

The name of a level: "debug", "info", "warn", "error".
Guarantee: nothrow. A static name; "?" for a level out of range.

## cf_numeric.h

cf_numeric.h - locale-independent numeric conversion, and units.

INTERNAL (D-51), but for cf_text_to_u64, the dates and the units: the
other conversions are exported for the tests, and outside the 1.x
promise - a minor release may change them. Their functions are declared
only under CF_INTERNAL_API (D-51, D-88). A program reads a number with
cf_value_from_text, and one whose type it does not know with
cf_value_infer. The units ("30s", "512MiB"; D-113, D-222) are public, in
their first minor release (D-89).

strtod, atoi and printf("%f") all follow the active locale's decimal
separator, so a configuration file written on one machine would not
parse identically on another. These conversions are therefore always
the library's own, at every standard level and on every toolchain.

Floating point uses exact integer digit generation (Steele & White /
Burger & Dybvig), which produces the shortest decimal string that
round-trips, identically on every platform. Decision D-25.

### Integers

```c
CF_NODISCARD CF_API cf_bool cf_text_to_i64(const char* s, size_t len, cf_i64* out, size_t* end);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_to_i64` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L59).

Parse an optionally signed decimal integer. Returns CF_TRUE on
success. Rejects overflow, empty input, and surrounding space;
callers trim deliberately. When end is NULL the whole input must be
consumed; otherwise *end receives the number of bytes consumed.

```c
CF_NODISCARD CF_API cf_bool cf_text_to_u64(const char* s, size_t len, cf_u64* out, size_t* end);
```

Implementation: [`cf_text_to_u64` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L30).

The decimal digits at the start of s[0..len) as a number, up to 2^64 - 1, which
no cf_value holds: an index, a count, a size. No sign, no space and no locale.
With `end` NULL the whole text has to be digits; otherwise *end is how many there
were. CF_FALSE for none of them, or a number past the largest. (2.18)
Guarantee: strong. `out` and `end` are written only on success.

### Floating point

Disable with CF_WITH_REAL=0 on targets where CF_REAL is not needed.
The exact digit generator uses about 1 KB of stack, which is the
only part of the library that a very small target might refuse.

```c
CF_API size_t cf_f64_to_text(double v, char* buf, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_f64_to_text` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L1121).

Write the shortest decimal string that reads back as exactly v, the sign
of a zero included; of two shortest strings as near to v, the one whose
last digit is even. Output is identical on every platform. Returns the
length written, or 0 when cap is too small or v is not finite.

NaN and infinity are deliberately not representable: a configuration
value cannot be either, and rejecting them here keeps every codec
from having to invent a spelling.

```c
CF_NODISCARD CF_API cf_bool cf_text_to_f64(const char* s, size_t len, double* out, size_t* end);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_to_f64` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L1446).

Parse a C-locale floating point number. The decimal separator is
always '.', never the locale's. Accepts the forms produced by
cf_f64_to_text and the usual hand-written ones.

Range: a number from 10^309 up, or one that would round to infinity,
is refused. Below the smallest subnormal the result is zero, down to
10^-400; a number under that is refused as well. The result is the
nearest double, the even one of two as near, however many digits the
text has.

```c
CF_NODISCARD CF_API cf_bool cf_text_to_f64_flags(const char* s, size_t len, double* out, size_t* end, unsigned* flags);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_to_f64_flags` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L1450).

```c
CF_NODISCARD CF_API cf_bool cf_f64_from_decimal(cf_u64 digits, int exp10, double* out);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_f64_from_decimal` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L1422).

digits x 10^exp10 for a reader that has the digits already, 19 at most: the
double that cf_text_to_f64 gives for their text, or CF_FALSE where one step
does not settle it, and the text has to be read. (2.10)

```c
CF_API cf_u64 cf_f64_bits(double d);
CF_API double cf_f64_from_bits(cf_u64 bits);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_f64_bits` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L1639), [`cf_f64_from_bits` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L1645).

A double as its IEEE 754 bit pattern, and back, by memcpy. (1.5)

```c
CF_API double cf_f64_from_f16_bits(cf_u32 bits);
CF_API double cf_f64_from_f32_bits(cf_u32 bits);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_f64_from_f16_bits` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L1654), [`cf_f64_from_f32_bits` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L1671).

A half- and a single-precision pattern (in the low 16 and 32 bits) as
a double, exactly, the non-finite ones included. (1.5)

### Tier 0 type inference

Used only when no definition exists. Deliberately timid: see the
Type Inference section of the specification and decision D-24.

```c
CF_API cf_scalar_kind cf_infer_scalar(const char* s, size_t len);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_infer_scalar` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L1776).

### Dates and times (D-326)

A configuration has no type for a date: its value is the text, which every reader
gives in one form. These read such a text, and write one. The grammar is RFC 3339's
(`2026-12-27T10:00:00.5+03:00`) and what TOML takes beside it: a space for the `T`,
a time without seconds, a date alone, a time alone, and both without an offset. No
locale, no table of time zones and no call of the platform, so the answer is the
same everywhere. (2.14)

```c
CF_NODISCARD CF_API cf_bool cf_datetime_parse(const char* s, size_t n, cf_datetime* out, const char** reason);
```

Implementation: [`cf_datetime_parse` (lib/numeric/src/datetime.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/datetime.c#L159).

All of a text as a date, a time or both. What is finer than a nanosecond is cut. On a
refusal `out` is as it was and `reason`, which may be NULL, is a sentence of the
library's own, or NULL for a missing argument.
Guarantee: strong.

```c
CF_API size_t cf_datetime_format(const cf_datetime* d, char* buf, size_t cap);
```

Implementation: [`cf_datetime_format` (lib/numeric/src/datetime.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/datetime.c#L221).

As RFC 3339 has it: `T`, seconds always, a fraction where there is one without zeros
at its end, `Z` for UTC. Returns the length written (the text is terminated), or 0
with an empty string when `cap` is too small or a part is out of its range.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_datetime_to_unix(const cf_datetime* d, cf_i64* seconds);
```

Implementation: [`cf_datetime_to_unix` (lib/numeric/src/datetime.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/datetime.c#L279).

The seconds from 1970-01-01T00:00:00Z to a date and time with its offset, as POSIX
counts them: a leap second is the one after it. Without an offset no one can say, and
the answer is CF_FALSE. The fraction is `nanosecond`, before 1970 too.
Guarantee: strong.

```c
CF_NODISCARD CF_API cf_bool cf_datetime_from_unix(cf_i64 seconds, cf_u32 nanosecond, cf_datetime* out);
```

Implementation: [`cf_datetime_from_unix` (lib/numeric/src/datetime.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/datetime.c#L291).

The way back, in UTC, for the years 0 to 9999; CF_FALSE outside them.
Guarantee: strong.

```c
CF_NODISCARD CF_API size_t cfi_datetime_read(const char* p, size_t n, cf_datetime* out, const char** why);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_datetime_read` (lib/numeric/src/datetime.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/datetime.c#L122).

The date, the time or both that `p` begins with: its bytes, or 0 with the reason.

### Units: durations and sizes (D-113, D-222)

`"1h30m"` and `"512MiB"` read as the whole number of the unit's base
(5400000 ms, 536870912 B). A unit is an open value: the two built-in
ones are reached through cf_unit_duration_get and cf_unit_size_get
(functions, not data, so that a shared library on every platform
exports them), and a program writes a cf_unit of its own with its own
parser. The parsers know no configuration: cf_def.unit (cf_define.h)
is what binds a key to one. Every abbreviation the two read is a row
of the table in docs/Guide.md, "Durations and sizes".

Notation: case-sensitive, no whitespace, no locale. A fraction ("1.5h")
is read when the result is a whole number of base units, and refused
otherwise, never rounded. A bare number is the base unit. A suffixed
form has no sign. Every product and sum is checked against the
largest cf_i64 before it is made; an overflow is a refusal.

```c
CF_API void cf_unit_options_init(cf_unit_options* o);
```

Implementation: [`cf_unit_options_init` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L2128).

The defaults above. A NULL pointer is accepted and left alone.
Guarantee: nothrow.

```c
CF_API const cf_unit* cf_unit_duration_get(void);
CF_API const cf_unit* cf_unit_size_get(void);
```

Implementation: [`cf_unit_duration_get` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L2535), [`cf_unit_size_get` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L2539).

The two built-in units, valid for the life of the program.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_unit_parse(const cf_unit* u, const char* s, size_t n, cf_i64* out, const char** reason);
```

Implementation: [`cf_unit_parse` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L2139).

`u->parse`, usable alone: NULL arguments (no unit, no text, no place for the
number) are refused. `reason` may be NULL, and is NULL on a refusal that has
no sentence of its own (the text is not in the unit's notation).
Guarantee: strong.

```c
CF_API size_t cf_unit_format(const cf_unit* u, cf_i64 v, char* buf, size_t cap);
```

Implementation: [`cf_unit_format` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L2150).

`u->format`: a duration as "1h30m", a size as "512MiB" (the largest exact
suffix), a negative number as the bare number. Returns the length written
(the text is terminated), or 0 with an empty string when `cap` is too small
or the unit has no formatter.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_unit_table_read(const cf_unit_table* t, const char* s, size_t n, cf_i64* out, const char** reason);
```

Implementation: [`cf_unit_table_read` (lib/numeric/src/numeric.c)](https://github.com/develooper1994/configforge/blob/main/lib/numeric/src/numeric.c#L2065).

One term, or a sum of terms, `number` and an abbreviation, read exactly (no
floating point): the notation above, over this table. A bare number
(optionally signed) is the base unit when `allow_bare`. A table whose
`size` does not reach `refused` is refused, as any other wrong table is.
2.1's experimental `cf_unit_table_parse` read the table without `size`; it
is gone rather than kept under its old name, so a program built against
2.1 fails to load instead of having its table read at the wrong offsets
(D-252).
Guarantee: strong.

## cf_platform.h

cf_platform.h - what the platform provides, behind one door.

INTERNAL (D-51): exported for ConfigForge Doctor and the tests, and
outside the 1.x promise - a minor release may change it. Its functions
are declared only under CF_INTERNAL_API (D-51, D-88), but
cf_platform_name and the cf_platform_has_ queries, which are promised:
a program may ask what the build can do. So are cf_platform_dir_list,
cf_platform_fopen, cf_platform_now_ms and cf_platform_fd_read, _write
and _nonblock (D-345), for which C has no answer either. A program uses the
configforge.h functions for the rest.

Three things a configuration library needs that C89 has no answer
for: the process environment, the command line as UTF-8, and a
directory listing. Each has a POSIX shape, a Windows shape, and a
target with neither.

The rule is the same one the portability layer follows for compilers:
**the build picks the file, the call site never asks**. A platform
implementation lives in src/platform/&lt;name>/ and is the only place
allowed to name a platform macro, which gate.semgrep enforces.

Each implementation guards its whole body with its own
CF_PLATFORM_* macro. That guard is not a scattered #ifdef: it exists
so the amalgamation, which is one translation unit and cannot have
the build choose for it, can carry every platform and let the
preprocessor select.

### Which platform

Decided in cf_platform_file.h, included above, and nowhere else:
CF_PLATFORM_WIN32, CF_PLATFORM_POSIX and CF_PLATFORM_NONE. NONE can be
set by hand for a target that has none of this, and then every
capability below reports that it is absent rather than pretending.

```c
CF_API const char* cf_platform_name(void);
```

Implementation: [`cf_platform_name` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L14), [`cf_platform_name` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L93), [`cf_platform_name` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L39).

The name this build was compiled for, for explain() and the report.
Guarantee: nothrow.

### Capabilities

Queried rather than assumed, so a caller can say "this build cannot
list a directory" instead of handing back an empty one - which looks
exactly like an empty configuration and is the more dangerous of the
two answers.

```c
CF_NODISCARD CF_API cf_bool cf_platform_has_environ(void);
```

Implementation: [`cf_platform_has_environ` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L18), [`cf_platform_has_environ` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L97), [`cf_platform_has_environ` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L43).

Guarantee: strong. A capability query; it changes nothing.

```c
CF_NODISCARD CF_API cf_bool cf_platform_has_dir_list(void);
```

Implementation: [`cf_platform_has_dir_list` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L22), [`cf_platform_has_dir_list` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L101), [`cf_platform_has_dir_list` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L47).

Guarantee: strong. A capability query; it changes nothing.

```c
CF_NODISCARD CF_API cf_bool cf_platform_has_wide_args(void);
```

Implementation: [`cf_platform_has_wide_args` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L26), [`cf_platform_has_wide_args` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L105), [`cf_platform_has_wide_args` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L51).

Guarantee: strong. A capability query; it changes nothing.

### The environment

```c
CF_API char* const* cf_platform_environ(void);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_environ` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L30), [`cf_platform_environ` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L111), [`cf_platform_environ` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L55).

NULL where none is reachable, which is not an error: a program with
no environment is a normal thing on a small target.

### A descriptor

What cf_serve_report needs of a connected stream socket (D-123): a
capability query, a socket test, the non-blocking flag, and a read and
a write each bounded by a time. POSIX, and Windows 10 and later, where
the int holds the SOCKET, the mode is left alone (it cannot be read
back) and each send is bounded by SO_SNDTIMEO, read back and restored
(C-10c-m); the none platform says no. The channel is a part behind an interface
(D-229).

```c
CF_NODISCARD CF_API cf_bool cf_platform_has_fd_io(void);
```

Implementation: [`cf_platform_has_fd_io` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L34), [`cf_platform_has_fd_io` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L119), [`cf_platform_has_fd_io` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L1044).

Guarantee: strong. A capability query; it changes nothing.

```c
CF_NODISCARD CF_API cf_bool cf_platform_fd_is_socket(int fd);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_fd_is_socket` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L38), [`cf_platform_fd_is_socket` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L123), [`cf_platform_fd_is_socket` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L1048).

Guarantee: strong. A query on the descriptor; it changes nothing.

```c
CF_API int cf_platform_fd_nonblock(int fd, int on);
```

Implementation: [`cf_platform_fd_nonblock` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L43), [`cf_platform_fd_nonblock` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L129), [`cf_platform_fd_nonblock` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L1062).

Set (`on` true) or clear O_NONBLOCK; returns the flag as it was, 1 or 0, or
-1 on failure. (2.18)
Guarantee: basic. The flag may be left as it was found when -1 is returned.

```c
CF_API long cf_platform_fd_read(int fd, void* buf, size_t cap, long timeout_ms);
```

Implementation: [`cf_platform_fd_read` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L49), [`cf_platform_fd_read` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L170), [`cf_platform_fd_read` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L1070).

Bytes read (at most `cap`), 0 at end of stream, -1 on failure, -2 when
`timeout_ms` passed with nothing to read; negative: no limit. (2.18)
Guarantee: basic. Nothing but `buf` is written; the descriptor's position is
the stream's.

```c
CF_NODISCARD CF_API cf_bool cf_platform_fd_write(int fd, const void* buf, size_t n, long timeout_ms);
```

Implementation: [`cf_platform_fd_write` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L57), [`cf_platform_fd_write` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L190), [`cf_platform_fd_write` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L1109).

Every byte of `buf`, or false: each wait is at most `timeout_ms` (negative:
no limit). A peer that went away is a false return and never a signal. (2.18)
Guarantee: basic. Some of the bytes may have been written when false is returned.

### The command line in UTF-8

On Windows `main`'s argv arrives in the active ANSI code page, so a
value containing any non-ASCII character is wrong before any parser
sees it - and what the code page dropped cannot be converted back,
which is why the Windows implementation reads the wide command line
rather than converting argv. It does so only for an argv that is this
process's own; one a caller made is returned as it is. Identity
everywhere else, so a caller writes the same two lines on every platform.

```c
CF_API char* const* cf_platform_args(int argc, char* const* argv, cf_arena* arena, int* out_argc);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_args` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L65), [`cf_platform_args` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L254), [`cf_platform_args` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L93).

### Directory listing

```c
CF_API int cf_platform_dir_list(const char* path, char (*names)[CF_PLATFORM_NAME_MAX], int max, cf_error* err);
```

Implementation: [`cf_platform_dir_list` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L99), [`cf_platform_dir_list` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1031), [`cf_platform_dir_list` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L382).

Names only, no path, no order, dotfiles already skipped. Returns the
count, or -1 with `err` set. The caller sorts, because the order
decides which file wins and that is the caller's rule, not the
platform's.

Only files are listed, and links are followed to see what they
name, because a Kubernetes mount is links to files. A subdirectory
is skipped. Anything else - a FIFO, a socket, a device, a link to
nothing - is -2 with `err` naming it: opened as a file, a FIFO waits
for a writer for ever. -2 is also more than `max` files, or a name
too long for a slot. -1 is a directory that cannot be read at all,
which an optional source may accept; -2 is one that was read and
cannot be handed over whole, which nothing should, because the file
left out could be the one that decides a value. (2.18)
Guarantee: basic. `names` is unspecified after a failure.

```c
CF_NODISCARD CF_API cf_bool cf_platform_has_trusted_dir(void);
```

Implementation: [`cf_platform_has_trusted_dir` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L109), [`cf_platform_has_trusted_dir` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1102), [`cf_platform_has_trusted_dir` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L461).

Whether this platform can say who may write to a directory and its
files (POSIX: yes; Windows and a build with no operating system:
no - an access control list is not a mode, and an answer that
guessed would be wrong both ways).
Guarantee: strong. A capability query; it changes nothing.

```c
CF_API int cf_platform_dir_list_trusted(const char* path, char (*names)[CF_PLATFORM_NAME_MAX], int max, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_dir_list_trusted` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L120), [`cf_platform_dir_list_trusted` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1110), [`cf_platform_dir_list_trusted` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L472).

cf_platform_dir_list, and in the same pass the check of D-83: the
directory, every entry and every file an entry names must be ones
nobody but their owner and root can change, and a sticky
directory's entries must belong to root, to the directory's owner
or to the program's user. -2 with
`err` naming the first that is not, as for any entry that cannot be
handed over (CF_OPTIONAL does not excuse it). Where
cf_platform_has_trusted_dir is false it is cf_platform_dir_list.

```c
CF_NODISCARD CF_API cf_bool cf_platform_file_trusted(const char* dir, const char* path, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_file_trusted` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L113), [`cf_platform_file_trusted` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1065), [`cf_platform_file_trusted` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L465).

The same rules on one file, `path`, that a document of the listed directory
`dir` includes: the file and every directory between the two. Both are
normalised, and `path` lies below `dir` ("": the current directory).

### The Windows Registry

Every value under one key, in UTF-8, each with the path of the
subkey holding it. Windows only; everywhere else the walk fails and
says so, because a registry source that read nothing on Linux would
look exactly like an empty one.

```c
CF_NODISCARD CF_API cf_bool cf_platform_has_registry(void);
```

Implementation: [`cf_platform_has_registry` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L154), [`cf_platform_has_registry` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L329), [`cf_platform_has_registry` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L785).

Guarantee: strong. A capability query; it changes nothing.

```c
CF_API int cf_platform_registry_walk(const char* root, cf_arena* arena, cf_platform_reg_fn fn, void* ctx, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_registry_walk` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L158), [`cf_platform_registry_walk` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L333), [`cf_platform_registry_walk` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L969).

Every value under `root` - "HKCU\\Software\\MyApp", HKCU, HKLM, HKCR,
HKU or HKCC first - and every subkey's, to CF_MAX_DEPTH. Buffers come
from `arena`. 0 when walked, 1 when `root` does not exist, -1 with
`err` set.

### macOS's user defaults

One domain's values as a document - dictionaries, arrays and values
in order - with each value's path for explain(). macOS only, under
CF_WITH_PREFERENCES; everywhere else the walk fails and says so,
because a source that read nothing would look exactly like an empty
domain.

```c
CF_NODISCARD CF_API cf_bool cf_platform_has_preferences(void);
```

Implementation: [`cf_platform_has_preferences` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L171), [`cf_platform_has_preferences` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L352), [`cf_platform_has_preferences` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L1163).

Guarantee: strong. A capability query; it changes nothing.

```c
CF_API int cf_platform_preferences_walk(const char* domain, cf_arena* arena, cf_platform_pref_fn fn, void* ctx, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_preferences_walk` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L175), [`cf_platform_preferences_walk` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L554), [`cf_platform_preferences_walk` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L1167).

Every value of `domain` ("com.example.app") in the scope W3-F2b's
answer names. Buffers come from `arena`. 0 when walked, 1 when the
domain has no values, -1 with `err` set.

### File stamps

Modification time and size, which is what a change check compares.
Cheap, portable and pollable - and it misses a file rewritten inside
one clock tick with the same length, which is said out loud here
rather than discovered later. The exact answer is to rebuild and
compare digests.

A directory is stamped by what it holds: the latest modification time
among it and its entries, and their total size plus their count, with
dotfiles skipped as the listing skips them. A directory's own time
moves when an entry is added or removed and not when one is edited in
place, so stamping only the directory missed the commonest change to
a drop-in directory there is.

```c
CF_NODISCARD CF_API cf_bool cf_platform_stamp(const char* path, cf_stamp* out);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_stamp` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L89), [`cf_platform_stamp` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L288), [`cf_platform_stamp` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L285).

False when the path cannot be stamped, which is not an error: a file
that is not there yet has a stamp saying so, and its arrival is a
change like any other.

```c
CF_NODISCARD CF_API int cf_platform_lock_take(cf_lock* held, const char* path, unsigned long wait_ms, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_lock_take` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L72), [`cf_platform_lock_take` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L753), [`cf_platform_lock_take` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L217).

The sidecar lock on `path`.cf-lock: 1 with it held; 0 with err set: CF_E_BUSY
"'%s' is busy: another writer holds its lock; try again" after `wait_ms`,
CF_E_SOURCE "cannot lock '%s': %s" when the lock file cannot be opened.
`held->handle` is a file descriptor on POSIX, (long)(INT_PTR) of the HANDLE
on Windows, -1 when not held. (D-227)

```c
CF_API void cf_platform_lock_give(cf_lock* held);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_lock_give` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L83), [`cf_platform_lock_give` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L809), [`cf_platform_lock_give` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L278).

Releases and closes; does nothing for a lock not held. The lock file is kept.

### Where a program is, and what is at a path (D-298)

```c
CF_NODISCARD CF_API cf_bool cf_platform_cwd(char* out, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_cwd` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L125), [`cf_platform_cwd` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L310), [`cf_platform_cwd` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L435).

The current directory, absolute, in UTF-8. False when there is none, it does
not fit or cannot be told.

```c
CF_NODISCARD CF_API int cf_platform_path_kind(const char* path);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_path_kind` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L132), [`cf_platform_path_kind` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L318), [`cf_platform_path_kind` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L447).

### Who can read a file

1 when every user of the machine can read it, 0 when not, -1 when
this platform cannot say. Windows says -1: whether "everyone" may read
a file is a walk over an access control list with inheritance and
group membership in it, and an answer that guessed would be wrong in
both directions - which, for the one question this exists to answer,
"is this secret exposed", is worse than no answer.

```c
CF_API int cf_platform_world_readable(const char* path);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_world_readable` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L137), [`cf_platform_world_readable` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L628), [`cf_platform_world_readable` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L310).

### Creating a file only its owner can read

For a file that may hold a secret and does not exist yet, such as a
new store. cf_platform_has_private_create says whether this platform
can do it; a caller that gets false creates the file its own way
rather than failing, because the default mode is what it had before.

cf_platform_create_private returns 1 when it created an empty file
that only its owner can read and write, 0 when the path already
exists (it is left exactly as it was, mode and contents; "exists" is
an answer, not an error), and -1 with `err` set, naming the path and
the reason, when it cannot be created - a directory that is not
there, no permission. It never replaces or truncates anything.

POSIX creates it with mode 0600 in the same call that creates it
(O_CREAT | O_EXCL), not by changing the mode afterwards, so there is
no moment at which another user could open it; the umask can only
remove bits from 0600, never add them. Windows creates it
(CREATE_NEW) with a protected access control list that grants full
access to the file's owner alone and inherits nothing from the
directory. What that does not do: an administrator can still take
ownership, and backup software still reads it. A build with no
operating system has no answer and reports it.

```c
CF_NODISCARD CF_API cf_bool cf_platform_has_private_create(void);
```

Implementation: [`cf_platform_has_private_create` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L142), [`cf_platform_has_private_create` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L820), [`cf_platform_has_private_create` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L315).

Guarantee: strong. A capability query; it changes nothing.

```c
CF_API int cf_platform_create_private(const char* path, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_create_private` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L146), [`cf_platform_create_private` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L824), [`cf_platform_create_private` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L319).

### A shared, read-only object for a child process (D-195)

The bytes of a configuration's image in an object another process can
map and nobody can change. Linux and FreeBSD: an anonymous memfd with
all four seals (write, shrink, grow, seal), so that even a descriptor
reopened through /proc maps nothing writable. macOS and the other BSDs,
which have no seals: a POSIX shared memory object opened a second time
read-only, whose name is unlinked at once; the read-only descriptor is
the one handed over. Windows: an unnamed section, duplicated with
FILE_MAP_READ access only. *handle is the descriptor, or the HANDLE's
value; the program hands it to the child it starts (an environment
variable, SCM_RIGHTS, PROC_THREAD_ATTRIBUTE_HANDLE_LIST) and closes it
with cf_platform_share_close.

cf_platform_share_map maps a handle read-only, refusing one that is not
sealed (Linux, FreeBSD) or that could write (elsewhere). Without
CF_WITH_IMAGE_SHARE, and on a platform with none of these, both refuse
with CF_E_CAPABILITY and say what to do instead.

```c
CF_NODISCARD CF_API cf_bool cf_platform_share_create(const void* bytes, size_t n, long* handle, cf_error* err);
CF_NODISCARD CF_API cf_bool cf_platform_share_map(long handle, const char** base, size_t* n, cf_error* err);
CF_API void cf_platform_share_unmap(const char* base, size_t n);
CF_API void cf_platform_share_close(long handle);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_share_create` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L243), [`cf_platform_share_create` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1830), [`cf_platform_share_create` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L1200), [`cf_platform_share_map` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L253), [`cf_platform_share_map` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1890), [`cf_platform_share_map` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L1240), [`cf_platform_share_unmap` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L265), [`cf_platform_share_unmap` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1946), [`cf_platform_share_unmap` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L1279), [`cf_platform_share_close` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L270), [`cf_platform_share_close` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1960), [`cf_platform_share_close` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L1286).

### A handle to wait on (D-35, option 3)

Something an event loop can wait on beside its own descriptors: an
inotify descriptor on Linux, a kqueue descriptor on macOS and the
BSDs, an event HANDLE on Windows. It is not a callback and it owns no
thread - the caller waits, on a thread of its choosing, when it
chooses.

What is watched is the directory each path lives in, or the path
itself when that is a directory. Editors save by writing a new file
and renaming it over the old one, and a watch on the old file follows
it into the bin. So a wake-up means "ask now", never "it changed": a
neighbouring file wakes it too, and cf_changed stays the authority.

A directory that does not exist yet is watched through its nearest
ancestor that does, and drain() moves the watch down as the missing
levels appear - so an optional file in a directory nobody has created
still wakes the caller when it arrives.

```c
CF_NODISCARD CF_API cf_bool cf_platform_has_wake(void);
```

Implementation: [`cf_platform_has_wake` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L192), [`cf_platform_has_wake` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1235), [`cf_platform_has_wake` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L647).

Guarantee: strong. A capability query; it changes nothing.

```c
CF_NODISCARD CF_API cf_platform_wake* cf_platform_wake_open(const char* const* paths, size_t              n, const cf_allocator* a, cf_error*           err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_wake_open` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L196), [`cf_platform_wake_open` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1239), [`cf_platform_wake_open` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L651).

NULL with `err` set, naming the path and the reason. The paths are
copied; nothing passed here need outlive the call.

```c
CF_API int cf_platform_wake_fd(const cf_platform_wake* w);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_wake_fd` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L206), [`cf_platform_wake_fd` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1288), [`cf_platform_wake_fd` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L700).

A descriptor that becomes readable, or -1 where the handle is not a
descriptor.

```c
CF_API void* cf_platform_wake_handle(const cf_platform_wake* w);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_wake_handle` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L211), [`cf_platform_wake_handle` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1292), [`cf_platform_wake_handle` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L705).

A HANDLE that becomes signalled, or NULL where the handle is not one.

```c
CF_NODISCARD CF_API cf_bool cf_platform_wake_drain(cf_platform_wake* w);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_wake_drain` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L216), [`cf_platform_wake_drain` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1302), [`cf_platform_wake_drain` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L709).

Consume what woke the handle and re-arm anything that needs it. False
when some path can no longer wake it; polling cf_changed still works.

```c
CF_API int cf_platform_wake_wait(cf_platform_wake* w, long timeout_ms);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_wake_wait` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L221), [`cf_platform_wake_wait` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1350), [`cf_platform_wake_wait` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L741).

Wait up to `timeout_ms` (negative: without limit). 1 when woken, and
then already drained; 0 on timeout; -1 when waiting failed.

```c
CF_API void cf_platform_wake_close(cf_platform_wake* w);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_wake_close` (lib/platform/src/none/none.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/none.c#L227), [`cf_platform_wake_close` (lib/platform/src/posix/posix.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/posix.c#L1375), [`cf_platform_wake_close` (lib/platform/src/win32/win32.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/win32.c#L761).

## cf_platform_file.h

cf_platform_file.h - which platform this is, and opening a file by a
UTF-8 path: the one thing of the platform layer that the serialization
library uses.

cf_platform_fopen and cf_platform_now_ms are promised (D-345). The rest is
INTERNAL (D-51): exported for the tests, outside the promise, and declared
only under CF_INTERNAL_API (D-88). cf_platform.h includes this header.

It is a header of its own so that the serialization library can open a
file without carrying the environment, the directory listing, the
Registry or the change handle behind cf_platform.h. For the same
reason it holds the choice of platform: the three files that
implement the opener guard themselves by it (src/platform/&lt;name>/file.c),
and may include nothing of the platform layer but this.

### Which platform

Decided here and nowhere else. CF_PLATFORM_NONE can be set by hand
for a target that has none of this, and then every capability below
reports that it is absent rather than pretending.

### Opening a file by a UTF-8 path

fopen, with the path in UTF-8 everywhere (D-15). On Windows fopen
takes the active code page, which cannot spell most of the world's
names - a home directory under a Turkish or Greek user name cannot
be opened through it on a Western code page - so the Windows
implementation converts to UTF-16 and calls _wfopen. Identity
elsewhere.

Returns a FILE* as void*, so that this header does not include
&lt;stdio.h> for everyone who includes the library: gate.interface
holds the public headers to the system headers they need. NULL when
the file cannot be opened, or on a build with no stdio.

```c
CF_API void* cf_platform_fopen(const char* path, const char* mode);
```

Implementation: [`cf_platform_fopen` (lib/platform/src/none/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/file.c#L24), [`cf_platform_fopen` (lib/platform/src/posix/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/file.c#L45), [`cf_platform_fopen` (lib/platform/src/win32/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/file.c#L45).

As above. Close it with fclose. (2.18)
Guarantee: strong. NULL and nothing is left open on failure.

```c
CF_API unsigned long cf_platform_now_ms(void);
```

Implementation: [`cf_platform_now_ms` (lib/platform/src/none/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/file.c#L93), [`cf_platform_now_ms` (lib/platform/src/posix/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/file.c#L182), [`cf_platform_now_ms` (lib/platform/src/win32/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/file.c#L65).

Milliseconds of a clock that never goes back, from an arbitrary start: the
difference of two is how long something took, past a change of the time of day
and past the counter's own end. (unsigned long)-1 where there is no clock. (2.18)
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_platform_has_files(void);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_has_files` (lib/platform/src/none/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/file.c#L36), [`cf_platform_has_files` (lib/platform/src/posix/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/file.c#L87), [`cf_platform_has_files` (lib/platform/src/win32/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/file.c#L61).

Whether this build has files to open: CF_TRUE on posix and win32, and on
none unless CF_NO_STDIO is defined. A reader asks before it opens, so that
a build with no files answers CF_E_CAPABILITY and not a plain "cannot
open" (K-11b, D-220).

```c
CF_NODISCARD CF_API cf_bool cfi_platform_slurp(const char* path, cf_arena* ar, void (*between)(void* user), void* user, cfi_slurp* out);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_platform_slurp` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L178), [`cfi_platform_slurp` (lib/platform/src/posix/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/file.c#L128).

```c
CF_NODISCARD CF_API cf_bool cfi_stamp_same(const cf_stamp* a, const cf_stamp* b);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_stamp_same` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L169).

Whether two stamps are of one state. Guarantee: nothrow.

```c
CF_API int cf_platform_write_file_with(const char* path, const void* data, size_t size, const cf_file_options* o, unsigned  fail_at, void (*on_retry)(void* user), void* user, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_write_file_with` (lib/platform/src/none/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/file.c#L47), [`cf_platform_write_file_with` (lib/platform/src/posix/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/file.c#L636), [`cf_platform_write_file_with` (lib/platform/src/win32/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/file.c#L424).

------------------------------------------------------------------ *
The core of cf_file_replace (cf_file.h; D-224, D-127)

1 or 0, failing at step `fail_at` (1 to cf_platform_write_steps()) as if
that system call had failed (0: no failure), and calling `on_retry(user)`
before each sleep of the Windows rename retry when not NULL (for the
test, which closes the holder there). No global state (D-101).
cf_file_replace is this with fail_at 0 and no hook.
------------------------------------------------------------------

### The replace refused when the file changed (D-186)

```c
CF_API int cf_platform_write_file_if_hook(const char* path, const void* data, size_t size, const void* expect, size_t expect_size, const cf_file_options* o, cf_bool owner_only, void (*between)(void* user), void* user, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_write_file_if_hook` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L253).

The core of cf_file_replace_if (cf_file.h): 1 when it is made, -1 when the file
no longer holds `expect`, 0 for any other failure. It calls `between(user)` once,
after the temporary is complete and before the comparison: for the test, which
changes the file there. No global state (D-101). NULL: no call. `owner_only`: a file
that was not there is made with mode 0600, the temporary's own from its open,
whatever the umask (F-9); one that is there keeps its mode. Windows: no effect.

```c
CF_API int cf_platform_write_file_if_with(const char* path, const void* data, size_t size, const void* expect, size_t expect_size, const cf_file_options* o, cf_bool owner_only, unsigned       fail_at, void (*between)(void* user), void* user, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_write_file_if_with` (lib/platform/src/none/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/file.c#L63), [`cf_platform_write_file_if_with` (lib/platform/src/posix/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/file.c#L653), [`cf_platform_write_file_if_with` (lib/platform/src/win32/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/file.c#L431).

The core of both, failing at step `fail_at` as cf_platform_write_file_with
does (the test's loop over the steps).

```c
CF_API int cf_platform_write_file_new(const char* path, const void* data, size_t size, const cf_file_options* o, unsigned fail_at, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_write_file_new` (lib/platform/src/none/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/file.c#L76), [`cf_platform_write_file_new` (lib/platform/src/posix/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/file.c#L669), [`cf_platform_write_file_new` (lib/platform/src/win32/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/file.c#L447).

1 when `path` is a new file that holds the data; -1 when an entry of that
name exists, which is left as it is; 0 for any other failure. The name is
given without replacing (POSIX link, Windows a move without replace), and
where that cannot be had this fails. cf_file_replace_if with no
`expect` then renames, after its check. On POSIX a `fail_at` one past the
last step is that case, for the test of both.

```c
CF_API int cfi_file_write_private(const char* path, const void* data, size_t size, const cf_file_options* o, cf_bool only_new, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_file_write_private` (lib/platform/src/none/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/file.c#L82), [`cfi_file_write_private` (lib/platform/src/posix/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/file.c#L683), [`cfi_file_write_private` (lib/platform/src/win32/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/file.c#L461).

cf_file_replace, or with `only_new` cf_platform_write_file_new, of a document with
secrets: a file that was not there is its owner's alone (0600), whatever the umask.
One that was there keeps its mode. Windows: as those are.

```c
CF_API unsigned cf_platform_write_steps(void);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_write_steps` (lib/platform/src/none/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/none/file.c#L89), [`cf_platform_write_steps` (lib/platform/src/posix/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/posix/file.c#L268), [`cf_platform_write_steps` (lib/platform/src/win32/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/win32/file.c#L114).

How many steps can fail: POSIX 6, Windows 5, none 0.

```c
CF_API unsigned long cf_platform_writer_syncs(const cf_file_writer* w);
CF_NODISCARD CF_API cf_bool cf_platform_writer_close_counted(cf_file_writer* w, unsigned long*  syncs, cf_error*       err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_platform_writer_syncs` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L314), [`cf_platform_writer_close_counted` (lib/platform/src/file_layer.c)](https://github.com/develooper1994/configforge/blob/main/lib/platform/src/file_layer.c#L319).

For the test: how many syncs this writer has issued, and the close that
says so (cf_file_writer_close, which also reports it in *syncs when that
is not NULL). A count of the writer's own, never a global.

## cf_port.h

cf_port.h - ConfigForge portability layer.

This is the ONLY header in the project permitted to test __STDC_VERSION__,
_MSC_VER, __GNUC__ or any comparable macro. Enforced by CI.

Baseline is C89. Where the toolchain offers more, it is used - but only for
capability and performance, never for anything whose output is part of a
contract. See the Portability Layer section of the specification.

Define CF_FORCE_PORTABLE to disable every opportunistic upgrade. CI builds
the whole suite both ways and compares the output byte for byte.

### Standard level detection

### Build features

In a header of their own, because there are two versions of it: the
source tree's holds defaults, and the one generated at configure time
holds the values a compiled library actually used. An installed
library ships the generated one, so a consumer cannot disagree with
it by accident - and disagreeing is not a small thing, because
CF_WITH_REAL decides whether cf_value's union has a double in it.

Included here rather than where each option is used, so that every
translation unit agrees whether or not it includes that header. A
feature macro visible in one file and absent in another is how two
objects end up with different struct layouts.

### 64-bit integer

Required. A build without one fails here rather than silently
narrowing CF_INT, because a value model that varies per platform
makes cross-platform determinism impossible.

### Boolean

Deliberately not _Bool even where available: an ABI type must not
change size with the consumer's language standard.

### GCC's extensions

CF_GNUC is GCC's version where GCC's extensions are really there, and
0 where they are not. __GNUC__ alone cannot say: the Portable C
Compiler defines it as 4 to get past system headers that test for it,
and has neither the atomic builtins nor all of the attributes, so a
test of __GNUC__ chose __sync_add_and_fetch and pcc stopped at the
first file. Everything below asks CF_GNUC.

### inline

### What a later standard can say (D-53)

The library is C89 so that it builds everywhere; a program compiled
as a later standard gets what that standard adds to the same
declarations, as the C++ header does for C++.

CF_NODISCARD marks a call whose result is the only way to know it
failed - a create, a try, an open, a write. C23's and C++17's
[[nodiscard]], which a (void) cast silences where ignoring is meant.
Not GCC's warn_unused_result, which a cast does not silence, so code
that ignores a result on purpose would have no way to say so.

### Export control

CF_API marks every function a program may call. In a static build it
is nothing. In a shared one it is what makes the library usable at
all on Windows - a DLL exports only what is marked, so without it the
DLL exported nothing - and on ELF and Mach-O it pairs with
-fvisibility=hidden, so the library's internals stay internal and the
dynamic symbol table holds the interface and nothing else.

CF_SHARED comes from cf_build_options.h, which states the build's
facts: a consumer of an installed DLL gets dllimport without being
told, unless it links configforge_baked, which is always static and
whose target defines CF_LINKS_STATIC. CF_BUILDING_LIBRARY is defined
only while the library's own sources compile.

### Compile-time assertion

The C89 fallback is the negative-array-size idiom. The typedef name
carries the line number so two assertions can share a scope.

### Function attributes

### Bits of a word

CF_HAVE_CLZ64: the compiler counts the zeros at either end of 64 bits
itself, __builtin_clzll and __builtin_ctzll. CF_WORD_LITTLE: and the
first byte in memory is a word's lowest, so that a scan may ask a word
where it has to stop.

### Registers wider than the target's

CF_HAVE_AVX2_ASKED: a function may be compiled for AVX2 by itself, and
__builtin_cpu_supports asks the processor the program runs on whether
it has it. CF_HAVE_AVX512_ASKED: the same for AVX-512 with VBMI2. MSVC
has neither.

### Atomic reference counting

Snapshot acquire/release needs one atomic increment. Toolchains with
no atomic support get a single-threaded build, refused at compile
time if threads were requested. Stated in the support matrix rather
than hidden.

```c
CF_API void cf_ref_init(cf_refcount* rc, cf_i32 n);
CF_API cf_i32 cf_ref_inc(cf_refcount* rc);
CF_API cf_i32 cf_ref_dec(cf_refcount* rc);
CF_API cf_i32 cf_ref_get(const cf_refcount* rc);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_ref_init` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L25), [`cf_ref_inc` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L29), [`cf_ref_dec` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L45), [`cf_ref_get` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L63).

Sets the initial count. Not a plain assignment at the call site:
the member is volatile on some builds and its spelling is this
layer's business, not the caller's.

### ASCII-only character handling

NEVER use &lt;ctype.h>. tolower/toupper/isspace/isdigit are
locale-dependent: in a Turkish locale toupper('i') is 'I' with a dot
and tolower('I') loses it, so key normalisation through the C library
resolves different keys on a Turkish system than on an English one.

```c
CF_API int cf_cmp_bytes(const char* a, size_t alen, const char* b, size_t blen);
CF_API int cf_cmp_ascii_ci(const char* a, size_t alen, const char* b, size_t blen);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_cmp_bytes` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L95), [`cf_cmp_ascii_ci` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L133).

Byte-wise comparison. Never strcoll: ordering must be reproducible.

### Integers

```c
CF_API size_t cf_i64_to_text(cf_i64 v, char* buf, size_t cap);
CF_API size_t cf_u64_to_text(cf_u64 v, char* buf, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_i64_to_text` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L272), [`cf_u64_to_text` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L228).

Write the decimal form of v. Returns the length written, or 0 when
cap is too small. Always terminates when cap > 0.

### Bounded formatting

snprintf is C99. The C89 fallback is not "use sprintf" - an unbounded
formatter is a defect at any standard level - so a small bounded
formatter is implemented instead, and used unconditionally so that
output is identical in both portability modes.

Supported conversions: %s %c %d %i %u %ld %li %lu %zu %x %% and the
ConfigForge extensions %I (cf_i64), %U (cf_u64) and %S (a const char* followed
by a size_t, for a slice that is not NUL-terminated). Width,
precision and flags are deliberately not supported; callers that
need alignment build it themselves. A conversion that is not one of
these is written as it stands, and so is the rest of the format: the
arguments after it cannot be told apart.

Returns the number of characters that would have been written,
excluding the terminator, as snprintf does. Always NUL-terminates
when cap > 0.

```c
CF_API size_t cf_fmt(char* buf, size_t cap, const char* fmt, ...);
```

Implementation: [`cf_fmt` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L477).

Guarantee: nothrow. The text is cut to `cap`, NUL-terminated; the return is the full
length.

```c
CF_API size_t cf_fmt_append(char* buf, size_t cap, size_t at, const char* fmt, ...);
```

Implementation: [`cf_fmt_append` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L492).

Guarantee: nothrow. As cf_fmt; an `at` past the end of `buf` writes nothing.

```c
CF_API size_t cfi_fmt_shown(char* buf, size_t cap, size_t at, const char* p, size_t n);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_fmt_shown` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L551).

Guarantee: nothrow. As cf_fmt_append, of p[0, n) as a line of a terminal or a log may
have it: a control character, a NUL, DEL and one of C1 as "\\n", "\\x1b" and
"\\u0085", every other byte as it is.

```c
CF_NODISCARD CF_API cf_bool cfi_text_plain(const char* s, size_t n);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_text_plain` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L581).

Guarantee: nothrow. Whether s[0, n) has no such character.

```c
CF_API size_t cf_vfmt(char* buf, size_t cap, const char* fmt, va_list ap);
```

Implementation: [`cf_vfmt` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L468).

Guarantee: nothrow. As cf_fmt.

### Build description, reported in explain() and in the provenance

report so that a restricted build is distinguishable from a full one.

```c
CF_API const char* cf_port_description(void);
```

Implementation: [`cf_port_description` (lib/port/src/port.c)](https://github.com/develooper1994/configforge/blob/main/lib/port/src/port.c#L594).

Guarantee: nothrow.

## cf_provenance.h

cf_provenance.h - a provenance report of a configuration that somebody else
resolved.

cf_report writes the report of a cf_config. An adapter has none: git, Spring or
systemd has decided, and says which file gave what. It records here what it was
told, and what comes out is a report that Doctor reads as any other.

    cf_provenance* p    = cf_provenance_new(NULL);
    cf_report_info info = CF_REPORT_INFO_INIT;

    cf_provenance_source(p, "global", "git", 10);
    cf_provenance_source(p, "local", "git", 0);
    cf_provenance_add(p, 10, "user.name", 9, &v, CF_FALSE, "/etc/gitconfig");
    cf_provenance_secret(p, NULL, 0);
    n = cf_provenance_report(p, &info, NULL, 0);
    ... cf_provenance_report(p, &info, buf, n + 1) ...
    cf_provenance_free(p);

Nothing is read and nothing is decided but what wins: of a key's values, the one
of the lowest rank, and of two of one source the later.

```c
CF_NODISCARD CF_API cf_provenance* cf_provenance_new(const cf_allocator* a);
```

Implementation: [`cf_provenance_new` (lib/config/src/diag/provenance.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/provenance.c#L38).

An empty record, its memory from `a`, or from malloc for NULL. NULL for no
memory. (2.18)
Guarantee: strong.

```c
CF_API void cf_provenance_free(cf_provenance* p);
```

Implementation: [`cf_provenance_free` (lib/config/src/diag/provenance.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/provenance.c#L54).

Guarantee: nothrow. NULL is nothing.

```c
CF_NODISCARD CF_API cf_bool cf_provenance_source(cf_provenance* p, const char* name, const char* kind, int rank);
```

Implementation: [`cf_provenance_source` (lib/config/src/diag/provenance.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/provenance.c#L69).

A source, which the report lists in the order of these calls: its name, what kind it
is ("file", "env", "git") and its rank, which no other source has; the lower wins.
Both texts are copied. It may come before or after its values. (2.18)
Guarantee: strong. CF_FALSE for a NULL argument, a rank that is taken, no room, and
once a report was written.

```c
CF_NODISCARD CF_API cf_bool cf_provenance_add(cf_provenance* p, int rank, const char* key, size_t n, const cf_value* v, cf_bool as_text, const char* at);
```

Implementation: [`cf_provenance_add` (lib/config/src/diag/provenance.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/provenance.c#L99).

A value that the source of `rank` gives key[0..n), and where: "app.ini:14:3", or
NULL. `as_text` is CF_TRUE for a source without types, whose `8080` may be a number.
All of it is copied. (2.18)
Guarantee: strong. CF_FALSE for a key that is none (cf_key_valid), no room, and once
a report was written.

```c
CF_NODISCARD CF_API cf_bool cf_provenance_secret(cf_provenance* p, const char* key, size_t n);
```

Implementation: [`cf_provenance_secret` (lib/config/src/diag/provenance.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/provenance.c#L128).

The key is a secret: a blind report has the length and a digest of its values and
not the values. A NULL `key` is every key, for a source that may hold credentials
anywhere. (2.18)
Guarantee: strong. CF_FALSE for a key that is none, no room, and once a report was
written.

```c
CF_API size_t cf_provenance_report(cf_provenance* p, const cf_report_info* info, char* buf, size_t cap);
```

Implementation: [`cf_provenance_report` (lib/config/src/diag/provenance.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/provenance.c#L176).

The report, as cf_report_write writes one: with a NULL `buf` only the length. The
record is closed by the first call, and may be written again. 0 and an empty `buf`
for no room, a value whose source was not given, what cf_report_write refuses, and a
build without CF_WITH_REPORT. (2.18)
Guarantee: basic. The record may be closed when it fails.

## cf_report.h

cf_report.h - the provenance report.

The artifact D-16 specifies. It is the interface between the library
and Doctor, between ConfigForge and any foreign-ecosystem adapter,
and - through Report Replay - a source format the library itself has
to read. Changing it later breaks all three, which is why the schema
is versioned from v1 and why the blind and full forms are
distinguishable at the top rather than by inspection.

```c
CF_API size_t cf_report_write(const cf_keyspace* ks, const cf_defset* ds, const cf_source_view* sv, const cf_report_info* info, char* buf, size_t cap);
```

Implementation: [`cf_report_write` (lib/config/src/diag/report.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/report.c#L456).

Render the report. Measure-or-write: with a NULL buffer nothing is
stored and the length still accumulates. `info` may be NULL, for a
blind report that names nothing. 0, and an empty `buf`, when there is
no key space or `info` did not start from CF_REPORT_INFO_INIT - its
size is below 1.0's - or its mode is neither CF_REPORT_BLIND nor
CF_REPORT_FULL. A call with no error to give refuses by writing
nothing.
Guarantee: strong. Key space, definitions and sources are read, never
written; `buf` is the caller's and holds an empty string on a refusal.

### Misreads (D-121), internal, not exported

```c
CF_API size_t cf_report_key_write(const cf_keyspace* ks, const cf_defset* ds, const cf_source_view* sv, const char* key, size_t keylen, cf_report_mode mode, char* buf, size_t cap);
```

Implementation: [`cf_report_key_write` (lib/config/src/diag/report.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/report.c#L392).

One key as the report writes it, alone - explain() for a machine:

  { "configforge_key": 1, "key": "server.port",
    "value": { "definition": ..., "candidates": [...], "selected": ... } }

The object under "value" is exactly what the report holds under
"keys.&lt;key>", so whatever reads one reads the other. A key nobody
supplied has no candidates and a null selection. `mode` redacts as
the report does. Unsupported modes return 0 and an empty buffer.
Measure-or-write; 0 without CF_WITH_REPORT.
Guarantee: strong. As cf_report_write.

```c
CF_API size_t cf_schema_write(const cf_defset* ds, const char* title, cf_bool closed, char* buf, size_t cap, cf_error* err);
```

Implementation: [`cf_schema_write` (lib/config/src/diag/report.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/report.c#L1368).

The definitions as a JSON Schema (draft 2020-12), for editors: a file
that names it gets completion, documentation and validation as it is
typed, from the contract the program declared. Design.md, section 41.

`closed` puts "additionalProperties": false on every object, and true
on a prefix opened with cf_defset_open, so an editor flags a misspelt
key the way CF_UNKNOWN_REJECT does and cf_defset_schema reads the
schema back as the same definitions. "required" is never
written - a required key may come from the environment, so a file
without it is not wrong - and neither is a sensitive key's default, nor
a CF_REL_IF_EQUALS relation on one, which would show its value.
Measure-or-write; 0 with `err` set when the keys nest deeper than
CF_MAX_DEPTH, or in a build without CF_WITH_REPORT.
Guarantee: strong. The definitions are read, never written; a refusal sets `err`
and leaves an empty `buf`.

```c
CF_API size_t cf_schema_write_hover(const cf_defset* ds, const char* title, cf_bool closed, const char* const* md, char* buf, size_t cap, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_schema_write_hover` (lib/config/src/diag/report.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/report.c#L1373).

INTERNAL (D-51, D-219): cf_schema_write with a "markdownDescription"
beside each definition's description, for `configforge gen hover`.
md[i] is the text for cf_defset_at(ds, i), or NULL for none; `md`
NULL writes what cf_schema_write writes. An item of a list gets none:
the list carries it. The texts are copied out, never kept.
Guarantee: strong, as cf_schema_write.

### Report Replay

A full report loaded as a source reproduces, on a developer's
machine, exactly the configuration a production process was running.
Not an approximation, and not a reconstruction from files that may
have changed since.

A blind report cannot be replayed, because it has no values. That is
refused rather than half-applied.

```c
CF_API size_t cf_source_replay_state_size(void);
```

Implementation: [`cf_source_replay_state_size` (lib/config/src/diag/report.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/report.c#L1606).

Guarantee: nothrow. A size.

```c
CF_NODISCARD CF_API cf_bool cf_source_replay(cf_source* s, const char* name, int rank, const char* path, unsigned flags, void* state, size_t state_size);
```

Implementation: [`cf_source_replay` (lib/config/src/diag/report.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/report.c#L1610).

Guarantee: strong. The arguments are checked before `s` or `state` is touched;
CF_FALSE leaves both as they were. The file is read at load, not here.

```c
CF_API const cf_error* cf_source_replay_error(const cf_source* s);
```

Implementation: [`cf_source_replay_error` (lib/config/src/diag/report.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/diag/report.c#L1631).

Guarantee: nothrow. The load's error, or NULL when it did not fail (or `s` is not
a replay source).

## cf_serialize.h

cf_serialize.h - the serialization layer.

Reading a configuration file and writing a provenance report are the
same problem seen from two sides: bytes to a key space, and a key
space to bytes. They are solved once, here, in a layer that knows
nothing about configuration semantics.

    bytes  &lt;->  blob / sink          byte source and sink
                codec                format grammar, both directions
                document events      begin_table, begin_array, scalar
                flattener            events &lt;-> flat key space

The flattener is deliberately not in this file. This layer may use
the leaf types - values, errors, arenas - and may not touch the key
space, the definitions or the sources. That boundary is checked in
CI so that extracting this layer later stays a directory move.

### Bytes in

A whole document in memory, the blob, is how every reader reads, and
the one way most callers need: configuration files are kilobytes, and
a whole input gives zero-copy string slices and exact locations.

A feed is the other way (2.4, D-173): the library pulls the bytes in
pieces, for a device without room for the whole file at once, where
the peak and not the steady footprint is what counts (D-61). A codec
with a reader of its own for a feed reads through a window of
CF_STREAM_WINDOW bytes; one without is given the whole input, gathered
first, so cf_codec_decode_stream works with every codec.

```c
CF_API void cf_blob_mem(cf_blob* b, const char* p, size_t n, const char* name);
```

Implementation: [`cf_blob_mem` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L24).

Guarantee: nothrow.

```c
CF_API cf_feed* cf_feed_mem(cf_feed_memory* m, const char* p, size_t n, const char* name);
```

Implementation: [`cf_feed_mem` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L50).

A feed over `n` bytes in memory, which must outlive it, for tests and
for input already in memory that a streaming reader is to read as it
would a file. It reads its bytes once. Returns &m->feed, or NULL for a
NULL `m`.
Guarantee: nothrow.

```c
CF_API void cf_feed_file(cf_feed* f, void* file, const char* name);
```

Implementation: [`cf_feed_file` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L91).

A feed over an open file: `file` is a FILE* opened for reading, passed
as void* so that this header needs no &lt;stdio.h> (as cf_platform_fopen
returns one). The caller opens and closes it; the feed reads it from
where it stands. In a build with no stdio the first read fails with
CF_E_CAPABILITY.
Guarantee: nothrow.

```c
CF_API size_t cf_blob_skip_bom(const cf_blob* b);
```

Implementation: [`cf_blob_skip_bom` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L130).

How many bytes a reader skips at the start of a document: 3 when it
begins with a UTF-8 byte order mark (EF BB BF), else 0. A mark is not
part of the text, and only the first bytes are one.
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_text_is_utf8(const char* p, size_t n);
```

Implementation: [`cf_text_is_utf8` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L138).

Whether n bytes are UTF-8 as RFC 3629 has it: no overlong form, no
surrogate (U+D800 to U+DFFF), nothing past U+10FFFF, no sequence cut
short. A NUL is a character like any other. (1.5)
Guarantee: strong. A pure check; it changes nothing.

```c
CF_NODISCARD CF_API cf_bool cf_blob_file(cf_blob* b, cf_arena* ar, const char* path, cf_error* err);
```

Implementation: [`cf_blob_file` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L248).

Reads a whole file into the arena. CF_E_SOURCE when it cannot be
opened or read; the caller decides whether that is fatal.
Guarantee: basic. `b` is untouched; the arena keeps the bytes it took and stays
valid; nothing leaks.

```c
CF_API cf_arena* cf_blob_arena(cf_arena* ar);
```

Implementation: [`cf_blob_arena` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L142).

Where a file's bytes go for one reading (D-61): an arena of their own,
from `ar`'s allocator, so that they are gone once the reader is done -
the key space keeps copies of the values - or `ar` itself when it is
fixed and has none to lend. NULL when there is no room for one.
cf_blob_arena_done frees it, zeroed, when it was its own.
Guarantee: strong. NULL when there is no room; `ar` is as it was.

```c
CF_API void cf_blob_arena_done(cf_arena* bytes, cf_arena* ar);
```

Implementation: [`cf_blob_arena_done` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L151).

Guarantee: nothrow.

### Bytes out

Measure-or-write, exactly like cf_fmt: with a NULL buffer nothing is
stored and the length still accumulates, so a caller sizes a buffer
by rendering once into nothing.

```c
CF_API void cf_sink_init(cf_sink* s, char* buf, size_t cap);
```

Implementation: [`cf_sink_init` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L294).

Guarantee: nothrow.

```c
CF_API void cf_sink_write(cf_sink* s, const char* p, size_t n);
```

Implementation: [`cf_sink_write` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L300).

Guarantee: basic. The sink stays valid; past its room the text is cut and the length
still counts. `p` may lie in the sink's own buffer: it is read before it is written.

```c
CF_API void cf_sink_putc(cf_sink* s, char c);
```

Implementation: [`cf_sink_putc` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L304).

Guarantee: basic. As cf_sink_write.

```c
CF_API void cf_sink_puts(cf_sink* s, const char* z);
```

Implementation: [`cf_sink_puts` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L365).

Guarantee: basic. As cf_sink_write; a NULL `z` writes nothing.

```c
CF_API void cf_sink_fmt(cf_sink* s, const char* fmt, ...);
```

Implementation: [`cf_sink_fmt` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L371).

Guarantee: basic. As cf_sink_write.

```c
CF_API void cf_sink_terminate(cf_sink* s);
```

Implementation: [`cf_sink_terminate` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L391).

Guarantee: basic. As cf_sink_write; the text is cut at the room and ends with a NUL.

```c
CF_NODISCARD CF_API cf_bool cf_sink_overflowed(const cf_sink* s);
```

Implementation: [`cf_sink_overflowed` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L397).

Guarantee: strong. A query; it changes nothing.

```c
CF_API void cf_sink_json_string(cf_sink* out, const char* p, size_t n);
```

Implementation: [`cf_sink_json_string` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L471).

JSON, written by hand where a document is not the key space's (a
report, a diff): text as a JSON string, escaped; a value as JSON.
Guarantee: basic. As cf_sink_write.

```c
CF_API void cf_sink_json_value(cf_sink* out, const cf_value* v);
```

Implementation: [`cf_sink_json_value` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L499).

Guarantee: basic. As cf_sink_write.

### Locations

```c
CF_API size_t cf_loc_text(const cf_loc* at, char* buf, size_t cap);
```

Implementation: [`cf_loc_text` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L646).

"app.toml:14:3"; "app.toml:14" when the column is 0, not counted, and
just the file when there is no position.
Guarantee: nothrow. Cut to `cap`; the return is the full length.

### Document events

A parser is an event producer, never a source. It emits these and
knows nothing about keys; one shared flattener owns key
construction, array counting and location formatting.

Without that split the key rules would live in every parser and
would drift apart, which is the repetition this project exists to
remove - applied to its own internals.

`name` is the member name inside a table and NULL inside an array,
where position is the name.

```c
CF_API size_t cf_sink_key_limit(const cf_doc_sink* out);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_sink_key_limit` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L860).

What a reader may build a key of: the sink's key_limit when it reaches
that member and lends workspace, otherwise CF_KEY_MAX - 1.

```c
CF_NODISCARD CF_API cf_bool cf_sink_grow(const cf_doc_sink* out, char** buf, size_t* cap, size_t keep, size_t need);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_sink_grow` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L886).

Room for `need` bytes in *buf, which holds `cap` and whose first `keep`
   bytes stay: when it is short, a block of twice the size (or `need`, if
   more) from reserve_work, the kept bytes copied. CF_FALSE, with *buf and
cap as they were, when the sink lends no workspace or is out of it.

```c
CF_NODISCARD CF_API cf_bool cf_sink_number(const cf_doc_sink* out, const char* name, size_t n, const cf_value* v, const char* text, size_t len, const cf_loc* at);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_sink_number` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L876).

A typed number to the sink, with its literal: the sink's number when it
reaches that member and sets it, otherwise scalar (not textual).

### Codecs

```c
CF_NODISCARD CF_API cf_bool cfi_codec_has_tree(const cf_codec* c);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_codec_has_tree` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L313).

Whether the codec has encode_tree: compiled with it, and set.

```c
CF_NODISCARD CF_API cf_bool cf_encoder_room(const cf_codec* c, size_t depth, size_t* n);
CF_NODISCARD CF_API cf_bool cf_encoder_deepen(const cf_codec* c, void* state, void* room, size_t n, size_t depth);
```

Implementation: [`cf_encoder_room` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L1000), [`cf_encoder_deepen` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L1021).

An encoder that `c->encoder` made writes CF_MAX_DEPTH levels. For more, up to
CF_DEPTH_CEILING (D-331), a program that calls it itself gives it room:
cf_encoder_room says in *n how many bytes a document of `depth` levels needs,
and cf_encoder_deepen gives them to the state the encoder has just made, before
the first event. `room` is aligned for any object and lasts as long as the
state. cf_dom_write_within does this for a tree. CF_FALSE for a codec of the
program's own, and for a writer that keeps its own limits (INI, CSV). (2.18)
Guarantee: strong. The state stays as it was on CF_FALSE.

```c
CF_API const cf_codec* cf_codec_by_name(const char* name);
```

Implementation: [`cf_codec_by_name` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L200).

Compiled-in codecs only. NULL when the format exists but this build
left it out, which the caller must report rather than ignore: a
configuration system whose purpose is explaining where values come
from must not have a build option that makes a file invisible.
Guarantee: nothrow. NULL for a name with no compiled-in codec.

```c
CF_API const cf_codec* cf_codec_by_path(const char* path);
```

Implementation: [`cf_codec_by_path` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L261).

Guarantee: nothrow. NULL for a path no compiled-in codec claims.

```c
CF_API const cf_codec* cf_codec_among(const cf_codec* const* list, size_t n, const char* name, const char* path);
```

Implementation: [`cf_codec_among` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L276).

Among a caller's codecs (cf_builder_codec): the one called `name`
when it is not NULL, else the one whose extensions match `path`;
NULL for none. The built-in codecs are not looked at.
Guarantee: nothrow. NULL for none.

```c
CF_NODISCARD CF_API cf_bool cf_codec_decode(const cf_codec* c, const cf_blob* in, const cf_doc_sink* out, cf_error* err);
```

Implementation: [`cf_codec_decode` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L518).

Reads `in` through `c`: its decode_self when its size reaches that
member and it is set, else its decode. False with `err` set when it
refuses the bytes, or has neither. A text codec that does not declare
its own encoding (CF_CODEC_SELF_ENCODED) reads only bytes that are
UTF-8: cf_encoding_check looks first, and refuses the rest with their
place. (1.5; the check 1.8, D-108)
Guarantee: basic. `in` is not changed; `out` may have been given the events before
the refusal.

```c
CF_NODISCARD CF_API cf_bool cf_codec_decode_insitu(const cf_codec* c, char* buf, size_t n, const char* name, const cf_doc_sink* out, cf_error*          err);
```

Implementation: [`cf_codec_decode_insitu` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L537).

A JSON or CBOR document read in a buffer the caller gives up (M-16,
D-181): no copy and no sink storage for its strings. JSON strings are
unescaped over their own bytes (an escape only shrinks), each ended by a
NUL written where its closing quote was, and the sink's scalar is handed
a pointer into `buf`, valid while the caller keeps the buffer as it is;
reserve_text is never called. CBOR's text strings are pointers into
`buf` too, length-delimited and not ended by a NUL; a string of chunks
(indefinite length) is gathered over its own bytes. A member name is
read as cf_codec_decode reads it. Any other codec, JSON5 included, is
refused with CF_E_CAPABILITY, "in-situ reading is for JSON and CBOR";
so is every call in a build without CF_WITH_INSITU, naming the option.
After the call, read or refused, the bytes of `buf` are no longer the
document: copy it first to keep it.
Guarantee: basic. `buf` is changed; `out` may have been given the
events before the refusal.

```c
CF_NODISCARD CF_API cf_bool cf_codec_decode_stream(const cf_codec* c, cf_feed* in, const cf_doc_sink* out, cf_error*          err);
```

Implementation: [`cf_codec_decode_stream` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L604).

Reads `in` through `c` in pieces (2.4, D-173): the codec's
decode_stream when its size reaches that member and it is set; else
the whole input is gathered in the sink's workspace (reserve_work) and
read by cf_codec_decode, with its refusals and its check for UTF-8. A
sink with no reserve_work is refused with CF_E_CAPABILITY, as is a feed
without its size or its read. A failing read's `err` is returned as it
set it.
Guarantee: basic. `out` may have been given the events before the
refusal; the feed has been read up to the failure. A feed is read once:
a TOML array of tables reopened after another table, which a whole read
takes, is refused.

```c
CF_NODISCARD CF_API cf_bool cfi_feed_open(cf_feed* f, const char* path, cf_error* err);
CF_API void cfi_feed_close(cf_feed* f);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_feed_open` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L102), [`cfi_feed_close` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L113).

The file at `path` opened as a feed, and closed again (D-174).

```c
CF_NODISCARD CF_API cf_bool cfi_blob_rest(cf_blob* b, cf_arena* ar, const char* path, void* stream, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_blob_rest` (lib/serialize/src/blob.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/blob.c#L173).

What is left of an open FILE*, which it closes, as cf_blob_file reads `path`.

```c
CF_API void cfi_window_open(cfi_window* w, cf_feed* feed, char* buf, size_t cap, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_window_open` (lib/serialize/src/window.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/window.c#L130).

```c
CF_API void cfi_window_utf8(cfi_window* w);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_window_utf8` (lib/serialize/src/window.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/window.c#L148).

From here on, a byte the feed gives that is not UTF-8 fails the window
with cf_encoding_check's message and place; a sequence cut between two
reads is held until the next completes it. Called before the first
peek.

```c
CF_API size_t cfi_window_peek(cfi_window* w, const char** p, size_t want);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_window_peek` (lib/serialize/src/window.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/window.c#L186).

At least `want` bytes at *p when the feed has them and the buffer holds
them, else as many as it has: fewer means the end of the input, a
failure (cfi_window_failed), or more than the window holds.

```c
CF_API void cfi_window_take(cfi_window* w, size_t n);
CF_API size_t cfi_window_mark(const cfi_window* w);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_window_take` (lib/serialize/src/window.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/window.c#L222), [`cfi_window_mark` (lib/serialize/src/window.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/window.c#L237).

Past n bytes of the last peek's.

```c
CF_NODISCARD CF_API cf_bool cfi_window_rewind(cfi_window* w, size_t mark);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_window_rewind` (lib/serialize/src/window.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/window.c#L241).

Back to a mark; CF_FALSE, and nothing moved, when its bytes are gone.

```c
CF_NODISCARD CF_API cf_bool cfi_window_failed(const cfi_window* w);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_window_failed` (lib/serialize/src/window.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/window.c#L257).

Whether a read failed or a byte was refused; `err` says which.

```c
CF_API void cfi_window_place(const cfi_window* w, cf_u32* line, cf_u32* col);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_window_place` (lib/serialize/src/window.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/window.c#L261).

The line and column, from 1, of the next byte.

```c
CF_NODISCARD CF_API cf_bool cfi_window_too_long(cfi_window* w);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_window_too_long` (lib/serialize/src/window.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/window.c#L266).

The refusal of a value or a look-back longer than the window, at the
next byte (its first), with CF_REASON_BUDGET. Returns CF_FALSE.

```c
CF_NODISCARD CF_API cf_bool cf_codec_can_read(const cf_codec* c);
```

Implementation: [`cf_codec_can_read` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L320).

Whether `c` reads: CF_CODEC_READ and a decoder of either kind. (1.5)
Guarantee: strong. A pure check; it changes nothing.

```c
CF_API const char* cf_format_of_path(const char* path);
```

Implementation: [`cf_format_of_path` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L769).

Names a format this library knows about whether or not it was
compiled in, so the error can say which option to turn on.
Guarantee: nothrow.

```c
CF_API const char* cf_format_option(const char* format);
```

Implementation: [`cf_format_option` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L842).

Guarantee: nothrow.

```c
CF_API const char* cf_format_at(size_t i);
```

Implementation: [`cf_format_at` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L784).

The name of the i-th format of the table, in table order, or NULL past
the end: every format this library knows about, whether or not this
build compiled its codec (cf_codec_at lists the built ones). The one
list the tools that print or test every format run through. (2.1)
Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_format_holds(const char* format, unsigned* holds);
```

Implementation: [`cf_format_holds` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L793).

CF_TRUE and *holds the bits of the format called `format`, whether
or not this build has its codec; CF_FALSE, *holds untouched, for a
format this library has no writer for (properties, ion) and for a
name it does not know. (1.8)
Guarantee: strong. `holds` is written only on success.

```c
CF_NODISCARD CF_API cf_bool cf_format_reads(const char* format, unsigned* reads);
```

Implementation: [`cf_format_reads` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L811).

CF_TRUE and *reads the CF_READS_* bits of the format called `format`,
whether or not this build has its codec; CF_FALSE, *reads untouched, for
a name this library does not know. YAML's stream is the built-in parser's:
a build that reads YAML with libyaml or libfyaml reads it whole. (2.4)
Guarantee: strong. `reads` is written only on success.

```c
CF_NODISCARD CF_API cf_bool cf_format_limits(const char* format, size_t* max_path, size_t* max_depth);
```

Implementation: [`cf_format_limits` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L826).

CF_TRUE and the limits of the reader of the format called `format`:
max_path the longest joined path of names (dots counted) to a table,
   array or value that the format both writes and reads back, a length
   the reader and the writer both take and not the first one refused
   (TOML's reader judges a header and a dotted key of a line as the one
   joined path); (size_t)-1 when there is none; and
max_depth the most tables and arrays one inside another below the
   document it accepts ((size_t)-1 for none; 0 for a format with no
   nesting). A format never writes what its own reader refuses, so the
   converter leaves out a table past these. CF_FALSE, both untouched, for
   a name this library does not know. (1.8)
   Guarantee: strong. Both outputs are written only on success.

```c
CF_API size_t cf_codec_count(void);
```

Implementation: [`cf_codec_count` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L107).

Guarantee: nothrow.

```c
CF_API const cf_codec* cf_codec_at(size_t i);
```

Implementation: [`cf_codec_at` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L115).

Guarantee: nothrow. NULL past the last codec.

```c
CF_API size_t cf_codec_select(unsigned all_of, unsigned none_of, const cf_codec** out, size_t cap);
```

Implementation: [`cf_codec_select` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L119).

The built-in codecs whose caps hold every bit of `all_of` and none of
`none_of`, in registry order: at most `cap` of them are written to
`out` (NULL when `cap` is 0), and the number that match in all is
returned, as the size cf_report needs is. (1.5)
Guarantee: nothrow. At most `cap` are written; the return is the number that match.

```c
CF_API size_t cf_codec_kind(const cf_codec* c, char* buf, size_t cap);
```

Implementation: [`cf_codec_kind` (lib/serialize/src/codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/codec.c#L149).

What kind of format `c` is, as text for a person, comma-separated in
this order: "text" or "binary"; "self-describing" or "schema-bound";
"typed" or "untyped"; "arrays", "arrays of values" or "no arrays";
"read and written", "read" or "written" ("neither read nor written"
for a codec that does neither). Returns the length needed, as
snprintf does; a NULL codec gives 0 and an empty string. (1.5)
Guarantee: nothrow. Cut to `cap`; the return is the length needed.

### Tag, length, value, by a layout the program gives (D-93)

TLV has no one standard, so it is a codec the program makes: the
layout says how wide a tag and a length are and in which byte
order, how the document ends, and what each tag is - its key, its
type, and for a nested one the tags inside it. Each value is placed
in explain() as "&lt;file>, byte &lt;n>", n the offset of its tag. A tag
the layout does not name is refused unless the layout says to skip
or keep it. Read only: writing back keeps what a layout skips, and
is wave 6's.

```c
CF_NODISCARD CF_API cf_bool cf_tlv_codec_sized(cf_codec* out, size_t out_size, const cf_tlv_layout* layout, cf_error*            err);
```

Implementation: [`cf_tlv_codec_sized` (lib/serialize/src/tlv.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/tlv.c#L1934).

A codec that reads `layout`, made in `out`: the program owns `out`,
the layout, and every table and key it points to, and each must
outlive every configuration that reads with the codec - as any codec
given to cf_builder_codec must; a `static` one is the usual way.
The layout is checked whole here, and false with `err` set
(CF_E_DEFINITION, the layout's name as source) names the first
mistake; `out` then reads nothing. The codec is named the layout's
name, takes its extensions, reads only, and is never chosen from
content (CF_CODEC_NAMED_ONLY). Off in a build without CF_WITH_TLV,
and says so. (1.5)
Guarantee: strong. `out` is the caller's output and reads nothing after a refusal;
nothing else is touched.

### A codec made of a schema (2.5, D-262)

For a format whose bytes do not say what they are, and whose schema the
program holds as its own tools wrote it.

```c
CF_NODISCARD CF_API cf_bool cf_schema_codec_sized(cf_codec* out, size_t out_size, const cf_codec_schema* schema, cf_error*              err);
```

Implementation: [`cf_schema_codec_sized` (lib/serialize/src/schema_codec.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/schema_codec.c#L212).

A codec that reads by `schema`, made in `out`: the program owns `out`, the
schema and all it points to, and each must outlive every configuration
that reads with the codec, as a layout's do (cf_tlv_codec). False with
`err` set (CF_E_DEFINITION) when the schema is not one, or does not
define the message; what a type refers to is looked for when a document
is read. The codec reads only, wants a sink that lends work storage, and
is never chosen from content (CF_CODEC_NAMED_ONLY). A build without the
kind's option says so (CF_E_CAPABILITY).
Guarantee: strong. `out` is the caller's output and reads nothing after a refusal;
nothing else is touched.

```c
CF_NODISCARD CF_API cf_bool cf_codec_compose_sized(cf_codec* out, size_t out_size, const cf_compose* spec, cf_error*         err);
```

Implementation: [`cf_codec_compose_sized` (lib/serialize/src/compose.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/compose.c#L256).

Make a named, read-only codec in the program's storage. Keep out, spec,
the base, the name and both contexts alive while any configuration uses
the codec. A repair lends its bytes until decoding returns. A filter
fills the four document callbacks of up and forwards events to down.
A build without CF_WITH_COMPOSE refuses with CF_E_CAPABILITY.
Guarantee: strong. `out` is the caller's output and reads nothing after a refusal;
nothing else is touched.

### The format from the name, then the content (D-73)

Several simple strategies in turn, the first that answers deciding, and
each says why it did: the format a program names; the name's extension;
and, when the name gives none, the content. The content is never taken
on a guess at a few bytes: a look at the first bytes only orders the
candidates, and the decision is by reading - each codec reads the bytes
into a sink that keeps a hash of the events, and one that accepts them
and yields at least one keyed value is a candidate. A strict format
(the builder's own, CBOR, JSON, JSON5, TOML, XML) is taken at once; a loose
one (YAML, INI) only when no other loose format reads the bytes into
different events, else the bytes are refused as ambiguous. Properties,
whose grammar accepts nearly any text, is never chosen from content.

```c
CF_API const cf_codec* cf_codec_detect(const cf_codec* const* own, size_t n, const cf_blob* in, const char* name, cf_arena* ar, cf_detect* out);
```

Implementation: [`cf_codec_detect` (lib/serialize/src/detect.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/detect.c#L368).

The codec for `in`, or NULL. `own` (n of them) are a builder's own
codecs, looked at first, as for extensions; `name`, when not NULL, is a
file name to take the extension's format from - that format is returned
as it stands, without reading, so no document read before is read
differently; with no name, or none whose extension a codec claims, the
content decides. `ar` is the trial readers' work space, and is not
reset: pass one that can be thrown away (cf_blob_arena), or NULL for one
made and released inside the call. `out`, when not NULL, says how the
answer was reached.
Guarantee: basic. `ar`, when lent, keeps what the trial readers took and stays valid;
nothing leaks.

```c
CF_NODISCARD CF_API cf_bool cf_codec_check(const cf_codec* codec, const cf_blob* in, cf_arena* scratch, cf_error* err);
```

Implementation: [`cf_codec_check` (lib/serialize/src/detect.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/detect.c#L515).

Validate a document using an already-selected reader. No tree is built;
the caller owns the scratch arena and its lifetime. Errors retain the
reader's reason and position.
Guarantee: basic. The scratch arena and error may be updated on failure.

```c
CF_API const cf_codec* cf_inspect_file( const char* path, const char* format, cf_detect* how, cf_error* err);
```

Implementation: [`cf_inspect_file` (lib/serialize/src/detect.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/detect.c#L606).

Inspect a file, using explicit format, extension, then content. An explicit
format or extension is not a syntax check. The returned codec is borrowed;
how may be NULL. No tree is built and no file is written.
Guarantee: basic. The selection and error outputs remain valid.

```c
CF_NODISCARD CF_API cf_bool cf_check_file(const char* path, const char* format, cf_detect* how, cf_error* err);
```

Implementation: [`cf_check_file` (lib/serialize/src/detect.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/detect.c#L611).

Inspect and validate the same captured file contents, without a tree.
How still describes format selection if validation then fails.
Guarantee: basic. Selection and error outputs may change on failure.

## cf_serialize_version.h

cf_serialize_version.h - the serialization library's version (D-90).

configforge_serialize is made of the headers cf_port.h, cf_error.h,
cf_numeric.h, cf_value.h, cf_alloc.h, cf_platform_file.h, cf_serialize.h
and this one. It does not include cf_version.h, which declares what this
library does not define.

```c
CF_API const char* cf_serialize_version(void);
```

Implementation: [`cf_serialize_version` (lib/serialize/src/version.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/version.c#L15).

The version the serialization library was compiled as: "1.7.0", and the
same as one number. (1.7)
Guarantee: nothrow.

```c
CF_API int cf_serialize_version_number(void);
```

Implementation: [`cf_serialize_version_number` (lib/serialize/src/version.c)](https://github.com/develooper1994/configforge/blob/main/lib/serialize/src/version.c#L20).

Guarantee: nothrow.

## cf_source.h

cf_source.h - sources.

A source produces candidates. It does not resolve anything and it
does not know what other sources exist; precedence is a rank it is
given, and the key space does the rest. That is what lets a source
be tested in isolation, and it is why the resolver has no per-source
special cases in it.

```c
CF_NODISCARD CF_API cf_bool cf_source_load(const cf_source* s, cf_keyspace* ks);
```

Implementation: [`cf_source_load` (lib/config/src/sources/memory.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/memory.c#L96).

Guarantee: basic. The key space stays valid and may hold some of the source's keys;
the caller drops it. The reason is the source's own (cf_source_file_error and its
kin) or the key space's refusal. A NULL or unfilled source, or a NULL key space,
fails and adds nothing.

```c
CF_API void cf_source_destroy(cf_source* s);
```

Implementation: [`cf_source_destroy` (lib/config/src/sources/memory.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/memory.c#L102).

Guarantee: nothrow. A NULL or unfilled source is accepted; no source owns memory,
its state is the caller's.

### A view over the sources

Defined here rather than with the diagnostics that consume it: it is
a view over sources, and having it in cf_explain.h meant the core
could not name a source without including the top layer. The apply
pass needs exactly that to resolve a per-parameter policy, which is
what made the misplacement visible.

### Memory source

Explicit pairs. Also serves as the defaults source: a default is a
value from the lowest-precedence source, not a separate mechanism.

```c
CF_NODISCARD CF_API cf_bool cf_source_memory(cf_source* s, const char* name, int rank, const cf_pair* pairs, size_t count);
```

Implementation: [`cf_source_memory` (lib/config/src/sources/memory.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/memory.c#L70).

Guarantee: strong. A NULL `s` or `pairs` fails with `s` as it was; the pairs are
borrowed.

### Environment source

The environment is passed in rather than taken from a global,
because C89 has no portable environ and because a source that can be
handed a fake environment can be tested properly.

Key derivation, with no definitions present:

    MYAPP_SERVER__PORT   ->  server.port
    MYAPP_TLS_MIN_VERSION ->  tls_min_version

A double underscore is the separator; a single underscore is a
literal underscore in the key. The obvious alternative, mapping a
single underscore to a dot, cannot be reversed: MYAPP_A_B_C could be
a.b.c, a.b_c, a_b.c or a_b_c, and picking one silently is exactly
the kind of guess this library exists to avoid. .NET reached the
same conclusion and uses the same escape.

Variables that do not carry the prefix, or that derive an invalid
key, are skipped rather than guessed at.

```c
CF_NODISCARD CF_API cf_bool cf_source_env(cf_source* s, const char* name, int rank, const char* prefix, char* const* environment);
```

Implementation: [`cf_source_env` (lib/config/src/sources/env.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/env.c#L126).

Guarantee: strong. A NULL `s` fails with `s` as it was; the prefix and the
environment are borrowed.

```c
CF_API char* const* cf_environ(void); /* cf_platform_environ, kept for callers */
```

Implementation: [`cf_environ` (lib/config/src/sources/compat.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/compat.c#L24).

The platform environment, or NULL where none is reachable.
Guarantee: nothrow. NULL where no environment is reachable.

```c
CF_API size_t cf_env_key(const char* prefix, const char* var, size_t varlen, char* out, size_t cap);
```

Implementation: [`cf_env_key` (lib/config/src/sources/env.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/env.c#L148).

Exposed for testing: derive a canonical key from a variable name.
Returns the length written, or 0 when the name does not belong to
this prefix or does not derive a valid key.
Guarantee: nothrow. 0 for a name that does not belong to the prefix, derives no
valid key or does not fit `cap`; `out` is the caller's.

### Command line source

Accepted forms:

    --server.port=8080       value
    --tls.enabled            bool true
    --                       stop parsing

The separate form "--key value" is deliberately absent at Tier 0: it
cannot be parsed correctly without knowing which options take
values, and a parser that guesses eats positional arguments. It
becomes available at Tier 1, where definitions say.

Keys are written with dots, not dashes. A command line can carry a
dot, so there is no reason to introduce an ambiguous escape the way
the environment needs one.

Arguments that are not options are ignored: they are the program's
positional arguments, not configuration. A contract may name some as
keys (cf_builder_argument, 2.9), and then one too many is refused.

```c
CF_NODISCARD CF_API cf_bool cf_source_cli(cf_source* s, const char* name, int rank, int argc, char* const* argv);
```

Implementation: [`cf_source_cli` (lib/config/src/sources/cli.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/cli.c#L311).

Guarantee: strong. A NULL `s` fails with `s` as it was; argv is borrowed.

### File source

Reads bytes, picks the codec - the format named, else the extension's,
else the content's (D-73) - and hands the events to the flattener. It
parses nothing itself.

A format that is not compiled in fails loudly and names the option
to turn on. Silently skipping the file would be the one thing a
library about provenance must never do.

```c
CF_API size_t cfi_app_places(cf_arena* ar, cf_app_platform platform, char* const* environment, const char* name, const char* format, const char* profile, cf_app_place* out, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_app_places` (lib/config/src/sources/appfiles.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/appfiles.c#L293).

Writes at most `cap` (>= CF_APP_PLACES_MAX) places into `out`, in the order
they are added, their strings in `ar`; returns how many, or (size_t)-1 for
no room, a smaller `cap` or a path past CF_PATH_MAX. `profile` (NULL for
none) adds the profile files. Reads nothing but `environment`.
Guarantee: basic. A refusal leaves `out` unspecified.

```c
CF_NODISCARD CF_API cf_bool cfi_builder_app_files(struct cf_builder* b, const char* name, const char* format, cf_app_platform platform, char* const*    environment);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_builder_app_files` (lib/config/src/core/config.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/config.c#L672).

cf_builder_app_files on a named platform and environment.
Guarantee: basic. As cf_builder_app_files.

```c
CF_API size_t cfi_path_up(cf_app_platform platform, const char* path, size_t n);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_path_up` (lib/config/src/sources/search.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/search.c#L70).

The first bytes of the absolute `path` that are the directory above its first
`n`: 0 when none is above, or the path is not absolute. Text alone.
Guarantee: nothrow. A read.

```c
CF_NODISCARD CF_API cf_bool cfi_search_up(cf_arena* ar, const char* from, const char* const* files, const char* const* roots, unsigned flags, char* buf, const char** above, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_search_up` (lib/config/src/sources/search.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/search.c#L189).

cf_builder_search_up's search: the path of the file, or of the first of `files`
in the project's root when none is there, in `buf`, of CF_PATH_MAX bytes. With
CF_TRUSTED_DIR `above` is what cfi_source_file_trusted is told, else NULL.
Guarantee: basic. A refusal says why in `err` and leaves `buf` unspecified.

```c
CF_API int cfi_app_profile(int argc, char* const* argv, char* const* environment, const char* prefix, char* out, size_t cap);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_app_profile` (lib/config/src/sources/appfiles.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/appfiles.c#L429).

The profile a program was started with (D-120): `--profile=NAME` or
`--profile NAME` in argv[1..] up to a `--` (the last wins, an empty NAME is
"no profile" and ends the search), else `&lt;prefix>PROFILE` of `environment`.
A name is 1 to 32 bytes of letters, digits, `_` and `-`. Returns 1 with the
name in `out`, 0 for none, -1 for a text that is no name (cut to fit in
`out`). `cap` is the room of `out`; 0 finds nothing.
Guarantee: basic. Reads only its arguments; `out` is written only when `cap`
is above 0.

```c
CF_NODISCARD CF_API cf_bool cf_file_read_stable(cf_blob* b, cf_arena* ar, const char* path, unsigned attempts, void (*between)(void* user), void* user, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_file_read_stable` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L125).

cf_blob_file, but the file is stamped before and after the read and read
again when the stamp moved (mtime, size or presence), up to `attempts`
reads in all (0 reads as 3, the default); CF_E_SOURCE "'%s' changed while
it was read" when all of them saw it move. `between(user)`, when not NULL,
is called after each stamp and before the read: for the test, which
changes the file there. A file that cannot be opened fails as
cf_blob_file's does, with no retry (an absent file is not a file being
written).

```c
CF_API size_t cf_source_file_state_size(void);
```

Implementation: [`cf_source_file_state_size` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1749).

Guarantee: nothrow. A constant.

```c
CF_NODISCARD CF_API cf_bool cf_source_file(cf_source* s, const char* name, int rank, const char* path, const char* format, unsigned flags, void* state, size_t state_size);
```

Implementation: [`cf_source_file` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1580).

Guarantee: strong. A NULL `s`, `path` or `state`, a `state` smaller than the state
size, or an encoding the build does not know fails with `s` and `state` as they
were.

```c
CF_NODISCARD CF_API cf_bool cf_source_file_overrides(cf_source* s);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_source_file_overrides` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1014).

The file source `s` (cf_source_file) made an overrides file (F-2a,
D-128): read as before, and written by cf_write, which reads the file
again, applies the items and writes the whole document back in its own
format. False for a source that is not a plain file source.

```c
CF_NODISCARD CF_API cf_bool cfi_overrides_write(const cf_source* s, const cf_keyspace*   policy, const cf_write_item* items, size_t count, const char*          meta, void (*between)(void* user), void* user, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_overrides_write` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1527).

cf_write's write of an overrides file, with `between(user)` called after
each attempt's document is complete and before the replace (the test's,
which changes the file there); inherit key/text limits from `policy` when given.
As many attempts as its options say while the
file changes under it. NULL `between`: what cf_write does.

```c
CF_NODISCARD CF_API cf_bool cfi_source_overrides_format(const cf_source* s, const char**     format);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_source_overrides_format` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1031).

Whether `s` is an overrides file, and the format it was given (NULL: its
name's) - not a derived configuration's stand-in for one.

```c
CF_NODISCARD CF_API cfi_write_how* cfi_file_write_how(const cf_source* s);
CF_NODISCARD CF_API cfi_write_how* cfi_store_write_how(const cf_source* s);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_file_write_how` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1571), [`cfi_store_write_how` (lib/config/src/bridge/store.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/store.c#L373).

The one of an overrides file, or of a store, or of a derived
configuration's stand-in for either; NULL for any other source.

```c
CF_API void cfi_source_file_attempts(const cf_source* s, unsigned attempts);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_source_file_attempts` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1023).

How many times in all the file source `s` is read while it changes.

```c
CF_NODISCARD CF_API cf_bool cfi_source_is_overrides_write(const cf_source* s);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_source_is_overrides_write` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1539).

Whether `s`, or a stand-in for it, writes as an overrides file does.

```c
CF_NODISCARD CF_API cf_bool cf_source_file_codec(cf_source* s, const char* name, int rank, const char* path, const struct cf_codec* codec, unsigned flags, void* state, size_t state_size);
```

Implementation: [`cf_source_file_codec` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1605).

The same, with the codec handed over rather than looked up: a format
this library does not have, written against cf_doc_sink - over
libyaml's events, a push parser's callbacks, anything that streams. The codec
is borrowed and must outlive the configuration.

Explicit rather than registered. A registry code could add to at run
time would be global mutable state, which this library has none of,
and two parts of one program registering different codecs under one
name would be a conflict nobody could see.
Guarantee: strong. As cf_source_file; a codec that cannot read fails the same way.

```c
CF_API const cf_error* cf_source_file_error(const cf_source* s);
```

Implementation: [`cf_source_file_error` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1753).

The reason a file source failed, or NULL when it did not. Sources
return a plain boolean because most cannot fail in interesting ways;
a file can fail in a dozen, and the caller needs the detail.
Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
one whose last load did not fail.

```c
CF_API void cf_source_file_codecs(cf_source* s, const struct cf_codec* const* codecs, size_t n);
```

Implementation: [`cf_source_file_codecs` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1652).

A program's own codecs for a file or a document, looked at before the
built-in ones, for the extension and for the content (D-73). The list
is borrowed and must outlive the source.
Guarantee: nothrow. A NULL source, or one of another kind, is ignored.

```c
CF_NODISCARD CF_API cf_bool cf_source_document(cf_source* s, const char* name, int rank, const char* bytes, size_t n, const char* format, unsigned flags, void* state, size_t state_size);
```

Implementation: [`cf_source_document` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1618).

A document the program holds in memory, as a source: the same reading
as a file's, from `bytes` (n of them) instead of a path. `name` is what
locations and explain() show; `format` is named, or NULL for the name's
extension and then the content (D-73). The bytes are borrowed here and
must outlive the source; cf_builder_document copies them.
Guarantee: strong. As cf_source_file; a NULL `name`, or NULL `bytes` with `n` above
0, fails the same way.

```c
CF_NODISCARD CF_API cf_bool cf_source_env_document(cf_source* s, const char* name, int rank, const char* variable, const char* format, unsigned flags, void* state, size_t state_size);
```

Implementation: [`cf_source_env_document` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1634).

A whole document in one environment variable, as a source (D-73),
opt-in per variable: its value is read as a document, `format` named,
or NULL for the content to decide, as for cf_source_document. Looked up
in the platform's environment at every load, so a reload sees what the
variable holds then. `name` is the source's (NULL: the variable); what
explain() and locations show is the variable. The variable is borrowed
and must outlive the source; cf_builder_env_document copies it. A
variable that is not set is an error, or nothing with CF_OPTIONAL.
Guarantee: strong. As cf_source_document; a NULL or empty variable name, or one
holding '=', fails the same way.

```c
CF_API const char* cf_source_file_format(const cf_source* s, cf_detect_how* how);
```

Implementation: [`cf_source_file_format` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1662).

The format a file or document source read with at its last load, by
the codec's name, and how it was chosen (CF_DETECT_NAMED, _EXTENSION or
_CONTENT; `how` may be NULL). NULL before a load, for a source that is
neither, and when no format was chosen. A load that failed in the
chosen format still names it.
Guarantee: nothrow. NULL for a NULL source or one of another kind, with `*how` then
CF_DETECT_NONE.

```c
CF_API const char* cf_source_file_encoding(const cf_source* s);
```

Implementation: [`cf_source_file_encoding` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1759).

The encoding the last load of a file, document or environment-document
source read, by its canonical name: "utf-8", "utf-16le" or "utf-16be"
(a byte-order mark said so), or the one named in the flags, such as
"windows-1254". NULL before a load and for any other kind of source.
(1.8, D-108)
Guarantee: nothrow. NULL for a NULL source or one of another kind.

```c
CF_API const char* cf_source_file_compression(const cf_source* s);
```

Implementation: [`cf_source_file_compression` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1731).

The method that unpacked what the last load of a file or document source
read, by its name ("gzip"); NULL when the bytes were not compressed,
before a load and for any other kind of source. (2.3, D-200)
Guarantee: nothrow. NULL for a NULL source or one of another kind.

```c
CF_API void cf_source_file_unpackers(cf_source* s, const struct cf_unpacker* const* list, size_t n);
CF_API void cf_source_dir_unpackers(cf_source* s, const struct cf_unpacker* const* list, size_t n);
CF_API void cf_source_image_unpackers(cf_source* s, const struct cf_unpacker* const* list, size_t n);
```

Implementation: [`cf_source_file_unpackers` (lib/config/src/bridge/file.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/file.c#L1739), [`cf_source_dir_unpackers` (lib/config/src/bridge/dir.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/dir.c#L388), [`cf_source_image_unpackers` (lib/config/src/bridge/image.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/image.c#L1024).

The program's own methods for a file, document, directory or image file
source, looked at before the built-in ones (cf_builder_unpacker). The list
is borrowed and must outlive the source; without CF_WITH_COMPRESS it is
not looked at. (2.3, D-200)
Guarantee: nothrow. A NULL source, or one of another kind, is ignored.

```c
CF_API size_t cf_source_dotenv_state_size(void);
```

Implementation: [`cf_source_dotenv_state_size` (lib/config/src/bridge/dotenv.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/dotenv.c#L146).

Guarantee: nothrow. A constant.

```c
CF_NODISCARD CF_API cf_bool cf_source_dotenv(cf_source* s, const char* name, int rank, const char* path, const char* prefix, unsigned flags, void* state, size_t state_size);
```

Implementation: [`cf_source_dotenv` (lib/config/src/bridge/dotenv.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/dotenv.c#L150).

Guarantee: strong. A NULL `s`, `path` or `state`, a `state` smaller than the state
size, or an encoding the build does not know fails with `s` and `state` as they
were.

```c
CF_API const cf_error* cf_source_dotenv_error(const cf_source* s);
```

Implementation: [`cf_source_dotenv_error` (lib/config/src/bridge/dotenv.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/dotenv.c#L174).

Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
one whose last load did not fail.

### A drop-in directory

conf.d is how systemd, sudo, apt and a dozen others let a package add
configuration without editing a file it does not own. Files are read
in byte order, and every one shares the source's rank, so 10-base
losing to 90-site is precedence rather than a merge rule and
explain() names the file that won.

Dotfiles are skipped: an editor's .swp and a package manager's
.dpkg-new both land in such a directory and neither is
configuration.

```c
CF_NODISCARD CF_API cf_bool cf_source_snapshot(cf_source* s, const char* name, const cf_keyspace* ks);
```

Implementation: [`cf_source_snapshot` (lib/config/src/sources/snapshot.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/snapshot.c#L41).

An existing key space, replayed. Every candidate at the rank it
originally had, not only the winners: a library whose premise is
explaining itself must not lose provenance at the moment a value
changes, which is exactly when somebody asks.
Guarantee: strong. A NULL `s` or `ks` fails with `s` as it was; `ks` is borrowed
and must outlive the source.

```c
CF_API const char* cf_source_path(const cf_source* s);
```

Implementation: [`cf_source_path` (lib/config/src/sources/compat.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/sources/compat.c#L17).

The file a source reads, or NULL.
Guarantee: nothrow. NULL for a NULL source and for one with no path.

```c
CF_API size_t cf_source_dir_state_size(void);
```

Implementation: [`cf_source_dir_state_size` (lib/config/src/bridge/dir.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/dir.c#L326).

Guarantee: nothrow. A constant.

```c
CF_NODISCARD CF_API cf_bool cf_source_dir(cf_source* s, const char* name, int rank, const char* path, const char* format, unsigned flags, void* state, size_t state_size);
```

Implementation: [`cf_source_dir` (lib/config/src/bridge/dir.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/dir.c#L330).

Guarantee: strong. A NULL `s`, `path` or `state`, a `state` smaller than the state
size, or an encoding the build does not know fails with `s` and `state` as they
were.

```c
CF_API const cf_error* cf_source_dir_error(const cf_source* s);
```

Implementation: [`cf_source_dir_error` (lib/config/src/bridge/dir.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/dir.c#L354).

Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
one whose last load did not fail.

```c
CF_API void cf_source_dir_codecs(cf_source* s, const struct cf_codec* const* codecs, size_t n);
```

Implementation: [`cf_source_dir_codecs` (lib/config/src/bridge/dir.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/dir.c#L364).

A program's own codecs for the directory's files, looked at before the
built-in ones (cf_builder_codec, D-68). The list is borrowed and must
outlive the source.
Guarantee: nothrow. A NULL source, or one of another kind, is ignored.

### A directory of secrets (CF_WITH_DIR)

One file a key, as Docker and Kubernetes mount secrets and systemd
hands over credentials: the file named db.password is db.password;
one named as an environment variable would be - MYAPP_DB__PASSWORD,
with `prefix` "MYAPP_" - is mapped as the environment's is; a name
that is neither is an error. The value is the file's content without
its one trailing newline, as text for the contract to type and, for
a secret, to mark CF_SENSITIVE. Dotfiles are skipped, which is also
what Kubernetes' own ..data entries are.

```c
CF_API size_t cf_source_secrets_state_size(void);
```

Implementation: [`cf_source_secrets_state_size` (lib/config/src/bridge/secrets.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/secrets.c#L262).

Guarantee: nothrow. A constant.

```c
CF_NODISCARD CF_API cf_bool cf_source_secrets(cf_source* s, const char* name, int rank, const char* path, const char* prefix, unsigned flags, void* state, size_t state_size);
```

Implementation: [`cf_source_secrets` (lib/config/src/bridge/secrets.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/secrets.c#L290).

Guarantee: strong. A NULL `s`, `path` or `state`, or a `state` smaller than the
state size, fails with `s` and `state` as they were.

```c
CF_API const cf_error* cf_source_secrets_error(const cf_source* s);
```

Implementation: [`cf_source_secrets_error` (lib/config/src/bridge/secrets.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/secrets.c#L308).

Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
one whose last load did not fail.

### A key of the Windows Registry

Every value under `root` - HKCU\Software\MyApp - and under its
subkeys, which are sections: Server\Port is server.port. Names are
lowered. REG_DWORD and REG_QWORD are integers, REG_SZ is text the
contract types, REG_EXPAND_SZ is not expanded, REG_MULTI_SZ is a list
(key.0, key.1, key.count); any other type, and a set unnamed value,
is an error naming it. explain() shows each value's full path.
CF_OPTIONAL makes a missing key acceptable. Windows only: on any
other platform the source fails, optional or not, and says why.

```c
CF_API size_t cf_source_registry_state_size(void);
```

Implementation: [`cf_source_registry_state_size` (lib/config/src/bridge/registry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/registry.c#L229).

Guarantee: nothrow. A constant.

```c
CF_NODISCARD CF_API cf_bool cf_source_registry(cf_source* s, const char* name, int rank, const char* root, unsigned flags, void* state, size_t state_size);
```

Implementation: [`cf_source_registry` (lib/config/src/bridge/registry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/registry.c#L233).

Guarantee: strong. A NULL `s`, `root` or `state`, or a `state` smaller than the
state size, fails with `s` and `state` as they were.

```c
CF_API const cf_error* cf_source_registry_error(const cf_source* s);
```

Implementation: [`cf_source_registry_error` (lib/config/src/bridge/registry.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/registry.c#L254).

Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
one whose last load did not fail.

### A SQLite store (CF_WITH_SQLITE)

The flat key space in one table - configforge(key, type, value,
meta) - read in key order, each value typed by its row, and located
as "&lt;path>: &lt;meta>", so whatever the writer said about a change is
what explain() says about it after a restart. The store is opened
read only and never created by reading; CF_OPTIONAL makes a
missing one acceptable. Without CF_WITH_SQLITE the source fails, and
says which option it needs.

```c
CF_API size_t cf_source_store_state_size(void);
```

Implementation: [`cf_source_store_state_size` (lib/config/src/bridge/store.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/store.c#L382).

Guarantee: nothrow. A constant.

```c
CF_NODISCARD CF_API cf_bool cf_source_store(cf_source* s, const char* name, int rank, const char* path, unsigned flags, void* state, size_t state_size);
```

Implementation: [`cf_source_store` (lib/config/src/bridge/store.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/store.c#L386).

Guarantee: strong. A NULL `s`, `path` or `state`, or a `state` smaller than the
state size, fails with `s` and `state` as they were.

```c
CF_API const cf_error* cf_source_store_error(const cf_source* s);
```

Implementation: [`cf_source_store_error` (lib/config/src/bridge/store.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/store.c#L407).

Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
one whose last load did not fail.

```c
CF_NODISCARD CF_API cf_bool cf_store_set(const char* path, const cf_write_item* items, size_t count, const char* meta, cf_error* err);
```

Implementation: [`cf_store_set` (lib/config/src/bridge/store.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/bridge/store.c#L307).

Write `items` to the store at `path`, creating it and its table if
need be, in one transaction: every item or none, and a key that is
not valid refuses the lot before anything is written. `meta` - who,
when, why - is stored with each and is what explain() shows as where
the value was set; NULL stores none. Hand-written documents are never
written: a store is where a running program's changes go (Design.md,
section 39).

This writes what it is given and asks nothing; it is the tool for
provisioning a store. A running program writes through cf_write,
which asks whether it may.
Guarantee: basic. The store holds none of `items` (one transaction, rolled back),
but a store that did not exist may be left behind, empty; `err` is set.

## cf_text.h

cf_text.h - the text helpers every reader shares: UTF-8 decoded,
validated and encoded, a hexadecimal digit read, and the hash of a
reader's name table (D-102).

INTERNAL (D-51): exported for the tests, and outside the 1.x promise - a
minor release may change it. Its functions are declared only under
CF_INTERNAL_API (D-51, D-88). A program uses cf_text_is_utf8 from
cf_serialize.h instead.

```c
CF_API size_t cf_text_seed(const void* where);
```

Implementation: [`cf_text_seed` (lib/text/src/hash.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/hash.c#L24).

A seed for cf_text_hash, so that who writes a document cannot choose names that
all land in one bucket: made of two addresses, `where` and a local's, which
differ from run to run where the system randomises them, and never 0. It is no
random number. (2.18)
Guarantee: nothrow. `where` is not read through.

```c
CF_API size_t cf_text_hash(size_t seed, const char* s, size_t n);
```

Implementation: [`cf_text_hash` (lib/text/src/hash.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/hash.c#L66).

The hash of n bytes from seed, for a table in memory: a bucket is its low
bits. It differs with the size and the byte order of a word, so it is never
written or compared between programs. (2.18)
Guarantee: nothrow.

```c
CF_API size_t cf_text_utf8_decode(const char* p, const char* end, cf_u32* cp);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_utf8_decode` (lib/text/src/utf8.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/utf8.c#L17).

The code point at p, and its length, or 0 when p does not start a
whole, valid sequence before end, and 0 when p == end. *cp is written
only when the length is not 0. Valid is RFC 3629's: no overlong form,
no surrogate, nothing above U+10FFFF.

```c
CF_API size_t cf_text_utf8_valid(const char* p, size_t n);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_utf8_valid` (lib/text/src/utf8.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/utf8.c#L309).

The length of the longest valid prefix of p[0..n).

```c
CF_API size_t cf_text_utf8_encode(cf_u32 cp, char out[4]);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_utf8_encode` (lib/text/src/utf8.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/utf8.c#L342).

Writes cp into out[0..3] and returns 1 to 4; the caller has refused
surrogates and values above 0x10FFFF.

```c
CF_API int cf_text_hex_value(int c);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_hex_value` (lib/text/src/hex.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/hex.c#L7).

0-15 for a hex digit of either case, -1 otherwise.

```c
CF_API void cf_text_esc_decode(const cf_text_esc_family* f, const char* p, const char* end, cf_text_esc* r);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_esc_decode` (lib/text/src/escape.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/escape.c#L56).

Decodes the escape whose letter is at p (the byte after the
backslash), reading nothing at or past end. Moves nothing.

```c
CF_API size_t cf_text_escape(const cf_text_escaper* e, cf_u32 cp, char out[8]);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_escape` (lib/text/src/escape.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/escape.c#L158).

The escape for cp into out (at most 6 bytes are written; out holds
8) and its length, or 0 when cp is written as it is.

```c
CF_API size_t cf_text_ref_count(const char* p, size_t n);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_ref_count` (lib/text/src/refs.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/refs.c#L14).

The "${" of a reference. How many of them n bytes hold.

```c
CF_API size_t cf_text_ref_next(const char* p, size_t n, size_t from);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_ref_next` (lib/text/src/refs.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/refs.c#L26).

The index of the '$' of the first "${" at or after `from`, or n.

```c
CF_API size_t cf_text_ref_unescape(const char* p, size_t n, char* out);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_ref_unescape` (lib/text/src/refs.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/refs.c#L37).

"$${" read as "${", into out, which holds n bytes; the length.

```c
CF_API void cf_text_ref_widen(char* buf, size_t from, size_t end, size_t limit);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_ref_widen` (lib/text/src/refs.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/refs.c#L51).

buf[from..end) widened in place, each "${" written "$${": from the
back, with extra = cf_text_ref_count(buf + from, end - from); a
byte is stored only where its new place is below `limit`.

```c
CF_API size_t cf_text_break(unsigned rule, const char* p, const char* end);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_break` (lib/text/src/space.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/space.c#L13).

The length of the break at p, or 0.

```c
CF_API const char* cf_text_eol(unsigned rule, const char* p, const char* end);
CF_API const char* cf_text_blanks(unsigned set, const char* p, const char* end);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_eol` (lib/text/src/space.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/space.c#L34), [`cf_text_blanks` (lib/text/src/space.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/space.c#L41).

The first break at or after p, or end.

```c
CF_API size_t cf_text_trim(const char* p, size_t n, const char** out);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_trim` (lib/text/src/space.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/space.c#L52).

Trim space, TAB and CR at both ends as INI and dotenv do.

```c
CF_API void cf_text_track_init(cf_text_track* t, const char* start);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_track_init` (lib/text/src/track.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/track.c#L7).

```c
CF_API void cf_text_track_line(cf_text_track* t, const char* after);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_track_line` (lib/text/src/track.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/track.c#L12).

A line ends. The next starts at after.

```c
CF_API unsigned int cf_text_track_col(const cf_text_track* t, const char* at);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_track_col` (lib/text/src/track.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/track.c#L17).

The 1-based column in bytes.

```c
CF_API size_t cf_text_plain(const char* p, size_t n, char quote);
CF_API size_t cf_text_plain_ascii(const char* p, size_t n, char quote);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_plain` (lib/text/src/plain.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/plain.c#L97), [`cf_text_plain_ascii` (lib/text/src/plain.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/plain.c#L176).

How many bytes from p a quoted string takes as they are: up to the first
that is a control byte (below 0x20, or DEL), `quote` or a backslash, n when
there is none. The second stops at any byte past ASCII as well.

```c
CF_API size_t cfi_text_markup(const char* p, size_t n, char other);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_text_markup` (lib/text/src/plain.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/plain.c#L275).

How many bytes from p a scan of markup takes as they are: up to the first that is a
control byte below 0x20, '&lt;', '&', `other`, or 0xEF, which begins the two characters
that XML does not have; n when there is none.

```c
CF_API size_t cfi_text_marks(const char* p, size_t n, char sep, cf_u16* at, size_t cap, size_t* seen);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_text_marks` (lib/text/src/marks.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/marks.c#L33).

The places in p[0..n) of what a table's text may turn at: each `sep`, '"' and byte of
0x0D or less (a tab and a line's end among them), in order, into at[0..cap). It ends
early where fewer than 64 more would fit, or at 65535 bytes: *seen is how many bytes
were looked at, at least one of them where n is not 0. How many places there are.
`cap` is 64 or more.

```c
CF_API const char* cfi_text_blank_run(cf_text_track* t, const char* p, const char* end);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cfi_text_blank_run` (lib/text/src/space.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/space.c#L258).

Past the run of spaces, tabs and line feeds at p, each line feed counted in t. A CR
ends it.

```c
CF_API int cf_text_skip(const cf_text_syntax* sy, cf_text_track* t, const char** pp, const char* end, const char** bad);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_skip` (lib/text/src/space.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/space.c#L280).

Past blanks, comments and line breaks, counting each break in t.
On refusal, bad and pp point at the refused byte or the end of an
unclosed comment. On success, bad is untouched.

```c
CF_API int cf_text_comment(const cf_text_syntax* sy, const char** pp, const char* end, const char** bad);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_comment` (lib/text/src/space.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/space.c#L72).

One '#' comment at pp, to its line's end. The TOML rule consumes a
CR before LF and checks the comment body.

```c
CF_NODISCARD CF_API cf_bool cf_text_fail(cf_error* err, cf_code code, const char* file, unsigned int line, unsigned int col, int reason, const char* fmt, ...);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_fail` (lib/text/src/fail.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/fail.c#L35).

Sets err with no key, file as source, and "file:line:col: body".
With col 0 the message is "file:line: body". line is at least 1.
fmt uses cf_fmt's conversions, including %S. Returns CF_FALSE.

```c
CF_NODISCARD CF_API cf_bool cf_text_fail_at(cf_error* err, cf_code code, const char* file, unsigned int line, unsigned int col, size_t offset, int reason, const char* fmt, ...);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_fail_at` (lib/text/src/fail.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/fail.c#L13).

As cf_text_fail, and the byte offset of the cause in the input, from 0
((size_t)-1 when the caller has none): what cf_error_place_at stores.

```c
CF_NODISCARD CF_API cf_bool cf_text_is_ecma_space(cf_u32 cp);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_is_ecma_space` (lib/text/src/space.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/space.c#L63).

The ECMAScript 5.1 whitespace and line terminators beyond the basic
ASCII spaces and CR/LF, including VT, FF, U+2028 and U+2029.

```c
CF_API void cf_text_place(const char* p, size_t at, unsigned unit, cf_u32* line, cf_u32* col);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_text_place` (lib/text/src/place.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/place.c#L16).

The line and column, both from 1, of the byte at offset `at` of p, in the
original's units (D-108): bytes for `unit` 1, two-byte code units for
CF_ENCODING_UTF16LE or CF_ENCODING_UTF16BE, a line ending at each LF
unit. For a refusal of bytes that are not UTF-8 (A-5) and of a byte with
no character in the encoding named (A-4).

```c
CF_NODISCARD CF_API const cf_regex* cf_regex_compile(cf_arena* ar, const char* pattern, cf_error* err);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_regex_compile` (lib/text/src/regex.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/regex.c#L655).

`pattern` compiled into `ar`; NULL with `err` set: CF_E_DEFINITION with the
column of what is refused, CF_E_MEMORY, or CF_E_CAPABILITY in a build
without CF_WITH_PATTERN.

```c
CF_NODISCARD CF_API int cf_regex_match(const cf_regex* r, const char* text, size_t n, unsigned long steps, cf_arena* ar);
```

Internal (`CF_INTERNAL_API`): exported for the library's own layers, Doctor and the tests, outside the 1.x promise; a program does not see it.

Implementation: [`cf_regex_match` (lib/text/src/regex.c)](https://github.com/develooper1994/configforge/blob/main/lib/text/src/regex.c#L798).

## cf_value.h

cf_value.h - the value model.

Five types. Structure is a naming convention on the key, never a
shape in the data: see the Value Model section of the design. That
decision is what keeps a C implementation reasonable, because there
is no recursive value and therefore no ownership graph.

```c
CF_API const char* cf_type_name(cf_type t);
```

Implementation: [`cf_type_name` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L13).

Guarantee: nothrow.

```c
CF_API const char* cf_type_json_name(cf_type t);
```

Implementation: [`cf_type_json_name` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L32).

JSON Schema spells the same types differently; the report and the
schema generator both need that spelling. Two names, one list.
Guarantee: nothrow.

```c
CF_API void cf_value_null(cf_value* v);
```

Implementation: [`cf_value_null` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L49).

Guarantee: nothrow.

```c
CF_API void cf_value_bool(cf_value* v, cf_bool b);
```

Implementation: [`cf_value_bool` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L54).

Guarantee: nothrow.

```c
CF_API void cf_value_int(cf_value* v, cf_i64 i);
```

Implementation: [`cf_value_int` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L59).

Guarantee: nothrow.

```c
CF_API void cf_value_real(cf_value* v, double r);
```

Implementation: [`cf_value_real` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L65).

Guarantee: nothrow.

```c
CF_API void cf_value_text(cf_value* v, const char* p, size_t n);
```

Implementation: [`cf_value_text` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L71).

Guarantee: nothrow. The text is referenced, not copied.

```c
CF_NODISCARD CF_API cf_bool cf_value_from_text(cf_type t, const char* s, size_t n, cf_value* out);
```

Implementation: [`cf_value_from_text` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L77).

Convert text to the requested type. Returns CF_FALSE when the text
does not denote a value of that type; the caller then reports a
conversion failure naming the parameter and the source, which is
the only place conversion errors are allowed to appear.
Guarantee: strong. `out` is written only when the text denotes the type.

```c
CF_NODISCARD CF_API cf_bool cf_value_infer(const char* s, size_t n, cf_value* out);
```

Implementation: [`cf_value_infer` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L131).

Infer a type from text. Used only where no definition exists, and
deliberately timid: see decision D-24.
Guarantee: strong. `out` is written only on success.

```c
CF_API size_t cf_value_to_text(const cf_value* v, char* buf, size_t cap);
```

Implementation: [`cf_value_to_text` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L152).

Canonical text form. Identical on every platform, which is what
makes the determinism hash and the golden fixtures meaningful.
Returns the length written, or 0 when cap is too small.
Guarantee: nothrow. When `cap` is too small, `buf` is left an empty string and the
length is 0.

```c
CF_API int cf_value_cmp(const cf_value* a, const cf_value* b);
```

Implementation: [`cf_value_cmp` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L238).

Guarantee: nothrow.

```c
CF_NODISCARD CF_API cf_bool cf_value_equal(const cf_value* a, const cf_value* b);
```

Implementation: [`cf_value_equal` (lib/base/src/value.c)](https://github.com/develooper1994/configforge/blob/main/lib/base/src/value.c#L278).

Guarantee: strong. A pure comparison; it changes nothing.

## cf_version.h

cf_version.h - one place the version exists.

A version that lives in two places is a version that disagrees with
itself. These three macros are the only place it is written by hand:
CMake reads them before project(), the Conan recipe reads them, and
the one copy that cannot read anything - the vcpkg manifest - is
rewritten with this file by `cmake -DTO=x.y.z -P scripts/release/version.cmake`
and checked against it by gate.version, as is the CHANGELOG's newest
section. A release is the tag vX.Y.Z on a commit where these say
X.Y.Z; the release workflow refuses any other.

Compatibility, restated from the design:

    0.x   nothing is promised; the C interface is not frozen
    1.0   the C interface freezes and semantic versioning begins

After 1.0 the C interface is additive only: no signature changes, no
struct layout changes. Descriptor structs carry a size field so that
fields can be added without either.

```c
CF_API const char* cf_version(void);
CF_API int cf_version_number(void);
```

Implementation: [`cf_version` (lib/config/src/core/version.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/version.c#L13), [`cf_version_number` (lib/config/src/core/version.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/version.c#L17).

The version the library was *compiled* as, which is not necessarily
the header the caller compiled against. A program that links a shared
build can compare the two and say so, which is the only way that
mismatch is ever noticed before it misbehaves.
Guarantee: nothrow. Static text and a number; nothing is allocated.

```c
CF_NODISCARD CF_API const char* cf_build_id(void);
```

Implementation: [`cf_build_id` (lib/config/src/core/version.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/version.c#L31).

The commit the library was built from, as git abbreviates it -
"20d0f4b" - with "-dirty" when the tree had uncommitted changes, or ""
when the build could not know (no git, or a copy that is neither a
checkout nor a git archive). Build metadata, not part of the version:
two builds of 0.2.0 compare equal by cf_version_number() and can still
be told apart by this. Never NULL. Set at build time, not configure
time, so it follows a checkout without reconfiguring; a build without
CMake can pass -DCF_BUILD_ID="\"...\"".
Guarantee: strong. A pure query of a constant (a nothrow function cannot be
CF_NODISCARD, so the word is strong); nothing changes.

```c
CF_NODISCARD CF_API const char* cf_build_profile(void);
```

Implementation: [`cf_build_profile` (lib/config/src/core/version.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/version.c#L35).

The build profile this library was built with (D-105): "default",
"minimal", "file:acme", or "unspecified" for a build of the sources
that named none. Never NULL.
Guarantee: strong. As cf_build_id.

```c
CF_API size_t cf_feature_count(void);
CF_API const char* cf_feature_at(size_t i);
CF_API cf_bool cf_has_feature(const char* name);
```

Implementation: [`cf_feature_count` (lib/config/src/core/version.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/version.c#L240), [`cf_feature_at` (lib/config/src/core/version.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/version.c#L244), [`cf_has_feature` (lib/config/src/core/version.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/version.c#L271).

What this build can do, as a NUL-terminated list: "ini", "json",
"real", and so on. Recorded in the provenance report as well, so a
report from a restricted build is distinguishable from a full one.
"lists" means the sized definition supports scalar lists, their
flat-source forms and append merging; it is present in every build
that implements them, including a minimal build.
Guarantee: nothrow. Reads a constant table; cf_feature_at gives NULL past the
end and cf_has_feature false for a NULL name.

```c
CF_API size_t cf_build_limit(const char* name);
```

Implementation: [`cf_build_limit` (lib/config/src/core/version.c)](https://github.com/develooper1994/configforge/blob/main/lib/config/src/core/version.c#L252).

A build limit, by name: "key" (CF_KEY_MAX), "source" (CF_SOURCE_MAX),
"message" (CF_MESSAGE_MAX), "path" (CF_PATH_MAX) and "depth"
(CF_MAX_DEPTH); 0 for a name it does not know. The first three size
cf_error's buffers, so they are part of a build's ABI (D-45): a
program, or a binding that mirrors cf_error, compiled against other
limits must not trust the layout, and this is how it can tell.
Guarantee: nothrow. 0 for a NULL or unknown name.

