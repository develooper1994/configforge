# Shared interpolation: copy literal byte runs

This is a draft, not an unconditional speedup. The trial changes the
shared configuration expansion path after source decoding, not a JSON
or TOML parser. It treats a bounded run of ordinary bytes as one unit
in both the sizing pass and the output pass. A dollar remains for the
existing escape, reference and expression branches. The two passes,
exact allocation, quota check before addition, and diagnostics are
unchanged.

## Experimental results

Baseline: `134e287ab7b6b86e9f064c1342ae8d0ecc681123`.
AMD EPYC 9V74, Linux x86-64, GCC 14.2.0, Release without optional PGO;
one logical CPU. Each process builds configurations through the public
API, checks the entire result against an independently constructed byte
string including its terminator, and prints a checksum and CPU time.
Timed work includes validation, output comparison and cleanup, not
file parsing. Each workload has 18 randomized A/B pairs and 10 A/A
pairs per series, with a distinct input seed per pair. The confirming
series uses a different set of seeds. Neither series is a hardware cache-counter experiment.

Percentages are paired process CPU time deltas. Negative is faster.
Interval is the percentile bootstrap of the median (10,000 draws).

| Bytes between references | A/A median | A/B median | A/B 95% interval |
| --- | ---: | ---: | ---: |
| 0 (dense references and assorted escapes) | −0.9% | +1.1% | −0.6 to +6.3% |
| 8 | +1.6% | +1.4% | −4.7 to +3.9% |
| 48 | −2.4% | −15.9% | −17.8 to −10.7% |
| 512 | +0.5% | −38.0% | −39.9 to −34.2% |
| 4096 | +2.5% | −45.2% | −48.5 to −35.2% |

[Raw timings for this candidate](timing-simple.csv). The
[confirmation with different seeds](timing-simple-repeat.csv) gave
A/B medians of +0.1%, +2.1%, −14.8%, −39.5%, −44.0%. Small
cases are inconclusive. For the x86-64 linked probe the text section remained at
485,326 bytes, with data and BSS unchanged. This is not a general size
or memory measurement.

A separate thresholded version tested two branches around a 16-byte
tail and alternated between a scalar store and a copy. In [its repeat
series](timing.csv), the dense case cost +2.9% (+1.5 to +6.2%) and probe
text grew by 320 bytes. Its [first series](timing-first.csv) was noisier.
The simpler bounded search from the following byte avoids those branches
and is the candidate here. The earlier branch's results are not pooled
with the final candidate.

## Correctness and reproduction

A regression test moves the template syntax across 81 byte offsets and
covers an ordinary trailing run, UTF-8, bare dollars, an escaped opener,
an actual reference and exact termination. Existing expression and
expansion-limit tests pass. In the local full CTest run, 373 passed, 3 optional recipes skipped, and
two Unix-socket tests failed with the same local restriction on both
commits. Neither failing test is disabled.

Build both trees with `cmake -S SRC -B BUILD -G Ninja -DCMAKE_BUILD_TYPE=Release`
and `cmake --build BUILD --target configforge configforge_serialize`.
Copy [probe.c.txt](probe.c.txt) to `probe.c`. For each build, link:

```sh
gcc -Wall -Wextra -Werror -O3 -I"$build/generated" \
  $(find "$src/lib" -type d -name include -printf ' -I%p') \
  probe.c "$build/libconfigforge.a" "$build/libconfigforge_serialize.a" \
  -lm -o check-base # use check-try for the trial
```

With both executables in a scratch directory, copy [run.py.txt](run.py.txt)
to `run.py` and run `python3 run.py SCRATCH` (add seed `721901`
for the confirmation). The fixture is sized for the
runner's documented cohorts, not a general-purpose command-line parser.
Run on Linux; the runner pins to the first CPU in its allowed mask.
