# CWE: what holds each weakness

Every weakness of the CWE Top 25 and every member of CWE-658 ("Weaknesses in
Software Written in C"), with what holds it in the library (D-253). It is about
the C core under `lib/`, not the tools, the bindings or Doctor. Ids only: the
titles are on <https://cwe.mitre.org>. The rows are written by hand, and
`gate.cwe` fails when a cell names something that does not exist, a CWE the
library prints (`cf_reason_weakness`) has no row, or the table is out of order
(`scripts/check/cwe.py`). A row is a judgement, not a proof that the weakness is
not there.

**Listed in** is `top25`, `658`, both, or `library`: an id the library prints
that is in neither list.

**Held by**: `design` a decision; `test` a ctest name; `fuzz` a reader of
`tests/fuzz/libfuzzer.c`; `proof` a file of `tests/proofs`; `weakness` a row of
[known-weaknesses.md](known-weaknesses.md); `cert` a rule of
[Cert.md](Cert.md); `misra` a rule [Matrix.md](Matrix.md) has as clean, which
`gate.misra` keeps so; `review` a person reads for it at a release, and the note
says what; `n/a` the library has no such facility, and the note starts with the
`grep` that shows it.

A test for a memory or an integer weakness fails when AddressSanitizer or
UndefinedBehaviorSanitizer see it: the `sanitize` preset, which CI runs. A
`review` note that starts with `open:` marks what reading untrusted bytes can do
wrong and no test, fuzzer or proof covers.

Rows: 129.
Lists read: CWE Top 25 of 2026 and CWE-658, on 2026-12-22.

| CWE | Listed in | Held by | Note |
| --- | --------- | ------- | ---- |
| CWE-14 | 658 | `review` | not a reader's weakness: `cf_arena_wipe` and the report's wipe write through a volatile pointer (`cf_wipe_memset` in lib/base/src/alloc.c, `srv_wipe` in lib/config/src/diag/serve.c); `unit.test_wipe` shows that a released configuration holds no secret, not that every compiler keeps the wipe |
| CWE-20 | top25 | `test unit.test_weaknesses`; `test unit.test_fuzz`; `test unit.test_define`; `fuzz json`; `fuzz toml`; `fuzz ini`; `fuzz yaml`; `fuzz xml`; `fuzz properties`; `fuzz json5`; `fuzz cbor`; `fuzz msgpack` | each reader refuses what its format does not allow, and the contract checks the type and the range of what was read |
| CWE-22 | top25 | `design D-240`; `test unit.test_include` | a file named by a document is off by default and stays under a root; the check is of the path as written, so a symbolic link is followed (docs/Safety.md) |
| CWE-77 | top25 | `n/a` | `grep -rn -e "[^_a-z]system(" -e "popen(" -e "execl(" -e "execlp(" -e "execv(" -e "execvp(" -e "execve(" -e "posix_spawn" -e "ShellExecute" -e "CreateProcess[AW]*(" lib/*/src lib/*/include` prints nothing: the library builds no command |
| CWE-78 | top25 | `n/a` | `grep -rn -e "[^_a-z]system(" -e "popen(" -e "execl(" -e "execlp(" -e "execv(" -e "execvp(" -e "execve(" -e "posix_spawn" -e "ShellExecute" -e "CreateProcess[AW]*(" lib/*/src lib/*/include` prints nothing: the library starts no program and no shell |
| CWE-79 | top25 | `n/a` | `grep -rn -e "<html" -e "text/html" -e "<script" lib/*/src lib/*/include` prints nothing: no web page is made; the one answer over a socket is `application/json` |
| CWE-89 | top25 | `test unit.test_store`; `review` | a key and a value written as SQL come back as they are and change nothing else; in lib/config/src/bridge/store.c every statement is a literal and every key and value is bound, so read each new statement for that |
| CWE-94 | top25 | `design D-244`; `test unit.test_expr` | an expression is arithmetic and joining of texts, with no call, loop or name of code; it is off by default, and no document is run as a program |
| CWE-98 | top25 | `design D-240`; `test unit.test_include` | the library has no PHP; its own include is off by default, refuses a scheme, an absolute path and a path that leaves the root |
| CWE-119 | 658 | `test unit.test_weaknesses`; `test unit.test_fuzz`; `fuzz json`; `fuzz toml`; `fuzz ini`; `fuzz yaml`; `fuzz xml`; `fuzz properties`; `fuzz json5`; `fuzz cbor`; `fuzz msgpack` | the rows from CWE-120 to CWE-131 and from CWE-786 to CWE-788 say what holds each kind of access |
| CWE-120 | 658 | `test gate.symbols`; `cert STR31-C`; `test unit.test_edges` | the built library imports no `strcpy`, `strcat` or `gets`; a caller's buffer is measured or written up to its size |
| CWE-121 | top25, 658 | `test unit.test_weaknesses`; `test unit.test_fuzz`; `proof proof_fmt.c`; `proof proof_int_to_text.c`; `cert ARR30-C` | buffers on the stack have a fixed size and their writers take it |
| CWE-122 | top25, 658 | `weakness KW-01`; `weakness KW-17`; `weakness KW-34`; `test unit.test_weaknesses`; `test unit.test_fuzz`; `fuzz json`; `fuzz toml`; `fuzz ini`; `fuzz yaml`; `fuzz xml`; `fuzz properties`; `fuzz json5`; `fuzz cbor`; `fuzz msgpack` | a write past a block of the heap on crafted input |
| CWE-123 | 658 | `test unit.test_weaknesses`; `test unit.test_fuzz`; `cert ARR30-C`; `fuzz json`; `fuzz toml`; `fuzz ini`; `fuzz yaml`; `fuzz xml`; `fuzz properties`; `fuzz json5`; `fuzz cbor`; `fuzz msgpack` | no address is taken from a document; an index or an offset read from one is checked before it is used |
| CWE-124 | 658 | `test unit.test_fuzz`; `proof proof_fmt.c`; `proof proof_int_to_text.c`; `cert ARR30-C` | the proofs of the two writers hold that no byte outside the buffer is written, below it included |
| CWE-125 | top25, 658 | `weakness KW-25`; `weakness KW-26`; `weakness KW-36`; `weakness KW-40`; `test unit.test_weaknesses`; `test unit.test_fuzz`; `proof proof_bom.c`; `proof proof_blob_file.c`; `proof proof_infer.c`; `proof proof_text_to_int.c`; `fuzz json`; `fuzz toml`; `fuzz ini`; `fuzz yaml`; `fuzz xml`; `fuzz properties`; `fuzz json5`; `fuzz cbor`; `fuzz msgpack` | `test_weaknesses` reads each document from a block of exactly its own size |
| CWE-126 | 658 | `weakness KW-25`; `weakness KW-40`; `test unit.test_weaknesses`; `test unit.test_fuzz`; `proof proof_bom.c`; `proof proof_text_to_int.c` | documents that are cut short |
| CWE-127 | 658 | `weakness KW-73`; `test unit.test_weaknesses`; `test unit.test_fuzz`; `cert ARR30-C` | a read before the start of a line or a buffer |
| CWE-128 | 658 | `weakness KW-81`; `test unit.test_weaknesses`; `test unit.test_interpolate`; `cert INT30-C` | a size that wraps: bounds are written as a subtraction (SECURITY.md) |
| CWE-129 | 658 | `cert ARR30-C`; `test unit.test_fuzz`; `test unit.test_image` | the image reader takes indexes and offsets from its input, and its fuzz cases corrupt them |
| CWE-130 | 658 | `weakness KW-81`; `weakness KW-82`; `test unit.test_weaknesses`; `test unit.test_tlv`; `test unit.test_fuzz`; `fuzz cbor`; `fuzz msgpack` | a declared length is held to the bytes that are there |
| CWE-131 | 658 | `weakness KW-34`; `weakness KW-59`; `weakness KW-81`; `test unit.test_weaknesses`; `test unit.test_oom`; `cert MEM35-C` | a size computed short, tried with the crafted inputs of known-weaknesses.md and with each allocation failing |
| CWE-134 | 658 | `weakness KW-67`; `test unit.test_weaknesses`; `review` | a text from a document is an argument and never the format, and `cf_fmt` has no `%n`; the compiler does not check the formats of `cf_fmt`: `gate.fmt` does where the text is in the call, so read each new format that is not |
| CWE-135 | 658 | `design D-108`; `test unit.test_utf8_refused`; `test unit.test_encoding`; `test unit.test_unicode` | every text is UTF-8 inside; a length is in bytes, and another encoding is recoded before it is read |
| CWE-158 | 658 | `weakness KW-31`; `weakness KW-73`; `test unit.test_weaknesses`; `review` | a raw NUL in a JSON or INI document is refused and a key has a fixed set of bytes; read each use of a value's text as a C string, which stops at a NUL |
| CWE-170 | 658 | `weakness KW-73`; `test unit.test_weaknesses`; `test unit.test_edges`; `cert STR32-C` | input is read with its length, and every text the library writes is terminated |
| CWE-176 | library | `design D-108`; `weakness KW-51`; `test unit.test_utf8_refused`; `test unit.test_encoding` | bytes that are not UTF-8 are refused with their place (`cf_reason_weakness` of `CF_REASON_UTF8`) |
| CWE-188 | 658 | `test unit.test_image`; `test unit.test_alloc`; `cert POS39-C` | the image is written and read byte by byte as little-endian; the arena aligns a caller's buffer itself |
| CWE-190 | 658 | `weakness KW-22`; `weakness KW-59`; `test unit.test_numeric`; `test unit.test_expr`; `test unit.test_weaknesses`; `proof proof_text_to_int.c`; `cert INT30-C`; `cert INT32-C` | number readers, unit suffixes and expressions refuse an overflow |
| CWE-191 | 658 | `test unit.test_numeric`; `test unit.test_expr`; `proof proof_text_to_int.c`; `proof proof_int_to_text.c`; `cert INT30-C`; `cert INT32-C` | the smallest integer is negated through the unsigned type |
| CWE-192 | 658 | `cert INT31-C`; `test unit.test_numeric`; `test unit.test_c11` | `-Wconversion` and `-Wsign-conversion` are errors |
| CWE-193 | 658 | `test unit.test_edges`; `test unit.test_codec_edges`; `test unit.test_weaknesses`; `proof proof_fmt.c`; `proof proof_text_to_int.c` | limits are tried at the limit and one past it |
| CWE-194 | 658 | `cert STR34-C`; `test unit.test_encoding`; `test unit.test_utf8_refused` | a byte is made unsigned before it widens; the recoding tables are tried wherever they differ from ISO-8859-1 |
| CWE-195 | 658 | `cert INT31-C`; `test unit.test_numeric`; `test unit.test_fuzz` | a change of sign without a cast is an error of the compiler |
| CWE-196 | 658 | `cert INT31-C`; `test unit.test_numeric`; `test unit.test_c11` | a value past the signed range is refused, not converted |
| CWE-197 | 658 | `cert INT31-C`; `cert FLP34-C`; `test unit.test_c11`; `test unit.test_numeric`; `review` | a read refuses a value the target cannot hold; a cast written by hand silences the compiler, so read each new one |
| CWE-200 | top25 | `design D-13`; `design D-84`; `test unit.test_secrets`; `test unit.test_marker` | a secret's value is not in `explain()`, the value-blind report, a diff or the reason of a refusal; what writes the configuration out writes its values |
| CWE-242 | 658 | `test gate.symbols` | `gets` and the unbounded copies are on the gate's list of forbidden imports |
| CWE-243 | 658 | `n/a` | `grep -rn -e "chroot(" lib/*/src lib/*/include` prints nothing: no `chroot` |
| CWE-244 | 658 | `test unit.test_wipe`; `review` | `test_wipe` searches each block a configuration gives back to the program's allocator; read any other buffer that held a value and is released |
| CWE-269 | top25 | `n/a` | `grep -rn -e "setuid(" -e "setgid(" -e "seteuid(" -e "setegid(" -e "setreuid(" -e "setresuid(" -e "cap_set" -e "AdjustTokenPrivileges" lib/*/src lib/*/include` prints nothing: the library changes no privilege |
| CWE-284 | top25 | `design D-83`; `test unit.test_trusted` | a secrets directory, and a drop-in directory that asks, is refused when anyone but its owner, the owner's private group and root could change what it holds |
| CWE-287 | top25 | `n/a` | `grep -rn -e "authenticat" -e "login" lib/*/src lib/*/include` prints nothing: the library authenticates nobody |
| CWE-288 | top25 | `n/a` | `grep -rn -e "authenticat" -e "login" lib/*/src lib/*/include` prints nothing: there is no authentication for another path to go round |
| CWE-306 | top25 | `design D-123`; `test unit.test_serve` | the one request the library answers on a socket gets the value-blind report, and a full one is refused; who may connect is the program's to decide |
| CWE-362 | 658 | `design D-14`; `test unit.test_threads`; `test unit.test_live`; `cert CON43-C`; `cert FIO45-C` | snapshots do not change, and the `tsan` preset runs the thread tests; FIO45-C is the rule for a file another program changes between a check and an open |
| CWE-364 | 658 | `n/a` | `grep -rn -e "signal(" -e "sigaction(" lib/*/src lib/*/include` prints nothing: the library installs no signal handler |
| CWE-366 | 658 | `design D-14`; `test unit.test_threads`; `test unit.test_live`; `test unit.test_misreads`; `cert CON40-C` | what two threads both write is the reference count and the log of misreads, which are atomic, and what `cf_live` guards with its lock |
| CWE-374 | 658 | `review` | not a reader's weakness: read each callback type for `const` on what the library hands to it |
| CWE-375 | 658 | `design D-14`; `cert EXP40-C` | a read returns a pointer to `const` into a snapshot that does not change |
| CWE-400 | library | `design D-82`; `weakness KW-04`; `weakness KW-08`; `weakness KW-15`; `test unit.test_budget`; `test unit.test_complexity`; `test unit.test_weaknesses`; `review` | what a reader makes of a document is bounded by its size (D-82), and `test_complexity` holds that time does not grow with the square of the keys; read what each later pass allocates for each item (`cf_reason_weakness` of `CF_REASON_BUDGET`) |
| CWE-401 | 658 | `test unit.test_oom`; `test unit.test_oom_paths`; `weakness KW-55`; `cert MEM31-C` | each allocation is made to fail in turn, and no block may be left |
| CWE-403 | 658 | `design D-190`; `test unit.test_cloexec` | every descriptor the library keeps is close-on-exec, or not inheritable on Windows |
| CWE-409 | library | `design D-82`; `design D-197`; `test unit.test_budget` | expansion by aliases is bounded by the budget; a compressed document by the bound of D-197, which `unit.test_compress` tries in a build with `CF_WITH_COMPRESS` (`cf_reason_weakness` of `CF_REASON_UNPACK_BOMB`) |
| CWE-415 | 658 | `weakness KW-63`; `test unit.test_oom_paths`; `cert MEM30-C` | memory is freed with its arena and never part by part |
| CWE-416 | top25, 658 | `weakness KW-63`; `test unit.test_lifetime`; `test unit.test_live`; `cert MEM30-C` | `test_lifetime` frees what a builder was given before it creates, and `test_live` reads a snapshot held across a reload |
| CWE-434 | top25 | `n/a` | `grep -rn -e "multipart" -e "upload" lib/*/src lib/*/include` prints nothing: the library takes no upload |
| CWE-457 | 658 | `cert EXP33-C`; `test unit.test_fuzz` | the `msan` preset runs the tests with MemorySanitizer in CI |
| CWE-460 | 658 | `test unit.test_wrapper_callback` | C has no exceptions; a throw from a C++ callback is caught before it reaches C |
| CWE-462 | 658 | `test unit.test_keyspace`; `test unit.test_reason` | TOML refuses a key written twice and XML an attribute written twice; where a source may repeat a key, the later wins and `explain()` shows both |
| CWE-463 | 658 | `test unit.test_edges`; `test unit.test_weaknesses`; `cert STR32-C` | a text's end is its length; the lists ended by a NULL are the program's own |
| CWE-464 | 658 | `weakness KW-31`; `test unit.test_weaknesses`; `review` | a NUL an input adds does not shorten what is read by length; read each use of a value's text as a C string |
| CWE-466 | 658 | `test unit.test_fuzz`; `test unit.test_image`; `cert ARR30-C` | the pointers computed from offsets of an input are those of the image reader, held to the image |
| CWE-467 | 658 | `cert EXP44-C`; `cert MEM35-C` | `bugprone-sizeof-expression` is on |
| CWE-468 | 658 | `cert ARR39-C` | pointer arithmetic with a scaled offset is a finding of `clang-tidy` |
| CWE-469 | 658 | `cert ARR36-C` | a difference of two pointers is taken inside one buffer |
| CWE-474 | 658 | `design D-25`; `test gate.symbols`; `test unit.test_numeric.de_DE.UTF-8`; `test unit.test_numeric.tr_TR.UTF-8` | numbers, classes of bytes and formatting are the library's own, so no locale or C library changes what is read |
| CWE-476 | 658 | `weakness KW-64`; `test unit.test_null`; `test unit.test_oom`; `test unit.test_fuzz`; `cert EXP34-C`; `review` | held for what the public calls and the readers are given and for a failed allocation; read each lookup that may find nothing for a test of its answer |
| CWE-478 | 658 | `test check.weaknesses`; `review` | `-Wswitch-enum` is an error where a `switch` over an enum misses a value, with a default or without; read a `switch` over anything else that has no default |
| CWE-479 | 658 | `n/a` | `grep -rn -e "signal(" -e "sigaction(" lib/*/src lib/*/include` prints nothing: the library installs no signal handler |
| CWE-480 | 658 | `cert EXP45-C`; `cert EXP46-C` | `-Wlogical-op` and `bugprone-assignment-in-if-condition` are errors |
| CWE-481 | 658 | `cert EXP45-C` | an assignment in a condition is an error |
| CWE-482 | 658 | `test check.weaknesses` | `-Wunused-value` of `-Wall` is an error for a comparison whose result is not used |
| CWE-483 | 658 | `test check.weaknesses`; `misra 15.6` | `-Wmisleading-indentation` of `-Wall` is an error, every body has its braces, and `gate.format.c` holds the layout |
| CWE-484 | 658 | `test check.weaknesses` | `-Wimplicit-fallthrough` is an error on a compiler that has it, as those of CI do |
| CWE-495 | 658 | `design D-03`; `design D-14`; `cert EXP40-C` | what a read returns is `const` and borrowed from a snapshot; a caller who casts that away is outside the contract |
| CWE-496 | 658 | `test unit.test_lifetime` | a builder copies the names, paths and definitions it is given |
| CWE-502 | top25 | `weakness KW-05`; `weakness KW-11`; `test unit.test_weaknesses`; `test unit.test_fuzz` | no format makes an object or calls code: a tag names no type, and the image is data checked as it is read |
| CWE-558 | 658 | `n/a` | `grep -rn -e "getlogin" lib/*/src lib/*/include` prints nothing: no `getlogin` |
| CWE-560 | 658 | `n/a` | `grep -rn -e "umask(" lib/*/src lib/*/include` prints nothing: no `umask` |
| CWE-562 | 658 | `cert DCL30-C`; `test unit.test_lifetime` | what outlives a call is in an arena or in the caller's buffer |
| CWE-587 | 658 | `n/a` | `grep -rnE "\*[[:space:]]*\)[[:space:]]*0x[0-9a-fA-F]" lib/*/src lib/*/include` prints nothing: no fixed address is made a pointer |
| CWE-588 | 658 | `cert EXP36-C`; `cert EXP39-C` | a cast to a more strictly aligned type is an error |
| CWE-590 | 658 | `test unit.test_alloc`; `test unit.test_starve`; `cert MEM34-C` | the fixed arena frees nothing of the caller's buffer |
| CWE-617 | 658 | `design D-232`; `test gate.guarantees`; `weakness KW-13`; `weakness KW-80` | no source of lib/ calls `assert` or `abort` |
| CWE-663 | 658 | `design D-239`; `test gate.symbols`; `cert CON33-C` | no writable global and no `strtok`; an error's text comes from the library's own table |
| CWE-674 | library | `design D-37`; `weakness KW-03`; `weakness KW-12`; `weakness KW-24`; `test unit.test_weaknesses`; `test unit.test_codec_edges`; `fuzz json`; `fuzz toml`; `fuzz ini`; `fuzz yaml`; `fuzz xml`; `fuzz properties`; `fuzz json5`; `fuzz cbor`; `fuzz msgpack` | nesting is bounded by `CF_MAX_DEPTH` (`cf_reason_weakness` of `CF_REASON_DEPTH`) |
| CWE-676 | 658 | `test gate.symbols` | the gate's list of forbidden imports: locale functions, unbounded copies, `strtok`, the `printf` family |
| CWE-680 | 658 | `weakness KW-34`; `weakness KW-59`; `weakness KW-81`; `test unit.test_weaknesses`; `test unit.test_interpolate`; `cert INT30-C` | `test_interpolate` has the doubling chain that would wrap a 32-bit size |
| CWE-681 | 658 | `cert FLP34-C`; `cert INT31-C`; `test unit.test_c11`; `test unit.test_numeric` | a conversion that would lose the value is refused |
| CWE-685 | 658 | `test gate.fmt`; `cert EXP37-C` | every call has a prototype, and `gate.fmt` holds the number of arguments of each call of `cf_fmt`, `cf_error_set` and what is built on them to the conversions of its text |
| CWE-688 | 658 | `test gate.fmt`; `test check.fmt`; `cert EXP37-C` | the compiler checks fixed arguments; `gate.fmt` counts those a format takes and has GCC or Clang check their types |
| CWE-689 | 658 | `test unit.test_writefile`; `review` | `test_writefile` checks the mode a replaced file keeps, not the mode while it is written: the temporary of a file that exists is made 0600 (the `open` with `exists ? 0600 : 0666` in lib/platform/src/posix/file.c) |
| CWE-690 | 658 | `design D-237`; `test unit.test_oom`; `test unit.test_oom_paths`; `test unit.test_oom_decode`; `review` | held for the allocator's answer, made to fail at each call; read each other call that may answer NULL |
| CWE-693 | top25 | `test unit.test_marker`; `test unit.test_budget`; `test unit.test_trusted`; `test unit.test_include` | the protections the library has are redaction, the budget, trusted directories and the include root, and each has its test |
| CWE-694 | library | `test unit.test_reason`; `test unit.test_keyspace` | a key written twice (`cf_reason_weakness` of `CF_REASON_DUPLICATE_KEY`); see CWE-462 |
| CWE-704 | 658 | `cert EXP32-C`; `cert EXP36-C`; `cert EXP39-C` | a cast that drops `const` or raises the alignment is an error |
| CWE-733 | 658 | `review` | not a reader's weakness: the one code an optimiser may remove for security is the wipe; see CWE-14 |
| CWE-761 | 658 | `test unit.test_oom_paths`; `cert MEM34-C` | only what the allocator returned is released, as it was returned |
| CWE-762 | 658 | `test gate.symbols`; `cert MEM34-C` | only lib/base/src/alloc.c calls `malloc` and `free` |
| CWE-763 | 658 | `test unit.test_oom_paths`; `test unit.test_alloc`; `cert MEM34-C` | as CWE-761; the sanitizers of the `sanitize` preset report a release of anything else |
| CWE-768 | 658 | `misra 13.5` | no right side of a logical "and" or "or" has a side effect |
| CWE-770 | library | `design D-82`; `design D-245`; `weakness KW-53`; `weakness KW-82`; `test unit.test_budget`; `test unit.test_limits` | keys, names, depth and the whole document have limits, and a program may make them tighter (`cf_reason_weakness` of `CF_REASON_TOO_LONG`) |
| CWE-781 | 658 | `n/a` | `grep -rn -e "ioctl(" -e "DeviceIoControl" lib/*/src lib/*/include` prints nothing: the library has no driver and no I/O control code |
| CWE-782 | 658 | `n/a` | `grep -rn -e "ioctl(" -e "DeviceIoControl" lib/*/src lib/*/include` prints nothing: the library exposes no I/O control |
| CWE-783 | 658 | `test check.weaknesses`; `review` | `-Wparentheses` of `-Wall` is an error for the mixes it knows; read a new expression that mixes others (MISRA 12.1 is not clean) |
| CWE-785 | 658 | `n/a` | `grep -rn -e "realpath(" -e "getwd(" -e "getcwd(" -e "PathCanonicalize" -e "PathAppend" -e "PathCombine" -e "_fullpath(" -e "GetFullPathName" lib/*/src lib/*/include` prints nothing: no such function is called; a path is joined by the library's own bounded code |
| CWE-786 | 658 | `weakness KW-73`; `test unit.test_weaknesses`; `test unit.test_fuzz`; `cert ARR30-C` | see CWE-124 and CWE-127 |
| CWE-787 | top25, 658 | `weakness KW-01`; `weakness KW-17`; `weakness KW-34`; `test unit.test_weaknesses`; `test unit.test_fuzz`; `proof proof_fmt.c`; `proof proof_int_to_text.c`; `fuzz json`; `fuzz toml`; `fuzz ini`; `fuzz yaml`; `fuzz xml`; `fuzz properties`; `fuzz json5`; `fuzz cbor`; `fuzz msgpack` | a write outside its buffer on crafted input |
| CWE-788 | 658 | `weakness KW-25`; `weakness KW-40`; `test unit.test_weaknesses`; `test unit.test_fuzz`; `cert ARR30-C` | see CWE-122 and CWE-126 |
| CWE-789 | 658 | `design D-82`; `weakness KW-53`; `weakness KW-82`; `test unit.test_budget`; `test unit.test_weaknesses`; `test unit.test_interpolate`; `review` | a declared length allocates nothing before the bytes are there, and the tests hold the bounds of D-82 and D-77; read each allocation whose size an input gives |
| CWE-805 | 658 | `weakness KW-81`; `test unit.test_weaknesses`; `test unit.test_tlv`; `cert ARR38-C`; `fuzz cbor`; `fuzz msgpack` | a length from an input is checked against what is left |
| CWE-806 | 658 | `cert STR31-C`; `cert ARR38-C`; `test unit.test_edges`; `proof proof_fmt.c`; `proof proof_int_to_text.c` | a writer takes the capacity of the destination, never the length of the source |
| CWE-822 | 658 | `design D-28`; `test unit.test_image`; `test unit.test_fuzz` | no input holds a pointer: the image holds offsets, and each is checked |
| CWE-823 | 658 | `test unit.test_image`; `test unit.test_fuzz`; `cert ARR37-C` | offsets of an image past its end are refused |
| CWE-824 | 658 | `cert EXP33-C`; `test unit.test_oom` | an uninitialized read is a finding of the compiler, `cppcheck` and the `msan` preset |
| CWE-825 | 658 | `weakness KW-63`; `test unit.test_lifetime`; `test unit.test_live`; `test unit.test_reader`; `cert MEM30-C` | a snapshot lives while anyone holds it |
| CWE-828 | 658 | `n/a` | `grep -rn -e "signal(" -e "sigaction(" lib/*/src lib/*/include` prints nothing: the library installs no signal handler |
| CWE-839 | 658 | `test unit.test_define`; `test unit.test_numeric`; `cert INT31-C`; `review` | a range has both its ends checked; read each new check of a signed index or length for its lower end |
| CWE-843 | 658 | `test unit.test_value`; `test unit.test_null`; `cert EXP39-C` | a value carries its type, and a getter of another type returns the fallback |
| CWE-862 | top25 | `design D-42`; `test unit.test_write` | a write needs the program's grant for the source |
| CWE-863 | top25 | `design D-42`; `design D-83`; `test unit.test_write`; `test unit.test_trusted` | a write is judged by the contract and the key's policy, as a read would be |
| CWE-910 | 658 | `cert FIO46-C`; `review` | read each `close` for a later use of the descriptor or handle |
| CWE-911 | 658 | `design D-14`; `test unit.test_threads`; `test unit.test_live`; `test unit.test_reader`; `cert CON40-C` | the count of a snapshot is atomic, and the sanitizers report a count that ends too soon or never |
| CWE-918 | top25 | `n/a` | `grep -rn -e "socket([AP]F_" -e "[^_a-z]connect(" -e "getaddrinfo(" -e "gethostbyname(" lib/*/src` prints nothing: the library opens no connection, and an include with a scheme is refused |
| CWE-1325 | 658 | `design D-77`; `design D-82`; `test unit.test_budget`; `test unit.test_interpolate`; `test unit.test_dirlimits`; `review` | what a reader makes of a document is bounded (D-82), and so is the value a reference makes, per value and in all (D-77); a directory has a limit of files; read each allocation made once for each item of an input |
| CWE-1335 | 658 | `cert INT34-C`; `test unit.test_cbor`; `test unit.test_msgpack`; `fuzz cbor`; `fuzz msgpack` | `-Wshift-overflow=2` is an error; the binary readers build lengths by shifts, where the `sanitize` preset reports an invalid one |
| CWE-1341 | 658 | `weakness KW-63`; `test unit.test_oom_paths`; `cert MEM30-C`; `cert FIO46-C` | a resource is released by the one that holds it, on every path the sweep reaches |
| CWE-1429 | 658 | `n/a` | `grep -rn -e "/dev/mem" -e "ioperm(" -e "iopl(" -e "outb(" -e "inb(" lib/*/src lib/*/include` prints nothing: the library has no hardware interface |
