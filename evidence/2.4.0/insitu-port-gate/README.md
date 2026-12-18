# Port gate investigation for #221

The failing [hosted run](https://github.com/develooper1994/configforge/actions/runs/50044725712)
on `7b6b90de01a3c04285ab3a8e42cb52bf7554ed55` reported 72 of 73 for
port. Merging its SQLite reports identifies one surviving condition:
`n > 0` in the hex formatter. It is redundant: after one unsigned
right shift per digit, the value is zero no later than the last slot.
Changing that comparison cannot distinguish any valid formatter input.
The three timed-out executables were not scored; the reports do not
establish that those timeouts caused the port result.

Use the actual `unsigned int` argument width to size the local digit
buffer and stop when its value reaches zero. This is not a floor change,
an excluded test, or a change to an exported type or symbol.

Linux x86-64, GCC 14.2, C89 Release with in-place decoding enabled:
the port and in-place tests, plus layering, API reference and codemap,
passed (5/5). The port test covers %x zero, interior zeros, UINT_MAX and
truncation. The separate C99 hosted oracle compared lengths, complete
outputs and untouched tails with snprintf for 131,073 values at each
capacity 0 through 10, with no differences.

To repeat from the repository root on GCC/CMake/Ninja:
```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCF_C89_ONLY=ON
cmake --build build --target test_port test_insitu
ctest --test-dir build --output-on-failure \
  -R '^(unit.test_(port|insitu)|gate.(apiref|layering|codemap))$'
cc -std=c99 -pedantic -Wall -Wextra -Werror -Ilib/port/include \
  evidence/2.4.0/insitu-port-gate/hex-parity.c \
  build/CMakeFiles/configforge.dir/lib/port/src/port.c.o -o build/hex-parity
build/hex-parity
```

No mutant was generated or run locally. Hosted mutation scores and platform
CI are not yet verified, and no speedup is claimed.
