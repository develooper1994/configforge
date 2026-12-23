#!/usr/bin/env bash
# In a scratch directory with E evidence, exact source worktree, pinned
# yyjson and local GCC/G++ 16.2. Do not overlap a compiler and benchmarks.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
test "$(git -C src rev-parse HEAD)" = 392629ed6b0db3a57bf08cb5dec13270787b725b
grep -E '^(d2d58|ef803)' E/array-cursor/cursor-environment.txt | sha256sum -c
sed -n '/git -C src restore/,/python E\/evolution-lexer\/lexer-variants.py/p' E/array-cursor/reproduce-cursor.sh | bash -e
python E/array-cursor/array-cursor.py
for f in gap-build.py stage-sample.c; do
 test "$here" = "$PWD" || cp "$here/$f" .
done
bash "$here/gap-build.sh"
python "$here/sample-stages.py" > samples-raw.jsonl
python "$here/reduce-stages.py" samples-raw.jsonl > stage-summary.jsonl
python "$here/exp-fusion.py"
python gap-build.py exponent merged
ln -s numeric.o shared.o
for v in shared cursor exponent merged; do ln -s "json-$v.o" "$v-json.o"; done
cp E/evolution-lexer/lexer-diff.cpp .
python "$here/fusion-diff.py"
python fusion-diff-generated.py > fusion-diff.json
"$(cat gcc.path)" -O2 E/measure.c -o measure
python "$here/fusion-trials.py" > fusion-a.jsonl
python "$here/fusion-trials.py" > fusion-b.jsonl
python "$here/fusion-score.py" fusion-a.jsonl fusion-b.jsonl > fusion-scores.jsonl
bash "$here/check-fusion.sh"
