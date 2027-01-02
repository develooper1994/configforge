# The tools

ConfigForge ships programs as well as a library, and one name starts all
of them: `configforge <command>` runs `configforge-<command>` with the rest
of the arguments, as `git <command>` runs `git-<command>`.

```text
configforge doctor lint report.json     runs configforge-doctor lint report.json
configforge help                        the list
configforge --version                   ConfigForge 1.7.0
```

## The front door

**The rule.** `argv[1]` is the command. A name is 1 to 64 bytes of `a-z`,
`0-9` and `-`, and does not start with `-`; anything else is refused
(`'../x' is not a command name`), so no path and no option is ever run.
The program is `configforge-<name>` (`configforge-<name>.exe` on Windows).
It is found beside `configforge` first, then on the `PATH`; never in the
current directory, unless the `PATH` names it. A program of your own,
`configforge-<name>` on the `PATH`, is run the same way the shipped ones
are. Six names are commands of `configforge-codec` and need no `codec`
before them: `combine`, `split`, `patch`, `select`, `redact` and `convert`.

**Your own names.** `configforge alias` gives a name to a command of ConfigForge
and its first arguments (D-261):

```text
$ configforge alias set tojson -- convert --to json --compact
$ configforge alias list
tojson = convert --to json --compact
$ configforge tojson app.toml        runs configforge convert --to json --compact app.toml
$ configforge alias remove tojson
```

The names are in one file of yours: `~/.config/configforge/aliases` (below
`$XDG_CONFIG_HOME` where that is set), `~/Library/Application
Support/configforge/aliases` on macOS, `%APPDATA%\configforge\aliases` on
Windows. None is read from the directory you are in. An alias is never of
another program, of a shell line or of another alias, a command is never hidden
by one, and its arguments are given on one by one as they were set. An option
that it gives cannot be given again, unless it is one that repeats, as `--set`.
The file is plain text; do not put a password in it.

**The help.** `configforge help`, `--help` or `-h` alone prints it on
stdout and exits 0; no argument prints it on stderr and exits 2.
`configforge --version` alone prints `ConfigForge <version>`.

**Exit codes.** The program's own, when it ran. 2 when the front door
refused the command line, when there is no such program (`'x' is not a
configforge command`), when it could not be started (`cannot run`), or
on out of memory. 127 and 126, which shells use for these, are not used:
Doctor and the other tools answer 2 to unusable input, so a CI step that
runs `configforge doctor lint` has one meaning for "it did not run". For
the same reason a program whose standard output did not take what it printed
(a full disk) says `cannot write to standard output` or names what it was
writing, and exits 2 whatever it found, and standard input that cannot be
read is unusable input, not an empty document.

**Where the programs are.** In a build tree every tool is in
`tools/bin/` (below `Debug/` or `Release/` for a multi-config generator);
in an install, in `bin/`. `cmake --install` installs the front door and the
tools in one directory, and the release archives carry them there. An
installed shared build finds `libconfigforge` by its run path
(`$ORIGIN/../lib`, `@loader_path/../lib` on macOS); on Windows the DLL is
in `bin/` beside them. The vcpkg, Conan and Python builds install no
tools.

**Windows.** Everything is UTF-16: the program's path is found with
`GetModuleFileNameW`, the arguments are read by `CommandLineToArgvW` and
written again by the rule it reads back, so an argument outside the code
page, with spaces, quotes or a trailing backslash, reaches the program
whole. Ctrl+C is the program's to answer: the front door waits and returns
the program's exit code.

**Where there are no processes.** WASI and `CF_PLATFORM=none` have no
`exec`: the front door is not built there (CMake says so).

## Which of them a build has

The programs are apart from the library: they show what it can do, and no
program of yours needs them. `CF_TOOLS` chooses them (D-344):

```sh
cmake -B build -DCF_TOOLS=codec,query   # these two
cmake -B build -DCF_TOOLS=none          # the library alone
```

The names are `codec`, `diff`, `doctor`, `gen`, `query` and `jq`. `all` is every
one but `jq`, which needs libjq. One that is named and cannot be built stops the
configuring and says what it needs. Without the option the repository built by
itself has those that its parts allow, and a project that takes ConfigForge in
with `add_subdirectory` has none.

## The tools

| Program | What it does | Page |
| --- | --- | --- |
| `configforge-diff` | Compares two documents by value. | [below](#configforge-diff) |
| `configforge-doctor` | Reads provenance reports: `explain`, `dump`, `lint`, `diff`, `history`, `blame`, `import-*`. | [Doctor](Doctor.md) |
| `configforge-codec` | The serialization library's own program: `formats`, `detect`, `check`, `dump`, `textconv`, `convert`, `format` and `recode`, on documents and never on a configuration. | [below](#configforge-codec) |
| `configforge-query` | One SQL statement over documents and SQLite tables, read or, for a document, `UPDATE`d. Selected by `CF_BUILD_QUERY`. | [below](#configforge-query) |
| `configforge-gen` | The contract's own program: `configforge gen --schema` writes a JSON Schema contract as C, `configforge gen check` holds files to it, `configforge gen schema --from` drafts one from a sample file, `configforge gen hover` writes it again with a report's origins in its hover text. | [below](#configforge-gen) |

## configforge diff

```text
configforge diff [--as-left FORMAT] [--as-right FORMAT] [--schema SCHEMA] [--] LEFT RIGHT
configforge diff --all [--as FORMAT] [--schema SCHEMA] [--] FILE...
```

Compare two files containing nested mappings of scalars and arrays. Arrays
can contain scalars, tables, or scalar arrays.
Each side uses its file extension, then its content, to select a reader. To name
a format explicitly, place its option before the paths. Use `--`
before paths beginning with a dash. Both paths name files, even `-`.

Keys can include dots, quotes and the empty string. Where a reader
accepts duplicate keys, a name met again is the same member, as for
[`convert`](#converting-between-formats): a table reopened is one table,
and anything else is replaced by the later one, with all that was under
it. Comparison preserves the
reader's scalar types, so the JSON string `"1"` differs from the number
`1`. Empty mappings are supported, and an empty nested table equals a
missing one. A scalar is named by its whole path, so `{"a.b":1}` and
`{"a":{"b":1}}` differ.

A named array of scalars is compared in order and reported once at its
whole path. For example, swapping the items in `{"peers":["a","b"]}`
prints `changed` for `$["peers"]`. An empty array counts as a value, so
adding one produces an `added` line.

An array whose elements are all tables is compared by element: each
member of element 3 of `hosts` is named by its own path, `$["hosts"][3]["name"]`,
and the index is a segment printed without quotes, sorted by number before
any name. Elements are numbered from 0 in the order the reader delivers them,
so reordering elements shows as changes. The array itself is one entry, so
removing it prints `removed` for `$["hosts"]` and for each member; adding
an element prints only its members. An empty element has no members, so
`[{}]` equals `[{}, {}]`. An element may hold scalar arrays and tables.

An array whose elements are all arrays is compared by element. For example,
`$["m"][1]` names the second inner array of `m`. Each inner array, including
an empty one, is one value and produces one line when changed, added or removed.
Adding or removing the outer array also produces a line for its own path.

An inner array can hold only scalars. An array of tables or arrays inside
an element of an array of tables is refused. Arrays that mix scalars,
tables or arrays, and root arrays, are also refused. A name that holds an
array of tables or arrays can be defined only once in the same table.

Each output line gives `added`, `removed` or `changed`, a tab and a path
such as `$["port"]` or `$["db"]["port"]`. Paths appear in order, segment
by segment, each in unsigned byte order. Double quotes
and backslashes are backslash-escaped. Bytes outside printable ASCII
appear as `\xhh` in lowercase hex. Key names are visible. Scalar values
and digests never appear in either stream.

With `--schema S` (a JSON Schema, once, before the paths; D-114) the tool
reads the contract as `configforge gen check` does, and compares a key whose
definition has a unit (`x-unit`: `duration` or `size`) by its value in the
unit, so `"30s"`, `"30000ms"` and `30000` are equal. The keys looked at are
those whose path is all names with no `.` in any of them (nothing inside an
array of tables or of arrays); a scalar or an array of scalars is read, each
element alike. A text that does not parse stays text and so differs from every
number, and types are otherwise as the readers delivered them: the contract
does not make `"8080"` equal `8080`. A contract that cannot be read is
`diff: schema refused: ...` and exit 2, before any file is read. Without
`--schema` nothing changes, and the output has no new field.

With `--schema` a line also ends with a third tab-separated field, only when
one applies: `out-of-range` when the new value of an added or changed key is not
one the definition permits (a number outside its range, a text that is not an
allowed spelling or has the wrong length; a unit key's text is converted first;
in a list, any element), and `secret` when the key is sensitive (`writeOnly`),
whatever the kind of change; both are joined by a comma, in that order (D-115):

```text
changed	$["db"]["port"]	out-of-range
added	$["db"]["password"]	secret
changed	$["pin"]	out-of-range,secret
```

A key the contract does not define, and a value of another type than the
definition's, has no field. No value, bound or digest is printed, and the exit
status is unchanged.

Exit 0 means equal (empty output), 1 means changes, and 2 means a usage,
input or output error. An input error identifies only the side that
failed and leaves stdout empty. One input's comparison is allowed 1 MiB of
memory and 64 bytes for each byte of it (D-82's bound); an input that needs
more, which takes a binary format's one-byte containers, is refused saying
so. Use `configforge diff --help` for usage.

### Many files

`configforge diff --all FILE...` takes 2 to 1024 files of any formats (`--all`
is the first option; `--as FORMAT`, once, names one format for every file;
`--schema SCHEMA`, once, a contract; `--as-left` and `--as-right` are usage
errors with it). Values are
compared as `diff` compares two. For each path the files do not all agree on,
one line `drift`, a tab, the path as above, then one tab-separated field a
group of agreeing files, smallest group first (ties by the group's first
file). A group is the 1-based positions of its files joined by `,`, and a
group of files without the key starts with `-`. A path every file agrees on
prints nothing, and no value or file name is printed (D-117):

```text
drift	$["log"]["level"]	3	1,2,4,5
drift	$["feature"]["flag"]	-5	1,2,3,4
```

With `--schema` the contract is read first (a refusal prints `diff: schema
refused: <message>` and exits 2 before any file is read), values agree as
the definition compares them (`60s` and `1m` on a key with a unit), and a
line may end with two more fields, in this order: `out-of-range=` and the
positions of the files whose value fails the range, allowed-value or length
check (a missing key is never listed), and `secret` when the key is
sensitive. A group field starts with a digit or `-`, a flag field with a
letter. An agreed key produces no drift, even if all its values are out of
range. Use `gen check` for full validation, including types. Drift records
on stdout contain no values, bounds or input filenames (D-247):

```text
drift	$["port"]	3	1,2,4,5	out-of-range=3
drift	$["pin"]	1	2	3	4	5	out-of-range=2	secret
```

Exit 0 means no path differs (empty output), 1 means one does, 2 means a
usage or input error; a refused file is `diff: input K refused`, K its
position. Every file is held in memory.

### Git difftool for JSON

Use this recipe for modified regular files containing JSON mappings of
scalars and scalar arrays. With `configforge` on `PATH`, run
`git config --local --edit` and add this stanza to the repository's local Git config.

```gitconfig
[difftool "configforge-json"]
  cmd = "configforge diff --as-left json --as-right json -- \"$LOCAL\" \"$REMOTE\"; rc=$?; test \"$rc\" -eq 1 || exit \"$rc\""
```

Select the tool for this invocation and pass the path of the file you
want to review. `--diff-filter=M` selects modifications.

```sh
git difftool --no-prompt --trust-exit-code --tool=configforge-json --diff-filter=M -- "app settings.json"
```

The recipe quotes both paths and explicitly selects JSON because Git
can supply temporary filenames. It maps the comparison's change status
of 1 to success and passes through other statuses. Git exits nonzero
on a tool error.

Changing just the value of `port` prints its key.

```text
changed	$["port"]
```

Changing `{"port":8000,"tag":"app"}` to `{"tag":"app","port":8000}`
only reorders keys and gives empty output.
See the [Git difftool manual](https://git-scm.com/docs/git-difftool).

### Git textconv for configuration

`git diff`, `git log -p` and `git show` can print a configuration file
by value, one line a key, in every format the library reads: a Git
`textconv` driver runs a program on each version of a file and diffs what
it prints. With `configforge` on `PATH`, add this stanza to the
repository's local Git config (`git config --local --edit`, or
`git config --local diff.configforge.textconv "configforge codec textconv"`).

```gitconfig
[diff "configforge"]
  textconv = configforge codec textconv
```

Then say which files use it, in `.gitattributes`, which is committed:

```gitattributes
*.json diff=configforge
*.json5 diff=configforge
*.jsonc diff=configforge
*.yaml diff=configforge
*.yml diff=configforge
*.toml diff=configforge
*.ini diff=configforge
*.properties diff=configforge
*.cbor diff=configforge
```

`*.conf`, `*.cfg` and `*.xml` are left out on purpose: the library reads
`.conf` and `.cfg` as INI, but most such files are another program's
syntax, and `.xml` is rarely configuration. A line for one path opts it in
(`etc/app.conf diff=configforge`), and `-diff` on a path turns the driver
off for it. The stanza is local config, so a fresh clone needs it once.

Re-indenting `app.json` or adding a comment to a YAML file now shows
nothing, and changing the port shows two lines:

```text
-port	int	8123
+port	int	9123
```

The text is [`configforge codec textconv`](#configforge-codec): one line a
key, in the file's order and not sorted, so keys that only moved show as
moved lines, as in any diff. A path joins names with dots, so `{"a.b":1}`
and `{"a":{"b":1}}` read alike: the text is for reading in a diff, not for
parsing back. A plain YAML scalar is untyped text and is shown as
`(textual)`, a quoted one is not, so adding quotes shows as a change. For a comparison that ignores order, use the difftool above.

**Values are shown, as the file holds them.** Nothing is redacted or
digested: a changed value has to show, and `git diff` without the driver
prints the same values from the same blobs. Read the plain diff with
`git diff --no-textconv`. To review a change without seeing values, use
the difftool recipe above, which lists keys only. Redaction that knows a
contract is not built yet.

A file the readers refuse (a syntax error in the new version, a merge
conflict, a name no format claims) is printed as it is, so `git diff`
shows the plain text diff and does not fail; the reason is one line on
standard error. Leave `diff.configforge.cachetextconv` unset: Git's cache
is keyed by the file's blob and not by this program's version, so a later
fix to the output would be shown stale from the cache.

## configforge codec

The serialization library's own program (`configforge-codec`), linked to
`configforge_serialize` and to nothing else: it reads documents, in every
format the build has, and never a configuration - no contract, no key
space, no layers. A document read wrong is a value explained wrong; which
format a file is, and whether it is one at all, are questions about bytes,
and this program answers them with the reader's own answer. It is built
wherever tools are, with no option of its own.

```text
configforge codec formats [--format text|markdown]
                               the built-in codecs and their kind
configforge codec detect <file> [--no-unpack]
                               the format of a file, and how it was told
configforge codec check <file>... [--as <format>] [--no-unpack] [--jobs <n>] [--missing error|warn|ignore] [--max-depth <n>]
                               whether each file is well formed
configforge codec dump <file> [--as <format>] [--no-unpack]
                               every value and table, with its place
configforge codec textconv <file> [--as <format>]
                               one line a key, for Git's textconv driver
configforge codec convert <file> --to <format> [--as <format>] [--out <file>] [--strict] [--compact] [--compress gzip|zstd] [--rows <key>] [--dialect sqlite|postgres|duckdb] [--shape records|nodes] [--table <name>] [--copy] [--key <table>=<column>]... [--ref <table>.<column>=<table>.<column>]...
                               the document in another format, and what it cannot hold
configforge codec format <file> [--as <format>] [--out <file>] [--strict] [--compact] [--compress gzip|zstd]
                               the document rewritten in its own format
configforge codec format <file> --keep-comments [--as json|json5|toml|yaml] [--write | --out <file>]
                               its white space set right, and every other byte as it was
configforge codec get <file> <key> [--as <format>]
                               the value of one key
configforge codec set <file> <key> <value> [--type text|int|real|bool|null] [--as <format>] [--out <file>]
                               the file with that value and every other byte as it was
configforge codec unset <file> <key> [--as <format>] [--out <file>]
                               the file without that key
configforge codec uncomment <file> [--as <format>] [--out <file>]
                               the file without its comments
configforge codec repair <file> [--as json|yaml] [--truncated] [--write | --out <file>]
                               a document that does not read, mended where the fault has one meaning
configforge combine <file> <file>... [--out <file>] [--to <format>] [--on-conflict error|first|last] [--missing error|warn|ignore] [--overwrite] [--dry-run]
                               documents merged into one by their values
configforge split <file> --part </path>=<file> [--to <format>]... [--rest <file> [--to <format>]] [--as <format>] [--overwrite] [--dry-run]
                               a document taken apart into files, and nothing of it lost
configforge patch <file> [--set </path>=<value>] [--set-text </path>=<text>] [--set-json </path>=<json>] [--remove </path>] [--move </path>=</path>]... [--out <file> | --in-place] [--to <format>] [--as <format>] [--overwrite] [--dry-run]
                               the document with these changes, made in their order: all of them, or none
configforge select <file> --keep </path>... [--out <file>] [--to <format>] [--as <format>] [--overwrite] [--dry-run]
                               the values at these paths and no other
configforge redact <file> [--mask </path>[=<text>]] [--remove </path>]... [--out <file>] [--to <format>] [--as <format>] [--overwrite] [--dry-run]
                               a copy to give away: values that are named made REDACTED or taken out
combine, split, patch, select, redact and codec convert take, too, [--decode </path>=<format>]... [--promote </path>=<format>]... [--embedded-depth <n>|auto]
                               the text at this path is a document: paths go into it, and it is a text again, or a table with --promote
split, patch, select, redact and codec check, dump, textconv, convert and get take, too, [--schema <file> --message <name> --as protobuf|thrift-binary|thrift-compact|flatbuffers|capnp|capnp-packed [--unknown refuse|skip] [--extensions]]
                               the document is one of a compiled schema
configforge codec recode <file> --from <encoding> [--out <file>]
                               the file's bytes in UTF-8, nothing else changed
configforge codec recode <file> --check
                               whether the file is UTF-8, and if not what it may be
configforge codec train <file>... --out <file> [--size <bytes>]
                               a zstd dictionary from files of one kind
configforge codec --version
```

Exit codes: 0 done (`check`: every file is well formed), 1 a file is not,
or its format cannot be told; 2 unusable input. Anything else is the usage
on stderr, exit 2.

When `check`, `dump` or `recode` refuses a file, a second line follows the
message on standard error, so that a person or a script filters by the reason
and not by the words of a message: `  reason: depth (warning, CWE-674)` (the
reason's name, its severity, and its weakness when it defends one). It is
printed whenever the refusal has a reason, and standard output is unchanged.

**Depth.** `--max-depth <n>` takes 1 to 1024 (2.15, D-331): a number below the build's
`CF_MAX_DEPTH` refuses earlier, one above it reads that deep. `check`, `dump`,
`textconv`, `format` and `convert` take it; `--max-write-depth <n>` of `format` and
`convert` is the same number when not given. A file whose format is told by its content
alone is detected at the build's depth: name a deeper one with `--as`.

**Many files.** `check --jobs <n>` reads its files on `n` threads, 64 at most, and 0
for as many as serve: the processors there are, and 32 for many small files, which are
mostly a wait for the disk; without the option it is one (D-323). The
output and the exit code are the same whatever `n` is, in the order of the
files. On 4 cores it is 3.8 times as fast, over 1000 small files as over 40 of 10
MiB, and as many files as threads are in memory at once. With fewer files than
threads, a JSON Lines file of 4 MiB or more is itself shared out (D-336): 256 MiB
take 0.23 s in place of 0.53 on 4 cores. Standard input,
compressed files and a run with `--schema` stay on one thread.

**Files that are not there.** `check` and `combine` take `--missing <how>` (D-332):
`error`, the default, fails with 2; `warn` leaves the file out and says so on standard
error; `ignore` leaves it out. A file that is there and cannot be read is an error
always, and so is a run in which none of the files is there.

**Compressed files.** In a build with `CF_WITH_COMPRESS`, `detect`, `check` and
`dump` unpack a gzip, zstd, xz or lz4 file first, as a configuration's sources do
(D-200): the method is told by the extension, then by the first bytes, the
format by the name without that extension, and one layer is taken. `detect`
then says `gzip, then toml (extension)`, and `dump` names the place in
`app.toml.gz (gzip)`. A file past the bounds, or damaged, is exit 1 with its
reason; a method this build left out is exit 2 and names its option.
`--no-unpack` refuses a compressed file, exit 1. `textconv` and `recode` take
the bytes as they are.

`convert` and `format` read a compressed file too, and write one with
`--compress gzip|zstd`, or when `--out` has the method's extension, which they
say on stderr (`packing as gzip by the extension`). There is no default
method: gzip is what every tool opens, zstd is smaller and faster where the
reader knows it. The same document, method and compression library make the
same bytes (D-201). An `--out` named `.xz` or `.lz4` is refused, exit 2: those
two are read and not written (D-203). A build without `CF_WITH_COMPRESS`
refuses an `--out` named for any of the four, exit 2.

**formats.** Every built-in codec: its name, its extensions and what kind
of format it is (text or binary, self-describing or schema-bound, typed,
arrays, read and written). `--format markdown` is the table in
docs/Formats.md, which a test holds the page to. It was `doctor formats`
until 1.7.x.

**detect.** `<name> (<how>)` and a newline, `how` being `extension` when
the file's name told the format and `content` when its bytes did
(`cf_codec_detect`, D-73). A file whose bytes no format reads, or that two
loose formats read differently, is exit 1 (`cannot tell the format of
<file>; name it with --as`): the bytes are the answer, not the command
line.

**check.** Each file is read by its format and decoded into a sink that
keeps nothing. It prints `<file>: ok`, or `<file>: ` and the reader's
message, one line each; the exit code is the worst. `--as <format>` names
the format for every file instead of detecting it; a format this build
left out says which option to turn on, and one no codec is called is exit
2. `-` is standard input. A TLV codec is not reachable: it needs a layout.

**dump.** One line for each event of the document, fields separated by a
tab, printed as the reader gives them - nothing is kept, so a large
document costs its own bytes and the path. A table or array opened is `-`,
its path (`.` for the document itself) and `table` or `array`. A value is
its place, its path, its type and its text, and ` (textual)` after the
text when the reader said the value was untyped text. The place is the one
`explain()` would name - `app.toml:3:5` for text, `app.cbor, byte 12` for
CBOR - so what the dump shows is what a report will say; a reader that
gives none is `-`. The path is the names joined by `.`, an array's members
by their index from 0; one too long for its buffer ends in `...`. A text
is quoted, with `\`, `"` and every byte below 0x20 or 0x7f written as
`\\`, `\"`, `\n`, `\r`, `\t` or `\xNN`, so nothing a file holds starts a
line of its own in a CI log. Exit 0 dumped; 1 the format cannot be told,
or the reader refused the bytes (its message on stderr, after what was
printed); 2 unusable input. A TLV codec is not reachable (no layout), and
the image (`cf_image`) is ConfigForge's own format, read by
`libconfigforge` and not by this program.

```text
$ configforge codec dump app.json
-       .       table
-       s       table
app.json:1:13   s.p     int     8080
-       t       array
app.json:1:26   t.0     text    "x"
app.json:1:43   u       null    null
```

**textconv.** The same lines without the place column and without the `-`
that stands in for one, in the file's order: `s.p`, a tab, `int`, a tab,
`8080`. It is the program of Git's `textconv` driver
([above](#git-textconv-for-configuration)), which wants one file in, text
out, and never a failure. The file is read twice, the first time with the
output held back, so a refusal in the middle prints nothing of the lines
before it. A file the reader refuses, or whose format cannot be told, is
written to standard output byte for byte, with the reason on standard
error, and the exit is 0. Standard output is binary on Windows, so no line
ending is changed. Exit 0 printed; 2 unusable input (the file cannot be
read, `--as` names no format) or the usage; 3 a bug. It never exits 1.

### By a schema

A Protocol Buffers, Thrift, FlatBuffers or Cap'n Proto document does not name
its values, so the commands that only read one take the schema its compiler
writes, the name of the message, struct or table that the document is, and the
format, which is never guessed (D-275):

```sh
protoc --include_imports --descriptor_set_out=settings.pb settings.proto
configforge codec dump app.binpb --schema settings.pb --message acme.Settings --as protobuf

thrift --gen json:merge settings.thrift
configforge codec check app.bin --schema gen-json/settings.json --message Settings --as thrift-compact

flatc --binary --schema settings.fbs
configforge codec get app.fb host --schema settings.bfbs --message acme.Settings --as flatbuffers

capnp compile -o- settings.capnp > settings.bin
configforge codec convert app.capnp --to json --schema settings.bin --message Settings --as capnp
```

`convert` writes all four too (D-339). `--schema` and `--message` are
then the target's, and the input is any other format, or the same one:

`convert app.yaml --to avro` needs no schema: it is made of the document (D-340). There
`--schema` is the input's.

```sh
configforge codec convert app.yaml --to protobuf --schema settings.pb --message acme.Settings --out app.binpb
```

What the schema does not have, or has as another type, is refused with its path,
exit 1, and no file is left.

`thrift-binary` and `capnp-packed` are the other form of their format. A field
that the schema does not have is refused by its number; `--unknown skip` passes
over it, for a document of a newer writer. `--extensions`, with `--as protobuf`,
reads what the schema's `extend` declares, under `[package.name]`. `check` reads all its files by the
one schema. The document may be standard input or compressed, the schema is a
file as its compiler wrote it.

Without `--message` and a format (`--as`, or `--to` of `convert`) the option is the usage, exit 2. A schema that
is not one, a message that it does not have and a format this build left out
are exit 2 with the library's message; a document that does not fit the schema
is exit 1. `convert` alone writes them, so `patch`, `select`, `redact` and
`split` need another target: `--to`, or an `--out` with its extension.

### Converting between formats

`configforge codec convert app.ini --to toml --out app.toml` reads a
document through its codec and writes it through another's encoder, as the
codecs' events: nesting and arrays kept, no key space and no contract on
the way (D-94). `--as` names the input's format, as for `dump`; without
`--out` the output is standard output, binary on Windows too, so a CBOR
file piped on is its bytes. `format` is `convert` into the document's own
format.

What the target cannot hold is read from one table, `cf_format_holds` and
`cf_format_limits` (D-109), and `configforge codec pairs` prints it: what
each format holds and what each pair loses, as the section of
`docs/Formats.md` that a test holds to it. A finding names a null, an
array, an array of tables or of arrays, an empty array or table, a name
that is empty or that the target would write unquoted, a path too long,
nesting too deep, a text with a line break or a NUL byte; it is on stderr,
with its path, and is left out; nothing is dropped quietly. `--strict` makes any finding exit 1
and writes nothing. `--compact` writes the shortest text the target's grammar allows
(one line for JSON, JSON5 and YAML; no spaces round `=` for TOML and INI), and exits 2 for a
target without a compact form (CBOR; D-243):

```text
$ configforge codec convert n.json --to toml
codec convert: a: a null, which toml cannot hold; left out
$ configforge codec convert et.json --to toml
codec convert: e: an empty table, which toml cannot hold; left out
```

Two notes are said once and are not findings, since they are about the
formats and not the file, and a `--strict` that failed on them would fail
every conversion out of TOML: that the source's format can hold comments,
which no reader keeps, and that an untyped source's values are written to
a typed target as text (INI's `port = 8080` is the JSON string `"8080"`).
A target with no types written values that were numbers, booleans or
nulls as their text is a finding, since a type was lost, and so is a target
that writes an integer past 64 bits as the nearest real number. Between text
formats a number of more digits than a double holds keeps them all. A `${` is
written as it was read, neither expanded nor doubled: a document is
converted, not a configuration. A name met again in a table is the same
member: a table reopened is one table, and anything else is replaced by
the later one. Comments are lost. Exit 0 converted; 1 `--strict` and a
finding, or a format that cannot be told; 2 unusable input; 3 an encoder
refused what the check let through (a bug).

The file `--out` names is written whole or not at all (D-127): a run that
fails leaves what was there, so a file may be formatted onto itself. A
symbolic link stays a link and the file it names is replaced (on Windows it
is written in place). What is not a regular file (a device, a FIFO,
`/dev/stdout`) is written through, and nothing is removed. This holds for
`--out` of `convert`, `format`, `recode`, `configforge gen`, `gen schema`
and `gen hover`.

A document written in its own format keeps what stood without quotes so:
YAML's `true` and TOML's date come out as they were, and a `"true"` in quotes
stays in quotes. `configforge convert` is the same command as
`configforge codec convert`.

A CSV, TSV or JSON Lines file is one list of records, which has no name in it:
the document it is read as has them under `rows`, and that is the list one is
written from. `--rows <key>` names another on the side that is none of the
three. What stands beside the list is left out by name. A record of JSON Lines
holds what a JSON object does; from one of CSV or TSV a list, a table and a null
are left out by name:

```console
$ configforge convert services.csv --to toml --rows services
codec convert: note: csv carries no types, so its values are written to toml as text
services = [{ name = "web", port = "80" }, { name = "db" }]
```

#### To a script of SQL

`--to sql` writes each list of tables of the document as a table, and what is
nested in a record as columns or as a table of its own (D-316). Of

```json
{"orders": [{"no": "A1", "ship": {"city": "Ankara"}, "items": [{"sku": "x", "n": 2}, {"sku": "y", "n": 1}]}]}
```

`configforge convert orders.json --to sql --key orders=no` makes

```sql
CREATE TABLE "orders" ("_pos" BIGINT NOT NULL, "no" TEXT NOT NULL PRIMARY KEY, "ship.city" TEXT);
CREATE TABLE "orders.items" ("_id" INTEGER PRIMARY KEY, "_parent" TEXT NOT NULL REFERENCES "orders" ("no"), "_pos" BIGINT NOT NULL, "sku" TEXT, "n" BIGINT, UNIQUE ("_parent", "_pos"));
```

and their rows. A table in a record is columns named by their path, a list is a
table whose `_parent` is the key of the row that holds it, a list of scalars has
its one column `value`, and `_pos` is the place in the list. `--key` names a
record's own key, an integer or a text that every record has and no two share;
without one `_id` is made. `--ref` makes a foreign key of a value that names
another list's record, and every such value has to be there; nothing is guessed
from a name. `--table` names the table when the document has one list, as a CSV
file has, whose table is else called as the file.

A column has one type, which all its values have. What the tables could not give
back is exit 1, with its path, and `--shape nodes` holds it: a member that is no
list of tables, a column of two types (integers and reals too), a null where
other records have no such member, an empty table, a list in a list, a number
past 64 bits, two names that differ in case alone (in SQLite and DuckDB) and a -0.0 (in
SQLite). The order of a record's members is not kept.

`--dialect duckdb` writes a script that DuckDB runs (D-324). DuckDB cannot add a
foreign key to a table that is there, so what `--ref` named is held in the
document and is not in the script, which a note says. The way back is DuckDB's
own: `COPY (SELECT ...) TO 'out.csv'`, which `convert` reads.

`--copy`, with `--dialect postgres`, writes the rows as `COPY ... FROM stdin` in
place of `INSERT`, which the server reads several times as fast. `psql` reads
such a script; most drivers do not.

`--to sql --shape nodes` writes a script that makes one table of the
document's nodes, and nothing of a document is lost in it (D-315):

```console
$ printf '{"port": 80, "tags": ["a"]}' | configforge convert - --as json --to sql --shape nodes --table app
BEGIN;
...
CREATE TABLE "app" ("seq" INTEGER PRIMARY KEY, "path" TEXT NOT NULL, "type" TEXT NOT NULL, "value");
INSERT INTO "app" VALUES
(0,'','table',NULL),
(1,'port','int',80),
(2,'tags','array',NULL),
(3,'tags[0]','string','a');
COMMIT;
```

`path` and `type` are those of [`configforge query`](#configforge-query)'s
node view, but a type is what this command reads: INI's `port = 8080` is a
text. The table has the file's stem for its name, or `--table`. `--dialect` is
`sqlite`, the default, whose `value` has each scalar in its own type, or
`postgres` or `duckdb`, whose `value` is text. A boolean is 1 or 0, and an integer past 64
bits, or a number of more digits than a double has, is its digits as text. The
tables `_configforge` and `_configforge_columns` say what the script made.

The whole script is one transaction, and a table that is there already stops
it with nothing written. The `sqlite3` program goes on behind an error, so in the
`sqlite` dialect the script counts its tables, in the temporary table
`_configforge_made`, and undoes all of it at the end when one was not made; the
errors after the first come from that. Nothing is written to a database: the script is a text, to be read and
then run. A NaN, or a text with a NUL byte, is exit 1 with its path. In the
`sqlite` dialect a number that an older SQLite would read a last place wrong
(up to 3.45 at the least, some three in 10,000) is written as an exact
quotient with the number beside it, and a carriage return, which the `sqlite3`
program drops at the end of a line, through `replace`.

### Combining and splitting documents

`configforge combine` merges documents of any formats into one, and
`configforge split` takes one apart into files (D-257). Both go by the values,
as `convert` does, so comments are not kept (a note says so).

```text
$ configforge combine base.toml site.yaml local.json --out app.toml
combine: embedded depth: N=0 (outer document only)
/server/port: base.toml:4 an integer, local.json:3 an integer
combine: 1 conflict(s); nothing written; --on-conflict first or last takes one
$ configforge combine base.toml local.json --out app.toml --on-conflict last
$ configforge split app.toml --part /server=server.yaml --part /log=log.json --rest rest.toml
```

* **Combine.** Tables are merged member by member, in the order of the files;
  a name stands where it first came. Two values that are equal and of one type
  are one. An array is one value: equal or not, in its order. Anything else at
  the same path is a conflict: `--on-conflict error`, the default, names every
  one with both places and writes nothing (exit 1); `first` keeps what an
  earlier file has and `last` takes what a later one has. A format without
  types (INI, YAML by D-39) gives texts, so its `80` conflicts with JSON's.
* **Split.** `--part /path=file` names a value by its path, a JSON pointer:
  `/server/port`, with `~1` for a slash in a name and `~0` for a tilde. A path
  goes through tables only; an array is taken whole. The part is written with
  the tables it is in, so `combine` of all the files is the document again.
  What no part takes needs `--rest`, or nothing is written (exit 1).
* **The format** of an output is `--to`, which for `split` belongs to the
  `--part` or `--rest` before it, else the extension's; a part whose file has
  no extension takes the document's own. `.gz` and `.zst` pack as `convert`
  does.
* **Nothing is written before all of it can be**: what a format cannot hold is
  a finding with its path, and refuses the output. A file that is there needs
  `--overwrite`. `split` refuses two outputs that are one file, and an output
  that is the document. When a later output of `split` cannot be written, the
  earlier ones are taken back; a crash between two of them can still leave
  some, since no file system replaces several files at once.
* **`--dry-run`** checks the same and prints what would be written, where and
  as what. No message and no preview shows a value, only paths, places and
  kinds. A text that itself holds a document is a text, unless you name it
  ([below](#a-document-in-a-text)): that is what the `embedded depth` line says.

Exit 0 done; 1 a conflict, a rest without `--rest`, a value the output cannot
hold or a document refused; 2 unusable input or options; 3 a bug.

### A list of changes

`configforge patch` makes several changes to one document, in the order they are
given, and writes it when all of them could be made (D-260).

```text
$ configforge patch app.json --set /server/port=8443 --move /server/tls=/tls --remove /debug --in-place --dry-run
patch: embedded depth: N=0 (outer document only)
set /server/port: an integer in the place of an integer
move /server/tls to /tls: a table
remove /debug: a boolean
3 operation(s), as json to app.json; nothing written
```

* `--set /path=value` gives the type `codec set` gives: text where a text is,
  else what the value reads as (`80`, `1.5`, `true`, `null`), and always text in
  a format without types. An integer past 64 bits is refused. `--set-text` gives a text, `--set-json` any JSON value,
  an array or a table too. Tables on the way that are not there are made.
* `--remove /path` takes a value or a whole table out; one that is not there is
  an error. `--move /from=/to` takes it elsewhere, where nothing may be.
* The paths are `split`'s. The first `=` ends one.
* The output is standard output, `--out <file>` or, with `--in-place`, the
  document itself, replaced whole. `--to` writes another format.
* An operation that cannot be made is named by its number and its path, and
  nothing is written (exit 2); nor is it when the format cannot hold the result
  (exit 1). A table that `--remove` or `--move` took the last value from is left
  out, and named, where the format has no empty one (INI).

Comments are not kept. To change one value and keep them, use `codec set`
([below](#editing-a-document)).

### Only some values, and a copy to give away

`configforge select` writes the values you name, in the tables they are in, and
no other. `configforge redact` writes a copy with the values you name masked or
taken out (D-267).

```text
$ configforge select shared.yaml --keep /billing --keep /log/level --out billing.json
$ configforge redact app.toml --mask /db/password --mask /tokens --remove /internal --out report.toml
```

* `--mask /path` puts `REDACTED` in the place of every value under the path,
  numbers too, and keeps the names; `--mask /path=text` puts another text.
* A path that is not there is an error, and nothing is written. Neither command
  writes over the document it reads. One that cannot be read is named with the
  line, and not with what the reader found there, which could be the secret:
  `codec check` says it.
* `redact` changes what you name and nothing else. The same secret at another
  path, or inside a text such as a connection string, is still there: look at the
  copy before you send it.

### A document in a text

Some documents hold others as texts; a Kubernetes ConfigMap is one. `--decode
/path=format` says that the text at a path is a document, and paths then go into
it (D-268):

```text
$ configforge patch map.yaml --decode /data/app.json=json --set /data/app.json/server/port=9090 --in-place
patch: embedded depth: N=1 (each text opened is read once more; at most 1024, and 64 MiB of them)
patch: 1 embedded document(s) opened, 1 deep
```

* No text is opened that you do not name, and none is looked at.
* An opened document is written back as a text in its own format. One in which
  nothing changed is the text it was, with its comments; one that was a single
  line stays one, in JSON. One that is written anew loses its comments, and a
  line says so; `select` and `redact` write each anew. `--promote /path=format` leaves it a table of the
  document instead: `configforge convert map.yaml --to toml --promote
  /data/app.json=json`.
* `combine`, `split`, `patch`, `select`, `redact` and `convert` take the options.
  `combine` then merges what is in the texts, and `split` can take a table out
  of one; `combine` of the files with the same `--decode` is the whole again.
* A document in an opened document needs `--embedded-depth 2`, or `auto`, and a
  `--decode` of its own. The most is 16.

### Editing a document

`configforge codec set app.toml server.port 9090` changes one value in the
file's own bytes: every comment, blank line, quote style and line ending
around it stays as it was. `get` prints a value and a line break, `unset`
removes a key, and `uncomment` cuts every comment out for a reader that
refuses them. JSON, JSON5, TOML, YAML, INI, `.properties`, CBOR and
MessagePack are edited so.

```text
$ configforge codec get app.toml server.port
8080
$ configforge codec set app.toml server.port 9090
$ configforge codec unset app.toml server.debug
```

* A key is the names joined by `.`; an array's element is its index
  (`ports.0`), or written as `configforge query` prints it (`ports[0]`, and a name
  in quotes). A key that is not there is added at the end of its table, and a
  missing table is made.
* The value's type is text where a text was, or in a format without types; else
  what it reads as: `true`, `false`, `null`, a number, or text. `--type` says
  another. After `--` nothing is an option, for a value that starts with `--`.
* The file is replaced whole or not at all (D-127). `--out` writes elsewhere,
  and `--out -` to standard output; `-` as the file is standard input and needs
  `--out`. A compressed file is packed again by its own method, and one that
  can only be read is refused.
* Before anything is written, the new document is read back and held against
  the old one: the change is there and nothing else differs.

What cannot be done is refused with its reason, exit 1, and the file is not
touched: an array made longer or shorter, a table or array as the value, a key
the document has twice, a value the format cannot hold (D-130). Exit 0 done; 1
refused, or `get` of a key that is not there; 2 unusable input; 3 the check
refused what the editor wrote (a bug; nothing is written).

### Mending a broken document

`configforge codec repair` takes a JSON or YAML document that its reader
refuses, mends what has one meaning, and shows the result. Each change is a
line on standard error with its place in the file as it was; the file changes
only with `--write`.

```text
$ cat app.json
{
  "host": "localhost"
  "debug": True
}
$ configforge codec repair app.json
codec repair: app.json:2:22: a comma put between this value and the next line
codec repair: app.json:3:12: 'True' made 'true'
{
  "host": "localhost",
  "debug": true
}
```

| Mended | Refused, with its place |
| ------ | ----------------------- |
| a comma missing between two lines | two values on one line with nothing between: `[12 34]` may be one number |
| Python's `True`, `False` and `None` | any other word, `NaN` among them |
| curly quotes around a text | curly quotes with another quote inside |
| a fence of Markdown around the document | anything else before or after the document |
| YAML: tabs that indent | tabs that are read in two ways, by how wide a tab is |
| with `--truncated`: what was open where the document was cut off is closed | a cut inside a text or a number, or after a key |

* The result is read by the strict reader before it is shown. A document that is
  right comes back byte for byte.
* A comma too many, comments, single quotes and keys without quotes are JSON5:
  `configforge convert broken.json --as json5 --to json`. The command says so when
  that is all.
* `--truncated` closes the document; what is missing stays missing.
* Exit codes: 0 nothing to mend, or written with `--write` or `--out`; 1 shown and not
  written; 2 refused, and nothing is shown.
* Only this command mends. No program that loads a configuration does: a setting
  that was guessed is worse than a file that is refused.

### Tidying a file that has comments

`configforge codec format app.yaml --keep-comments --write` sets the white
space of a JSON, JSON5, TOML or YAML document right and leaves every other
byte as it was (D-335).

```text
$ cat app.toml
[ server ]
  port=8080   # the port
  hosts=[ "a","b" ,
     "c" ]
$ configforge codec format app.toml --keep-comments
[server]
port = 8080   # the port
hosts = ["a", "b",
     "c"]
```

* A line stays a line: a list on one line is not taken apart. One empty line
  of several is kept.
* A level is as deep as the document's first one is, or two spaces.
* What comes out is read again before it is shown: it has the values and the
  comments of the document, or it is refused, as YAML with tabs for an
  indentation is.
* Without `--write` or `--out` it is printed. A file that is tidy is not written.
* Without `--keep-comments`, `codec format` writes the document again from its
  values, in the library's own layout and with no comments.

### Converting a file to UTF-8

`configforge codec recode app.ini --from windows-1254 --out app.utf8.ini`
writes the file's bytes recoded to UTF-8 and nothing else changed: line
endings, comments and layout come out as they went in, and no UTF-8 mark is
added, so a person reviews the result as a diff, after which no reader needs
to be lenient (D-108). `--from` takes the names `cf_encoding_by_name` knows
(`windows-1254`, `cp1254`, `latin5`...); without `--out` the result is
standard output, binary on Windows too. A file that starts with a UTF-16
byte-order mark needs no `--from`: the mark decides and is dropped. `--out`
may not be the input, by any name of it, and a byte with no character in the encoding is
refused with its line and column and nothing is written.
`recode <file> --check` says `'<file>' is UTF-8` (exit 0), or exit 1 with the
refusal a reader would give, hint included, or `is UTF-16LE (by its
byte-order mark): recode it with --from utf-16le`; a UTF-32 file is refused
by name.

## configforge gen

The contract's program (`configforge-gen`). A JSON Schema can be the
contract itself (`cf_builder_schema_file`, D-64): the keys, their types,
ranges, defaults and spellings, written once and read by the program, by an
editor and by these two commands, which use it without the program (D-67).
It is built wherever Doctor is, and not where tools are off (WASI,
`CF_PLATFORM=none`).

```text
configforge gen --schema <schema> [--lang <lang>] [--name <name>] [--out <file>]
                               the contract as code, C by default
configforge gen check --schema <schema> [--report <path>|-] [--unknown warn|reject] [--all] [--json] <file>...
                               files against the contract
configforge gen build --schema <schema> --source <file>=<rank> ... --target <target> [--out <file>]
                               the files made one image, report or file
configforge gen build --file <build file>
                               the same, for every target a file describes
configforge gen schema --from <file> [--as <format>] [--title <t>] [--out <file>]
                               a draft contract from a sample file
configforge gen hover --schema <schema> --report <report> [--out <file>]
                               the schema with a report's origins in its hover text
configforge gen --version
```

Exit codes: 0 done, and for `check` every file holds to the contract; 1 a
file does not; 2 unusable input, which is also a file that cannot be read
and more than the sixteen files the builder takes. `doctor check` and `doctor gen` of earlier
releases are these two commands; Doctor stopped answering them in 1.8.0
(Doctor.md, section 7).

`configforge gen check --schema app.schema.json app.toml [local.toml ...]`
reads the files as the program would - in that order, each overriding the
ones before - against the contract, unknown keys refused outside a prefix
the schema opens. It prints `ok` and exits 0, or prints the first refusal,
with the key and the reason, and exits 1; a schema or a file it cannot read
is unusable input, exit 2. A required key is required of the files: check the
files that together make a complete configuration. In CI or a pre-commit
hook it catches a misspelt key or a port out of range before a deploy does:

```text
$ configforge gen check --schema app.schema.json app.json
unknown key 'server.prot'; did you mean 'server.port'?
```

`--all` prints every error and every warning (a deprecated key in use), not
the first error only (D-209), one a line, with its place:

```text
$ configforge gen check --schema app.schema.json --all app.toml
app.toml:2:8: error: server.port: 70000 is outside 1..65535
app.toml:3:8: error: unknown key 'server.prot'; did you mean 'server.port'?
```

`--json` prints the same list as JSON, in the shape of `terraform validate
-json`, also when it is empty:

```json
{
  "valid": false,
  "error_count": 1,
  "warning_count": 0,
  "diagnostics": [
    {"severity": "error", "summary": "server.port: 70000 is outside 1..65535", "detail": null, "key": "server.port", "source": "app.toml", "range": {"filename": "app.toml", "start": {"line": 2, "column": 8}}}
  ]
}
```

`key`, `source` and `range` are null when there is none. An error that only
follows from another is not in the list: a key that was refused is not also
missing, and while a file cannot be read nothing is called missing. Exit codes
are the same as without the option. Neither goes with `--report`, which has
every refusal already.

With `--report <path>` (or `-` for standard output) the command writes the
report of what the files would configure, marked `"predicted": true`, instead
of judging them: a blind report for `configforge doctor lint`, with locations
for supplied candidates. A refused value with a typed validation reason keeps
its location, outcome and reason kind, but not the raw value. A declared
scalar reference with no target value is a refusal at its authored location;
an eligible lower-priority candidate can still win. A missing required key
has no selected value. For a key outside the closed contract,
the default `--unknown reject` records the refusal without selecting a value;
`--unknown warn` keeps it eligible.
Exit 0 means the report was written, not that there are no findings. Exit 2
means no report could be made: a file or the schema could not be read, the
structure could not be resolved (for example, a reference cycle, an
inconsistent list or a policy that prevents resolution), or the report could not be
written. A report file is written whole or not at all. The same files give
the same bytes (D-214).

`configforge gen build` is the contract's compiler (D-205): files of any
format are made one configuration by rank, checked against the contract, and
written.

```sh
configforge gen build --schema app.schema.json \
  --source base.yaml=sys-file --source prod.toml=user-file \
  --runtime env,cli --target image --out app.cfgb
```

- `--source <file>=<rank>`, once a file. The ranks, the strongest first:
  `override`, `cli`, `env`, `user-profile`, `user-file`, `sys-dropin`,
  `sys-profile`, `sys-file`. The stronger rank wins in any order of the
  options; of two files at one rank the later one does.
- `--target`: `image` (`cf_image_write`; needs `--out`), `report` (blind,
  marked predicted, for `configforge doctor`), `c` or `c-baked` (below), or a
  format that can be written, such as `toml` or `json`. `--profile <name>`
  labels the report.
- `--runtime <rank>,...`, or `none`: the sources the program will still have
  when it runs (D-206). A required key that no file gives and none of them may
  set is refused, since it could never be set; one they may set is left out of
  the output. A `${...}` naming such a key is refused. `--verbose` lists the
  keys the run cannot change. Without `--runtime` every required key has to
  be in the files.
- Defaults are left out, so that the next release can change them, and a
  sensitive value is refused; `--include defaults` and `--include secrets`
  ask for them (D-207). `--include provenance` makes an image carry where each
  value came from, for `explain` on the device; it is larger.
- `--unknown warn` keeps a key the contract does not have; the default is
  `reject`.
- `--json` prints every error and warning as `gen check --json` does. The
  target then needs `--out`.
- `--manifest <file>` writes what the output was made from (D-210): the
  library's version, the profile, each input, what an input includes, and the contract with their
  SHA-256, the open and the sealed keys (null without `--runtime`), the output
  with its SHA-256 (for `--target c` the header, and in `source` the `.c` beside
  it with its own), and `SOURCE_DATE_EPOCH` when the environment has it. Paths
  are as they were given. `--manifest-in-image` puts the same text into the
  image, where `cf_image_manifest` finds it; its digest is then that of the
  image without it (D-213).

Two targets are C89 source, for a program that holds its configuration and no
parser (D-208):

- `--target c --out app_config.h` writes that header and `app_config.c`:
  `struct app_config` with a member for each key and a struct for each table,
  and `extern const struct app_config APP_CONFIG`. It needs no library. `-` and
  `.` become `_`, a word C or C++ keeps gets a `_` after it, and a list is an
  array with `<name>_count` beside it. A comment says where each value came
  from. Integers are `long`, and `long long` with `--int64`, without which one
  past 32 bits is refused. An array of tables is an array of structs with its
  count, `APP_CONFIG.upstream[1].host`, where every table has the same members,
  types and lengths; else it is refused at the first key that differs, and
  `--include defaults` fills the members that have a default (D-279). An empty
  one, an array of arrays and one with a null in it have no form here.
- `--target c-baked --out app_config.c` writes one file of constant tables, which
  `cf_baked.h` reads; the program links `configforge_baked`.
- `--symbol <name>` is what the C names begin with: `app` for the first,
  `baked_config` for the second.

A repository with several targets keeps the description in a file and runs
`configforge gen build --file build.toml` (D-212):

```toml
schema = "app.schema.json"
runtime = ["env", "cli"]

[[source]]
path = "base.yaml"
rank = "sys-file"

[[source]]
path = "prod.toml"
rank = "user-file"

[[target]]
name = "device"
kind = "image"
out = "app.cfgb"
manifest = "app.cfgb.json"
include = ["defaults"]
```

The names are the options'. `profile` and `unknown` may stand beside
`schema`, and `manifest_in_image`, `symbol` and `int64` in a target; `runtime = []` is `none`. The
file can be in any format the library reads. Its relative paths are relative
to the file, and a manifest holds them as the file does. It takes at most 16
sources and 64 targets. Every target is made in the file's order; one that
fails stops the run and is named, and those before it are written. The file is
the whole description, so no other option goes with `--file`. A mistake in it
is exit 2, with its line and column.

An output that is a file the build reads, or the one another output of the
build is, by any name, is refused before anything is written; so is one whose
path is too long to be replaced whole.

The same inputs give the same bytes: no clock, no host name and nothing of
the environment but `SOURCE_DATE_EPOCH` is read. Exit codes: 0 written; 1 the
contract refuses the result, with the reason on standard output and nothing
written; 2 unusable input.

A property can say which sources may set it, in their order of precedence:
`"x-sources": ["env", "user-file"]`. It is the definition's `policy`, and the
names are the program's own source names; `gen build` names each file's source
by its rank.

An integer property can declare `"x-unit": "duration"` or `"x-unit": "size"`.
For an array of integers, put `x-unit` in `items`. Bounds and defaults are
in milliseconds for durations and bytes for sizes. See [Durations and
sizes](Guide.md#durations-and-sizes) for accepted spellings.

`configforge gen --schema app.schema.json --name app_contract --out
app_contract.c` writes one C89 function, `cf_bool app_contract(cf_builder*
b)`, that defines every key with `cf_def` and `cf_builder_define` and opens
what the schema opens. A build without the JSON reader - an embedded one,
`CF_WITH_JSON=OFF` - then has the same contract from the same file, and the
schema stays the one place it is written. Generate it in the build rather
than checking it in; the function reads back through `cf_schema` as the
schema it came from, which `tests/gen/test_gen.c` holds it to. A generated
file says in its first comment that `configforge gen --schema` wrote it.

The generated file checks itself where the compiler can (D-75): compiled as
C++11 or later each key is checked by `cf::key_is_valid`, as C11 a key's
length and every int default and text default against its bounds, so a build
with a smaller `CF_KEY_MAX`, or a schema whose default its own bounds refuse,
does not compile. As C89 it is plain calls, checked by `cf_builder_create`.

`--lang` selects `c` (the default), `cpp`, `rust`, `python`, `contract-json`,
`bash`, `zsh`, `fish` or `powershell`. Other names refer to external generators
(see "A generator of your own" below). When the generator cannot be found,
the error lists the built-in languages and exits 2. `--name` follows the
selected language's identifier rules. It names the C function or C++
namespace (default `cf_contract`), the Rust or Python struct (default
`Settings`), or the command a shell script completes (default `program`).
A C name is not a keyword, `main`, or a macro the generated file's include
defines; a C++ name is not a keyword, `cf`, `cf_i64` or such a macro. An
option is given once.

`--lang cpp` writes one header. It holds the same calls as the C file, whole
- descriptions, enumerations, lengths, lists, aliases, policies and the
opened prefixes, which a `cf::Key` has no place for - in `inline bool
define(cf_builder*)`, so it needs no JSON reader either; and, where a program
reads, two things that cannot drift from them. `keys` has a `cf::Key` for each
key, named by its text with `.` and `-` as `_` (`server.max-conn` is
`server_max_conn`; a leading digit gets `k_`, and a reserved word, or a
name the header's includes define as a macro or a type, such as `linux`,
`errno` or `cf_i64`, gets `_` after it),
its default the schema's. A struct is made of the keys' shape: a key of one
segment is a field of `Settings`, one of two or more a field of its top
segment's struct (`server.tls.cert` is `Server::tls_cert`), in the order the
keys come. `read` fills it from a configuration. A list is a `std::vector`, of
its values or, for an array of tables, of a struct named by the list's whole
key (`srv.upstream` is `std::vector<SrvUpstream> upstream` in `Srv`), whose
fields are the tables' members (`tls.key` is `tls_key`) and whose lists are
vectors again (D-278). One that is not set is empty, and a member that a table
does not have is its default or its type's zero. Names that the user picks,
`server.<name>.host`, are a `std::map<std::string, Server> server` in the same way,
and `labels.<name>` is a map of values (2.9, D-291); a name right under a name is a
comment. `bind` fills the fields that are no list and no map through a `cf::Binding`, which reaches a field through two levels
at most: that is why the shape of the other keys stops there. Two keys that
come to one name are refused (`gen: 'a.b' and 'a_b' are both 'a_b' in cpp;
rename one`). The struct is `Settings` whatever `--name` is.

```cpp
#include "app_contract.hpp"   /* configforge gen --schema app.schema.json
                                 --lang cpp --name app --out app_contract.hpp */

cf::Config cfg = cf::Builder()
                     .define(app::Contract())
                     .file("app", CF_RANK_USER_FILE, "app.json")
                     .create();
long port = (long)cfg.get(app::keys::server_port);

app::Settings s = app::read(cfg);       /* s.server.port, s.upstream[0].host ... */
```

A key's range and flags are the definition's, not the `Key`'s: a `Key` here
only names a key and reads it. The header compiles as C++98 and later; from
C++11 it is checked at compile time as the C file is (D-75), and
`tests/gen/test_gen_cpp.cpp` builds it from the test contract and holds it
to the schema, as `test_gen_tables.cpp` does with lists and `test_gen_maps.cpp`
with maps.

`--lang rust` writes one module, and defines the contract with the schema
itself: the schema's text is in the file as a string (`SCHEMA`), and
`contract(Builder) -> Builder` gives it to `Builder::schema`, which the
library reads as it would read the schema file - descriptions, enumerations,
lengths, lists, reals, deprecations and opened prefixes, by the library's one
rule set (D-67). The Rust crate's own defining calls carry a type, a default,
a range and flags and nothing else, so a contract written through them would
lose the rest. What the file adds is read only: a `Key` constant for each key
(`SERVER_PORT: Key<i64>`, named by the key's identifier in uppercase, its
default the schema's or the type's zero) and one flat `settings!` struct,
`Settings`, a field for each key (`server_port`), because `settings!` does
not nest. A bool is `bool`, an int `i64`, a real `f64`, a text `String`; a
real and a list have no constant, since a `Key` holds neither, and a comment
says so. A list is a `Vec`, of its values or, for an array of tables, of a
struct named by the list's whole key (`srv.up` is `srv_up: Vec<SrvUp>`), and a
table in one is a struct again (`tls.key` is `tls: SrvUpTls` with `key`). A
member that is neither required nor has a default is an `Option`. In a list's
table the binding reads a member by the name of its field, so one whose name is
no identifier (`max-conn`) is a comment, to be read by its key; a reserved word
is written `r#type` (D-278). Names that the user picks are a
`BTreeMap<String, T>` (2.9, D-291). Elsewhere the identifier rule is the C++ one, with
Rust's reserved words. The file has no inner attribute or doc comment, so it can be a module
or be `include!`d.

```rust
mod app_contract { include!("app_contract.rs"); }   // configforge gen --schema
                                                    // app.schema.json --lang rust
let cfg = app_contract::contract(Builder::app("app")).create()?;
let port = cfg.read(&app_contract::SERVER_PORT);
let s = app_contract::Settings::read(&cfg);          // s.server_port ...
```

`tests/gen/contract.rs` is the module the test contract gives, checked in:
`gen.rust` holds the program's output to it byte for byte, so a change to the
writer shows as a diff of that file, and the Rust crate compiles and runs it
(`bindings/rust/tests/gen_contract.rs`, under cargo).

`--lang python` writes one module, as Rust's does: the schema's text is in the
file as `SCHEMA`, one literal a line, and `contract(b)` gives it to
`Builder.schema`, so the library reads every rule the schema holds. What the
file adds only reads: a dataclass for each top segment of the keys and one,
`Settings`, for the module - deeper keys are flattened into their class by
their identifier, a type Python does not read is a comment where its field
would be, and a class comes before the one that uses it. A list is a
`typing.List`, of its values or of a dataclass for each table, named as in Rust;
names that the user picks are a `typing.Dict` in the same way (2.9, D-291);
one that is not set has the schema's default or is empty, and a member that is
neither required nor has a default is `Optional`. The binding reads a list, and
all that is in its tables, by the name of its field: where that is not the key's
own (`max-conn`, `class`, or a list two sections deep, `srv.a.up`) a comment
stands in its place. Each other field is a
`cf.setting(key, default, ...)` of its type (`bool`, `int`, `float`, `str`),
with `range` the schema's, `doc` its description and `flags` the definition's
(`cf.flag.REQUIRED`, `SENSITIVE`, `DEPRECATED`, `TRANSIENT`, `RESTART`);
nothing reads those when the contract is the schema, but a `SENSITIVE` field
stays out of the dataclass's `repr`. The program reads with `cf.read(cfg,
Settings)` and does not also call `cf.define`: the keys are defined already.
The identifier rule is Python's, with its reserved words, the module's own
names and `bool`, `float`, `int` and `str`; a name that begins and ends with
`__` is Python's own, so its field is `k__init__` for the key `__init__`. The
file is UTF-8.

```python
import app_contract                      # configforge gen --schema app.schema.json
                                         #   --lang python --out app_contract.py
cfg = app_contract.contract(cf.Builder.app("app")).create()
s = cf.read(cfg, app_contract.Settings)   # s.server.port ...
```

`tests/gen/test_gen_python.py` imports the module the test contract gives, by
its path, and reads a configuration through it (`gen.python`, in a shared
build with a Python).

`--lang bash`, `zsh`, `fish` and `powershell` write completion scripts for
the contract's long flags. `--name` names the program to complete and
accepts 1 to 64 ASCII letters, digits, dots, underscores or hyphens, starting
with a letter or digit.

```sh
configforge gen --schema app.schema.json --lang bash --name myapp --out myapp.bash
```

Bash, Zsh and Fish complete permitted spellings for text keys. Bash includes
only spellings made up of ASCII letters, digits and the characters
`. _ - + : @ % / =`. PowerShell completes flag names only.

`configforge gen --schema app.schema.json --lang man --name myapp --env-prefix MYAPP_ --out myapp.1`
writes a section 1 man page from a contract. `--name` defaults to
`program` and follows the same spelling rules as for completions.
`--env-prefix` is accepted only for `man`; it prints environment names
using the same mapping as `cf_usage`. Without the option, they are omitted.

```roff
.TH MYAPP 1 "" "ConfigForge" "User Commands"
.SH NAME
myapp \- a program configured with ConfigForge
```

Use `--lang sample-toml` or `--lang sample-yaml` for a sample file with
descriptions as comments. The samples ignore `--name`. They set defaults
where present, never disclose a sensitive default, and leave keys with no
default commented out. Uncomment and fill in required keys before using
the sample. INI, `.properties`, dotenv and JSON5 samples are not built.

```toml
[server]
# The port to listen on.
port = 8080
```

```yaml
server:
  # The port to listen on.
  port: 8080
```

`configforge gen schema --from app.toml --out app.schema.json` drafts a
contract from a file you already have, for a program with configuration and
no contract yet. Every value the file holds is a key, its type the value's:
an integer, a real, a boolean or text; text a format has no types for (INI,
YAML's plain scalars, `.properties`) is typed by the library's own Tier 0
inference (D-24), so INI's `port = 8080` is an integer. An array of values of
one type is a list of that type, and an array of tables has the members of all
its tables, each of the type it has in them: an integer in one and a real in
another are a real, and any other two types leave the member out (D-280). What a
contract has no type for is left out and named on stderr with its key - a null,
an array of arrays or of mixed types, an empty array, a member of an array's
tables whose name is a number - and the exit code stays 0. `--as` names the
file's format (`-` reads standard input, whose format it must be told or find
in the content), `--title` the schema's title (else the file's name without
its extension), `--out` the file written (else standard output). The draft has
no defaults, ranges or `required`: one file shows what a value was, not what
it may be, and a value written as a default would be inherited by every
deployment without a word (D-96). Every key is optional and every description
empty, and the schema is closed, so `configforge gen check` against it refuses
a misspelt key. It is a draft: review it, fill in the descriptions and add the
ranges before it is the contract.

`configforge gen hover --schema app.schema.json --report report.json --out
app.hover.json` writes the contract's schema again for an editor's hover: each
key's description, default, range or allowed spellings, and whether it is
sensitive or deprecated, then, from the report, the source and place that set
it and what it was set over (D-219):

```text
The port the server listens on.

Default: `8080`. From `1` to `65535`.

In this report it is set by `site.toml` at `site.toml:2`, over the default `8080`.
```

The text is the property's `markdownDescription`, which yaml-language-server
shows, and its `description` as plain text, which Taplo shows. Nothing of a
value in the report is written whatever its mode: a refused value is named by
its kind (`range`), and a sensitive key shows only the source that set it. A
key the report does not hold says `not set by any source in this report`. The
file is still the contract: `gen check --schema app.hover.json` holds files to
it as to `app.schema.json`. Without `--out` the schema goes to standard
output; exit 2 is a schema or a report that cannot be read.

The pre-commit hook `configforge-check` (`actions/doctor/check.sh`) runs
`configforge gen check` on each staged file. It uses the `configforge-gen`
that `CONFIGFORGE_GEN` names, else one it builds once from the checkout.

### A generator of your own

A language the project does not ship is a program, not a change to it
(D-110): `configforge gen --schema S --lang X`, when X is no language of the
table, runs `configforge-gen-X`, as git runs `git-X`. The order of a `--lang`:

1. a name the table holds (`c`, `cpp`, `rust`, `python`, `contract-json`,
   `bash`, `zsh`, `fish`, `powershell`) is
   the table's writer, and nothing outside the tree is looked at: a program
   called `configforge-gen-c` on the PATH never replaces C;
2. else the name must be 1 to 64 bytes of `a-z`, `0-9` and `-`, not starting
   with `-`, so `../x` and `Fake` are never run: `gen: 'Fake' is not a
   language name`, exit 2;
3. else the program is looked for in the directory of `configforge-gen`
   first, then in each directory of the PATH - never the current directory,
   and never an empty PATH entry. The first that is a regular file that may
   be run is the one. On Windows the file is `configforge-gen-X.exe`, and
   only that: not PATHEXT, and no `.cmd` or `.bat`, which Windows runs
   through `cmd.exe` and its quoting (batch-file arguments have been
   injected through it); a generator written as a script needs an `.exe` to
   start it. Not found, `gen: no language 'X'; there are: c, cpp, rust,
   python, contract-json, bash, zsh, fish, powershell; no configforge-gen-X
   in <dir> or on the PATH`, exit 2;
4. else the schema is read as for any language (one that cannot be read is
   `gen: <message>`, exit 2, and nothing is started), and the program runs.

The program is given the contract as JSON on its standard input, written
whole and then closed, and on its command line every argument `configforge
gen` was given but `--lang <lang>` and `--schema <schema>`, in order and
unchanged: `--name <name>` and `--out <file>` when they were given, nothing
when not. `--name N` is what the generated thing is called in the generator's
language; `--out F` is where the generated file goes, standard output without
it. `gen` checks neither - the identifier rules above are the built-in
languages' - so it is for the generator to check them and to have a default.
The program's standard output and standard error are `gen`'s own, and `gen`
writes nothing to either; a file `--out` names is the generator's, which `gen`
does not create, truncate or remove.

The exit code is the generator's, unchanged. `gen` itself uses 2 when the
program cannot be started (`gen: cannot run <path>`) or was stopped by a
signal or, on Windows, ended with a code above 255 (`gen: <path> was stopped
(signal <n>)`, `gen: <path> stopped with code 0x<8 hex digits>`). A generator
that does not read its input and exits is not a failure of `gen`: the write
that finds the pipe closed is dropped, and its code is returned.

`configforge gen --schema S --lang contract-json` writes that JSON itself, to
see an input before writing a program for it. Two spaces of indent, one member
or array element a line but for an array of scalars; every member is always
there, an absent value `null`, so a generator never tests for a missing key
(but for `relations`):

| Member | Holds |
|---|---|
| `format`, `version` | `"configforge-contract"` and `1` |
| `schema` | the schema file's name, without its directories |
| `name` | the `--name` given, or `null` |
| `schema_text` | the schema file's bytes, as a string |
| `open` | the prefixes the schema opens, in order |
| `relations` | the rules across keys (D-211), and only when the contract has some: objects of `kind` (`"requires"`, `"at_least"`, `"one_of"`, `"if_equals"`, `"matches"` or `"at_most_one"`), `key`, `others` and, for `"if_equals"`, `value` |
| `definitions` | one object for each key, in the library's order |

A definition has, in this order: `key`; `type`, `"bool"`, `"int"`, `"real"` or
`"text"`; `description`, a string or `null`; `flags`, those set of
`"required"`, `"sensitive"`, `"deprecated"`, `"transient"`, `"restart"`;
`on_invalid`, `"strict"` or `"fallback"`; `replaced_by`; `default`, `null`
without one, else the value, for a list the array of its default values;
`min` and `max`, the range of an int or a real, else `null`; `unit`, the
unit name or `null`; `min_length` and
`max_length`, the text bounds, `null` for none; `allowed`, `aliases` and
`policy`, an array of text or `null`; and `list`, `null` for a scalar, else
`{"mode": "replace"|"append", "separator": null|","}`. An integer is its exact
decimal digits, 64 bits, which a reader in a language of doubles must read as
it can; a real always has a `.` or an exponent, so it is never taken for an
integer. The schema's closedness, the compile-time checks a language makes and
the library's version are not in it.

`tests/gen/fake_gen.c` is the tested reference for a program that reads the
input, and `tests/gen/golden_contract.json` the JSON of the test contract
(`gen.external` holds the program to it byte for byte). No example in another
language is written here, because it would not be tested.

## configforge query

One SQL statement over documents read by ConfigForge's own
readers and tables of SQLite and PostgreSQL, with no JSON in between
(D-246). `CF_BUILD_QUERY=ON` builds the tool with its own SQLite dependency.
`CF_BUILD_QUERY=AUTO`, the default, follows the SDK's `CF_WITH_SQLITE` setting.
`CF_BUILD_QUERY=OFF` leaves the executable out. The release archives carry the
tool with SQLite inside and without PostgreSQL, which needs a
build with `CF_WITH_PQ` ([below](#postgresql)). A statement
only reads, but for [`UPDATE`](#update) of a document.

```text
configforge query <sql-or-file> [--source <entry>[,<entry>...]]...
                  [--format table|json|csv|<format>] [--name <key>]
                  [--emit-sql standard] [--emit-c <name>]
                  [--max-rows <n>] [--max-input-bytes <n>] [--timeout-ms <n>]
                  [--pushdown on|off] [--explain] [--stats]
configforge query "UPDATE <name> SET <column> = <value>[, ...] [WHERE ...]"
                  --source <entry> [--write]
configforge query --document --source <what> --format <format>
                  [--nest <table>.<column>]...
                  [--max-rows <n>] [--max-input-bytes <n>] [--timeout-ms <n>]
```

The first argument is a file of SQL when a file of that name exists, and
the statement itself otherwise. An entry is
`[name=|schema.name=]<file>[#<selector>]`, a document read by the reader
its name picks, `[name=|schema.name=]sqlite:<db>/<table>`, a table of a
database opened to be read, or
`[name=|schema.name=]postgres:<profile>/<schema>.<table>`. A document's table is named by its file's stem
unless the entry names it; a SQLite table by its own name, and a PostgreSQL
one by its schema and its name. `\,` is a comma
inside an entry; an empty entry, and two entries with one name, are exit 2.
A statement reads at least one `--source` or one [`source()`](#source).

`--format` takes the name of any format that is written and has a list of
tables: the rows are such a list, one table a row, the columns in the
statement's order. `--name <key>` puts the list under a key; TOML, XML and
BSON, whose top is a table, need it, and `table`, `csv`, `tsv` and `jsonl` have no
place for it. What a format cannot hold is exit 2 with nothing printed, never
a changed value: a NULL in TOML, XML or another format without null (a
`WHERE` leaves it out), a BLOB, two columns of one name, and in XML a
list of no row or of one, which would not read back as a list.

A document is the table of its nodes, `(path, type, value, present)`, one
row a node in document order: `path` is reversible (the root is empty, a
key joined by `.`, a position as `[n]`, a key that is not a plain word
quoted, so `"a.b"` is one key and `a.b` two), `type` is `table`, `array`,
`string`, `int`, `real`, `bool`, `null` or `binary`, and `value` is the
scalar in its own SQL type. `present` is 1 on every row: a key the
document does not have has no row, and a key it gives as null has a row
whose `type` is `null`. A table or an array has its own row, an empty one
too, with no value. A value YAML gives as plain text is typed as
the library types it, so `0755` stays text; a run of digits without a
leading zero that is past 64 bits is exit 2 naming its path. A view may hold
the run's staging budget and is refused, naming the limit, when it would
pass it or when staging passes the deadline.
`#services` selects the table or array at that path whose members are
tables: one row a member, its columns every member's scalar keys in order
of first appearance, NULL where a member lacks one. A container in a
scalar column or a record key containing NUL is refused, with its path.
SQLite STRICT `ANY` columns keep their stored value types.

### Many files as one table

An entry whose file name has a `*` or a `?` is every file that matches, as one
table with a first column `file` (D-321). Where do the hosts differ?

```text
$ configforge query "SELECT name, min(port) AS least, max(port) AS most FROM t
    GROUP BY name HAVING min(port) <> max(port)" --source "t=hosts/*.yaml#services"
name  least  most
web   80     81
```

Quote it, so that the shell leaves it alone. The entry needs a name. `*` is any
run of characters and `?` one; both stand in the last part of the path only,
case counts on every system, and a name that begins with a dot is not found.
The rows come file by file, by the bytes of the names. The columns are those of
all the files, NULL where a file has none, and a column has one type over all of
them. No match, a file that does not read and one without the selector are exit
2 with the file's name. The limits of a source hold for its files together, and
a directory may hold 4096.

### UPDATE

A document's values are changed where they are, every comment, quote and blank
line around them as it was (D-320):

```text
$ configforge query "UPDATE s SET port = 8081 WHERE name = 'web'" --source s=app.yaml#services
services[0].port: 8080 -> 8081
$ configforge query "UPDATE s SET port = 8081 WHERE name = 'web'" --source s=app.yaml#services --write
services[0].port: 8080 -> 8081
```

Without `--write` nothing is written, and exit 1 says that something would
change. With it the file is replaced whole or not at all, and not when another
program wrote it meanwhile. Without a selector the table is the node view, and
one value is set by its path:

```sh
configforge query "UPDATE app SET value = 8081 WHERE path = 'server.port'" --source app.toml --write
```

* A value is a number, a string, `TRUE`, `FALSE`, `NULL`, or a text made of the
  row's own values by the [functions](#the-portable-subset) and `||`:
  `SET name = replace(name, '-prod', '')`, `SET host = name || '.local'`.
  Every value of a row is made of what the row was before the change. A column
  of the
  records keeps its one type; a whole number in a column of reals is a real.
* One `--source`: a document in a format that `codec set`
  [edits](#editing-a-document), or [a table](#a-table-of-a-database).
* Refused with exit 2 and the file as it was: a member that a chosen row does
  not have, a NULL in TOML, a name with a dot in it, a string for a date of TOML,
  a string that INI would read back as a number, `INSERT` and `DELETE`.
* The run's limits hold: the editor reads the document again for each change, so
  thousands of changes in a large file can run past the time.

### A table of a database

The same statement changes a table of SQLite or PostgreSQL:

```sh
$ configforge query "UPDATE s SET port = 8081 WHERE name = 'web'" --source s=sqlite:app.db/services
s[1].port: 8080 -> 8081
```

A row is named by its primary key (`s["web", 2]` for one of two columns), or by
its number in a SQLite table. Without `--write` the database is opened to be read
and exit 1 says that something would change. With it every row is changed in one
transaction, or none is.

* The rows are the ones `SELECT` gives for the same `WHERE`.
* A PostgreSQL profile has to say `write = true`, and the table needs a primary
  key. A view is refused.
* A value the column would not give back as it was given is refused before
  anything is changed: a real for an integer, a text for a number, a text longer
  than `varchar(n)`. So is a column of a type that is not read, such as `numeric`
  in PostgreSQL.
* What the database refuses (a constraint, a lock held past the run's time, a row
  that another session changed meanwhile) is exit 2 with its message and the
  row's name, and nothing is changed.
* A column that the database computes is refused, without `--write` too.
* Triggers and foreign keys run, as for any program, and may change more than the
  lines show; standard error says how many triggers the table has and, for SQLite,
  how many changes came with the ones shown.
* `INSERT` and `DELETE` are refused.

### A database as a document

`--document` takes no statement: it writes every table of its one source as one
document (D-317). The source is `sqlite:<db>`, a database opened read-only;
`sql:<file>`, a script of SQL; `postgres:<profile>/<schema>`, a schema; or entries
that are tables, `sqlite:<db>/<table>` and `postgres:<profile>/<schema>.<table>`.

A script or a database that [`convert --to sql`](#to-a-script-of-sql) made gives
back the document it was made of, in either shape and any format that holds it;
only the order of a record's members is not kept by the related tables. Rows
that were added, changed or taken away since are in the document as they are.
What was recorded beside the tables is checked: a table or a column that is
recorded and not there, or there and not recorded, is exit 2.

Any other database is a list for each table, its rows in the order of the
primary key, else of the row's number. A foreign key is the plain value it is,
until `--nest` puts the rows in the row that they name:

```text
$ configforge query --document --source sqlite:company.db --format json --nest emp.dept
{"dept": [{"id": 1, "name": "a", "emp": [{"id": 3, "name": "Ada"}]}, ...
```

`--nest <table>.<column>` takes a column that is a foreign key of its own, which
the table then does without. A row whose key is NULL or names no row, a table
nested twice, tables that are in each other, and a list whose name the rows
have already are exit 2: no row is lost and none is there twice. A column
declared `BOOLEAN` that holds nothing but 0, 1 and NULL is of booleans. Views
and triggers are not data: a line on standard error counts those there are. A
virtual table is refused. What the format cannot hold
is exit 2, as for a statement: a NULL in TOML, a BLOB anywhere, text that is
not UTF-8.

A script is read by SQLite, in a database in memory, and only makes tables and
indexes and fills them; any other statement is refused by its line. So the
dialect is SQLite's, `.dump` of its shell included; a script for PostgreSQL is
run there first and read with `postgres:`. All tables are read in one
transaction. The limits are 10,000,000 rows, 1 GiB of values or of script,
1 GiB of SQLite's heap and 10 minutes, and the three flags lower them.

### PostgreSQL

A build with `CF_WITH_PQ` (off by default; it needs libpq and
`CF_WITH_INI`) also reads a
table, a view or a foreign table of a PostgreSQL server:

```sh
configforge query "SELECT r.name, r.port FROM inventory.registrations AS r
    WHERE r.port = 444 ORDER BY r.name" \
  --source postgres:stock/inventory.registrations
```

`stock` is a connection profile, the file `profiles/stock.conf` of the
tool's configuration directory: `$CONFIGFORGE_CONFIG_DIR`, or else
`$XDG_CONFIG_HOME/configforge` (`~/.config/configforge`), and
`%APPDATA%/configforge` on Windows.

```ini
host = db.example.org
port = 5432
database = stock
user = reader
password_env = STOCK_PASSWORD
```

| Key | What it is |
| --- | --- |
| `host`, `port` | The server, one name or address; `localhost` and 5432 without them. |
| `database`, `user` | Required. The user needs no right but to read the table, and to change it for an `UPDATE`. |
| `password_env` | The name of the environment variable that holds the password, never the password. Without it libpq looks where it always does, such as `~/.pgpass`. |
| `write` | `true` lets an `UPDATE` with `--write` change tables through this profile. Without it nothing is written. |
| `sslmode`, `sslrootcert` | libpq's own. Without `sslmode` a server on this machine is `prefer` and any other is `verify-full`: its certificate must be good for its name. |

The password is never on the command line, in the SQL, in an export or in
a message, and an error names the profile. But for an `UPDATE` with `--write`
the connection is read-only by the server's own setting, which the tool asks back before it reads. A
connection that fails, a table that is not there and a scan that passes the
run's deadline are each exit 2, never an empty table.

Integers, booleans (as 0 and 1), `real` and `double precision`, `text`,
`varchar`, `char` and `bytea` are read. A column of any other type, such as
`numeric` or a date, has no value here that keeps all of it: a statement
that reads one is exit 2 naming it, and a view on the server that casts it
to text is the way round. So is a NaN.

The server is asked only for the columns the statement reads, and for the
rows of a condition it judges as the tool does: a column and a literal with
`=`, `<>`, `<`, `<=`, `>` or `>=`, over an integer, a boolean, or a text in
the `C` collation, and `IS [NOT] NULL`, where the condition is one of those
`AND` joins in `WHERE`. A table that is the right side of a `LEFT JOIN`, or
that the statement reads twice, is given no condition. All else - text in
another collation, reals, joins, sorts - is done here, and the whole
statement always is, so the rows are the same with `--pushdown off`, which
reads the whole table. `--explain` prints on standard error the scan the
server was given, its values, and each condition it was not given with the
reason:

```text
query: postgres:stock/inventory.registrations: SELECT name, port FROM inventory.registrations WHERE port = $1 [$1 = 444]
```

The [limits](#running-and-limits) of a source hold for what the server
sends, so a condition that is sent can bring a large table within them.

### The portable subset

The tool reads the statement with a parser of its own, for this subset of
standard SQL and nothing else. What is outside it is exit 2 with the line
and a mark under the token. The statement is bound to the sources,
written again from the result, and that text is what SQLite gets.

```text
SELECT item [, item]...
  [FROM relation [, relation | [INNER] JOIN relation ON condition
                             | LEFT [OUTER] JOIN relation ON condition]...]
  [WHERE condition] [GROUP BY column [, column]...] [HAVING condition]
  [ORDER BY key [ASC|DESC] [NULLS FIRST|LAST] [, ...]]
  [FETCH FIRST n ROWS ONLY | LIMIT n]

item       *  |  relation.*  |  value [[AS] alias]
relation   [schema.]table [[AS] alias]  |  source('locator') [[AS] alias]
value      [[schema.]relation.]column  |  [-]number  |  'text'  |  X'0a1b'
           | count(*)  |  count(value) | sum(value) | min(value)
           | max(value) | avg(value)
           | upper(value) | lower(value) | trim(value) | length(value)
           | replace(value, old, new) | substr(value, start[, count])
           | value || value
condition  value = value  (and <>, !=, <, <=, >, >=)
           | value IS [NOT] NULL  |  value [NOT] IN (value, ...)
           | value [NOT] BETWEEN value AND value
           | value [NOT] LIKE value [ESCAPE 'c']
           | NOT condition | condition AND condition
           | condition OR condition | (condition)
key        a column, a result column's name, an aggregate, a function of
           texts, or values joined by ||
```

* Names match without regard to ASCII case. A name that is a word of the
  language, or is not a plain word, is written in double quotes.
* Two tables of one name in two schemas need no alias: `a.t.path` and
  `b.t.path` are told apart. The export writes the second as `t_2`, and
  names the schema `main` only where another schema's table has the name.
* A condition is not a value and a value is not a condition. `NULL` is
  written only after `IS`.
* Where there is a `GROUP BY` or an aggregate, a column outside an
  aggregate is one of `GROUP BY`'s. `HAVING` needs one of the two.
* An `ON` sees the relations of its own chain of joins, not one before a
  comma.
* `upper` and `lower` change the letters A to Z alone: `ç`, `ğ` and `ı` stay
  as they are. `trim` takes spaces from both ends, `length` counts
  characters, and `substr` counts from 1, or from the end where `start` is
  negative. A number is taken as its text, and a NULL makes the result NULL.
  `GROUP BY` still takes columns only.
* A row limit needs an `ORDER BY`, and `n` is an integer that is not
  negative. `LIMIT n` is SQLite's spelling of the same limit. Rows that
  tie on every key come in no promised order.
* `LIKE` compares case, as the standard's does (SQLite's own does not).
* Text is compared by its bytes, whatever collation a source's column
  declares, such as `COLLATE NOCASE`.
* Text against a number follows SQLite's affinity: a column declared
  `INTEGER` compared with `'443'` compares as a number, a `TEXT` column
  compared with `443` as text, and a column with no declared type, such as
  a node view's `value`, never finds `'443'` equal to `443`.

Outside it, for example: subqueries, `WITH`, `UNION`, `DISTINCT`, window
functions, arithmetic, `CASE`, `CAST`, `COLLATE`, other
functions (`coalesce`, `printf` and the like), parameters, `RIGHT`, `FULL`,
`CROSS` and `NATURAL` joins, `USING`, `OFFSET`, and a sort key given as a
column's number. A second statement is refused as `one statement only`,
and one that is not a `SELECT` as `not allowed`; trailing comments and `;`
are accepted. A statement may have 100,000 tokens, 64 levels of nesting,
32 relations and 2,000 result columns.

### source()

`source('locator')` reads a document in the statement itself, with the
entry syntax and the readers of `--source`, as the node view: always the
columns `path, type, value, present`. With `#selector` it is the node at
that path and every node below it; record columns need a `--source` entry,
since a locator cannot change a statement's columns.

```sh
configforge query "SELECT d.path, d.type, d.value
    FROM source('services.yaml#services') AS d ORDER BY d.path"
```

It reads only a file inside the directory the tool runs in. The locator is
a string literal, relative or absolute, with no `..`, no scheme
(`http:`), no `sqlite:` and no alias. A locator that leaves the directory
is refused before anything is read, and so is a link inside the directory
whose file is outside it. A file `--source` names is not held to this: the
command line's author chooses it.

### --emit-sql standard

`--emit-sql standard` runs no statement. It reads the sources and prints
the statement in the subset above, a line `---`, and the binding manifest:

```text
$ configforge query "SELECT d.path, d.value FROM source('services.yaml#services') AS d
    WHERE d.type = 'int' ORDER BY d.path LIMIT 2" --emit-sql standard
SELECT "d"."path" AS "path", "d"."value" AS "value" FROM "d" AS "d" WHERE "d"."type" = 'int' ORDER BY "d"."path" ASC NULLS FIRST FETCH FIRST 2 ROWS ONLY
---
{"relations": [{"name": "d", "schema": null, "adapter": "yaml-nodes", "profile": null, "locator": "services.yaml", "selector": "services", "columns": [{"name": "path", "type": "TEXT"}, {"name": "type", "type": "TEXT"}, {"name": "value", "type": ""}, {"name": "present", "type": "INTEGER"}]}], "parameters": []}
```

Each `source()` becomes a relation named by its alias, or `source_1`,
`source_2` in order of appearance, passing over a name already in use. The
names are quoted, the place of NULLs is always said, and a row limit is
spelled `FETCH FIRST n ROWS ONLY`. The same statement over the same
sources gives the same bytes.

A relation of the manifest has:

| Key | What it is |
| --- | --- |
| `name`, `schema` | The relation the statement reads; `schema` is `null` for the default one. |
| `adapter` | `sqlite` or `postgres` (a database's table), `<reader>-nodes` or `<reader>-records`, such as `yaml-nodes`. |
| `profile` | A PostgreSQL table's connection profile, by name; `null` for the rest. A manifest never holds a credential. |
| `locator` | The file, or the whole `postgres:` entry, as it was given: a relative one is relative to the directory the export ran in. |
| `selector` | The `#selector`, or a SQLite table; `null` for a whole document and for PostgreSQL. |
| `files` | Only for a [pattern](#many-files-as-one-table): the files it matched, in order. |
| `columns` | Each column's `name` and declared `type`; `""` is none, each value keeping its own. |

`parameters` is empty: the tool binds none, so a statement with a
parameter is refused. To replay an export, bind each relation as the
manifest says, under the same access policy, and run the statement. On
SQLite, write `FETCH FIRST n ROWS ONLY` as `LIMIT n` and set
`PRAGMA case_sensitive_like = ON`. The rows are tested to be the same on
SQLite (`query.replay`); another engine may refuse a comparison of text
with a number, or order text by its own collation, and so does SQLite where
a relation is bound to a column that declares one. A `SELECT` without
`FROM` has no standard spelling and is not exported.

<a id="emit-c"></a>
### --emit-c

`--emit-c <name>` runs no statement either. It prints a C file with one
function that does what the statement does, by this library's readers: no
SQLite in the program, and no SQL in it (D-334).

```sh
configforge query "SELECT name, port FROM s WHERE port > 8000" \
  --source "s=app.yaml#services" --emit-c big_ports > big_ports.h
```

```c
#define BIG_PORTS_IMPLEMENTATION /* in one file of the program */
#include "big_ports.h"

static cf_bool show(void* ctx, const cf_value* row) {
    printf("%s\n", row[BIG_PORTS_0_NAME].u.t.p);
    return CF_TRUE; /* CF_FALSE stops the reading */
}

ok = big_ports(&doc, show, NULL, &err); /* doc: a cf_blob, cf_blob_file() */
```

* It is C89, and C++ takes it too. It links `configforge` or
  `configforge_serialize`.
* The source is the records of one JSON, JSON5, JSON Lines, YAML, CBOR or
  MessagePack document. The function reads any document of that format with
  records at that path and columns of those types, and refuses another.
* A result is a column. The condition may have comparisons, `IN`,
  `BETWEEN`, `IS NULL`, `AND`, `OR` and `NOT`. Functions, `LIKE`, joins,
  `GROUP BY`, `ORDER BY`, a row limit and a text compared with a number are
  refused, and nothing is written.
* A column that is NULL has the type `CF_TYPE_NULL`, whatever it is declared
  as; a boolean is the integer 0 or 1.
* Where a document is refused halfway, the rows given before are not to be
  used.

### Running and limits

The statement runs in an in-memory SQLite that may only read, with the
functions `count`, `sum`, `min`, `max`, `avg` and `like`.
The limits are finite: 16 MiB and 100,000 rows a source, 64 MiB staged in
all and of SQLite's heap, 32 MiB of a reader's workspace, 10,000 rows and
16 MiB of result, 10 seconds. Three flags lower them for one run, each a
number from 0 to the limit it lowers: `--max-rows` (result rows),
`--max-input-bytes` (the bytes of each document, and of the values read
from each database table) and `--timeout-ms` (the run's time). Passing a
limit is exit 2 with the word `limit`, never a shorter result. The rows
are printed once the statement has finished
within them: `table` pads each column with a header line, `json`
is an array of objects with each value in its JSON type, `csv` is RFC 4180
(records end in CRLF). A BLOB is written losslessly as `{"$blob":"<hex>"}`
in JSON and as `x'<hex>'` in table and CSV output. Exit 0 with rows or
without; 2 for any error, which prints nothing on standard output.

`--stats` prints three lines on standard error after the result: the time
and the peak memory of reading the sources, of putting their rows in the
coordinator, and of the statement itself. On Linux each peak is that
phase's own; elsewhere it is the process's so far, and says so.
[The cost](research/query-cost.md) compares them with importing first.

```text
$ configforge query 'SELECT s.name, s.port AS configured_port, r.port AS registered_port
    FROM docs.services AS s LEFT JOIN inventory.registrations AS r ON r.name = s.name
    WHERE r.name IS NULL OR r.port IS NULL OR r.port <> s.port ORDER BY s.name;' \
    --source 'docs.services=services.yaml#services,inventory.registrations=sqlite:inventory.db/registrations'
name        configured_port  registered_port
changed     443              444
missing     443              NULL
unreported  443              NULL
```

## configforge jq

`configforge jq FILTER FILE [--as FORMAT] [--to FORMAT]` evaluates a jq
filter on a document. The reader supplies values directly to libjq, and
the result goes directly to the output format's writer. There is no
intermediate JSON document. The output defaults to the input format.

```sh
configforge jq '.services[].name |= ascii_upcase' app.yaml --to yaml
configforge jq '.port += 1' app.toml
```

Build the Linux tool with `-DCF_WITH_JQ=ON` and a libjq with the 1.7
literal-number API. Without the option, the command reports that jq
support is disabled and exits 2. Builds without tools do not discover
libjq. The executable has its own dependency manifest installed with
the tools.

Unquoted YAML values use ConfigForge's ordinary scalar inference.
Large integer literals survive an identity filter when the output
format can represent them. Arithmetic follows libjq's number semantics.
Output is rewritten, so comments are lost. Only JSON output permits
multiple results, as a sequence of JSON values. Results are staged until
the filter and serialization succeed. The tool limits processing to
two seconds, 128 MiB of process address space and 32 MiB of staged output.

On 1,200 random documents of JSON, JSON5, YAML, TOML, CBOR and MessagePack
and 30 filters the results were those of `jq` over the same document as
JSON; the same double may be spelt another way (`1.5e+300`, `1.5E+300`).
The release archives do not carry it.

## From C

No program has to be started for what a command does with documents or with a
configuration: the commands are built on the library. The table names the
calls. The first part is one program,
[`examples/c/documents.c`](https://github.com/develooper1994/configforge/blob/dev/examples/c/documents.c),
which the test `example.documents` runs beside the commands: the bytes it
writes are theirs.

| Command | From C | Tested |
| ------- | ------ | ------ |
| `codec formats`, `codec list` | `cf_codec_at`, `cf_codec_kind`; every format, built or not: `cf_format_at`, `cf_format_option` | `example.documents` |
| `codec list --tag` | the bits of `cf_codec.caps`; `cf_codec_can_read` | `unit.test_codec` |
| `codec pairs` | `cf_format_holds`, `cf_format_limits`: what one format holds and the other does not | `example.documents` |
| `codec detect` | `cf_inspect_file`; bytes in memory: `cf_codec_detect` | `example.documents`, `unit.test_detect` |
| `codec check` | `cf_check_file`; bytes in memory: `cf_codec_check` | `example.documents`, `unit.test_detect` |
| `--schema`, `--message` | `cf_schema_codec`, and the codec it makes in the calls above and below | `unit.test_protobuf`, `codec.schema` |
| `codec dump`, `codec textconv` | `cf_dom_read`, then `cf_dom_first` and `cf_dom_next`; a value's place: `cf_dom_at` | `example.documents` |
| `codec format`, `codec convert` | `cf_dom_read`, then `cf_dom_write` | `example.documents` |
| `codec recode` | `cf_encoding_by_name`, `cf_encoding_recode`; `--check`: `cf_encoding_check` | `example.documents` |
| `diff` | two configurations and `cf_diff`, `cf_diff_text` or `cf_diff_json` | `example.documents` |
| `gen check` | `cf_builder_schema_file` and `cf_builder_create`; every error: `cf_builder_errors` | `unit.test_schema`, `unit.test_diag` |
| `gen build --target image`, `report` | `cf_image_write_with`, `cf_report_write` | `unit.test_image`, `unit.test_report` |
| `gen build --target <format>` | `cf_emit`, `cf_write_new_file` | `unit.test_emit` |
| `doctor explain`, `doctor dump` | of the running program's own configuration: `cf_explain`, `cf_inspect` | `unit.test_report` |
| `doctor lint`, `diff`, `history`, `blame`, `drift` | `cf_doctor.h`, the library `configforge_doctor` that the command is made of (D-41): `cf_doctor_lint` and `cf_doctor_diff` of configurations, `cf_doctor_lint_report` of a report in memory, `cf_doctor_contract_file` for `--schema`, and `cf_doctor_history_files`, `cf_doctor_blame_files` and `cf_doctor_drift_files` | `doctor.api` |

The commands add choices of their own to three of these:

* `codec convert` leaves out what the target cannot hold and names it, and
  puts a table's values before its arrays and its tables. `cf_dom_write`
  leaves nothing out: it refuses the document, and `cf_format_holds` says
  beforehand what the format lacks.
* `diff` compares an array as one value. The library's configuration has a
  key for each element, so `cf_diff` names the element.
* `cf_diff` also reports a value that is the same and comes from somewhere
  else (`CF_CHANGE_ORIGIN`), which two documents always are.

What stays with the programs, and why:

| Command | Why |
| ------- | --- |
| `gen --lang`, `gen build --target c` | writes source code, which a build does before there is a program |
| `doctor pull` | a client for a program that already serves its report (`cf_serve_report`) |
| `doctor import-*` | turn another tool's output into a report |
| `query` | SQLite's: the statement, its limits and its tables; a program that links SQLite asks it directly |
| `configforge` | finds and starts the others |
