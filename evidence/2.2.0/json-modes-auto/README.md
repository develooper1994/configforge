# JSON auto: choose one reader by request, not a hybrid

Experiments only. The default and the writer do not change. An explicit
auto request chooses one existing strategy, once, before parsing. It
does not inspect content to decide, switch during parsing, or run two
parsers. All successful routes still validate the entire document.

| Required result | Route |
|---|---|
| Standard config load or full event delivery | Current SAX-like events. Config load still needs flattening, precedence and policy. |
| A reusable, randomly traversable document tree | DOM when the backend offers it; otherwise unavailable. |
| Only named fields | Strict validating projection if supported; otherwise existing event decode with a selector sink that produces the same fields. |
| Validated byte ranges are explicitly part of the result | Range index only with supported backing, ownership of the exact immutable capture and a sufficient byte allowance; otherwise unavailable. |

File size and repetition alone do not warrant an index. The measured
index from the preceding comparison was slower for repeated long text.
An unsupported output cannot be replaced with a different output.
No pre-scan, content heuristic, cache, or late fallback. The benchmark
uses a 256 KiB backing cap only to test the branch, not as a product
setting, and returns dispatch/resource refusal separately from JSON
syntax errors. The scalar demo prints the same answer for fair comparison;
its tree/range wrappers do not introduce new production return types.
A future API must document full capabilities and budgets instead of exposing
this fixed-field trial. The encoder continues to consume events and write
bytes: it does not take part in selecting JSON readers.

## Evidence, Linux x86-64 / GCC 14.2

- 112 pure-policy decisions across 16 capability masks: dispatch, same-result
  fallback, exact budget boundary and missing ownership.
- 432 end-to-end pairs against the explicit native modes, including identical
  results and detailed diagnostics, plus two observed budget checks. At
  more than 256 KiB, explicit range intent was refused, but selected-field
  intent still succeeded. One full validation per selected run.
- No ARM/Windows or benchmark improvement claimed. Source and test are
  bench-only; compare a real explicit API before proposing any default switch.

## Reproduce

From an isolated checkout, run:

```sh
p=evidence/2.2.0/json-modes-auto
git apply "$p/runner-auto.patch"
cmake -S . -B build-auto -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_SHARED_LIBS=OFF -DCF_BUILD_JSON_MODE_PILOT=ON
cmake --build build-auto --target configforge_serialize
cc -std=c89 -Wall -Wextra -Werror -pedantic "$p/test-route.c" -o test-route
./test-route
cc -std=c89 -Wall -Wextra -Werror -pedantic -DCF_INTERNAL_API=1 -O3 \
  -I. -I"$p" -Ibuild-auto/staged/include bench/json_modes/runner.c \
  build-auto/libconfigforge_serialize.a -lm -o run-auto
python3 "$p/check-auto.py" ./run-auto
```
