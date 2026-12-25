# Y - what the maintainer asked for, 2026-11-26

These cards come from the maintainer's five ideas of 2026-11-26
(`docs/Roadmap.md`, "From the maintainer, 2026-11-26"), each researched
first in `docs/research/<topic>.md`: reads and writes at the same time,
guarded by choice (`concurrent-access.md`), threads and processes made
easier (`threads-and-processes.md`), and three more whose cards come
later in this file. Each card is read cold against the tree, by someone
who did not write it, before it opens (docs/Plan.md, "Read again after
the layout changes"). Line numbers are those of the tree at cbff5a9;
a card that finds them moved finds the symbol by name, and a symbol that
is gone is a "stop if". Cards of this group are numbered Y-1 onward; the
decisions of this group are numbered from D-186.

Cards of one topic that touch files F-1a and F-2a (`docs/plan/F-files.md`)
rely on those two cards as they now read, with the amendments of
2026-11-26 written into them (the Windows retry in F-1a, the optimistic
check in F-2a). Neither has landed: a card of this file that names
`cf_platform_write_file` or `overrides_write` names what F-1a and F-2a
decide, and a symbol that is not in the tree when the card opens is that
card's "stop if" only when the card it needs has landed.

Every question a research left open was decided on 2026-11-27 (the
maintainer's standing approval, which leaves nothing undecided or parked):
each card says its choice under "decided", with a "Rejected:" line, and
the date under "Organiser's answers". No card here waits on an answer,
and none is parked.

Decisions of this group: D-186 (a write checks the file is still what it
was read from, Y-2), D-187 (the lock a program asks for, Y-3), D-188
(how long a write waits, and "busy", Y-4), D-189 (a file is read twice
and compared, Y-5), D-190 (every descriptor the library keeps is close-on-exec, Y-8),
D-191 (a second driver of a `cf_live` is refused, Y-9), D-192 (the read path is
measured before it is changed, Y-10), D-193 (a worker's reader handle, Y-11),
D-194 (workers told of a swap, Y-12), D-195 (a shared image, Y-13-m).

Compression (`docs/research/compression.md`), Y-14 to Y-23-m: D-196 and
D-197 (a byte layer under the codecs, its bounds, Y-15), D-198 (gzip, Y-16),
D-199 (zstd, Y-17), D-200 (the sources read through the layer, Y-18), D-201
(writing, deterministic, Y-20), D-202 to D-204 (the built-in inflate,
xz and lz4, zstd dictionaries). The configuration
compiler (`docs/research/config-compiler.md`), Y-24 to Y-33: D-205 to D-210
(Y-24 to Y-29), D-211 (relations across keys, Y-30-m), D-212 (a build file,
Y-32-m), D-213 (the manifest in the image, Y-33). The analysis tool
(`docs/research/analysis-tool.md`), Y-34 to Y-40-m: D-214 and D-215 (a
predicted report and Doctor on it, Y-34 and Y-35), D-216 and D-217
(CFD022, CFD023), D-218 and D-219 (`pattern` in the contract, the language
server's hover through the schema). The analysis tool builds on C-8a and C-8b
(`docs/plan/C-change-2.md`), which it does not repeat.

---

## Approved by the maintainer, 2026-11-26 (relayed from a side session: "I approve")

These two decisions replace Y-15's open questions 1, 4 and 5 (all
decided; every other open question of this file was decided on 2026-11-27). **Y-15 to Y-20,
and Y-21-m to Y-23-m where they touch it, follow D-221** (done: Y-15 is split into
Y-15a and Y-15b as point 7 says, and each of Y-15a to Y-20 carries this
answer under "Organiser's answers"). Both are copied into
`docs/Decisions.md` by the first card that lands under them.

* **D-220 - Parts that compose, options with defaults.** Every later
  design is made of atomic parts, each simple and usable alone, that
  compose into something rich. A limit is an option with a default
  value, never a fixed number ("in a system's design I always prefer an
  option and a default value to a hard limit", the maintainer). A layer
  is made only when a second real user of it exists: no empty layers.
  The platform is one of those parts (the maintainer, 2026-11-26: "Platform
  bir parçadır; OS'suz ortamda olmayan özellik derlenmez ve tabloda
  yazar"): no feature assumes an operating system; a feature the target
  platform cannot provide (files, locks, sync, threads, `cf_live`, clock,
  environment, `malloc`) is either reached through the platform part or
  not compiled at all for that platform (the `none` platform), so its use
  is a link error, never a run-time surprise, or `CF_E_CAPABILITY` where
  the call must exist; the documents carry one table of each feature
  against each platform. The groups L (embedded targets) and every later
  card follow it; `--target c` (Y-27) is the answer offered where there
  is no operating system.
* **D-221 - Compression, its own component.**
  1. `lib/compress` (D-100): bytes in, bytes out; it knows nothing of
     serialization, codecs or configuration, and is usable alone.
  2. Two interfaces, `cf_packer` and `cf_unpacker` (not one struct with
     a NULL half): a method that only decompresses gives a `cf_unpacker`
     only. A method is a value filling the interface (`cf_gzip_packer`,
     `cf_zstd_unpacker`, or the program's own); adding one fills a struct
     and touches no other file. One-call entry points:
     `cf_pack(const cf_packer*, const cf_pack_options*, in, out)` and
     `cf_unpack(const cf_unpacker*, const cf_unpack_options*, in, out)`.
  3. Streaming interfaces (open, read or write, finish, close), so that
     they chain: file, unpacker, codec reader, without the whole document
     in memory; `cf_pack` and `cf_unpack` are the one-call shortcuts.
     `cf_unpack_chain(...)` composes unpackers and is itself a
     `cf_unpacker`.
  4. No fixed limits: `cf_unpack_options` and `cf_pack_options`
     (`max_ratio`, `max_size`, `min_floor`, `level`, `window`, ...).
     NULL options take the defaults; 0 means unlimited, chosen
     explicitly; the bomb guard is on by default. The defaults are the
     method's own: each `cf_packer` and `cf_unpacker` carries its default
     options (a ZPAQ-like method may default to far more memory and window
     than gzip); the caller's options override them field by field.
  5. Configuration binds through one call, e.g.
     `cf_builder_unpacker(b, &cf_zstd_unpacker)`; `lib/compress` knows
     nothing of it. Detection by magic or extension (`cf_unpack_detect`
     over an optional registry) is optional; a program may name the
     method.
  6. The backends (zlib, zstd) are build options, OFF by default; the
     core stays without dependencies.
  6b. (2026-11-26, the maintainer: "compression was only an add-on; it must be
     optional") `lib/compress` itself is an optional component, OFF by
     default: not built or linked unless enabled, and nothing of it enters
     the core otherwise.
  7. Y-15 splits in two: Y-15a, the two interfaces, the options with the
     method's defaults, the one-call shortcuts and a test backend; Y-15b,
     streaming and the chain. Both stay 1.10.0.

<a id="y-50-m"></a>
## Y-50-m - OpenZL as an optional backend, `CF_WITH_OPENZL` (parked)

* **id**: Y-50-m
* **goal**: with `-DCF_WITH_OPENZL=ON` a program can pack and unpack a large binary payload that has a layout (a TLV file, an image of numbers) with OpenZL through the same `cf_packer` and `cf_unpacker` interfaces as gzip and zstd.
* **why**: `docs/research/compression.md` section 8.1 and section 8.5 item 7: format-aware compression for large binary payloads, behind an OFF option, "revisit when it tags a 1.0 or states a format guarantee, and when a user has such data. No card now".
* **needs**: Y-15a
* **size**: medium
* **version**: 2.4.0
* **status**: parked: when asked
* **decided**:
  * Not before a user has such data and OpenZL has a stable release or a written format guarantee (the research's condition). Never the format of a file the library promises to keep readable. OFF by default and in every profile.
  * Shape, when the card opens: a backend in `lib/compress/src/` wired as Y-16 wires `CF_WITH_ZLIB` and Y-17 `CF_WITH_ZSTD`, with a fuzz target and a floor on the library's version.
  * **TO DECIDE (maintainer)**: when to open it; whether OpenZL is told the layout from a `cf_tlv_layout` or reads a payload it is given trained.
* **files**: none now; known so far: `lib/compress/src/` (a new file), `lib/compress/CMakeLists.txt`, `cmake/ConfigForgeOptions.cmake`, `docs/Dependencies.md`.
* **steps**: written when the card opens.
* **accept**: written when the card opens.
* **stop if**: OpenZL has no release a distribution carries and no format guarantee (leave it parked).
* **docs**: `CHANGELOG.md`, `docs/Dependencies.md`, `docs/Decisions.md`.
* **notes**: empty.

---

## D-228 - Extensions keep the formats standard (the maintainer, 2026-11-26)

Approved in a side session ("I approve"). Copied into `docs/Decisions.md` by Y-42, the first card that lands under it. Cards: Y-42 (include and import), Y-41-m (simple expressions, off by default). Next free id after them: Y-43.

1. The syntax always stays valid TOML, JSON or YAML: other tools read our files without an error.
2. Each extension is enabled by an option of each source, `cf_file_source_options.extensions` (`include`, `import`, `ref`, `expr`), and `--extensions` in `gen build`. `${key}` stays on by default (as today); `include` and `import` are off by default (a file that makes the library read other files is a choice of security).
3. A double extension, `app.cfx.toml`, turns the extensions on for that file while editors still see `.toml`; no new extensions such as `.tomlx`.

## The query across sources (2026-12-11, `docs/research/query.md`)

D-246 (decided 2026-12-12, confirmed by the maintainer 2026-12-19 when Y-43 landed) decides the design of
`docs/research/query.md`: a read-only SQL query across native
serialization and database sources, in the tools, with no new dependency
of the core and no part in the 2.1.0 release gate. Its four prospective
work slices are the four cards below, in the research's order. The
condition "D-246 is agreed" is the first item of each card's "stop if".
The Python and Rust bindings get no card now; they follow Y-44.

---

## One struct, one call: lists, and the program's own check (2026-12-25, for 2.8.0)

What D-256 and D-270 left for later, in C and in what `gen` writes. The
order is the one below: Y-58 is built on what Y-57 adds, and Y-59b on the
shape that Y-59a makes. The decisions are D-276 to D-280.

<a id="y-57"></a>
## Y-57 - `cf_field`: a list of values, and the program's own check

* **id**: Y-57
* **goal**: a table of `cf_field` fills an array member and its count from a list, and asks a function of the program's whether it takes a value.
* **why**: C is the one language whose one-call struct has neither (D-256, D-269): a program with a list of ports, or a rule that no range says, has to leave `cf_load` for a builder of its own.
* **needs**: nothing
* **size**: medium
* **version**: 2.8.0
* **status**: done (a9a17654)
* **decided**:
  * D-276. Two entries that say more of the field **before** them in the table, and no new member of `cf_field`:
    ```c
    typedef struct settings {
        unsigned short ports[8];
        unsigned       ports_count;
        char           host[64];
    } settings;

    static const cf_field_rule local = {is_local, NULL}; /* a cf_check_fn, its user */

    static const cf_field fields[] = {
        CF_FIELD_UINT(settings, ports[0], "ports", 0, 1, 65535),
        CF_FIELD_LIST(settings, ports, ports_count),
        CF_FIELD_TEXT(settings, host, "host", "localhost"),
        CF_FIELD_RULE(settings, local)};
    ```
  * Why entries and not members: a member costs its bytes in every entry of every table, in flash too, and `cf_field` ends with members that a build without reals does not have, so a new one behind them would have two offsets. A table without the two entries is the same bytes as today, and `each` stays.
  * `CF_FIELD_LIST(S, m, n)`: the field before it is an element, written as `m[0]`, so that every macro there is serves a list with its own check of the type; a text is `names[0]` of a `char names[8][32]`. The entry has the kind `CF_FIELD_KIND_LIST`, the offset and size of `n`, an unsigned integer checked as `CF_FIELD_UINT`'s member is, and in `dflt`, `min` and `max` the offset of `m`, the size of one element and how many there are. The comment of the enum says so.
  * `CF_FIELD_RULE(S, rule)`: the kind `CF_FIELD_KIND_RULE`, and `text` is the address of `rule`, a constant `cf_field_rule`: `typedef struct cf_field_rule { cf_check_fn check; void* user; } cf_field_rule;`. The macro takes `(const char*)&(rule).check`, so another structure does not compile, and `fields.c` goes back through `const void*`. It becomes `cf_def.check` and `check_user`; a list's is asked of each element (D-269). The reason, the place and the silence about a `CF_SENSITIVE` value are the contract's.
  * A field has at most one of each, in any order. Refused by `cf_fields_define`, as an entry that contradicts itself: `a list or a rule with no field before it`; `two lists or two rules for one field`; `its array is not the member before it` (the offset or the element's size differ); `its array has no elements`; `its count's member is too narrow` (it cannot hold the array's length); `its rule has no function`.
  * **A list's default is the empty one.** The entry's own default is not looked at, as with `CF_REQUIRED`; with `CF_REQUIRED` in the element's flags the list has to be set, and an empty one that is set is set. A program that wants another default gives it in a source of its own.
  * The definition: `list_mode = CF_LIST_REPLACE`, `list_separator = ','`, so `APP_PORTS=80,443` and `--ports=80,443` are read as every declared list's are; the element's range, names, unit, flags and description as for one value.
  * **More elements than the array has are refused, never cut**, by `cf_fields_read`, at the place of the list's length: `it has %zu elements, and its member holds %zu`. The contract has no such bound of its own for a list of values, and this card adds none.
  * An element that is not there, a null in the list, is refused by the message of its code, under its own key (`ports.2`).
  * What is written: the elements, zero bytes in the rest of the array, and the count. All or nothing as today: the first pass checks every element and the count, the second writes.
  * `cf_fields_define`, `cf_fields_read` and `cf_load` keep their signatures and their promise (D-272). The new names are macros and types, marked `(2.8)`. An older library refuses the new kinds by `its kind is none there is`.
  * No option: `fields.c` is linked only by a program that calls it. A table without lists pays a look at the next entry's kind.
  * Taken from libConfuse (`CFG_INT_LIST` and `cfg_set_validate_func`: one table with the list and the check in it) and from Go's and .NET's side of D-256. No code is copied.
  * Rejected: `CF_FIELD_INT_LIST` and so on for eight kinds (sixteen macros for what one entry says); allocated arrays (something to free, and D-256 has nothing to); a list cut at the array's end; a check member in each entry (above).
* **files**: `lib/config/include/configforge/cf_fields.h`, `lib/config/src/core/fields.c`, `lib/config/tests/test_fields.c`, `lib/config/tests/test_oom_paths.c`, `lib/config/tests/CMakeLists.txt`, `examples/c/fields.c`; last `docs/Guide.md`, `docs/Limits.md`, `docs/decisions/D-276.md`, `docs/decisions/D-256.md`, `CHANGELOG.md`.
* **steps**:
  1. The tests in `test_fields.c`, a struct with guards around each array: a list of each kind (bool, signed and unsigned of each width, duration, bytes, real, text, choice); none, one, and exactly as many as fit; one more; from the environment and the command line with the separator, and from a file; an element out of range, of another type, too long, with a NUL; a null in the middle; a higher source with a shorter list; `ports.0` alone without a length; `CF_REQUIRED` unset, and set to the empty list.
  2. After each refusal the struct is byte for byte as it was, and the message has the key and the place; for `CF_SENSITIVE` it has no value.
  3. The rule: takes, refuses with a reason and without one; on a list; on a default; with its `user`; both orders with a list.
  4. Each refused table of "decided" by its text. A table with the entry size of a build without reals (`each` cut at `real`) and both new entries reads the same.
  5. `unit.refused.field5` to `field7`: a count that is signed, an array of pointers under `CF_FIELD_TEXT`, a rule that is another structure.
  6. `try_fields` (`lib/config/tests/test_oom_paths.c:869`) gets a list of texts.
  7. See them fail; the header; the code. The key of an element is made with `cf_array_key` in a buffer of `CF_KEY_MAX`, in a function that holds no `cf_def`: 1,024 bytes of stack a function in `minimal`.
  8. The example gets a list and a rule between its markers; the pages; format, API reference, code map, `git add -A`.
* **accept**: `unit.test_fields`, `unit.refused.field*`, `unit.test_oom_paths`, `example.fields`, `gate.abi` without a new symbol; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI; the `none` platform's preset builds it.
* **stop if**: `fields.o` grows by more than 1.5 KB at `-Os` on a Cortex-M4, or a compiler that CI has does not take `offsetof(S, m[0])` in a constant.
* **docs**: `docs/decisions/D-276.md` and its row, a line in `docs/decisions/D-256.md`; `CHANGELOG.md` "### Added"; `docs/Guide.md` ("One struct, one call", and where a program's own check is told); `docs/Limits.md` (the array's length is the limit); `docs/Roadmap.md`.

---

<a id="y-58"></a>
## Y-58 - `cf_field`: a list of structs

* **id**: Y-58
* **goal**: a table of `cf_field` fills an array of structs from a list of tables, each element by a table of its own.
* **why**: C++, Python, Rust, Go and .NET have it since 2.6.0 (D-270), and `docs/Guide.md`'s table of languages has no row for C.
* **needs**: the card before it, `cf_field` with a list of values, landed (named in words, so that `ready.py` can pass before it is)
* **size**: medium
* **version**: 2.8.0
* **status**: done (fb6ab686)
* **decided**:
  * D-277. It starts when Y-57 has landed, whose way of an entry with a constant behind it is used again.
  * The shape:
    ```c
    typedef struct upstream { char host[64]; unsigned short port; } upstream;
    typedef struct settings { upstream up[8]; unsigned up_count; } settings;

    static const cf_field upstream_fields[] = {
        CF_FIELD_TEXT_WITH(upstream, host, "host", NULL, CF_REQUIRED, "Where it is"),
        CF_FIELD_UINT(upstream, port, "port", 80, 1, 65535)};
    static const cf_field_table upstream_table = {CF_FIELDS_OF(upstream_fields)};

    static const cf_field fields[] = {
        CF_FIELD_TABLES(settings, up, up_count, "upstream", upstream_table)};
    ```
  * `typedef struct cf_field_table { const cf_field* fields; size_t count; size_t each; } cf_field_table;`. `CF_FIELD_TABLES(S, m, n, key, table)` is `CF_FIELD_TABLES_WITH(S, m, n, key, table, 0u, NULL)`, whose last two are the flags and the description. The kind is `CF_FIELD_KIND_TABLES`; the offset and size are those of `n`, `dflt`, `min` and `max` hold the offset of `m`, the size of one struct and how many there are, and `text` the address of `table`, taken as `(const char*)&(table).fields`.
  * The definitions: each entry of the table under `<key>.*.` (`upstream.*.host`), and `<key>.count`, an integer from 0 to the array's length with the description, required with `CF_REQUIRED`, else 0 by default. So too many elements are the contract's refusal, with the place, before anything is read. The only flag that may be given is `CF_REQUIRED`; another is refused by `a list of structs has no flag but CF_REQUIRED`: its fields have theirs.
  * An element's defaults, what it requires, an unknown key in it and one that only the environment has are the contract's (D-270). Nothing of it is made again in `fields.c`.
  * An element's table may have everything Y-57 has: a list of values (`upstream.*.tags`) and a rule. **It may not have a list of structs**: `a list of structs inside another`. One level needs no recursion and no count of depth, and a program that needs more has `cf_iter_children`.
  * Also refused at the definition: an element's table that has no entries, `its table has no fields`; an entry that reaches past the struct, `its field lies outside its struct`; and what `fields_known` refuses.
  * Written: the elements that are there, zero bytes in the rest of the array, the count. Two passes over all, so all or nothing.
  * A build without `CF_WITH_MEMBERS` refuses the entry at the definition, by the message that any `*` in a key has there. The macros are there all the same.
  * No option of its own; `cf_field` has the size it had. Public functions: none new.
  * Taken from Go's `[]Upstream` of D-270 in shape, and from libConfuse's `CFG_SEC` with `CFGF_MULTI`, a table for each section named in the parent's. No code is copied.
  * Rejected: pointers to allocated elements; keys written whole in the element's table (`upstream.*.host`), which would tie it to one list; the element's table given without its count.
* **files**: as Y-57, with `docs/decisions/D-277.md` in place of `docs/decisions/D-276.md`.
* **steps**:
  1. The tests: none, one, eight and nine elements, from a file, the environment (`APP_UPSTREAM__0__HOST`) and both at once; a missing `host`; a default in the second element alone; an unknown `upstream.0.nope`; `upstream` as a text; an element's list of texts and its rule; two lists with the same element's table; eleven elements in an array of twelve, whose keys are not in the order of their numbers.
  2. Each refused table by its text; the guards around the array and in each element; the struct as it was after a refusal in the last element.
  3. A build with `-DCF_WITH_MEMBERS=OFF` refuses by its text.
  4. The allocation sweep of `test_oom_paths.c` with two elements.
  5. See them fail; the header; the code: a function that makes an element's key from the prefix, the index and the entry's key, refused past `CF_KEY_MAX - 1` as any key is.
  6. Measure `cf_load` with the table of `examples/c/fields.c` before and after: within 1 %.
  7. The example; the pages; format, API reference, code map, `git add -A`.
* **accept**: as Y-57.
* **stop if**: a definition of `<key>.count` beside its members does not bound the length as `docs/Guide.md` says it does, or `fields.o` grows by more than 1.5 KB at `-Os` on a Cortex-M4.
* **docs**: `docs/decisions/D-277.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md` (the C row of the table of languages; "One struct, one call"); `docs/Roadmap.md`.

---

<a id="y-59a"></a>
## Y-59a - `gen --lang cpp`: lists in the generated structs

* **id**: Y-59a
* **goal**: the header that `gen --lang cpp` writes has a `std::vector` for each list of the schema, of values or of structs, and one call that reads them all.
* **why**: where a list is, the generated struct has a comment today (`cx_member`), so a program reads the most structured part of its configuration by hand-made keys.
* **needs**: nothing
* **size**: medium
* **version**: 2.8.0
* **status**: done (a1bffaf8)
* **decided**:
  * D-278, for Y-59a and Y-59b.
  * The header stays C++98 and needs nothing new of `configforge.hpp`: `cf::Binding` does not read lists and is not taught to.
  * A list of values is `std::vector<T> name;`, of a type that `cx_type` has. A list of tables is `std::vector<Type> name;`, whose struct is written before the one that uses it.
  * The type's name is the list's whole key without `*`, by the rule of `gen_struct_name`: `srv.up` gives `SrvUp`, `srv.up.*.path` gives `SrvUpPath`. Its fields are the members' keys past the last `*.`, by `gen_ident`: `tls.key` is `tls_key`. Lists in the tables of a list go as deep as the schema does.
  * Where the list's field is: as any key's, by its own key: `srv.up` is `up` in `Srv`, `up` a field of `Settings`.
  * Two names that meet, a type's or a field's, are refused by `cx_clash` with both keys, as today.
  * The reading: `inline Settings read(const cf::Config& c)`, written after `bind`. It fills the plain fields through a `Binding` and `bind`, and each list by its length `<list>.count` and its keys, made with `cf_array_key`. It is written for every schema, with a list or without. `bind` stays what it is and says in its comment that the lists are `read`'s. `read` becomes a reserved name of the C++ table, so a key called `read` gets its `_`, as other names the header makes do.
  * A list that nobody set is empty; a member that is absent has its schema's default or its type's zero, as `Key`'s have. What is required, and how many, is the contract's, which `create()` has checked.
  * `<vector>` is included only when there is a list, so a header without one differs from today's by `read` alone.
  * `keys` has no constant for a list or for a member of its tables: a `cf::Key` names one key. The comment there is stays in no other place.
  * A member whose type C++ does not read stays a comment.
  * Out of this card: `--lang c`, which writes definitions and no struct; Y-57 and Y-58 are its answer, and a generator of `cf_field` tables is written when someone asks.
  * Taken from quicktype (a type for each nested object, named by its path) and protoc's C++ (repeated messages as sequences). No code is copied.
  * Rejected: teaching `Binding` lists (a public class of the promised C++ layer, for generated code alone); `std::map` of elements; C++11 only.
* **files**: `tools/gen/contract.c`, `tests/gen/test_gen_cpp.cpp`, `tests/gen/tables.schema.json`, `tests/gen/CMakeLists.txt`; last `docs/Tools.md`, `docs/decisions/D-278.md`, `CHANGELOG.md`.
* **steps**:
  1. The test: `tests/gen/CMakeLists.txt` makes a second header from `tables.schema.json`, in a build with `CF_WITH_MEMBERS`, and `test_gen_cpp.cpp` reads a document through it: two elements, one inside another, a default, a member with a dot, none, eleven elements (the order of the numbers), a list of texts and one of booleans.
  2. `tables.schema.json` gets a list of values in a table of a list, and one at the top. Its other users are updated in the same commit: `test_gen_python.py` and the `golden_tables.*` files.
  3. A schema with `a.b` and `a_b` as lists of tables: exit 2 and both keys.
  4. A schema with a key `read`; a list with the name of a reserved word; a list of tables all of whose members are of unread types (an empty struct is C++).
  5. See them fail; `cx_shape` (`tools/gen/contract.c:1154`) makes a struct for each list of tables; then `cx_structs`, `cx_bind` and the new function.
  6. The header compiles with `-std=c++98 -Wall -Wextra -Werror`, and with 11, 17 and 20, by GCC, Clang and MSVC, as the test of today's does.
  7. The page; format, code map, `git add -A`.
* **accept**: `gen.*`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: `read` cannot be written without a new public function of the C++ layer.
* **docs**: `docs/decisions/D-278.md` and its row; `CHANGELOG.md` "### Added"; `docs/Tools.md` ("`--lang cpp` writes one header", with a list in the example); `docs/Roadmap.md`.

---

<a id="y-59b"></a>
## Y-59b - `gen --lang rust` and `--lang python`: lists in the generated structs

* **id**: Y-59b
* **goal**: the Rust and the Python module that `gen` writes have a field for each list that their binding can name, of values or of structs.
* **why**: as Y-59a; both bindings read such lists since 2.6.0 (D-270), and only the generator does not say so.
* **needs**: the card before it, the C++ half, landed (named in words, so that `ready.py` can pass before it is)
* **size**: medium
* **version**: 2.8.0
* **status**: done (54aabb98)
* **decided**:
  * D-278. After Y-59a, whose shape of the tables (`cx_model`) both writers use.
  * **Rust.** `Settings` stays flat. A list of values is `pub tags: Vec<String> = "tags" => vec![],`, a list of tables `pub srv_up: Vec<SrvUp> = "srv.up" => vec![],`, with `SrvUp` in a `settings!` of its own before it. In `SrvUp` a field has no key, since a table in a list has no whole one (`within`, `bindings/rust/src/settings.rs:699`): a member is written when its key's segment is its own Rust name, `r#` for a reserved word. `tls.key` is a field `tls` of a struct `SrvUpTls` with `key` in it.
  * A member with a default has `=> <default>`; one without has none, and is then required by the macro's reading, which it is only when the schema says so: a member that is neither required nor has a default is `Option<T>`.
  * A real is a field and a key now, `f64`, in Rust: the binding reads it (`impl Value for f64`, `bindings/rust/src/typed.rs:57`), and the comment that it "does not read yet" goes.
  * **Python.** The class of a list's tables is a dataclass with plain fields (`host: str`, `name: str = "/"`), since `cf.setting()` in one is a `TypeError`. A field without a default comes before those with one, as dataclasses want; one that is neither required nor has a default is `typing.Optional[T] = None`.
  * The list's own field is `up: typing.List[SrvUp] = dataclasses.field(default_factory=list)` in the class of its section, where its key is the section's name and its own. `typing`'s names and not `list[SrvUp]` or `T | None`, because the binding evaluates the annotations and supports Python 3.8, which has neither. `import dataclasses` and `import typing` are written only with a list, and both words join Python's reserved names.
  * **What cannot be named stays a comment**, in both: a member or a list whose segment is not its identifier (`max-conn`), and in Python a list deeper than its section's own name (`srv.a.up`), where the key is not the class's and the field's. The comment ends with `: its name is no identifier; read it by its key`. Rust's top-level lists have their key in the file and no such case.
  * Descriptions, ranges and flags are in the schema, which `contract` gives; the fields do not repeat them for a list.
  * Rejected: a `rename` in `settings!` and in the Python binding for the sake of generated code: a feature of two bindings, for a name that a person would write otherwise; it can be asked for by itself.
* **files**: `tools/gen/contract.c`, `tests/gen/contract.rs`, `tests/gen/tables.rs` (new, checked in as `contract.rs` is), `tests/gen/test_gen_python.py`, `tests/gen/CMakeLists.txt`, `bindings/rust/tests/gen_contract.rs`; last `docs/Tools.md`, `docs/decisions/D-278.md`, `CHANGELOG.md`.
* **steps**:
  1. The tests: `gen.rust` also holds the output for `tables.schema.json` to `tests/gen/tables.rs`; `bindings/rust/tests/gen_contract.rs` includes that file and reads a document with two elements, one inside another, none, a required member, one absent without a default, a real; `test_gen_python.py` does the same, and `repr` of the result.
  2. A schema with `max-conn` in a list's table, a member called `type` and one called `class`: the comment, `r#type`, and in Python `class` as a comment, for the field would be `class_`.
  3. See them fail; the writers `rs_shape`, `rs_struct`, `py_member` and `py_class`.
  4. `tests/gen/contract.rs` changes only where a list or a real was a comment: read the diff.
  5. `cargo test`, `cargo clippy`, `ruff` and `mypy --strict` on what is written.
  6. The page; format, code map, `git add -A`.
* **accept**: `gen.rust`, `gen.python`, the Rust and Python suites; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: `settings!` does not take `Option<T>` or a struct as a field of a list's struct; the binding is not changed for this card.
* **docs**: `docs/decisions/D-278.md`; `CHANGELOG.md` "### Added" and, for the real in Rust, "### Fixed"; `docs/Tools.md` (the paragraphs of `--lang rust`, which says that a real and a list are comments, and of `--lang python`); `docs/Roadmap.md`.

---

<a id="y-60"></a>
## Y-60 - `gen build --target c`: an array of tables

* **id**: Y-60
* **goal**: `gen build --target c` writes an array of tables as an array of structs, and an empty one is a refusal with a reason.
* **why**: such an array "has no form here" (docs/Tools.md), though C has one: a program that compiles its configuration in has to choose `c-baked` and a library for one list of upstreams.
* **needs**: nothing
* **size**: medium
* **version**: 2.8.0
* **status**: done (3fb818c0)
* **decided**:
  * D-279. The form: `struct { const char* host; app_int port; } up[2]; unsigned up_count;`, the initialiser an element in braces each, `2u` after it. Structs without a tag, as every table of this target is.
  * **All elements have the same members of the same types**, else the build is refused, exit 2, at the first key that differs: `the tables of this array differ here, and a C array has one struct; --include defaults writes every member, or --target c-baked writes them as they are`. A struct with a zero where a value was not given would say something that the sources do not.
  * A list of values in the elements has the same length in each, and so has an array of tables in them, at any depth; the same refusal otherwise. The longest of them as the size, with a count beside it, is not done: it needs every element read before the first is declared, and `c-baked` is there.
  * An **empty** array of tables is refused: `an empty array of tables has no plain C form: nothing says what its struct has; --target c-baked writes it`. Since 2.7.0 it is refused with the words of a full one (`CG_NO_LIST` in `tools/gen/cgen.c`); this card gives it its own.
  * An array with a null in it, one of arrays and one of scalars and tables keep today's refusal, whose text now is `an array of arrays, or with a null in it, has no plain C form; --target c-baked writes it`.
  * The declaration's comments name the place of the first element's values; the definition has a comment with each element's place before its brace.
  * The members' names are claimed once, for the first element; the others are held to its keys, not to its names.
  * No new option, no library, `long long` only with `--int64` as today; `c-baked` and the image do not change.
  * The shape is this target's own, for one more kind of value. No code is taken from anywhere.
  * Rejected: a union of all members, with a flag for each (a program would have to test it before every read); pointers to a struct for each element (another relocation in flash).
* **files**: `tools/gen/cgen.c`, `tests/gen_build/c.cmake`, `tests/gen_build/c.schema.json`, `tests/gen_build/c.toml`, `tests/gen_build/c_values.c`; last `docs/Tools.md`, `docs/Guide.md`, `docs/decisions/D-279.md`, `CHANGELOG.md`.
* **steps**:
  1. The test of the empty one, in `tests/gen_build/c.cmake`, with a schema whose `s` is a list of tables: source `{"s": []}`, and no source with `--include defaults`. The first stands there since 2.7.0 (`no_tables`) and gets the new words.
  2. `made(tables ...)`, which wants the refusal, wants the file; `c.toml` gets an array of three tables with a text, an integer, a table and a list in each, and one with an array of tables in it; `c_values.c` compares each value and count.
  3. The refusals: a member missing in the second element; an integer against a text; lists of two lengths; arrays of two lengths; a null; eleven elements that differ in the last, for `s.10` sorts before `s.2`.
  4. Two members of an element that make one C name, refused as today.
  5. See them fail; `cg_list` (`tools/gen/cgen.c:377`) for tables: the element's keys are found by their prefix, the first declared by `cg_members`, each other compared with it, key past the index by key.
  6. What is written compiles as C89 with `-Wall -Wextra -Wmissing-braces -Werror`, as C++98 for the header, and by MSVC.
  7. The pages; format, code map, `git add -A`.
* **accept**: `gen_build.*`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a file that is written today changes by a byte.
* **docs**: `docs/decisions/D-279.md` and its row; `CHANGELOG.md` "### Added"; `docs/Tools.md` ("Two targets are C89 source": the sentence that an array of tables has no form here); `docs/Guide.md` ("A configuration baked into the program": an array of tables is an array with its count); `docs/Roadmap.md`.

---

<a id="y-61"></a>
## Y-61 - `gen schema --from`: an array of tables in the draft

* **id**: Y-61
* **goal**: the contract that `gen schema --from` drafts has the members of an array of tables.
* **why**: the draft leaves the array out with "which a contract has no type for", which stopped being true in 2.6.0 (D-270); the array is the part of a file that takes longest to write out by hand.
* **needs**: nothing
* **size**: small
* **version**: 2.8.0
* **status**: done (6ac1c2b5)
* **decided**:
  * D-280, which amends D-96 for arrays of tables.
  * An array whose elements are all tables is walked with `*` for the index: `upstream.*.host`, at any depth. The schema's writer has that form since D-270.
  * A member's type is that of all the elements that have it. The same type again is nothing new; an integer and a real are a real; a null says nothing, and a member that is null in all is left out as today. Any other two types leave the member out: `the tables of the array have it as two types; left out`. A member that is a value in one element and a table or a list in another is left out the same way, with what is under it.
  * An element without a member says nothing: the draft has no `required` (D-96).
  * Left out as today, by today's words: an array of arrays, one of mixed types, tables among scalars included, an empty one, one of nulls. A list of values that is empty in one element and not in another has the type of the other.
  * A build without `CF_WITH_MEMBERS` keeps leaving the array out: `an array of tables, and this build was compiled without CF_WITH_MEMBERS; left out`.
  * The code: the walk gathers `{key, type, list, left out}` in the arena in the order they are met, and the definitions are made from it when the document has ended, since a later element can change an earlier's type. What is known of the array being read (`index`, `etype` and the three flags of `sd_walk`) moves into `sd_frame`, for arrays are now in arrays. A mixed array takes back what its tables added. A key is looked for from the first entry of its outermost array on.
  * Exit codes, options and the draft of a file without such an array are the same byte for byte.
  * Taken from quicktype and GenSON, which join the types of an array's elements. No code is copied.
  * Rejected: a union of types (the contract has none); `required` where every element has the member (one file shows what a value was, not what it has to be).
* **files**: `tools/gen/contract.c`, `tests/gen/schema.cmake`, `tests/gen/CMakeLists.txt`; last `docs/Tools.md`, `docs/decisions/D-280.md`, `CHANGELOG.md`.
* **steps**:
  1. The tests in `tests/gen/schema.cmake`, given `-DMEMBERS=${CF_WITH_MEMBERS}`: a TOML and a JSON sample with two tables, the second with one member more; an array in an array; a list of texts in each table; integer and real; integer and text; a value here and a table there; null here and a text there; tables and a scalar in one array; an empty array; an INI file, which has none.
  2. The sample holds to its own draft (`gen check`), and a misspelt member of the second element does not.
  3. See them fail; the code from `sd_walk` (`tools/gen/contract.c:3081`) to `sd_end` (`tools/gen/contract.c:3246`).
  4. A sample of 10,000 tables with ten members each takes less than a second.
  5. The page; format, code map, `git add -A`.
* **accept**: `gen.schema`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI; a build with `-DCF_WITH_MEMBERS=OFF`.
* **stop if**: the draft of an existing test changes.
* **docs**: `docs/decisions/D-280.md` and its row, a line in `docs/decisions/D-96.md`; `CHANGELOG.md` "### Added"; `docs/Tools.md` (the paragraph of `gen schema --from`); `docs/Roadmap.md`.

<a id="y-62"></a>
## Y-62 - Doctor holds a report to a contract

* **id**: Y-62
* **goal**: `configforge doctor lint` and `doctor diff` take `--schema <file>`, and CFD012 then says which keys a contract has and a report does not, and the other way.
* **why**: CFD012 compares two lists of keys. A key that both environments lack is not seen, and of one that a single environment has it cannot say which of the two is wrong. It is the last of the ideas of 2026-11-05 (`docs/Roadmap.md`, "10, the ideas left") that is not built.
* **needs**: nothing
* **size**: medium
* **version**: 2.8.0
* **status**: done (1fc2ecdb)
* **decided**:
  * D-284. The contract is a file, a JSON Schema as `configforge gen schema` writes it and `configforge diff --schema` reads it, by the library's own `cf_defset_schema_file`. A report's own definitions are no contract for this: they are the build's that wrote it, which is what is in question.
  * The library half is `cf_doctor_contract_file(D, path, &err)` beside `cf_doctor_only_changed_file` in `cf_doctor.h`; the tool has the option. In a build without `CF_WITH_SCHEMA` it is refused by `cf_defset_schema_file`'s own message.
  * `lint`: a required key of the contract or one with a default that the report does not have is CFD012, `in the contract, absent in <report>`: a report leaves out what nothing set, so another key says nothing by its absence. One that the report has and no key or pattern of the contract covers is CFD012, `in <report>, not in the contract`. A deprecated key of the contract that is absent is no finding, since it is meant to go. A pattern (`servers.*.host`) that no key of the report fits is no finding, since a list may be empty.
  * `diff`: a key that one side lacks is said once, as today, with what the contract says of it at the end: `; the contract has it` or `; the contract does not have it`. What both lack or both have beyond the contract is said as `lint` says it, once, with both paths.
  * A key that the contract has and the report shows as undefined, in a report that defines others, is said too: the program is older than the contract.
  * Warnings, as CFD012 is; `--severity`, `--baseline`, `--base --only-changed` and `--redact-all` work on them as on any finding, and no value is in any of them.
  * Without `--schema` nothing changes, in words or in cost.
  * Rejected: a rule of its own (the question is CFD012's, and a baseline that has one has to keep matching); the contract out of a program that is run (Doctor runs nothing); checking the values, which `configforge gen check` does and CFD006 reports.
* **files**: `tools/doctor/include/configforge/cf_doctor.h`, `tools/doctor/engine.c`, `tools/doctor/engine.h`, `tools/doctor/doctor.c`, `tests/doctor/`; last `docs/Doctor.md`, `docs/Tools.md`, `docs/decisions/D-284.md`, `CHANGELOG.md`.
* **steps**:
  1. Tests that fail: a contract with a plain key, a deprecated one, a pattern and a nested table; reports that lack each, have one more, and fit; `diff` with a key on one side, on both beyond the contract, and on neither; a file that is no contract; SARIF and Markdown; a baseline.
  2. The library's function, the two rules, the option and its usage.
  3. The pages; "Not implemented yet" leaves `docs/Doctor.md`.
* **accept**: the doctor tests, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: `lint` of a report of 10,000 keys takes twice as long with a contract of as many.
* **docs**: `docs/decisions/D-284.md` and its row; `CHANGELOG.md` "### Added"; `docs/Doctor.md`; `docs/Tools.md`; `docs/Roadmap.md`.

<a id="y-63"></a>
## Y-63 - A key read from an environment variable of a chosen name

* **id**: Y-63
* **goal**: a definition names the environment variables that also give its key: `PORT`, `DATABASE_URL`.
* **why**: Platforms hand a program names without its prefix, and a program that moves to ConfigForge has names that its users set. D-06 decided on "an optional explicit override per parameter"; it was not built. clap (`Arg::env`), node-convict (`env`), Viper (`BindEnv`) and pydantic (`AliasChoices`) have it.
* **needs**: nothing
* **size**: medium
* **version**: 2.8.0
* **status**: done (9324dc2b)
* **decided**:
  * D-285. A call on the builder, `cf_builder_env_name(b, key, name)`, once for each name: exact names as the process has them, without the prefix. (The card first had a member of `cf_def`; the page says why it is a call.)
  * The derived name stays, and wins when both are set: it is the one that names this program. Among the chosen ones the first that is set wins. The value is the environment source's in every way: its rank, a policy that names `env`, lists by their separator, `explain()` with the variable's name.
  * One name given to two keys is refused; so are an empty name and one with `=` in it. A member of a table in a list has none.
  * A program without a chosen name pays one test of a counter for each load.
  * A schema has them as `x-env`, an array of texts, read and written; `cf_usage`, the manual page and the sample show them after the derived name; a table of fields has `CF_FIELD_ENV`; C++ has `cf::env` and `envName`, and every binding the call.
  * Rejected: the chosen name in place of the derived one, since a program that adds one would stop reading what its users have set.
* **files**: `lib/config/include/configforge/cf_define.h`, `lib/config/src/core/define.c`, `lib/config/src/sources/env.c`, `lib/config/src/bridge/schema.c`, `lib/config/src/diag/`, `tools/gen/`, `lib/cxx/`, `tests/unit/`; last the pages.
* **steps**:
  1. Tests that fail: one name, two, both set, a list, a policy, a secret, a refused pair, the schema there and back.
  2. The definition and the source.
  3. The schema, the usage, the generator, C++.
  4. The pages.
* **accept**: `unit.test_env_names`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a load without a chosen name takes one instruction in a hundred more.
* **docs**: `docs/decisions/D-285.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.

<a id="y-64"></a>
## Y-64 - At most one of several keys

* **id**: Y-64
* **goal**: `CF_REL_AT_MOST_ONE`: of a key and the others, one or none is given.
* **why**: `password` or `password_file` or neither cannot be said: `CF_REL_ONE_OF` asks for exactly one. clap has `conflicts_with`.
* **needs**: nothing
* **size**: small
* **version**: 2.8.0
* **status**: done (cbc84b72)
* **decided**:
  * D-286. The sixth relation, after `CF_REL_MATCHES`, checked where the others are and worded as they are: `'password' and 'password_file' are both given: at most one may be`.
  * A key that only its default gives is not given, as for `CF_REL_ONE_OF`.
  * In a schema it is `not` with `required` of two names, one for each pair, which is how JSON Schema says it; a `not` of another shape is refused as before.
  * C++, Python and the other bindings have it by the name they give the others.
* **files**: `lib/config/include/configforge/cf_define.h`, `lib/config/src/core/relation.c`, `lib/config/src/bridge/schema.c`, `lib/cxx/`, `bindings/`, `tests/unit/`; last the pages.
* **steps**:
  1. Tests that fail: none, one, two and three of three, a default, the schema there and back.
  2. The relation, the schema, the bindings.
  3. The pages.
* **accept**: `unit.test_relation`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: the check of a contract without this relation costs more.
* **docs**: `docs/decisions/D-286.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.

<a id="y-65"></a>
## Y-65 - An include that may be absent, and one of several files

* **id**: Y-65
* **goal**: `"$include" = "local.toml?"` reads a file if it is there, and `"$include" = "conf.d/*.toml"` reads each file that fits, in the order of their names.
* **why**: The two lines that most configurations with includes have. libucl has `.include(try=true, glob=true)`, Spring `optional:` and a `*` in a location.
* **needs**: nothing
* **size**: medium
* **version**: 2.8.0
* **status**: done (ba1c4c92)
* **decided**:
  * D-287. The member keeps its name, so that a file is valid in its own format; what is asked is in the text. A `?` at the end says the file may be absent; a name that ends in `?` is not one that Windows can have.
  * Only absence is forgiven: a file that is there and cannot be read or parsed is an error as before.
  * A `*` stands for any bytes of one name and is allowed in the last segment only, so that one directory is read. A name that begins with a dot does not fit. The order is by bytes, the last wins, as for a drop-in directory. No file that fits is no error: a directory that is not there is one, unless the text ends in `?`.
  * Each file that fits is held to the rules of an include: the root, the depth, the cycle, `CF_TRUSTED_DIR`, and 4,096 of them at most for all the `*` of a source, so that files that each have one do not multiply. `explain()` names the file.
  * `cf_changed`, the watchers and `cf_live` see a file that appears or goes, for both forms.
  * `$import` takes the `?` before its `#`, and no `*`: a part of several files is no part.
  * A loader of the program's own (`cf_include_loader`) gets the name without the `?` and answers absence by no name; it gets a `*` as written, as it did.
* **files**: `lib/config/src/bridge/include.c`, `lib/config/src/bridge/dir.c`, `lib/config/include/configforge/configforge.h`, `tests/unit/`; last the pages.
* **steps**:
  1. Tests that fail: absent, there, there and broken, a `*` with none, one and three files, a directory that is not there, a name with a dot, a cycle through a `*`, a link that leaves the root, a file that appears under `cf_live`.
  2. The parser of the text, the directory's list, the watch.
  3. A fuzz run of the reader of the text. The pages.
* **accept**: `unit.test_include`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a document without an include costs more.
* **docs**: `docs/decisions/D-287.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.

<a id="y-66"></a>
## Y-66 - A text in a contract has a format

* **id**: Y-66
* **goal**: a definition says that a text is an IP address, a host name, a URI, a UUID or a date, and a value that is none is refused.
* **why**: The commonest wrong values after a wrong type. JSON Schema has `format` for it, node-convict and pydantic have types.
* **needs**: nothing
* **size**: medium
* **version**: 2.8.0
* **status**: done (653761a7)
* **decided**:
  * D-288. `cf_def` has `cf_text_format format`: none, `ipv4`, `ipv6`, `hostname`, `uri`, `uuid`, `date`, `date-time`, by the names and the rules of JSON Schema (RFC 2673, 4291, 1123, 3986, 4122, 3339). The enumeration may grow.
  * It is a check and no conversion: the text stays as it was written. A list has it for each element. For another type than text it is refused by `cf_define`.
  * Written from the RFCs, without a table larger than 256 bytes and without the platform's `inet_pton`, which a device does not have.
  * A schema's `format` is read and written; one that is not in the list is an annotation, as before. `gen` writes it in the manual page and in the sample.
  * The option `CF_WITH_FORMATS` is not made: the seven checks are 2.4 KB on a Cortex-M4, and D-273 asks for 4 KB.
* **files**: `lib/config/include/configforge/cf_define.h`, `lib/config/src/core/validate.c`, a new `lib/config/src/core/textformat.c`, `lib/config/src/bridge/schema.c`, `tools/gen/`, `lib/cxx/`, `bindings/`, `tests/unit/`; last the pages.
* **steps**:
  1. Tests that fail, with the examples of the RFCs and of JSON-Schema-Test-Suite (MIT), `optional/format`.
  2. The checks, the definition, the schema, the generator, the bindings.
  3. A comparison with Python's `ipaddress` and `uuid` over random texts. The pages.
* **accept**: `unit.test_textformat`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: the checks take more than 4 KB on a Cortex-M4 with `-Os`.
* **docs**: `docs/decisions/D-288.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.

<a id="y-67"></a>
## Y-67 - `$ref`, `uniqueItems` and `multipleOf` in a contract

* **id**: Y-67
* **goal**: a schema that names a part of itself is read, and a list without a value twice and a number in steps can be asked for.
* **why**: Schemas written by hand and by pydantic or schemars put every nested struct under `$defs`, and are refused today by the first `$ref`.
* **needs**: nothing
* **size**: medium
* **version**: 2.8.0
* **status**: open
* **decided**:
  * D-289. `$ref` takes `#/$defs/<name>`, `#/definitions/<name>` and any JSON Pointer in the same document; another document is refused by name, since a contract opens no other file. The words beside it apply too, as in 2020-12, and one that says another thing than the part it names is refused.
  * What is read is the part in the place of the reference. A reference to itself, by any way, is refused with its path: a contract of a tree has no end. 65,536 definitions from one document at most, so that references of references cannot make more.
  * `uniqueItems: true` is a flag of a list, `CF_UNIQUE`; the second of the two equal ones is named. `multipleOf` is `step` of an int, 1 and more; one of a real is refused, since 0.1 has no exact value.
  * Written by `cf_schema_write` as they are read; references are not written, for the definitions do not hold where they came from.
* **files**: `lib/config/src/bridge/schema.c`, `lib/config/include/configforge/cf_define.h`, `lib/config/src/core/validate.c`, `lib/cxx/`, `tests/unit/`; last the pages.
* **steps**:
  1. Tests that fail: a part used twice, in a list, a chain, a cycle, a pointer to nothing, one with escapes, another document, a billion laughs; schemas that pydantic and schemars wrote.
  2. The reader; the two words, there and back.
  3. A fuzz run of the schema reader. The pages.
* **accept**: `unit.test_schema`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a schema without a reference takes longer to read.
* **docs**: `docs/decisions/D-289.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.

<a id="y-68"></a>
## Y-68 - A contract for tables whose names the user picks

* **id**: Y-68
* **goal**: `server.<name>.host` defines a member of every table under `server`, and `labels.<name>` every value under `labels`.
* **why**: D-270 has it for the tables of a list. A file as often names them: `[server.alpha]`, `[server.beta]`. Such a prefix must be left open today, where no name, type or default is looked at. Viper, figment, Spring and pydantic fill a map of structs.
* **needs**: nothing
* **size**: large
* **version**: 2.8.0
* **status**: open
* **decided**:
  * D-290. A segment of a definition's key in angle brackets stands for one name: `<name>`, `<host>`, any word of `[a-z0-9_]`, which the usage and the manual page then show. All definitions under one map write the same word.
  * It is found by the key: `cf_defset_find` of `server.alpha.port` is the definition of `server.<name>.port`, and every rule and message is the one that any key has, with the key as given.
  * What there is decides: a default is given to each table that some source has a member of, and a required member is asked for in each. A map that nobody gives has nothing to ask.
  * Tables of two sources with one name are one table, member by member, as any keys are: a name says which is which, where an index does not. So there is no length and no owner, which is the difference from D-270.
  * A name is one segment. A definition beside the names (`server.default.port`) is refused, as beside a list's tables. A map in a list's table and a list in a map's table are allowed.
  * `labels.<name>`, at the end of a key, is a value of each name; it has no default and is not required, for no name is known that lacks it.
  * In a schema it is `additionalProperties` with a schema in it, read and written; `x-name` keeps the word.
  * The generators show one table, commented out, as for a list's. A program's struct for it is Y-69.
  * In a build without `CF_WITH_MEMBERS` it is refused as `*` is.
* **files**: `lib/config/src/core/members.c`, `lib/config/src/core/define.c`, `lib/config/src/bridge/schema.c`, `lib/config/src/diag/`, `tools/gen/`, `tests/unit/`; last the pages.
* **steps**:
  1. Tests that fail: two tables in two sources, a default, a required member, a mistyped member, a secret, a policy, a map in a list and the other way, a digit as a name, `labels`, the environment and the command line, a refused neighbour, the schema there and back.
  2. Finding, defining, applying; the schema; the usage and the generators.
  3. Instructions of a load with neither, and of one with 10,000 tables. The pages.
* **accept**: `unit.test_members`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a contract with neither a list's tables nor a map takes more instructions than before.
* **docs**: `docs/decisions/D-290.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.
