# Windows atomic replace: an allocation-free MinGW candidate

The [native UCRT64 preview job](https://github.com/develooper1994/configforge/actions/runs/49622152213/job/152820066699)
reported one violating function: `file_core`, 3,120 bytes at a 2,048-byte
per-function budget. The plain rerun was not justified.

Replay the five non-generated files from PR #265 (head
`d2e0896b98299040ad2fa5e1528278cfbdf1d23f`, its merge base
`47b69a50d1d529dbc9ee06028f6aab4671908c43`) onto `f9a01f7956668f35ba926d91c46839f31d037f36`.
Exclude the old generated API/Codemap and regenerate them before production.
The [patch](noheap.patch) applies to that replay, not to the old export docs.

One early local approach put the UTF-8 and UTF-16 temporary buffers in
small inline storage with a checked fallback allocation. It passed the
cross stack gate, but it would violate the existing allocation-free
replace expectation for long paths. **Rejected.**

Instead, make the non-overlapping byte buffers live in different phases.
Destination validation uses a wide path before temporary creation. The
narrow temporary name dies after open. The final commit derives a stable
wide destination before guard or retry callbacks, with no heap allocation.
This adds one destination UTF-8 conversion; native runtime/latency is not
yet measured, and the existing fault injection, guarded/retry, Unicode
and cleanup tests still need the Windows runner.

## Cross compiler evidence

Debian trixie signed `gcc-mingw-w64-ucrt64` 14.2.0-19+27+b1, Release,
Windows x86-64/UCRT toolchain on Linux. Both configforge and
configforge_serialize built with the unchanged 2,048-byte stack gate.
The same command line with the original source reports 3,120 bytes for
`file_core`. Candidate `-fstack-usage` records:

| Function or helper | Frame bytes |
| --- | ---: |
| `file_core` | 1,552 |
| `file_check_target` | 1,136 |
| `file_open_temp` | 672 |
| `file_commit` | 1,184 |

Longest of these local caller/helper frame sums: 2,736 bytes, versus
3,120 bytes for the original combined function. This is not a total
process/call-stack measurement; Windows and C runtime calls are excluded.
The largest library frame was 1,984 bytes. Cross compilation and compiler
frame records only, **not native Windows execution or proof of identical
runtime effects**. Keep the Windows preview gate and the no-allocation
contract; run native Windows tests before merging.
