# Performance

What the library costs, measured, with the machine and the compiler
beside every number. A change that is meant to make something faster is
judged against the numbers here, and adds its own.

## Lead lines

ConfigForge against the best other library of each format, on the `mixed`
document at 16 MiB: written by `scripts/bench/lead.py` from `bench/lead.json`.

<!-- bench:lead:begin -->
- **JSON memory:** 148.9x simdjson-ondemand
- **TOML parse:** 4.3x tomlpp
- **TOML memory:** 3.4x tomlpp
- **INI parse:** 3.2x inih
- **YAML memory:** 1.6x libyaml
- **YAML parse:** 1.4x libyaml
- **CBOR parse:** 1.3x tinycbor
- INI memory: behind inih by 2.1x
- XML parse: behind expat by 2.1x
- CBOR memory: behind tinycbor by 2.1x
- XML memory: behind expat by 2.4x
- JSON parse: behind simdjson-ondemand by 5.5x

The measurements behind these lines, with the machine and compiler, are below.
<!-- bench:lead:end -->

## The benchmark

The benchmark is `bench/bench.c`. It is not a test and not a gate and
is not built by default:

```sh
cmake -B build-bench -DCMAKE_BUILD_TYPE=Release -DCF_BUILD_BENCH=ON
cmake --build build-bench --target cf_bench
build-bench/bench/cf_bench docs            # 1 and 16 MiB of each format
build-bench/bench/cf_bench docs --large    # and 256 MiB
build-bench/bench/cf_bench docs json cbor  # only these formats
```

Release, or the numbers are the debug build's. The other cases of the
benchmark (`cf_bench`, `files`, `reload`, `define`, `emit`) measure
configurations of thousands of keys, and D-76 has their sizes.

## Allocation

### Where a builder load spends time

Ubuntu 26.04.1 VM, GCC 15.2, Release `-O2`. Each mixed 16 MiB document
went through builder creation, key resolution and release. Before P-4,
the byte-at-a-time wipe accounted for much of the cost of freeing an arena.
The percentages below are perf self samples. Asked is the counting
allocator's total, and the last column estimates superseded candidate
arrays from their allocation sizes.

| Format | Calls | Asked (MiB) | malloc + free (%) | Arena alloc (%) | Arena free (%) | Superseded arrays (MB, est.) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| JSON | 12,727 | 443 | 0.31 | 0.78 | 9.7 | 156 |
| YAML | 11,788 | 424 | 0.30 | 0.65 | 15.4 | 101 |
| TOML | 12,520 | 410 | 0.25 | 0.57 | 10.7 | 72 |
| CBOR | 17,518 | 566 | 0.38 | 0.68 | 11.4 | 205 |
| INI | 11,360 | 404 | 0.45 | 1.10 | 11.2 | 100 |
| XML | 8,047 | 172 | 0.81 | 0.63 | 7.0 | 3 |

**Wipe (0), kept.** Each used block region is zeroed with `memset`
through a volatile function pointer. The table gives Callgrind
instructions for 1 MiB and the better of two wall times for 16 MiB.

| Linux builder load | Metric | Before (`8ef51e9`) | After (`d32708a`) |
| --- | --- | ---: | ---: |
| JSON mixed, 1 MiB | instructions | 569,665,696 | 430,337,353 |
| CBOR mixed, 1 MiB | instructions | 673,817,626 | 494,910,137 |
| JSON many-tiny, 1 MiB | instructions | 1,820,347,853 | 513,607,893 |
| JSON mixed, 16 MiB | seconds | 1.16 | 1.04 |
| YAML mixed, 16 MiB | seconds | 1.16 | 1.07 |
| INI mixed, 16 MiB | seconds | 0.98 | 0.89 |
| JSON many-tiny, 16 MiB | seconds | 1.66 | 0.47 |
| YAML many-tiny, 16 MiB | seconds | 2.11 | 0.71 |
| CBOR many-tiny, 16 MiB | seconds | 2.06 | 0.54 |
| INI many-tiny, 16 MiB | seconds | 1.80 | 0.49 |

On many-tiny, arena release took 47–73% of perf samples before the
wipe change. A reusable arena would also need wiping. The profile
put libc allocation and release below 1% on every mixed 16 MiB load,
so P-4 closed the mimalloc comparison without running it.

### Windows builder loads after the wipe change

Windows x64, Intel Core i7-10750H, MSVC 19.52.37029, Ninja Release
(`/O2`), built-in YAML. CMake could not find Expat. The library is
`d32708a`. Run `cf_bench allocation` with `CF_BUILD_BENCH=ON`.
Each row totals one pass over the generated input. Each tiny document
gets its own builder and configuration. The time is the fastest of three
passes, including release and excluding input generation. Bytes asked
and arena slack are sums over loads. Slack counts unused block capacity.
Superseded key-space arrays still count as used.

| Format | Document | MiB | Loads | Allocator calls | Bytes asked | Capacity minus used (bytes) | Best of 3 (s) |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| json | mixed | 1 | 1 | 812 | 29266232 | 18056 | 0.066 |
| json | many-tiny | 1 | 21907 | 153349 | 499129088 | 187458504 | 0.047 |
| json | mixed | 16 | 1 | 12729 | 464762944 | 72600 | 1.338 |
| json | many-tiny | 16 | 350322 | 2452254 | 7981736448 | 2997693496 | 1.293 |
| yaml | mixed | 1 | 1 | 752 | 17171408 | 13544 | 0.072 |
| yaml | many-tiny | 1 | 25736 | 180152 | 586369024 | 219035856 | 0.078 |
| yaml | mixed | 16 | 1 | 11790 | 444904736 | 56032 | 1.600 |
| yaml | many-tiny | 16 | 411573 | 2881011 | 9377279232 | 3502811688 | 1.636 |
| toml | mixed | 1 | 1 | 826 | 26511944 | 40960 | 0.066 |
| toml | many-tiny | 1 | 24465 | 171255 | 557410560 | 153104800 | 0.053 |
| toml | mixed | 16 | 1 | 12521 | 429669712 | 113384 | 1.563 |
| toml | many-tiny | 16 | 391185 | 2738295 | 8912759040 | 2448053152 | 0.718 |
| cbor | mixed | 1 | 1 | 1208 | 38431824 | 26272 | 0.062 |
| cbor | many-tiny | 1 | 26061 | 182427 | 593773824 | 222786232 | 0.038 |
| cbor | mixed | 16 | 1 | 19418 | 601566920 | 143920 | 1.200 |
| cbor | many-tiny | 16 | 416751 | 2917257 | 9495254784 | 3562631728 | 0.600 |
| ini | mixed | 1 | 1 | 725 | 26611648 | 12952 | 0.038 |
| ini | many-tiny | 1 | 25655 | 179585 | 584523520 | 219504904 | 0.036 |
| ini | mixed | 16 | 1 | 11362 | 423135768 | 56824 | 0.736 |
| ini | many-tiny | 16 | 410326 | 2872282 | 9348867584 | 3510741560 | 0.812 |

### Windows allocation policy trials

All three sizing candidates were reverted. Each row compares a trial
with its baseline. Times are best of three. Peak is the maximum live requested
bytes in one configuration, measured separately from timing.

| Candidate | 16 MiB mixed load | Baseline → trial (s) | Peak that ruled it out | Baseline → trial (bytes) |
| --- | --- | ---: | --- | ---: |
| (2) Next block sized from input | INI | 0.803 → 1.774 | each tiny document | 22,784 → 32,960 |
| (1) Doubling blocks, 256 KiB cap | JSON | 0.891 → 0.949 | each tiny document | 22,784 → 28,864 |
| (3) Candidate capacity from input | CBOR | 1.089 → 1.314 | YAML mixed, 1 MiB | 17,171,360 → 34,158,560 |

On 16 MiB JSON, doubling cut allocator calls from 12,729 to 217 but
increased unused arena capacity from 72,600 to 1,467,288 bytes. On
16 MiB CBOR the capacity estimate saved 110,990,080 requested bytes.
Neither trial sped up any mixed 16 MiB read. The card records all
five formats, both document sizes and both workloads. P-4's trial tables (docs/plan/Done.md, "Before 1.9.0"; the card's text is in git)

## Large documents

A format library is also handed megabytes: a JSON export, a CBOR dump.
`cf_bench docs` reads one document of each format at 1, 16 and (with
`--large`) 256 MiB, through the public codec API (`cf_codec_decode`)
into a sink that only counts what it is given, and prints one line per
format and size: the median of the runs, in MiB of document per second.

The documents are made by the benchmark itself, the same bytes every
run (a fixed seed), so no large file is committed. A document is
records until it is the size asked. A record has:

* a string of 40 to 240 bytes, and once in 64 records one of 16 to 64 KiB;
* a string with escapes (`\n`, `\t`, `\"`, `\\`, `é`, and `\/` in
  JSON and YAML), in the formats that have them, and the same bytes
  raw in CBOR;
* a string of 200 bytes that is non-ASCII UTF-8 (two, three and four
  byte sequences) in a record of every four;
* 8 to 31 small numbers, a fifth of them negative;
* once in 16 records, a chain of 8 to 23 nested tables (within
  `CF_MAX_DEPTH`).

The records sit side by side under one top-level table, so a document
is wide as well as deep. JSON is minified in one record and indented in
the next; YAML quotes its strings in every other record and writes its
numbers as a block in one and a flow sequence in the next; INI cannot
escape, and writes its strings as they are, a number to a line. The
numbers are the codec's alone: no configuration is built, so the
flattener's bound (D-82) is not what a document meets here, only each
reader's own limits, and none of them refused 256 MiB.

### The other formats (X-15, X-16)

The same records in the formats that came after CBOR, with CBOR and JSON
beside them. MiB of document per second, medians; one virtual machine (Xeon,
2.10 GHz, Linux), GCC 13.3 and Clang 18.1, Release. A binary document of one
size holds more or fewer records than a text one, so a row says how fast bytes
are read and not how fast the same content is.

| Format | GCC, 1 MiB | GCC, 16 MiB | Clang, 1 MiB | Clang, 16 MiB |
| ------ | ---------- | ----------- | ------------ | ------------- |
| MessagePack | 1983 | 1554 | 1695 | 1303 |
| Avro | 1809 | 1364 | 1684 | 1264 |
| CBOR | 1772 | 1396 | 1821 | 1374 |
| UBJSON | 1727 | 1359 | 1584 | 1228 |
| Bencode | 1588 | 1218 | 1528 | 1172 |
| BSON | 1553 | 1196 | 1541 | 1166 |
| Smile | 1517 | 1192 | 1610 | 1239 |
| Ion | 1481 | 1127 | 1457 | 1067 |
| Property list, binary | 950 | 754 | 955 | 740 |
| JSON | 576 | 442 | 557 | 418 |
| Property list, XML | 448 | 362 | 426 | 350 |
| HCL | 354 | 212 | 364 | 205 |
| HOCON | 299 | 177 | 302 | 178 |
| KDL | 245 | 146 | 242 | 148 |

HCL, HOCON, KDL and both property lists hold their values in a tree before
they give them out, since a later line may add to an earlier table or an
object may be anywhere in the file; the others give each value as it is read.
KDL's reader looks at every byte twice, because a few characters may not stand
in a document even in a comment. `cf_bench docs <format>` measures again;
`cf_bench docs-same` checks that every format says the same.

### Text in place (X-17)

Instructions per byte of a 1 MiB document of the comparison's, GCC 13.3, before
and after JSON's and TOML's readers hand a plain string over where it lies, to
a sink that sets `CF_SINK_TEXT_LENT`; the
last two columns are the change with GCC and with Clang 18.1.

| Document | Before | After | GCC | Clang |
| -------- | ------ | ----- | --- | ----- |
| JSON `mixed` | 133.7 | 120.1 | -10.2% | -10.3% |
| JSON `records` | 47.0 | 44.8 | -4.7% | -4.9% |
| JSON `table-wide` | 116.8 | 103.4 | -11.4% | -11.3% |
| JSON `strings-plain` | 12.8 | 12.5 | -2.8% | -3.4% |
| JSON `strings-escape` | 219.4 | 219.0 | -0.2% | -0.2% |
| JSON `numbers-edge` | 398.9 | 398.9 | 0.0% | 0.0% |
| TOML `mixed` | 208.6 | 195.0 | -6.5% | -6.5% |
| TOML `records` | 68.9 | 54.2 | -21.4% | -22.2% |
| TOML `strings-plain` | 23.5 | 13.8 | -41.0% | -40.4% |
| TOML `strings-utf8` | 154.3 | 50.1 | -67.6% | -71.2% |
| TOML `strings-escape` | 202.6 | 202.8 | +0.1% | -1.7% |
| TOML `numbers-edge` | 434.7 | 434.8 | 0.0% | 0.0% |

YAML's quoted strings were tried the same way and gained 1%; that change was
taken back.

### Baseline, before any change (P-1)

| | |
| --- | --- |
| Machine | Intel Core i7-10750H, 2.6 GHz, 32 GB, Windows 11 |
| Compiler | MSVC 19.5 (Visual Studio 18), `/O2 /Ob2 /DNDEBUG`, Release |
| Library | the 1.8.0 tree at P-1: every format built in; YAML by the backend this build finds |
| Timer | `clock()`: CPU time. 1 MiB is timed 16 decodes at a time |

MiB of document per second, median (runs: 9 at 1 MiB, 5 at 16, 3 at
256):

| Format | 1 MiB | 16 MiB | 256 MiB |
| ------ | ----: | -----: | ------: |
| INI | 1455 | 1232 | 1045 |
| CBOR | 400 | 381 | 285 |
| JSON | 195 | 211 | 201 |
| TOML | 159 | 115 | 110 |
| YAML | 115 | 101 | 99 |

What the numbers say, and no more than they say:

* INI reads five times faster than JSON; YAML and TOML are the slow ones, by about half.
* CBOR and INI slow as the document outgrows the cache (CBOR 400 to
  285); JSON, YAML and TOML hardly move. A time that grows with size
  where the work per byte should not is a cost of memory, not of a scan.
* The spread within a format (best against median, on a laptop) is
  10 to 20 percent: a change below that is not a result.

### The same on Linux, GCC and Clang

The same machine, WSL 2 (Ubuntu 26.04), GCC 15.2 and Clang 21.1, a
Release build with the optimisation level replaced; medians, MiB/s.

| Format | GCC -O2 1 MiB | 16 MiB | GCC -O3 1 MiB | 16 MiB | Clang -O2 1 MiB | 16 MiB | Clang -O3 1 MiB | 16 MiB |
| ------ | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| INI | 1703 | 1588 | 1931 | 1686 | 1894 | 1781 | 1842 | 1663 |
| CBOR | 707 | 635 | 728 | 655 | 781 | 675 | 800 | 684 |
| JSON | 302 | 291 | 342 | 329 | 223 | 220 | 222 | 219 |
| TOML | 243 | 233 | 233 | 223 | 215 | 210 | 216 | 212 |
| YAML | 185 | 179 | 189 | 185 | 159 | 155 | 170 | 168 |

* GCC reads JSON a third faster than Clang (291 against 220 MiB/s at
  -O2); Clang reads CBOR and INI faster. The compiler alone moves a
  format by up to a third: a change is compared under one compiler.
* -O3 gives GCC's JSON 13 percent and TOML nothing (a little less);
  Clang's -O3 changes nothing beyond the spread but YAML's 8 percent.
* Every Linux build reads one and a half to three times as fast as
  MSVC's: what the MSVC numbers measure is partly MSVC.

Where the time goes inside each reader is the profile below.

### The profile

One command takes the profile, from HEAD, on every place it can reach and
with every profiler that is there ([Maintaining](Maintaining.md), "The tools that check the code", group 13):

```sh
python scripts/work/profile.py json yaml toml cbor ini           # all reachable places
python scripts/work/profile.py --host cfvm --wsl --windows json  # or named ones
```

It builds `cf_bench` with symbols (RelWithDebInfo, `-O2 -g
-fno-omit-frame-pointer`; MSVC on Windows) and writes one Markdown file in
`CF_WORK` - for each format the top six functions by time (perf with
`cpu-clock`, hardware events when the kernel has them; on Windows Visual
Studio's collector read with `xperf`, no administrator rights), by
instructions (callgrind), cache misses (cachegrind), the peak and the
count of allocations (heaptrack, else massif) and the loops GCC did not
vectorize in the source files of the top functions - and one summary
line per format on the screen. A tool or place that is missing is one
`skipped:` line and the run goes on. The tables below were taken this
way, first by hand.

Each format's top functions are written below, with the compiler and
its flags, and the compiler's vectorization report for the scans the
profile names (GCC `-fopt-info-vec-all`, Clang `-Rpass=loop-vectorize`
and `-Rpass-missed=loop-vectorize`). The baseline is taken at `-O2` with
GCC and Clang, and once at `-O3` for the record.

The distribution here has no `perf`; the profile was taken with
Valgrind's callgrind instead (instructions, not time: the same ranking
for code that does not wait on memory), GCC 15.2 `-O2 -g`, `cf_bench docs
<format>` at 1 and 16 MiB:

```sh
valgrind --tool=callgrind --callgrind-out-file=cg-json.out build-prof/bench/cf_bench docs json
callgrind_annotate --inclusive=no cg-json.out | head -30
```

| Format | Top functions (self) | Share |
| ------ | -------------------- | ----: |
| JSON | `js_string` (json.c), and its inlined `memcpy` | 79 + 3 % |
| | `js_space`, `js_value`, `cf_text_to_u64` | 4, 3, 2 % |
| TOML | `toml_string` (toml.c) | 80 % |
| | `toml_value`, `toml_digits`, `cf_text_to_u64` | 3, 2, 2 % |
| YAML | `yp_quoted`, `yp_is_key` (yamlparse.c) | 36, 25 % |
| | `yp_plain_line`, `yp_plain_stop`, `yp_plain` | 9, 7, 4 % |
| CBOR | `cf_vformat` (port.c), `cf_text_is_utf8` (blob.c), `cf_u64_to_text` | 34, 25, 13 % |
| | `cbor_item`, `cbor_head_read` | 7, 5 % |
| INI | `ini_decode`, `ini_trim` (ini.c) | 68, 9 % |

The same, by time, on a Linux virtual machine (VMware, Ubuntu 26.04,
4 cores, GCC 15.2 `-O2 -g -fno-omit-frame-pointer`) with `perf record -e
cpu-clock -F 4000 -g`, self time:

| Format | Top functions by time | Share |
| ------ | --------------------- | ----: |
| JSON | `js_string`, `js_value`, `js_space` | 76, 5, 4 % |
| TOML | `toml_string`, `toml_value`, `toml_find` | 71, 4, 3 % |
| YAML | `yp_quoted`, `yp_is_key`, `yp_plain_line` | 43, 19, 7 % |
| CBOR | `cf_text_is_utf8`, `cf_vformat`, `cf_u64_to_text` | 32, 24, 10 % |
| INI | `ini_decode`, `ini_trim` | 64, 7 % |

Time agrees with the instruction counts on every format but one: in CBOR
the UTF-8 check is first by time (32 against 25 %), a sign that it waits
on memory. A virtual machine gives perf no hardware counters unless the
host lets it (VMware: "Virtualize CPU performance counters"); `cpu-clock`
sampling works without them, cycles and cache events do not.

On Windows, without administrator rights: Visual Studio's collector
samples the program, and the Windows Performance Toolkit's `xperf` turns
the trace into a table (MSVC RelWithDebInfo, `cf_bench docs json`):

```bat
VSDiagnostics.exe start 7 /launch:cf_bench.exe /launchArgs:"docs json" /loadConfig:"<Collector>\AgentConfigs\CpuUsageHigh.json"
VSDiagnostics.exe stop 7 /output:json.diagsession
rem a .diagsession is a zip; its sc.user_aux.etl is the trace
set _NT_SYMBOL_PATH=<the directory of cf_bench.pdb>
xperf -i sc.user_aux.etl -symbols -o json-prof.txt -a profile -detail
```

| Format | Top functions by time, MSVC | Share |
| ------ | --------------------------- | ----: |
| JSON | `js_string`, `js_put`, `memcpy` (vcruntime) | 52, 24, 10 % |

MSVC keeps `js_put` - the append of each byte to the value - a call of
its own, a quarter of the time, where GCC and Clang inline it into
`js_string`: part of why MSVC reads JSON at 200 MiB/s and GCC at 290.

The weekly benchmark profiles JSON, YAML, TOML, CBOR and INI. Download
the run's `bench-profile` artifact, then run
`python3 scripts/bench/profdiff.py old.json new.json` to see which
functions' shares moved. The comparison covers the displayed rows only;
an appeared or gone row can mean the function moved across the top-six cut.

What it answers for P-3: in JSON and TOML four fifths of the work is the
string scan - the search for a quote, a backslash and a control byte -
and in YAML the quoted scan and the key test are three fifths: those are
the scans a word at a time is for. CBOR is the exception: its time is
not a scan but text made for each value (`cf_vformat` and
`cf_u64_to_text`, an array index written as a name) and the UTF-8
check of every string; the first is work to remove, not to speed up.
INI is already fast and its time is its one loop.

### Why a document is slow: the procedure

`profile.py` says where this library's time goes. `scripts/bench/counters.py`
says why, beside a rival or beside the build before, on one document. Use it for
every change made for speed, in this order.

1. **The machine.** `python3 scripts/bench/counters.py --check`. Hardware
   counters: yes, load under 0.5, no battery; the last column says what to do
   about each. Without counters go on, but a wrong guess of a branch is then
   valgrind's model of one, and what waits on memory is not seen.
2. **The programs and the documents**, once:

   ```sh
   cmake -S . -B build-bench -DCMAKE_BUILD_TYPE=Release -DCF_BUILD_BENCH=ON
   cmake --build build-bench --target cf_bench --parallel
   mkdir -p build-prof/docs && build-bench/bench/cf_bench --emit-docs build-prof/docs --size 1
   cmake -DLIBS=$PWD/build-prof/libs -P scripts/bench/fetch.cmake
   cmake -S bench/compare -B build-cfb -DCF_BENCH_LIBS=$PWD/build-prof/libs \
       -DCF_BENCH_SYMBOLS=ON
   cmake --build build-cfb --target cfb_compare --parallel
   ```

3. **Beside the rival that is ahead.** One document at a time:

   ```sh
   python3 scripts/bench/counters.py --exe build-cfb/cfb_compare \
       --lib configforge,simdjson-ondemand,yyjson \
       --doc build-prof/docs/json-whitespace-1.json --keep build-prof/perf \
       --out build-prof/why.md
   ```

4. **Read it by this table**, and write the cause down before any code:

   | What it shows | What it is | What helps |
   | ------------- | ---------- | ---------- |
   | more instructions a byte than the rival, the same instructions a cycle | more work | a wider step, one pass for two, a test that is made twice |
   | wrong guesses with a fifth of the cycles or more | a branch the data decides | a mask or a table for the branch, the common case first |
   | few instructions a cycle, few wrong guesses, few misses | each step waits for the one before | two independent streams, a shorter chain |
   | few instructions a cycle, many L1d misses | memory | touch less, in order; smaller records |
   | the same all over, and still slower | the measurement | step 1 again |

   "Their cycles, about" takes 15 cycles for a wrong guess (`--penalty`).
5. **The line.** `perf annotate --stdio -i build-prof/perf/<case>.data <function>`.
6. **The change, and one at a time.** Keep the build before
   (`cp build-cfb/cfb_compare build-prof/before`). `build-cfb/configforge*` is made
   when CMake configures: remove it and configure again, or the old library is
   measured.
7. **The verdict**, with every document of the format and not only the one the
   change is for:

   ```sh
   python3 scripts/bench/counters.py --exe build-prof/before --exe build-cfb/cfb_compare \
       --no-functions $(printf -- '--doc %s ' build-prof/docs/json-*-1.json)
   ```

   Ten rounds, the two in turn on one processor. "faster" and "slower" need 1%
   and nine rounds of ten; "not proven" is no change. The change stays with 5%
   in its own cell with GCC and with Clang (`-DCMAKE_C_COMPILER=clang
   -DCMAKE_CXX_COMPILER=clang++`), and nothing "slower".
8. **What was found goes into the decision**, a change that was left too, with
   its numbers and the processor's name.

WebAssembly has no counters: `node --cpu-prof` on a program that reads the
document through the module names its functions, and the time decides.

### The word-at-a-time backend of lanes (P-2)

`cf_bench lanes` runs each span operation of lanes' word backend against
its scalar loop, on spans of 8 to 4096 bytes, and prints the ratio (above 1
is faster). The rule that decides what the word backend keeps: an operation
keeps its word body when it is at least 5% faster than the loop on the
spans of 64 bytes and longer, for every kind of input measured, and loses
by no more than 5% on 16 bytes; otherwise its table entry is the scalar
function (`LANES_SWAR_KEEP_*` in `lib/lanes/src/swar.c`). The numbers are
GCC 15.2, `-O2`, x86-64, a shared Linux machine (WSL, 12 logical CPUs, other
builds running: figures on the shortest spans move by 10 to 15% from run to
run), `swar64`, best of fifteen short runs:

| Operation, input | 8 | 16 | 64 | 256 | 4096 | Kept |
| ---------------- | -: | -: | -: | -: | ---: | ---- |
| `find_byte`, no match | 2.1 | 2.0 | 3.5 | 3.2 | 2.8 | yes |
| `find_lt` (0x20), none | 2.0 | 2.1 | 3.4 | 2.6 | 2.9 | yes |
| `ascii_run`, all ASCII | 1.7 | 2.0 | 5.7 | 7.2 | 7.1 | yes |
| `count_byte`, one in eight | 2.3 | 1.4 | 1.7 | 1.9 | 1.9 | yes |
| `find_any`, four blanks, none | 0.8 | 0.9 | 0.9 | 1.4 | 1.8 | no |
| `find_any`, JSON stops, none | 0.9 | 0.9 | 1.0 | 1.3 | 2.4 | no |
| `utf8_valid`, ASCII | 1.3 | 1.6 | 6.1 | 5.8 | 11.4 | no |
| `utf8_valid`, a 2-byte letter in 12 | 0.6 | 0.7 | 0.9 | 0.9 | 0.9 | no |
| `utf8_valid`, dense 3-byte | 0.7 | 0.8 | 0.9 | 1.0 | 1.0 | no |

`find_any` and `utf8_valid` win on long and on ASCII spans and lose or tie
on short and on non-ASCII ones, so by the rule they keep the loop for now;
their word bodies stay in the file and P-3 measures them on the readers' own
inputs (JSON strings, the CBOR text check), which is what decides a caller.
`find_any` takes a set apart on every call and so wins only from 128 bytes
(`LANES_SWAR_ANY_MIN`); caching the shape in `lanes_set` would change A-2's
struct and is the maintainer's to decide when P-3's numbers ask for it.
MSVC and Clang are judged by CI and a later run: only GCC is in this table.

### Eight-digit conversion (P-16)

Run `cf_bench lanes digits8` to compare scalar and the configured word
backend on identical buffers of eight-digit groups. The two rows cover
all-valid input and a non-digit in the last byte of every group. Before
timing, the command compares each group's success flag and numeric
output; a mismatch is reported as `DIFFER` with a nonzero exit status.

The separate [seeded P-16 pilot](https://github.com/develooper1994/configforge/blob/ee13d7401ac5a294f229d7aca3fd62add13aeaca/evidence/2.2.0/p16-digits8/README.md)
records the machine, compiler, raw samples and additional input mixes.
Its timings are for the conversion primitive, not for a complete parser,
and do not establish speedups on other targets. A backend that falls
back to scalar is comparing two scalar paths.

### The readers' runs, a word at a time (P-3)

Instructions of one read of a 4 MiB document, in millions, before and after
the round of 2.4.0, with GCC 13.3.0 and Clang 18.1.3 (`cfb_compare --mode
count` under callgrind, the flags the library ships with). What changed: the
UTF-8 check of a document takes ASCII sixteen bytes at a time and any other
character by the length of its sequence; an escape is decoded without a call
a digit; a space is passed over before the other blanks are asked for; and
the inside of a TOML comment is a run like a string's (D-258).

| Document | GCC before | after | | Clang before | after | |
| -------- | ---------: | ----: | -: | -----------: | ----: | -: |
| CBOR `mixed` | 285.0 | 276.5 | -3% | 289.9 | 272.8 | -6% |
| CBOR `records` | 72.4 | 46.2 | -36% | 80.0 | 45.3 | -43% |
| CBOR `strings-utf8` | 43.2 | 41.4 | -4% | 51.8 | 38.7 | -25% |
| INI `mixed` | 152.1 | 120.9 | -21% | 160.4 | 120.5 | -25% |
| INI `records` | 58.5 | 29.0 | -50% | 66.8 | 28.4 | -57% |
| INI `strings-plain` | 34.7 | 3.5 | -90% | 43.1 | 3.3 | -92% |
| INI `strings-utf8` | 42.4 | 40.4 | -5% | 51.0 | 37.7 | -26% |
| INI `whitespace` | 64.5 | 33.3 | -48% | 79.6 | 39.8 | -50% |
| JSON `mixed` | 305.9 | 274.8 | -10% | 310.0 | 270.2 | -13% |
| JSON `records` | 135.7 | 103.3 | -24% | 139.8 | 99.1 | -29% |
| JSON `strings-escape` | 529.7 | 423.6 | -20% | 568.5 | 470.9 | -17% |
| JSON `strings-plain` | 53.7 | 22.5 | -58% | 57.3 | 17.5 | -70% |
| JSON `strings-utf8` | 62.4 | 60.3 | -3% | 66.2 | 52.9 | -20% |
| JSON `whitespace` | 104.0 | 57.9 | -44% | 130.4 | 78.8 | -40% |
| TOML `mixed` | 461.1 | 426.7 | -7% | 466.2 | 421.1 | -10% |
| TOML `records` | 184.4 | 152.2 | -17% | 187.0 | 146.1 | -22% |
| TOML `strings-escape` | 503.6 | 388.5 | -23% | 519.7 | 417.2 | -20% |
| TOML `strings-utf8` | 321.0 | 318.9 | -1% | 339.1 | 325.8 | -4% |
| TOML `whitespace` | 152.6 | 48.9 | -68% | 181.5 | 56.3 | -69% |
| XML `mixed` | 1037.0 | 1036.4 | 0% | 1032.6 | 1034.2 | 0% |
| XML `whitespace` | 873.1 | 873.1 | 0% | 879.3 | 879.4 | 0% |
| YAML `mixed` | 599.0 | 567.8 | -5% | 630.7 | 590.9 | -6% |
| YAML `records` | 232.4 | 202.7 | -13% | 241.1 | 203.0 | -16% |
| YAML `strings-escape` | 413.2 | 340.0 | -18% | 448.2 | 377.0 | -16% |
| YAML `strings-utf8` | 84.0 | 81.9 | -2% | 83.5 | 70.2 | -16% |
| YAML `whitespace` | 89.6 | 58.4 | -35% | 105.8 | 65.9 | -38% |

No document costs more. XML is Expat's, but for the few percent below. What
was tried and taken back is in D-258: a change stayed only where its own
document fell by 5% or more with both compilers and no other rose by more
than 1%.

### The second profile (P-9)

The first profile looked at the mixed document of five formats. This one is
of the others, after the round above: the share of the instructions in each
function itself, in percent, with the hottest line of the first three; GCC
13.3.0, an Intel Xeon at 2.1 GHz, 4 MiB each. The last column is Clang's first
function where it is another one.

| Document | Instructions, M | Functions | Clang |
| -------- | --------------: | --------- | ----- |
| INI `strings-plain` | 3.5 | `utf8_ascii` (utf8.c:75) 67, `memchr` 15, `ini_document` (ini.c:448) 10, `cf_text_trim` 3, `cf_text_blanks` 2 | `cf_text_utf8_valid` 56 |
| INI `whitespace` | 33.3 | `cf_text_blanks` (space.c:39) 45, `ini_document` (ini.c:363) 32, `utf8_ascii` (utf8.c:75) 7, `cf_text_track_line` 6, `memchr` 4 |  |
| INI `records` | 29.0 | `ini_document` (ini.c:448) 42, `cf_text_trim` (space.c:52) 13, `utf8_ascii` (utf8.c:75) 11, `cf_text_blanks` 7, `memchr` 7, `cf_text_utf8_valid` 6 |  |
| JSON `strings-escape` | 423.6 | `cf_text_esc_decode` (escape.c:90) 48, `js_escape` (json.c:151) 24, `js_string` (json.c:270) 14, `cf_text_utf8_encode` 5, `memcpy` 3, `cf_text_break` 3 |  |
| JSON `whitespace` | 57.9 | `cf_text_skip` (space.c:138) 68, `cf_text_blanks` (space.c:39) 15, `cf_text_track_line` (track.c:12) 7, `utf8_ascii` 4 |  |
| JSON `records` | 103.3 | `cf_text_plain` (plain.c:46) 27, `js_value` (json.c:925) 10, `js_string` (json.c:270) 6, `cf_text_to_u64` 6, `cf_text_esc_decode` 6, `js_space` 6 |  |
| TOML `strings-escape` | 388.5 | `cf_text_esc_decode` (escape.c:90) 53, `toml_string` (toml.c:519) 29, `cf_text_utf8_encode` (utf8.c:135) 6, `memcpy` 4, `cf_text_break` 3 |  |
| TOML `whitespace` | 48.9 | `cf_text_skip` (space.c:138) 38, `cf_text_plain_ascii` (plain.c:59) 28, `cf_text_blanks` (space.c:39) 8, `utf8_ascii` 5, `cf_text_track_line` 4, `cf_text_comment` 3 |  |
| TOML `records` | 152.2 | `cf_text_plain_ascii` (plain.c:59) 31, `toml_value` (toml.c:1750) 10, `toml_string` (toml.c:408) 8, `cf_text_to_u64` 4, `cf_text_esc_decode` 4, `toml_digits` 4 |  |
| YAML `strings-escape` | 340.0 | `cf_text_esc_decode` (escape.c:90) 45, `yp_is_key` (yamlparse.c:1446) 19, `yp_quoted` (yamlparse.c:1057) 16, `yp_put` 9, `cf_text_break` 4, `cf_text_utf8_encode` 3 |  |
| YAML `whitespace` | 58.4 | `cf_text_blanks` (space.c:39) 23, `yp_skip` (yamlparse.c:375) 22, `cf_text_break` (space.c:11) 18, `yp_comment` 13, `utf8_ascii` 4, `cf_text_track_line` 3 |  |
| YAML `records` | 202.7 | `yp_is_key` (yamlparse.c:1427) 16, `cf_text_plain` (plain.c:41) 15, `yp_plain_line` (yamlparse.c:829) 12, `yp_emit` 5, `yp_plain` 5, `yp_block_node` 5 |  |
| CBOR `records` | 46.2 | `cf_u64_to_text` (port.c:141) 21, `cbor_item` (cbor.c:845) 13, `cbor_head_read` (cbor.c:159) 11, `utf8_ascii` 9, `cbor_emit` 9, `cbor_tagged` 8 |  |
| XML `mixed` | 1038.3 | Expat 80, `xml_scan_start` (xml.c:334) 2, `xml_slot_of` (xml.c:217) 2, `memcpy` 1, `xml_emit_start` 1, `xml_emit_end` 1 |  |
| XML `strings-plain` | 141.7 | Expat 96, `memcpy` 1 |  |
| XML `strings-escape` | 690.9 | Expat 88, `xml_emit_text` (xml.c:576) 3, `xml_grow` (xml.c:175) 2, `memcpy` 2, `xml_scan_text` 2 |  |
| XML `whitespace` | 873.1 | Expat 89, `xml_scan_text` (xml.c:447) 4, `xml_emit_text` (xml.c:576) 3 |  |

What the first function of each format is:

* **INI**: its own loop over a line, and the blanks and the UTF-8 check around
  it. The loops are scans already as short as they get in C; the runs are too
  short for a word.
* **JSON** and **TOML**: with escapes, the decoder, which is a conversion;
  without, the runs, which are a word at a time already.
* **YAML**: the same, and the question asked of each line, whether it is a
  key (`yp_is_key`): the line is read once for the answer and once more for
  the key.
* **CBOR**: the text of a number. It is an array's index written as a name,
  which is work that could be left out, not made faster.
* **XML**: Expat. Between 4 and 20% is the library's.

The candidates it leaves, for a card to take or leave:

| # | Function | Share | The form | Must improve | Must not regress |
| -: | -------- | ----: | -------- | ------------ | ---------------- |
| 1 | `yp_is_key` (yamlparse.c:1446) | 16 to 19% of YAML | remove work: keep the end the answer found | YAML `records`, `mixed` | YAML `strings-escape` |
| 2 | `cf_u64_to_text` (port.c:141) | 21% of CBOR `records` | remove work: count an index up in its text | CBOR `records` | CBOR `mixed` |
| 3 | `cf_text_esc_decode` (escape.c:90) | 45 to 53% of `strings-escape` | restate: a letter's class from a table | the three `strings-escape` | the `records` |
| 4 | `cf_text_blanks` (space.c:39) | 45% of INI `whitespace` | leave: tried, other documents lose | INI `whitespace` | INI `records` |
| 5 | `ini_document` (ini.c:448) | 42% of INI `records` | leave: tried, 3 to 4% | INI `mixed` | INI `whitespace` |

### SSE2 and NEON against the word backend (P-13)

`cf_bench lanes-simd` runs SSE2 and NEON forms of four of lanes' operations
through a table, as a backend would be, against the word backend and the
loops; `--check` holds each to the loops' answers first, and is a test. The
ratio of the speeds, above 1 is faster; best of fifteen runs, `-O2`, an Intel
Xeon at 2.1 GHz.

| Operation | Compiler | SSE2 against | 8 | 16 | 64 | 256 | 4096 |
| --------- | -------- | ------------ | -: | -: | -: | -: | ---: |
| `find_byte` | GCC | `swar64` | 0.40 | 1.80 | 1.23 | 1.30 | 1.83 |
| | Clang | `swar64` | 0.57 | 1.62 | 1.74 | 1.88 | 1.84 |
| | GCC | the loop | 0.92 | 3.95 | 6.05 | 5.56 | 9.18 |
| `find_lt` | GCC | `swar64` | 0.46 | 1.54 | 1.19 | 1.73 | 1.72 |
| | Clang | `swar64` | 0.55 | 1.56 | 1.99 | 2.43 | 1.66 |
| | GCC | the loop | 0.97 | 3.09 | 5.80 | 7.43 | 8.73 |
| `ascii_run` | GCC | `swar64` | 0.37 | 1.67 | 1.28 | 1.06 | 1.29 |
| | Clang | `swar64` | 0.39 | 1.14 | 1.06 | 1.08 | 1.14 |
| | GCC | the loop | 0.95 | 4.18 | 7.63 | 7.84 | 9.78 |
| `count_byte` | GCC | `swar64` | 0.59 | 1.00 | 1.89 | 3.31 | 4.08 |
| | Clang | `swar64` | 0.54 | 0.87 | 2.34 | 4.92 | 5.87 |
| | GCC | the loop | 0.96 | 1.60 | 4.02 | 7.25 | 9.11 |

NEON's speed is not measured: no Arm hardware. Its form compiles and answers
as the loops do under qemu, which says nothing of speed.

**Recommendation: no backend.** By D-169's rule an operation needs 1.5 times
the word backend's speed at 64 bytes and longer, and at most a 5% loss at 16,
under both compilers. `find_byte` and `find_lt` miss the first with GCC,
`ascii_run` with both, and `count_byte`, whose gain on long spans is real,
misses the second with Clang. Below 16 bytes, where a configuration's names
and values are, SSE2 is half as fast. And the readers no longer call lanes
(D-258), so nothing would move by a backend under it.

**`CF_WITH_SIMD`.** Its shape was decided before the numbers: an option of
its own beside `CF_LANES_BACKENDS`, off by default, never in `misra` or
`minimal`. With nothing to put behind it, it is not added.

### A compiler taught by a run (PGO)

The library's code is the same; the compiler is told which way its tests go. GCC 13,
built with `-fprofile-generate`, run once over `records`, `mixed`, `strings-utf8` and
`many-tiny` of six formats, built again with `-fprofile-use`; measured on twelve
documents that the run had not seen (1 MiB, GCC, 2026-12-27; work is instructions,
time the median of five). Work is the measure to trust here: the two rows of
`nest-deep` for XML and JSON were read again in noisy rounds as 0.84 and 0.81 by time,
with the same work.

| Document | Work | Time |
| --- | --- | --- |
| INI `table-wide` | 1.07 | 1.21 times |
| YAML `table-wide` | 1.06 | 1.19 |
| JSON `array-huge` | 1.06 | 1.17 |
| YAML `nest-deep` | 1.04 | 1.09 |
| JSON `numbers-int` | 1.04 | 1.08 |
| XML `nest-deep` | 1.05 | 1.07 |
| TOML `table-wide`, `nest-deep` | 1.05 | 1.06 |
| XML `table-wide` | 1.07 | 1.04 |
| CBOR `table-wide` | 1.02 | 1.04 |
| JSON `nest-deep` | 1.00 | 1.01 |
| JSON `table-wide` | 0.91 | 0.99 |

A program that builds the library itself can have it by its own documents:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-fprofile-generate
cmake --build build --target configforge
# link your program with build/libconfigforge.a and -fprofile-generate, and run it
# over your own files
cmake -S . -B build \
    -DCMAKE_C_FLAGS="-fprofile-use -fprofile-correction -Wno-missing-profile"
cmake --build build --target configforge
```

`-Wno-missing-profile`: the library is built with warnings as errors, and a file that
your program never ran has no profile. The library alone is built this way: the
tests, inlined by a profile, meet false warnings of GCC's.

`-flto` alone is not worth it: YAML and INI gained 3 to 14%, JSON `array-huge` lost 17%
and `numbers-int` 5%.

## The ways to read

`cf_bench ways` reads one 4 MiB document in each way the reader has (M-17):
the "mixed" document of `bench/compare/`, JSON and CBOR. `lazy` opens it and
reads three values, one of its first record, one of its middle and one of its
last. Instructions are callgrind's for one read, GCC 13.3.0, Release,
2026-12-23; memory is what the library's allocator held at most, beside the
document.

| Way | JSON, instructions | of events | JSON, memory | CBOR, instructions | of events | CBOR, memory |
| --- | -----------------: | --------: | -----------: | -----------------: | --------: | -----------: |
| events (`cf_codec_decode`) | 287.7 M | 1.00 | none | 257.9 M | 1.00 | none |
| tree (`cf_dom_read`) | 439.2 M | 1.53 | 46.8 MB | 448.6 M | 1.74 | 59.5 MB |
| stream (`cf_codec_decode_stream`) | 484.9 M | 1.69 | the window | 400.5 M | 1.55 | the window |
| lazy (`cf_lazy_open`), three values | 216.6 M | 0.75 | 5.6 MB | 149.3 M | 0.58 | 6.7 MB |
| in situ (`cf_codec_decode_insitu`) | 285.7 M | 0.99 | none | 257.9 M | 1.00 | none |

What the table says of each. The stream costs half as much again: it asks at
each token whether the window holds it, which is the price of never holding
the document. In situ saves no instructions on a document whose strings are
mostly free of escapes, because the ordinary read already hands such a string
out as a slice; what it saves is the caller's room for the decoded ones. Lazy
is the one to take for a few values, and the tree for a document that is walked
more than once.

The index of a lazy read is one allocation that grows. It grew by doubling at
first, and on this document the copies and the memory touched for the first
time made it slower than the events, 19.9 ms against 14.9 ms, with a quarter
fewer instructions. It now takes its room from how many bytes an entry
has taken so far, and is copied once or twice.

## Combine and split

`configforge combine` and `split` beside `configforge codec convert` of the
same document, JSON to JSON: what they add is the merge or the cut, since the
reading, the checking and the writing are convert's own (C-43). Medians of 25
runs, shuffled, GCC 13.3.0, Release, 2026-12-23; `convert` is there twice, and
how far the two are apart is the noise.

| Document | Command | Wall, ms | Processor, ms | Peak, KiB | Written |
|---|---|---|---|---|---|
| 1 KiB | convert | 2.1 | 1.4 | 1,988 | 1,724 |
| 1 KiB | convert, again | 2.2 | 1.3 | 1,988 | 1,724 |
| 1 KiB | combine, 2 files | 2.1 | 1.4 | 1,996 | 1,724 |
| 1 KiB | split, 2 files | 2.6 | 1.5 | 2,052 | 1,727 |
| 1 MiB | convert | 32.5 | 30.9 | 15,824 | 1,327,105 |
| 1 MiB | convert, again | 32.9 | 31.2 | 15,828 | 1,327,105 |
| 1 MiB | combine, 64 files | 34.1 | 31.8 | 16,320 | 1,327,105 |
| 1 MiB | split, 2 files | 32.8 | 30.8 | 15,816 | 1,327,108 |
| 8 MiB | convert | 288.5 | 283.0 | 113,336 | 10,570,423 |
| 8 MiB | convert, again | 288.3 | 282.5 | 113,476 | 10,570,423 |
| 8 MiB | combine, 4 files | 290.5 | 284.7 | 113,464 | 10,570,423 |
| 8 MiB | split, 2 files | 288.9 | 283.2 | 113,604 | 10,570,426 |

Nothing of either shows above the noise but the opening of the files: 64 of
them, or a second one written. The first `combine` copied what it took from
each file into the merged document, and cost 27% more time and 60% more memory
than `convert` on the 8 MiB document; the documents now share one member
table, and a table or value of a later one is moved to its place. The samples
and the way to make them are in
`evidence/2.4.0/edit-cost/README.md`.

## Against the other libraries

A reader that is faster than itself last month is not shown to be fast;
one that is faster than what a user would otherwise pick is. `bench/compare/`
reads the same documents through ConfigForge and through yyjson, simdjson,
RapidJSON, cJSON, libyaml, rapidyaml, tomlc17, toml++, tinycbor, pugixml,
libxml2, expat, inih and libconfig, under one set of flags and the same work, and reports speed,
instructions, peak memory and code size (D-111). Whole configuration libraries
are compared by a program and not by a document (D-281, "Whole libraries" below). Later cards, P-2 and P-3
and the SWAR and SIMD backend, are held to the numbers it produces.

### Lookup after parsing

Full runs measure native lookups on the generated `mixed` 16 MiB documents.
For each format, the reference codec selects up to 1,000 evenly spaced scalar
paths from the actual document. The `.keys` file records one dotted path and
its expected scalar kind per line. Adapters must find every requested path
and match its kind, including the distinction between integers and reals.
The quick comparison and its baselines are unchanged.

The measurement subtracts a warmed parse-only run through the same adapter
from parse plus lookup, then divides by the number of paths. It includes
any native index work required by the lookups; negative differences are
noise, not zero-cost lookups. The generated history table shows accepted
rows from a full run, leaves refusals un-timed, and omits readers that do
not retain a native lookup structure or preserve the required kinds (for
example, cJSON does not preserve integer versus real in its tree).

#### A local lookup sample (L-15a)

Debian 13 container, AMD EPYC 9V74 80-Core Processor, GCC 14.2,
[`4490adc`](https://github.com/develooper1994/configforge/commit/4490adcc61beae9ef3c408f8c96292fd50a2ed07).
The timed comparator and its ConfigForge build used the Release
`CF_BENCH_FLAGSET=shipped` preset: `-O2 -fstack-protector-strong
-fstack-clash-protection -fcf-protection=full -U_FORTIFY_SOURCE
-D_FORTIFY_SOURCE=3`. The comparator clears CMake's default Release
`-O3 -DNDEBUG`; those defaults belong to the separate, untimed document
generator, not the timed comparison.
This is one bounded local run of normal mixed documents, not the weekly
comparison or a performance guarantee. Shared CPU load affects small
differences. A separate [Ubuntu CI check](https://github.com/develooper1994/configforge/actions/runs/48275452675)
verified the same accepted and refused row counts.

| Format | Library | Paths matched | ns per lookup | Parse ms |
| ------ | ------- | ------------: | ------------: | -------: |
| CBOR | configforge | 1000/1000 | 39825.7 | 1313.60 |
| INI | inih | 1000/1000 | - (noise) | 871.42 |
| JSON | configforge | 1000/1000 | - (noise) | 1097.01 |
| JSON | rapidjson | 1000/1000 | 143324.8 | 72.14 |
| JSON | rapidjson-nocheck | 1000/1000 | 144987.1 | 61.57 |
| JSON | simdjson-dom | 1000/1000 | 427342.4 | 12.17 |
| JSON | yyjson | 1000/1000 | 266482.0 | 25.55 |
| TOML | configforge | 1000/1000 | - (noise) | 1190.92 |
| TOML | tomlc17 | 0/1000 | - | - |
| TOML | tomlpp | 1000/1000 | 3382.4 | 969.32 |
| YAML | configforge | 1000/1000 | 35711.5 | 1123.74 |
| YAML | rapidyaml | 1000/1000 | 471803.6 | 370.10 |

The pinned tomlc17 refuses this corpus at its native table limit, so it
has no timing result. cJSON and streaming-only readers have no row.

#### libconfig (L-15b)

libconfig reads its own syntax, so its row is the `mixed` document converted
from JSON (`scripts/bench/json_to_libconfig.py`: objects are groups, arrays
lists), and no other document. One local run in the Linux cloud container the
card was carried out in (Intel Xeon @ 2.10GHz, 4 CPUs, GCC 13.3, Ubuntu 24.04,
glibc 2.39, `CF_BENCH_FLAGSET=shipped`, libconfig v1.8.3
[`a211339ea575`](https://github.com/hyperrealm/libconfig/commit/a211339ea575bb1253e3e24eee47089249f6bda1),
LGPL-2.1-or-later, built into `cfb_compare` only), three repetitions, the
1 and 16 MiB documents; no cell above 16 MiB is run (`max_mib` in `settings.json`, below). It is a
different machine from the L-15a sample above: the numbers are not to be
read against its rows.

| Measure | libconfig |
| ------- | --------: |
| Parse, `mixed` 1 MiB | 6.83 MiB/s |
| Parse, `mixed` 16 MiB | 0.19 MiB/s |
| Instructions per byte, `mixed` 1 MiB | 1437 |
| Peak memory growth, `mixed` 16 MiB | 245104 KiB |
| Lookup, `mixed` 16 MiB, paths matched | 1000/1000 |
| Lookup, ns per lookup | 3292059.8 |
| Lookup, parse ms | 85993.14 |
| Bytes added to a program (stripped) | 36872 |

The hosted comparison agrees: run
[48795928317](https://github.com/develooper1994/configforge/actions/runs/48795928317)
(validated, 1,269 cells per compiler) measured 245188 KiB of growth with GCC
and 245036 KiB with Clang, against 172 and 384 KiB for ConfigForge's JSON on
the same document. Its timings are a different machine's and are not mixed
into the table.

The speed falls by a factor of 36 from 1 to 16 MiB: libconfig's parser
searches a group's members from the front for every name it adds (to refuse a
duplicate), and `mixed` is one root group of about 100,000 members at 16 MiB,
so a parse costs the square of the member count. A lookup in that group is the
same search, which is what the 3.3 ms per path is. A document of 256 MiB (1.7
million members) would take hours a parse; it is not run: libconfig's entry in `settings.json` has
`max_mib` 16 (an option of an entry, absent for every other library), the
run skips its larger cells and the page shows `-` for them.

### How it is measured

The weekly comparison reports two kinds of outlier: throughput dropping
below 70% from 1 MiB to 256 MiB, and instruction cost per byte at least five
times the median in other formats for the same document and size. Run
`python3 scripts/bench/scaling.py results.json --expected bench/compare/scaling.expected`
to repeat the check. A finding starts an investigation; it does not fail
the weekly benchmark.

`bench/hard.json` keeps the documents that another library reads faster at 16 MiB, hardest
first, with the ratio of the last results and the lowest there ever was. A document that is
in it stays, so that a change to a reader is tried on what was hard before. `python3
scripts/bench/hard.py --add results.json` adds to it, and `run.py --scope full --hard
--sizes 16` runs these documents alone.

* **The same bytes.** `cf_bench --emit-docs <dir>` writes every document
  as a file, deterministic (a fixed seed, mixed with the document's
  number, so one document does not change when another is added), and
  prints a line a file: name, bytes, FNV-1a. The comparison reads these
  files and generates nothing, so every library, and every compiler, is
  given the same bytes. `bench/docs-1mib.fnv` holds the 1 MiB lines, and
  the check `bench.docs` regenerates them: a generator that drifts, or
  differs between compilers, is seen.
* **The same flags.** No library is built by its own build files. Each
  one's sources are compiled by this project's compiler with one flag
  set, `shipped` (the headline: `-O2` with the hardening ConfigForge
  ships with), `bare` (`-O2` alone) or `native` (`-O3 -march=native`,
  for the record, never a headline), and ConfigForge is configured to
  match. GCC and Clang, the runner's own, one build each; the headline
  is GCC's. x86-64 Linux only: macOS and arm64 are added when a runner
  for each is in CI. MSVC is not in the comparison; the baseline above
  has it.
* **The same work.** Every adapter parses and touches every value in
  one fold: containers, strings (keys and values) and their bytes,
  numbers (read into a 64-bit integer or a double and folded into an
  accumulator, so the conversion stays in the loop), booleans, nulls. A
  format whose values are all text counts every value as a string. The
  check `bench.touch` gives every adapter of a format the same
  documents at 1 MiB and fails when a counter differs.
* **Validation, on or off for both, and shown.** Every adapter has
  `--strict` (default: every check the library offers that ConfigForge
  makes) and `--loose` (the library's own default). The headline rows
  are strict. `bench.probes` compares the eight probes of each library
  with `bench/compare/probes.expected`; the gaps are printed below.
* **Speed** is the median of 9 runs (3 at 256 MiB) after a warm-up,
  each run at least 200 ms for a small document, the input read once into
  one buffer with 64 bytes of padding for every library alike, pinned to
  one CPU where `taskset` exists. **Instructions** are one parse under
  callgrind, `cfb_cell` alone. **Memory** is the peak growth of the
  process over its size after the input was loaded. **Size** is what a
  library adds to a program that parses one fixed document, with
  unused sections dropped and the result stripped.
* **The gate counts instructions, never wall time.** CI fails a change
  that makes a format's 4 MiB read cost more than 110% of the
  instructions of `bench/baseline/instructions.json`; a shared runner
  varies by tens of percent in time and by almost nothing in
  instructions. The baseline is raised only in a commit whose message
  says what made the code cost more, and lowered in the commit that made
  it cheaper.
* **Not measured in this round:** one thread against every thread (no
  library here parses in parallel), printing speed for any format but JSON
  (D-167, P-11, P-11b: ConfigForge, yyjson, RapidJSON and cJSON, all
  compact; the binary formats' writers came later, see "Writing against other
  libraries"), and in-situ and lazy
  reading as modes of their own.

### What the fastest libraries do

A row for each idea of yyjson, simdjson and RapidJSON that an optimisation
card might take (D-166, P-10). The ideas are taken, not the code (C++, and
the licences differ). The sources were read at the commits pinned in
`bench/compare/libraries.cmake`: yyjson 0.13.0 at `6447536`, simdjson
v5.0.5 at `9c00353`, RapidJSON at `24b5e7a`. Library file:line are paths
inside those trees; ConfigForge's are in this one, as of this commit.

The cell is a `format/doc/size` key of `bench/baseline/instructions.json`,
where ConfigForge's figure is: instructions for the 4 MiB document. The
library's figure is the median MiB/s of the same document at 16 MiB in the
latest full run (`bench-full-gcc` of run 48631670108, 2026-12-10, commit
`64b1db9`, GCC 15.2.0, AMD EPYC 9V74, 4 CPUs). The two are not the same
unit and not the same size: the column pair says where a gap is, not how
big. ConfigForge's own median MiB/s in that run, for the same documents:
mixed 128.16, numbers-edge 7.44, strings-plain 180.55, whitespace 180.89.
A `-` cell is one no baseline cell shows. The verdict is the reason for the
card that follows, not the card.

| # | idea | library, file:line at <commit> | ConfigForge, file:line | cell | the library's figure | ConfigForge's figure | verdict |
|---|---|---|---|---|---|---|---|
| 1 | yyjson: reading in one pass, no separate tokenizer | `src/yyjson.c:6255-6323` (`yyjson_read_opts` picks `read_root_minify` or `read_root_pretty`, one `goto` state machine) at yyjson 6447536 | `lib/serialize/src/json.c:714` (`js_value`), `590` (`js_object`), `643` (`js_array`) | json/mixed/4 | yyjson 334.03 MiB/s (2026-12-10, run 48631670108) | 414822934 instructions | `already here` |
| 2 | yyjson: the document in two contiguous areas, values and strings | `src/yyjson.c:5417-5420` (one array of values, sized from the input length), `6284-6292` and `5756` (strings stay in one copy of the input, `doc->str_pool`) at yyjson 6447536 | `lib/base/src/alloc.c:246-295` (`cf_arena_alloc`); the JSON reader allocates nothing, `lib/serialize/src/json.c:1-8` | - | - | - | `not taken: the JSON reader builds no document and allocates nothing (json.c:1-8), so there is no allocation to pool` |
| 3 | yyjson: the number reader, integers and reals, with a table of powers | `src/yyjson.c:4490-4545` (`read_num`), `4205-4272` (the 128-bit product against `pow10_sig_table`), `1237-1240` (the table, 128 bits per power from 10^-343 to 10^324) at yyjson 6447536 | `lib/numeric/src/numeric.c:28-53` (`cf_text_to_u64`), `740-901` (`cf_text_to_f64`) | json/numbers-edge/4 | yyjson 421.70 MiB/s (2026-12-10, run 48631670108) | 7262799802 instructions | `take as a layer operation` |
| 4 | yyjson: the string scan for the closing quote | `src/yyjson.c:4795-4854` (`read_str_opt`: sixteen byte tests unrolled by `goto`, one byte each, no SIMD; the quote is overwritten with NUL in place) at yyjson 6447536 | `lib/serialize/src/json.c:197-251` (`js_string`; `js_text` at `673-712` runs it twice) | json/strings-plain/4 | yyjson 2505.67 MiB/s (2026-12-10, run 48631670108) | 244176457 instructions | `take as a lanes operation` |
| 5 | simdjson: stage 1, the structural index with SIMD (Langdale and Lemire, VLDB Journal 28(6), 2019) | `src/generic/stage1/json_structural_indexer.h:194-246` (128 bytes a step), `include/simdjson/generic/dom_parser_implementation.h:63-72` (the index: one `uint32_t` per input byte, rounded to 64, plus 9) at simdjson 9c00353 | none (a scan per token) | json/mixed/4 | simdjson-dom 623.26 MiB/s (2026-12-10, run 48631670108) | 414822934 instructions | `not taken: needs an index of 4 bytes per input byte, and the reader streams events with no allocation (json.c:1-8)` |
| 6 | simdjson: On-Demand, reading only what is asked | `include/simdjson/generic/ondemand/parser-inl.h:54-67` (`iterate` runs stage 1 over the whole input, then values are read when asked) at simdjson 9c00353 | none (lazy reading is a Roadmap item, "Ways to read") | json/mixed/4 | simdjson-ondemand 708.36 MiB/s (2026-12-10, run 48631670108) | 414822934 instructions | `not taken: it needs stage 1 first (row 5), and lazy reading is a new public interface, not a speed card` |
| 7 | simdjson: eight digits at a time | `include/simdjson/generic/numberparsing.h:578-590` (`is_made_of_eight_digits_fast`, one 64-bit word), `640-648` (the loop), `include/simdjson/haswell/numberparsing_defs.h:18` (`parse_eight_digits_unrolled`, SSE; the fallback is `fallback/numberparsing_defs.h:24`) at simdjson 9c00353 | `lib/lanes/include/lanes/lanes.h:115` (`lanes_ops.digits8`), no caller | json/numbers-edge/4 | simdjson-dom 584.88 MiB/s (2026-12-10, run 48631670108) | 7262799802 instructions | `take as a lanes operation` |
| 8 | simdjson: reals by a 128-bit multiply against a table of powers of five (Eisel-Lemire) | `include/simdjson/generic/numberparsing.h:65-69` (`compute_float_64`), `176-226` (`full_multiplication` against `power_of_five_128`), `include/simdjson/internal/numberparsing_tables.h:58` (the table, 651 powers) at simdjson 9c00353 | P-7 not done | json/numbers-edge/4 | simdjson-dom 584.88 MiB/s (2026-12-10, run 48631670108) | 7262799802 instructions | `not taken: P-7 not done` |
| 9 | simdjson: a parser for the processor chosen at run time | `src/implementation.cpp:286-294` (`detect_best_supported`: the first of a priority list the processor supports), `296-311` (chosen on first use) at simdjson 9c00353 | `lib/lanes/src/lanes.c:185-189` (`lanes_best`) | - | - | - | `not taken: lanes has two backends, scalar and word-at-a-time, and lanes_best needs no detection until a SIMD backend exists (P-13 measures the case)` |
| 10 | RapidJSON: in-situ parsing, strings decoded in the input's own buffer | `include/rapidjson/reader.h:957-975` (`ParseString`; the `kParseInsituFlag` branch at `967-973`) at RapidJSON 24b5e7a | none (the input is `const`) | - | - | - | `not taken: the input is const, and no cell measures in-situ (the benchmark parses RapidJSON by copy)` |
| 11 | RapidJSON: SSE2 and SSE4.2 whitespace skips | `include/rapidjson/reader.h:281-308` (`SkipWhitespace_SIMD`, SSE4.2 `pcmpistri`, 16 bytes), `331-376` (SSE2), `416-461` (NEON) at RapidJSON 24b5e7a | `lib/serialize/src/json.c:76-84` (`js_space`) calling `lib/text/src/space.c:123-176` (`cf_text_skip`) | json/whitespace/4 | rapidjson 1183.45 MiB/s (2026-12-10, run 48631670108) | 104187029 instructions | `take as a lanes operation` |
| 12 | RapidJSON: Grisu2 for printing reals, and NEON | `include/rapidjson/internal/dtoa.h:116-122` (`Grisu2`), `220-242` (`dtoa`); NEON is in `reader.h:416-501` and `1232-1405` (whitespace, string scan) and `writer.h:645-713` (string escape scan), not in `dtoa.h` at RapidJSON 24b5e7a | `lib/numeric/src/numeric.c:531-620` (`cf_f64_to_text`), digits from `378` (`cf_gen_digits`, exact) | - | - | - | `not taken: no cell measures printing in the baseline or the latest full run` |

What the reading found, row by row, where the Roadmap's "Where optimization
learns from" said "not confirmed":

* Row 1 confirmed: yyjson reads in one pass with no token array. ConfigForge's
  reader is one pass as well, a recursive descent that hands events to a sink.
* Row 2 corrected: the reader's "pool" is not a pool. The reader makes one
  array of values and keeps strings in one copy of the input, decoded in
  place; the chunked `val_pool` and `str_pool` (`yyjson.c:2569-2680`)
  belong to the mutable document.
* Row 3: the digits are read in a loop, and a real is settled by a 128-bit
  product against the table when the digit count and exponent allow, an exact
  fallback otherwise. ConfigForge's real reader settles a value by one
  multiply or divide when it fits a double exactly (`numeric.c:851-870`), and
  otherwise by big-integer division; P-7 owns that, and row 8 is the
  algorithm it may not add.
* Row 4: yyjson is not wider than a byte at a time here. Its speed on plain
  strings comes from the unrolled test and from not copying, which is row 2
  and row 10's subject; simdjson tests 64 bytes at a step, in stage 1.
  ConfigForge's loop tests several conditions and the room left for each byte,
  twice per string (`js_text` measures, then decodes).
* Row 5: stage 1's index is a `uint32_t` per input byte at worst; a
  ConfigForge reader would need that much memory beside a streaming design.
* Row 7: simdjson's check is a word (SWAR) and the read is SIMD where the
  processor has it. ConfigForge's `digits8` has a scalar and a SWAR entry
  (`scalar.c:137`, `swar.c:163`) and no caller.
* Row 11: RapidJSON's SIMD is opt-in (`rapidjson.h:354-380`), and the
  benchmark defines no `RAPIDJSON_SSE*` in the `shipped` flags this run used
  (`bench/compare/settings.json`: SSE4.2 only in `native`). The 1183.45 MiB/s
  is therefore RapidJSON's scalar skip, already about 6.5 times
  ConfigForge's 180.89; the SIMD figure is a `native` run's.
* Rows 10 and 12: RapidJSON's in-situ flag and its NEON are as the Roadmap
  remembered them; NEON is in the reader and the writer's string scans, and
  Grisu2 has no NEON.
* Rows 2, 5, 6, 8, 9, 10 and 12 are `not taken` now; a later card that gives
  the reason a different answer (a measurement, a decision) changes the
  verdict, not this table's form.

### What is not compared

JSON5, JSONC, `.properties`, dotenv and TLV: no library was found whose
job is the same. libfyaml (which ConfigForge can use as a backend, D-62)
and libcbor (a tree, a different interface) are a second round. libconfig
reads only the `mixed` document, converted from JSON to its own syntax
(`scripts/bench/json_to_libconfig.py`): the other documents hold a value it
has no type for or a shape its syntax cannot say.

XML is read by three other libraries. They do not all check the same:
pugixml does not check well-formedness fully, UTF-8 or duplicate
attributes (the settings table above and the probes say what each takes),
so a speed of it is not a speed at the same work.

### The machine

A hosted runner cannot fix its frequency, and the record says so
rather than claims it: every results file holds the kernel, the CPU's
name, the logical CPU count, the compiler's first `--version` line, the
C library's, the runner image (`ImageOS`, `ImageVersion`) and the
governor (or `unknown`). Numbers from different machines are not drawn
as one line: the instruction counts are the trend, and the speed chart
is noisy by the runner and says so.

### What was tried

The log that the cards after P-1b add a row to: the change, the cell,
before, after, kept or reverted, and the commit. The numbers in the
section "Measured" of `docs/Maintaining.md` stay and are linked there.

| Change | Cell | Before | After | Kept | Commit |
| ------ | ---- | -----: | ----: | ---- | ------ |
| `cbor_place` copies the name and `cf_u64_to_text` writes the offset (P-8) | `cbor/mixed` 4 MiB, GCC | 455644709 | 261887699 (-42.5%) | kept | P-8 |
| same | `cbor/mixed` 4 MiB, Clang | 475339130 | 286569106 (-39.7%) | kept | P-8 |
| same | `cbor/numbers-edge` 4 MiB, GCC | 494138491 | 250462187 (-49.3%) | kept | P-8 |
| same | `cbor/numbers-edge` 4 MiB, Clang | 504841428 | 267427962 (-47.0%) | kept | P-8 |
| Reals read and written without a big number where 64 bits settle it, and with powers of five where they do not | `json/numbers-edge` 1 MiB, GCC | 861147564 | 218402686 (-74.6%) | kept | batch 9 |
| `cf_text_plain`: a quoted string's plain bytes eight at a time (JSON, TOML, YAML) | `json/strings-plain` 1 MiB, GCC | 25959164 | 5348137 (-79.4%) | kept | batch 9 |
| same | `json/strings-escape` 1 MiB, GCC | 105468908 | 107352288 (+1.8%) | kept; +24% before the scan was left out at a backslash | batch 9 |
| same | `yaml/strings-escape` 1 MiB, GCC | 86542567 | 89235112 (+3.1%) | kept | batch 9 |
| The skipper is not called where there is nothing to skip (JSON, TOML) | `toml/array-huge` 1 MiB, GCC | 246322843 | 219391055 (-10.9%) | kept | batch 9 |
| Two digits a division in `cf_u64_to_text`, and the part CBOR's places share written once | `cbor/numbers-int` 1 MiB, GCC | 162250704 | 127094203 (-21.7%) | kept | batch 9 |
| An INI line's end by `memchr` | `ini/records` 1 MiB, GCC | 10408381 | 5112597 (-50.9%) | kept | batch 9 |
| Blanks tested before breaks in `cf_text_skip` and `cf_text_blanks` | `json/whitespace` 1 MiB, GCC | 17939041 | 19679128 (+9.7%) | reverted | - |
| A document node cleared by assignment, not `memset` | `cf_dom_read`, `json/array-huge` 1 MiB, GCC | 392627292 | 383793178 (-2.3%) | reverted: no difference in time | - |
| An alias replayed inside another anchor is recorded by where its text already is, not copied again | `yaml/aliases` 1 MiB, GCC | 2730671789 | 1528336700 (-44%) | kept | batch 10 |
| A value's place (`file:line:column`) put together without `cf_fmt` | a load of 40,000 array elements, 300 KB of JSON, GCC | 178081675 | 163462685 (-8%) | kept | batch 10 |
| Two halves already in order copied, not merged, in the sort of the keys | the same load | 163462685 | 148790468 (-9%) | kept; 20,000 names in no order cost 2% more | batch 10 |
| A file read through one descriptor, `open`, `fstat`, `read`, `fstat`, `close`: 5 system calls, which were 12 (P-19) | one load (Whole libraries), GCC | 23.0 µs | 19.7 µs | kept | P-19 |
| A definition written where it stays, its key hashed once; the room for a struct's keys at once; no second `cf_error` | same | 247432 instructions | 231688 | kept | P-19 |
| A field looked up once, for the check and for the writing; a default's key and text not copied again | same | 231688 | 205768 (-11%), 16.3 µs | kept | P-19 |
| The hash a word at a time, the environment's variables without the prefix gone past once, the first eight bytes of two keys compared as one number | same | 205768 | 193760 (-6%), 15.5 µs | kept | P-19 |
| The candidates that are in order at the end, the defaults, left out of the sort; policies not looked for where there are none | same | 193760 | 182115 (-6%), 14.5 µs | kept | P-19 |
| Keys of up to 64 bytes compared without `memcmp`, tables of the size they need | same | 180103 | 171619 (-5%), 14.0 µs | kept | P-19 |
| A key's bytes checked a word at a time | same | 182115 | 181915 | reverted: most keys are shorter than two words | - |
| A definition copied in pieces of 64 bytes, not by a string instruction | same | 14.4 µs | 14.7 µs | reverted | - |

<!-- bench:static:begin -->

### The libraries

Each library's sources are compiled by this project's compiler with one set of flags, and read the same files. One row a library: its pinned version, the settings it is given, and what each gets.

| Library | Version | Commit | Licence | Reads | Settings |
| ------- | ------- | ------ | ------- | ----- | -------- |
| ConfigForge | this tree | - | MIT | JSON, YAML, TOML, CBOR, INI, XML, MessagePack, BSON, UBJSON, Smile, Bencode, property list, binary, Ion, Avro, HCL, HOCON, KDL, property list, XML | cf_codec_by_name(<format>) once, as other readers keep their parser between documents, and cf_codec_decode into a cf_doc_sink whose callbacks touch the value; reserve_text from one buffer kept between documents; strict supplies reserve_work (TOML's duplicate check; YAML cannot be read without it) from blocks freed between documents. The readers library (configforge_serialize), built with CF_HARDEN=ON in `shipped`, OFF in `bare` and `native`; its own YAML reader (D-69), and its own XML reader (D-306). |
| [yyjson](https://github.com/ibireme/yyjson) | 0.13.0 | `6447536015f3` | MIT | JSON | yyjson_read with no flag: it validates structure and UTF-8, and reads a copy of the input. Strict and loose are the same: the library has no option that checks more. |
| [simdjson](https://github.com/simdjson/simdjson) | v5.5.0 | `a4d43ea36203` | Apache-2.0 OR MIT | JSON | The runtime-dispatched kernel it picks, padded input, one parser reused between documents (its documented fast path). dom::parser, and ondemand::parser, which is lazy: the adapter touches every value, so the work is equal. UTF-8 is always validated; no option checks more. |
| [RapidJSON](https://github.com/Tencent/rapidjson) | commit of 2026-11-03 | `297637bc0a0f` | MIT | JSON | Document::Parse over the bytes and their length. `rapidjson`: kParseValidateEncodingFlag in strict mode (ConfigForge refuses invalid UTF-8 from A-5 on, D-108), the default flags in loose; `rapidjson-nocheck`: the default flags (kParseDefaultFlags), which do not check the encoding. No SSE define in `shipped` (a generic target); RAPIDJSON_SSE42 in `native`. |
| [cJSON](https://github.com/DaveGamble/cJSON) | v1.7.19 | `c859b25da029` | MIT | JSON | cJSON_ParseWithLength; strict: cJSON_ParseWithLengthOpts(..., require_null_terminated = 1) over the document and its NUL (a slice of many-tiny has no NUL after it and is parsed by cJSON_ParseWithLength alone). |
| [libyaml](https://github.com/yaml/libyaml) | 0.2.7 | `1ebd83d894d4` | MIT | YAML | yaml_parser_parse in an event loop over yaml_parser_set_input_string. Every scalar is text to it, and to ConfigForge's YAML reader: every scalar is a string here. |
| [rapidyaml](https://github.com/biojppm/rapidyaml) | v0.16.0 | `f8ac8dd50f4f` | MIT | YAML | ryml::parse_in_arena (a copy of the input; parse_in_place destroys its input and is the in-situ row of a later card). Errors throw so that a refusal is an answer. c4core is carried in rapidyaml's own tree at 0.16.0 (ext/c4core.src), so one commit pins both. |
| [tomlc17](https://github.com/cktan/tomlc17) | R261116 | `bfc5b9cd953d` | MIT | TOML | toml_parse over the bytes and their length; strict turns on its check_utf8 option (a global, off by default). |
| [toml++](https://github.com/marzer/tomlplusplus) | v3.5.2 | `2a9b0e630446` | MIT | TOML | toml::parse of a string_view with TOML_EXCEPTIONS=0 and TOML_HEADER_ONLY=1, the parse_result checked. No option checks more than it does. |
| [tinycbor](https://github.com/intel/tinycbor) | v7.1 | `da6421f2b5b9` | MIT | CBOR | cbor_parser_init and the iteration calls, with cbor_value_validate first. Strict: CborValidateUtf8 \| CborValidateCompleteData, the checks ConfigForge's CBOR reader also makes. The check for unique keys exists only with sorted keys (CborValidateMapIsSorted), which a document is not, so a duplicate key is not checked. |
| [mpack](https://github.com/ludocode/mpack) | v1.1.1 | `79d3fcd3e043` | MIT | MessagePack | mpack_reader_init_data and mpack_read_tag, an element at a time, with no tree. Strict: each string by mpack_read_utf8_inplace, and nothing after the document. It has no check for a duplicate key. |
| [msgpack-c](https://github.com/msgpack/msgpack-c) | c-7.0.2 | `e17beb371b59` | BSL-1.0 | MessagePack | msgpack_unpack_next into its zone, and a walk over the tree. Strict: nothing after the document. |
| [libbson](https://github.com/mongodb/mongo-c-driver) | 2.6.1 | `278b25d8387b` | Apache-2.0 | BSON | bson_init_static and its iterators, a string in place. Strict: bson_validate with BSON_VALIDATE_UTF8 first, the check ConfigForge's BSON reader also makes. It has no check for a duplicate key. |
| [inih](https://github.com/benhoyt/inih) | r63 | `611ab51f8dd7` | BSD-3-Clause | INI | ini_parse_string with INI_STOP_ON_FIRST_ERROR 1, INI_USE_STACK 0, INI_ALLOW_REALLOC 1 and INI_MAX_LINE 8192 (its default of 200 bytes would refuse the long-line documents; without INI_ALLOW_REALLOC a heap buffer stays at 200 bytes whatever INI_MAX_LINE is). A slice with no NUL after it (many-tiny) is copied first: ini_parse_string needs one. |
| [pugixml](https://github.com/zeux/pugixml) | v1.16 | `c8033ce9d039` | MIT | XML | load_buffer_inplace with parse_default and encoding_utf8 over a copy of the input in a buffer kept between documents (the copy is timed), the document object reused, the tree walked; ConfigForge's mapping (D-23) rebuilt from it. Strict and loose are the same. It does not check: UTF-8, the characters of a name or of text, a duplicate attribute, a second root or text after the root, a `<` or an undefined entity in a value. A document it reads is not shown to be well-formed. |
| [libxml2](https://github.com/GNOME/libxml2) | v2.15.4 | `96498992efa4` | MIT | XML | xmlCtxtReadMemory over a SAX2 context kept between documents (its dictionary of names is reused), handlers only, no tree, with XML_PARSE_NOENT, NONET, NO_XXE and HUGE (without HUGE a depth over 256 is refused); ConfigForge's mapping (D-23) rebuilt from the events. Built with no optional part (no iconv, ICU, zlib, threads, ...). It checks well-formedness and UTF-8; a namespace error (an undeclared prefix) does not make it refuse. |
| expat | the system's (libexpat1-dev) | - | MIT | XML | XML_Parse in one call over a parser kept between documents (XML_ParserReset), handlers for start, end and character data; ConfigForge's mapping (D-23) rebuilt from the events, nothing allocated per element. The system's libexpat1-dev. It checks well-formedness and UTF-8, not namespaces. |
| [libconfig](https://github.com/hyperrealm/libconfig) | v1.8.3 | `a211339ea575` | LGPL-2.1-or-later | libconfig (up to 16 MiB) | config_read_string over the document converted from the `mixed` JSON one by scripts/bench/json_to_libconfig.py (objects are groups, arrays lists, an integer past 32 bits written with the L suffix, a null dropped and counted in the file's first comment), CONFIG_OPTION_ALLOW_SCIENTIFIC_NOTATION on; the C API only (the C++ part is not built), built with LIBCONFIG_STATIC from the sources of its git tree (grammar.c and scanner.c are generated and committed there). The walk is config_setting_get_elem; lookup is config_lookup with the dotted path (an array index written [n]). Strict and loose are the same: the library has no option that checks more. |

Notes on a library:

* **ConfigForge**: The root container, and YAML's empty second one, are not counted. The size rows use the default build; the `minimal` row waits for CF_PROFILE (A-11).
* **RapidJSON**: Not a tagged release: RapidJSON's last release, a 2016 tag, does not build with today's compilers; the pin is a commit of master.
* **cJSON**: One number type: every number is counted in `numbers`, and the integer or real is not told.
* **libyaml**: An alias is one event and is not expanded; ConfigForge expands it under D-63 and D-82's bound. The yaml-aliases outcome table shows what each does.
* **rapidyaml**: An alias is kept as a reference and not expanded.
* **tomlc17**: The library has limits of its own that ConfigForge does not: an array of many elements (`array too large`), a table of many keys (`table too large`) and a dotted key of many parts (`too many key parts`) are refused. They are shown as refusals, not left out. Refused in this round: `array-huge` (array too large), `numbers-int` (array too large), `numbers-edge` (array too large), `table-wide` (table too large), `nest-deep` (too many key parts), `records` (too many key parts).
* **msgpack-c**: it does not check that a string is UTF-8, which ConfigForge's MessagePack reader does for each, so a document of long strings compares a check with none.
* **libbson**: built from the MongoDB C driver's repository, without the driver.
* **inih**: The handler is given names and values, not structure: sections and name[] runs are rebuilt from them. Its line limit is a limit of the library: P-1's records, with strings of up to 64 KiB on a line, are refused. Refused in this round: `records` (a line over INI_MAX_LINE (8192 bytes)).
* **pugixml**: A DOM read in place: it checks less than ConfigForge, expat and libxml2 do, and is as fast as a reader that checks less can be. Beside the readers that check, compare those two.
* **expat**: Until 2.9 ConfigForge read XML through it.
* **libconfig**: Only the `mixed` document is read: the others hold a value libconfig has no type for (an integer past 64 bits, a null) or a shape its syntax cannot say. Its licence, LGPL-2.1-or-later, attaches to distributing a binary that links it: it is built into cfb_compare only, a tool that is never shipped (L-15b). libconfig's parse is quadratic in a group's members (`mixed`'s root group holds about 100,000 members at 16 MiB; 16 MiB parses in about 3 minutes here), so cells above 16 MiB are not run (`max_mib`, an option of the library's entry; absent means no cap).

Not compared, and said so: JSON5, JSONC, `.properties`, dotenv and TLV (no library found whose job is the same); libfyaml and libcbor wait for a second round.

### The documents

Each is chosen to hurt a reader. A letter says the document exists in that format (J JSON, Y YAML, T TOML, C CBOR, M MessagePack, B BSON, I INI, X XML), a blank that the format cannot say it. Sizes 1, 16 and 256 MiB.

| Name | What it is | J | Y | T | C | M | B | I | X |
| ---- | ---------- | - | - | - | - | - | - | - | - |
| `mixed` | tables of strings, integers, reals, booleans and short arrays, as a configuration looks | J | Y | T | C | M | B | I | X |
| `strings-plain` | strings of 64 to 4096 ASCII bytes, no escape | J | Y | T | C | M | B | I | X |
| `strings-escape` | every byte of every string an escape: a line feed, a backslash, a quote, an e-acute, a character outside the first plane (a surrogate pair in JSON); entities in XML | J | Y | T |   |   |   |   | X |
| `strings-utf8` | half the bytes non-ASCII, two-, three- and four-byte sequences mixed | J | Y | T | C | M | B | I | X |
| `numbers-int` | integers of one to three digits, one a line or element | J | Y | T | C | M | B |   |   |
| `numbers-edge` | the int64 limits and their neighbours, reals of 17 significant digits, the largest and smallest exponents, subnormals | J | Y | T | C | M | B |   |   |
| `nest-deep` | tables or arrays 31 levels deep (CF_MAX_DEPTH 32 allows 31 inside the document), repeated | J | Y | T | C | M | B |   | X |
| `array-huge` | one array of one-digit elements, as many as the size holds (INI: name[] = x lines, D-60) | J | Y | T | C | M | B | I | X |
| `table-wide` | one table of unique short keys, as many as the size holds | J | Y | T | C | M | B | I | X |
| `keys-prefix` | keys sharing a 200-byte prefix (under CF_KEY_MAX): quadratic time on crafted keys | J | Y | T | C | M | B | I |   |
| `whitespace` | mostly blanks, newlines, indentation and comments, a value now and then | J | Y | T |   |   |   | I | X |
| `many-tiny` | documents of 20 to 64 bytes, parsed one at a time from their own slice; measures what one parse costs to start and to end | J | Y | T | C | M | B | I | X |
| `invalid-late` | a valid document with its one error in the last KiB: a stray ] (JSON), a tab indent (YAML), a duplicate key (TOML), a truncated last item (CBOR, MessagePack, BSON), a line with no = (INI), a mismatched end tag (XML); measures the time to refuse | J | Y | T | C | M | B | I | X |
| `records` | P-1's records (docs/Performance.md, Large documents): strings of 40 to 240 bytes and, once in 64 records, of 16 to 64 KiB, escapes, non-ASCII, 8 to 31 small numbers, a chain of nested tables | J | Y | T | C | M | B | I |   |
| `yaml-aliases` | YAML alone, 1 MiB: plain entries, then aliases of aliases nine levels deep; an outcome table, not a speed row |   | Y |   |   |   |   |   |   |

### Whole libraries

A program does not pick a configuration library by its reader alone. `bench/compare/whole/` has one small program, written once for each: 24 settings with defaults (integers with a range, booleans, reals and texts), a file that sets 16 of them, the environment and the command line, typed and checked, in one struct. What a library does not do, its program does by hand, and that is in its numbers. All print the same settings and refuse the same wrong ones before anything is measured (`whole.same`; D-281).

| Library | Version | Licence | Syntax | How it is used |
| ------- | ------- | ------- | ------ | -------------- |
| ConfigForge | this tree | MIT | TOML | cf_app_builder, cf_builder_file and a table of cf_field; the default build, with every format. |
| ConfigForge, TOML alone | this tree | MIT | TOML | The same program with a build that has TOML and none of the parts it does not call (`CF_WITH_*`). |
| [libconfig](https://github.com/hyperrealm/libconfig) | v1.8.3 | LGPL-2.1-or-later | its own | config_read_file, and config_lookup_<type> for each key. |
| [libConfuse](https://github.com/libconfuse/libconfuse) | v3.4 | ISC | its own | A table of CFG_* options with their defaults, and cfg_set_validate_func for each range. |
| [libucl](https://github.com/vstakhov/libucl) | 0.10.0 | BSD-2-Clause | its own | ucl_parser_add_file, then ucl_object_validate with a JSON Schema for types, ranges and keys, which is parsed at each load; what the environment and the command line set is put into its objects. |

What each does by itself:

| Library | Defaults | Environment | Command line | Types | Ranges | Unknown keys | Place of a wrong value |
| ------- | --- | --- | --- | --- | --- | --- | --- |
| ConfigForge | yes | yes | yes | yes | yes | refused, on request | source and line |
| ConfigForge, TOML alone | yes | yes | yes | yes | yes | refused, on request | source and line |
| libconfig | no | no | no | at the lookup | no | no | line, when asked for |
| libConfuse | yes | no | no | yes | by a function of the program's | refused | line |
| libucl | no | no | no | by the schema | by the schema | by the schema | the text of the error; a line for wrong syntax alone |

### What each library checks

`cfb_compare --mode probe` gives every reader the same eight probe documents per format (invalid UTF-8 in a string, a duplicate key, an integer past int64, a truncated document, text after the root value, nesting 100 deep, a lone surrogate escape, a NUL inside a string) in strict mode, which turns on every check the library offers that ConfigForge makes. A line is a probe ConfigForge refuses and the library reads: the gap is shown, not hidden. The table is `bench/compare/probes.expected`.

| Library | Format | Does not check (strict) |
| ------- | ------ | ----------------------- |
| yyjson | JSON | nesting-100 |
| simdjson-dom | JSON | nesting-100 |
| simdjson-ondemand | JSON | nesting-100 |
| rapidjson | JSON | nesting-100 |
| rapidjson-nocheck | JSON | invalid-utf8, nesting-100 |
| cjson | JSON | invalid-utf8, nesting-100 |
| libyaml | YAML | nesting-100 |
| rapidyaml | YAML | invalid-utf8, nesting-100, lone-surrogate |
| tomlc17 | TOML | nothing ConfigForge checks |
| tomlpp | TOML | nesting-100 |
| tinycbor | CBOR | int-past-int64, nesting-100 |
| mpack | MessagePack | int-past-int64, nesting-100 |
| msgpack-c | MessagePack | invalid-utf8, int-past-int64, lone-surrogate |
| libbson | BSON | nesting-100 |
| inih | INI | invalid-utf8, nesting-100 |
| pugixml | XML | invalid-utf8, duplicate-key, trailing-text, nesting-100, lone-surrogate, nul-in-string |
| libxml2 | XML | duplicate-key, nesting-100 |
| expat | XML | duplicate-key, nesting-100 |

<!-- bench:static:end -->

## Documents and SQL

One list of 200,000 records of six members, 29.4 MB of JSON, both ways (Q-5):
wall time and the most memory of a process, the best of three runs, each with
its start. Intel Xeon at 2.1 GHz, a shared virtual machine, GCC, Release;
sqlite3 3.45.1, sqlite-utils 4.4, DuckDB 2.0.1 held to one thread.

| From | To | By | Seconds | Peak MiB |
| --- | --- | --- | ---: | ---: |
| JSON | script | `configforge convert --to sql` | 0.76 | 323 |
| JSON | script, `COPY` | `configforge convert --to sql --copy` | 0.73 | 323 |
| JSON | SQLite database | `configforge convert`, then `sqlite3` | 1.18 | 307 |
| JSON | SQLite database | `sqlite-utils insert` | 2.71 | 163 |
| JSON | DuckDB database | DuckDB `read_json` | 0.64 | 252 |
| SQLite database | JSON | `configforge query --document` | 1.01 | 319 |
| SQLite database | JSON | `sqlite3 -json` | 0.32 | 14 |
| SQLite database | JSON | `sqlite-utils rows` | 1.89 | 30 |
| script | JSON | `configforge query --document` | 1.44 | 337 |
| script | JSON | `sqlite3 -json` on a database in memory | 0.84 | 22 |

They do not do the same work. `sqlite3 -json` writes each row as it comes, for one
table, and gives a boolean as 0 or 1; DuckDB takes a type for each column from a
sample of the rows. ConfigForge holds the whole document, checks that each value
comes back as it was, and says what does not.

Where it is behind, callgrind says why: a node of the tree is 176 bytes that are
set to zero twice, a string of JSON is written a byte at a time where it could go a
run at a time, and SQLite is asked for each column under a lock. The card P-20 has them.

## Where a rival is ahead

Taken 2026-12-31 on 2.16.0's readers: documents of 1 MiB, GCC and Clang, a
cloud VM of 4 cores with AVX-512, medians of 7 rounds in turn, ours for one of
the rival's. A cell that is not here is level or ours. Work is the instructions
of one reading under callgrind, which has no AVX-512.

| Cell | Rival | Time, GCC and Clang | Work, GCC | What was tried, and what is left |
| ---- | ----- | ------------------- | --------- | -------------------------------- |
| JSON `many-tiny` (48 bytes each) | simdjson, yyjson | 0.42 and 0.46; 0.77 and 0.79 after a gain of 7 to 12% | 1.86; 1.40 before | What a document costs before its first byte: the state is made in place, a sink with no levels of its own is passed on as it is, a line feed at either end is one step. A shorter way inside the loop over members cost `nest-deep` 33% and was taken back |
| JSON `whitespace` | simdjson | 0.61 and 0.63 after a gain of 37 and 47% | 1.80, then 1.44 | Its question for a blank, one table look for 64 bytes, is ours for a run (D-309); it asks once for the whole document, we once a run. 64 bytes in one AVX-512 register gave 0 to 7% more and were not kept |
| XML `nest-deep` | pugixml | 0.78 and 0.62 before a gain of 22 and 10% | 1.77, then 1.67 | No line has more than 4% of the work. We read ahead to know which elements are a list, count places and check UTF-8; pugixml does none of the three |
| JSON `numbers-edge` | simdjson | 0.83 and 0.90 | 1.13 | The least integer without a second reading cost lists 12 to 16% |
| JSON `strings-escape` | simdjson | 0.88 and 1.16 | 1.39 | one compiler's |
| MessagePack `strings-plain`, `strings-utf8`, `keys-prefix` | msgpack-c | 0.36, 0.14, 0.82 (GCC) | not counted | msgpack-c does not check that a text is UTF-8; we do. mpack is 8 to 33 times slower than ours there |
| MessagePack `array-huge`, `numbers-edge` | mpack | 1.23 and 1.28; 1.23 and 1.09 since a sink can say that it reads no place (D-338); 0.81 and 0.79 (GCC) before | not counted | Its loop calls nothing of its own between two numbers, and neither does ours now; the sign of a number is asked of no branch. What is left is the program's own call for each number, where mpack's caller asks for the next |
| Protocol Buffers, by a schema read at run time | upb | `reals` 1.10 and 0.88, `ints` 1.78 and 1.87, `records` 1.66 and 1.65, `small` 1.41 and 1.58, `strings` 1.11 and 1.06 | not counted | Both give every value to the program: upb decodes into its arena and the message is walked by reflection. upb's decoding alone is 2 times as fast as ours on records and 10 times on packed doubles, which it copies as they lie. Medians of three, 2027-01-01, with `CF_SINK_NO_PLACES`; not one of the comparison's programs |

simdjson is ahead of us in `many-tiny` by reading on demand: it hands out what is
asked for, and gives no events.

## Thrift, FlatBuffers and Cap'n Proto against their own libraries

Measured 2027-01-01, MiB of document a second, medians of 5 rounds of 41, about 1 MB
each: 9000 records of eight fields, 130,000 integers, as many reals, 18,000 texts.
Both sides give every value to the program; ours reads the schema at run time and has
`CF_SINK_NO_PLACES`. The rivals are the distribution's: Thrift 0.19.0, FlatBuffers 2.0.8,
Cap'n Proto 1.0.1. Not among the comparison's programs.

| Format | The rival's way | Document | ours | rival | ours for one of theirs, GCC and Clang |
| --- | --- | --- | ---: | ---: | ---: |
| Thrift, binary | generated C++ | records | 482 | 583 | 0.83, 0.81 |
|  | | integers | 1687 | 2805 | 0.60, 0.54 |
|  | | reals | 1481 | 3014 | 0.49, 0.68 |
|  | | texts | 2115 | 954 | 2.22, 2.20 |
| Thrift, compact | generated C++ | records | 348 | 310 | 1.12, 1.12 |
|  | | integers | 334 | 197 | 1.70, 1.72 |
|  | | reals | 1838 | 2931 | 0.63, 0.64 |
|  | | texts | 1842 | 817 | 2.25, 2.30 |
| FlatBuffers | by reflection, verified first | records | 535 | 1239 | 0.43, 0.56 |
|  | | integers | 1801 | 3218 | 0.56, 0.51 |
|  | | reals | 2007 | 3392 | 0.59, 0.61 |
|  | | texts | 1918 | 32649 | 0.06, 0.07 |
| Cap'n Proto | `DynamicStruct`, a schema at run time | records | 474 | 143 | 3.31, 4.32 |
|  | | integers | 1676 | 475 | 3.53, 3.49 |
|  | | reals | 1961 | 473 | 4.15, 4.54 |
|  | | texts | 1639 | 1537 | 1.07, 1.37 |
| Cap'n Proto, packed | the same | records | 173 | 85 | 2.04, 2.95 |
|  | | integers | 187 | 152 | 1.23, 1.48 |
|  | | reals | 1606 | 454 | 3.54, 3.92 |
|  | | texts | 500 | 612 | 0.82, 1.14 |

- A list of numbers is read in one loop that all three share (`cfi_bin_row`), which asks
  nothing of a value but its bits: by callgrind a third to a fifth of the work that an
  element took as a field of any type, and 1.5 to 4.4 times the speed. Nothing else takes
  over 1.5% more work.
- A packed message is measured by the bits of its tags and then unpacked without a question
  for each byte, as Cap'n Proto's own library does: a quarter less work on records, and 1.2
  to 2.7 times the speed where the rest is the same.
- After the table (2.17.0): a length, an offset and a number of 2, 4 and 8 bytes are one
  load (`cfi_little_of`) and no loop over their bytes, and what a field of FlatBuffers
  takes is worked out once for its type. FlatBuffers' records take 17 and 9% less work
  with GCC and Clang and are read 19 and 8% faster; Cap'n Proto's 14 and 5% less, 12%
  faster with GCC and level with Clang; its texts 19 and 3% less, 23% faster and level.
- Thrift's, after the table too: a number is one load in every binary reader that has the
  high byte first (`cfi_bin_big`), its sign is asked of no branch, and the fields of a
  struct are read in one loop. Binary records take 15 and 12% less work with GCC and Clang
  and are read 19 and 11% faster; compact ones 8% less, 4% faster and level.
- FlatBuffers' generated code, which checks the buffer and then takes each value from where
  it lies, is 8 to 17 times as fast as ours. That format is made to be read in place, and a
  reader that gives every value away does not compete with it.
- FlatBuffers' checks do not ask whether a text is UTF-8; ours do.

## Writing against other libraries

Measured 2027-01-01, `cfb_compare --mode write`: JSON without blanks, MiB of output
a second, medians of 7 rounds in turn, 1 MB documents, one cloud VM of 4 cores. The
document is read before the clock starts. Ours is a list of events given to the
encoder, in a buffer whose size is known; the others print the tree they hold into a
buffer that they grow. The binary formats are
after it.

| Document | ours | yyjson | RapidJSON | cJSON | ours for one of yyjson's, GCC and Clang |
| --- | ---: | ---: | ---: | ---: | ---: |
| `strings-plain` | 8812 | 3853 | 774 | 342 | 2.29, 2.42 |
| `strings-utf8` | 6170 | 3954 | 914 | 781 | 1.56, 2.16 |
| `strings-escape` | 398 | 317 | 253 | 139 | 1.25, 1.06 |
| `records` | 2331 | 2176 | 872 | 377 | 1.07, 0.88 |
| `reals` | 242 | 228 | 129 | 14 | 1.06, 0.94 |
| `array-huge` | 278 | 270 | 236 | 40 | 1.03, 1.07 |
| `table-wide` | 1096 | 1081 | 486 | 193 | 1.01, 0.97 |
| `whitespace` | 597 | 671 | 413 | 119 | 0.89, 1.04 |
| `mixed` | 610 | 844 | 362 | 115 | 0.72, 0.83 |
| `nest-deep` | 281 | 433 | 267 | 58 | 0.65, 0.70 |
| `keys-prefix` | 7582 | 13188 | 862 | 760 | 0.57, 0.63 |
| `numbers-int` | 389 | 779 | 343 | 73 | 0.50, 0.52 |
| `numbers-edge` | 482 | 995 | 338 | 25 | 0.48, 0.53 |
| `reals17` | 364 | 786 | 223 | 35 | 0.46, 0.41 |

Texts without an escape are written one and a half to two and a half times as fast as
yyjson writes them. An integer in a list and a real are written in one step with the
comma before them, as yyjson reserves the room of a whole value once: against the version
before, by callgrind, a list of integers takes half the work, and reals take 14 to 19%
less. What is left behind are long numbers, at half of yyjson's speed: a real of
seventeen digits is first tried as a short one, which most reals of a configuration are
and which would cost those a third more the other way about.

The binary formats, the same way, but as the time of the other library for one of ours,
GCC and Clang: above 1, ours is faster. Time, because the outputs differ in length:
ConfigForge is not told how many members a map has and writes the long form of the
count, where the others are told. libbson, mpack and tinycbor are given the same kind of
list as ours, and msgpack-c packs the tree that it read.

| Document | MessagePack: mpack | MessagePack: msgpack-c | CBOR: tinycbor | BSON: libbson |
| --- | ---: | ---: | ---: | ---: |
| `keys-prefix` | 2.52, 2.50 | 1.40, 1.59 | 1.26, 1.22 | 3.03, 2.57 |
| `records` | 1.61, 1.79 | 1.46, 1.44 | 1.15, 1.21 | 2.11, 1.63 |
| `strings-plain` | 0.98, 0.93 | 1.16, 1.14 | 1.41, 1.25 | 1.32, 1.18 |
| `strings-utf8` | 0.93, 0.97 | 1.17, 1.21 | 1.35, 1.28 | 1.24, 1.52 |
| `array-huge` | 0.86, 0.83 | 1.28, 1.46 | 1.31, 1.36 | 1.29, 1.02 |
| `numbers-int` | 0.95, 0.98 | 1.54, 1.62 | 1.12, 1.29 | 1.42, 1.12 |
| `nest-deep` | 0.92, 0.82 | 1.32, 1.22 | 1.43, 1.69 | 1.96, 1.49 |
| `table-wide` | 0.66, 0.89 | 2.21, 2.35 | 1.43, 1.76 | 2.01, 1.70 |
| `numbers-edge` | 0.63, 0.63 | 1.20, 1.21 | 1.93, 2.12 | 1.36, 1.13 |
| `mixed` | 0.71, 0.98 | 1.84, 1.99 | 1.28, 1.60 | 1.82, 1.59 |

BSON and CBOR are ahead everywhere. Against mpack, names and records are ahead, texts and
short integers about level, and other numbers and small values behind: each of ours is a
call through the sink's table, and mpack's is a direct one. What a value takes when its
buffer is nearly full is a function of its own now, which the usual value does not carry
(8 to 15% less time for `mixed`), and the sign of a CBOR integer is worked out and not
asked about (20 to 25% less for `numbers-int`). A real's length worked out in the same way
made GCC's code slower, and was taken back. Reals were at 0.47 of mpack's speed: each was made a single and back to
see whether that holds it. Now its bits say so, with no conversion, in MessagePack, CBOR,
UBJSON and Ion alike, which is 30% fewer instructions for a list of reals and long
integers, and half the wrong guesses. The new way was held against the old one on every
single there is, its neighbours, and 900 million other reals.

**Protocol Buffers**, against upb, Google's own encoder in C: MiB of output a second, GCC
and Clang. They do not hold the same thing. upb encodes a message that it has, whose
fields are known and whose lists are arrays; `cf_dom_write` is given a document of names
and values, as a YAML file is read into, and finds and checks each field by the schema.

| Document | ours | upb | ours for one of upb's | against the version before, GCC |
| --- | ---: | ---: | ---: | ---: |
| integers of 1 to 50 bits, packed | 134, 340 | 213, 260 | 0.63, 1.31 | 3.4 |
| integers below 128, packed | 66, 64 | 1406, 1348 | 0.05, 0.05 | 4.4 |
| doubles, packed | 692, 816 | 23745, 28042 | 0.03, 0.03 | 3.4 |
| records of 8 fields | 198, 215 | 972, 1033 | 0.20, 0.21 | 1.5 |
| messages in messages | 49, 44 | 276, 249 | 0.18, 0.18 | 1.4 |
| texts of 20 to 90 bytes | 1087, 990 | 4350, 3969 | 0.25, 0.25 | 1.5 |

upb is far ahead, and will be where the message is there already: a list of doubles is
one copy for it, and here a walk over 125,000 nodes of a tree. What could be had was
taken: a packed list is written from its first number to its last, with nothing noted of
each; a number's groups of seven bits are made in one word, and how many there are is
counted and not asked about; and the message is written in the caller's buffer where it
fits. 35,000 random messages come out as Google's `protobuf` writes them, in buffers that
fit, that are one byte short, and of half the length. The rest of the time is the walk.

A walk over a tree is a walk through memory, so a node is small: 72 bytes where it was
104. That serves every format: a tree of many keys or a long list is read 12 to 25 %
faster (JSON, TOML and YAML `table-wide`, JSON `array-huge` and `mixed`); one that is
mostly text is read as before.

## One document on many cores

Measured 2026-12-31 (P-21-m): JSON Lines, a record of some 160 bytes, cut at line ends,
on the machine above, against one thread. Pieces of 64 KiB to 1 MiB are taken in turn
from a ring of 16, whichever size was best; the calling thread reads pieces too while
it waits.

| Document | 4 cores, no order asked | 4 cores, events in one order | the same, with some work a value |
| -------: | ----------------------- | ---------------------------- | -------------------------------- |
| 1 MiB | 0.8 times | 1.3 | 1.0 |
| 4 MiB | 2.9 | 1.5 | 1.0 |
| 16 MiB | 3.4 | 1.8 | 1.0 |
| 64 MiB | 4.2 | 1.6 | 1.2 |
| 256 MiB | 4.2 | 1.6 | 1.0 |

The order is the limit, not the threads: giving the events is one core's work, and what
the program does with them is as well. On 2 cores the ordered reading gains nothing. A
first design read all pieces, then gave all events; it reached 2.0 to 2.2 times at 256
MiB and took 617 MiB beside the document. So the library reads a document on the
caller's thread. Where no order is asked, the cores are used: `codec check --jobs`
shares one large JSON Lines file out (D-336), 256 MiB in 228 ms in place of 534, of which
reading the file is one core's.

A program that needs no order gets the first column with what there is: cut the
text at line ends, and give each piece to a thread with `cf_codec_by_name("jsonl")`, a sink
and an arena of its own.

## Many files

A thousand configuration files of 200 to 4096 bytes, the `conf.d` case
(F-7): read, loaded one configuration a file, and written by
`cf_file_replace`. `bench/many_files.c` (`cf_many_files`, built with
`-DCF_BUILD_BENCH=ON`) times nothing; wall time is the shell's, and the
system calls' share is `strace -f -T`'s.

The machine: a cloud VM, 4 cores, ext4 on a virtio disk mounted
`nobarrier` (a flush is cheap here, so every sync below is a floor),
Linux 6.x, GCC 13, Release, 2026-12-12.

| What | Time for 1000 files | Where it goes |
| ---- | ------------------- | ------------- |
| read (`cf_blob_file`) | 0.003 to 0.009 s | system calls |
| load (one configuration a file) | 0.031 s | parsing about 90%: the read above is the rest |
| write, a replace each | median 0.357 s (7 runs) | the file's fsync 52 to 69%, the directory's fsync 31 to 41% (median 35%, five runs) |
| write, the directory synced once (`cf_file_replace_deferred`, then `cf_file_sync_directory`) | median 0.283 s (7 runs), -21% | 1001 fsyncs in place of 2000 |

The card's rule kept one change: the directory's syncs were above a third
of the write's time, so a replace can defer its directory's sync and the
program syncs the directory once at the end of a batch. The read's
one-`read` change was not made, since a load is parsing. On a disk that
honours flushes, every sync costs more, so the batch saves more there.

## Readers under threads

`cf_bench live-get` times the pair `cfg = cf_live_get(live); cf_config_free(cfg);` on 1, 2, 4 and twice-the-cores threads, after a start barrier, as wall-clock time (Y-10). The control, `ref/1`, is `cf_config_ref` and `cf_config_free` on one snapshot from one thread, with no lock. Each cell is the median of three runs; a thread does 1,000,000 pairs, and 2,000 when there are more threads than cores (a cell there runs minutes at 1,000,000: the rates are per pair, so the cells compare). Not gated: the cell is wall-clock, and bench-gate gates instruction counts.

| Cell | Threads | Pairs per second, all threads | ns per pair per thread |
| ---- | ------: | ----------------------------: | ---------------------: |
| ref/1 | 1 | 58,874,740 | 17.0 |
| live-get/1 | 1 | 48,418,237 | 20.7 |
| live-get/2 | 2 | 3,264,124 | 612.7 |
| live-get/4 | 4 | 1,796,331 | 2,226.8 |
| live-get/8 | 8 | 21,742 | 367,948.0 |

Machine: Linux 6.18.44-fc-v1252 (a cloud container), 4 cores, GCC 13.3.0, Release. A knee is where the total at 2 threads is under 1.2 times that at 1, or the total falls from one count to the next. There is one: 2 threads give 0.07 times the total of 1, and the total falls at each count after (4 threads: 0.55 times that of 2; 8 threads, past the cores, 0.012 times that of 4, where a thread switched out holding its ticket stalls every waiter behind it). The lock costs next to nothing alone (20.7 ns against 17.0 ns for the bare count) and a great deal as soon as two threads meet it, so a knee at 2: Y-11, the reader handle, is the next card.

The reader handle (Y-11, D-193): the same run's `reader/<n>` rows, where
each thread calls `cf_live_reader_get` on its own reader (opened, and its
first snapshot taken, before the clock starts) and nothing is swapped.
Same machine, GCC 13.3.0, Release, 2026-12-12; the `live-get` rows of this
run are beside them, as the run printed them:

| Cell | Threads | Calls per second, all threads | ns per call per thread |
| ---- | ------: | ----------------------------: | ---------------------: |
| live-get/1 | 1 | 45,384,908 | 22.0 |
| live-get/2 | 2 | 3,937,139 | 508.0 |
| live-get/4 | 4 | 2,412,683 | 1,657.9 |
| reader/1 | 1 | 622,596,389 | 1.6 |
| reader/2 | 2 | 1,249,590,757 | 1.6 |
| reader/4 | 4 | 2,176,909,844 | 1.8 |
| reader/8 | 8 | 109,884,070 | 72.8 |

No knee up to the cores: the total doubles from 1 to 2 threads and grows
again at 4, because a call that finds the epoch unchanged is one shared
load and no write. At 8 threads, past the 4 cores, a thread does 2,000
calls and the cell is mostly thread switching, not the reader. A swap
costs a reader one `cf_live_get` at its next call; this run swaps nothing.

### The history

<!-- bench:history:begin -->
No history yet: the page is filled by CI from the branch bench-history.
<!-- bench:history:end -->
