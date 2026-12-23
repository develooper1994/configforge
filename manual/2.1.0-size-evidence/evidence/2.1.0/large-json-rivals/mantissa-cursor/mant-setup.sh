#!/usr/bin/env bash
# Use pinned evidence, pinned yyjson, and pristine scratch source (see parent).
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
test "$(git -C src rev-parse HEAD)" = 392629ed6b0db3a57bf08cb5dec13270787b725b
grep -E '^(d2d58|ef803)' E/array-cursor/cursor-environment.txt | sha256sum -c
sed -n '/git -C src restore/,/python E\/evolution-lexer\/lexer-variants.py/p' E/array-cursor/reproduce-cursor.sh | bash -e
python E/array-cursor/array-cursor.py
python "$here/mantissa-cursor.py"
cp E/numeric-stage-fusion/{gap-build.py,gap-build.sh,stage-sample.c} .
bash gap-build.sh shared cursor mantissa both yy
ln -s numeric.o shared.o
for v in shared cursor mantissa both; do ln -s "json-$v.o" "$v-json.o"; done
cp E/evolution-lexer/lexer-diff.cpp .
python E/numeric-stage-fusion/fusion-diff.py
sed -i "s/'exponent','merged'/'mantissa','both'/;s/496231966/735910615/" fusion-diff-generated.py
python "$here/mant-boundary.py"
python fusion-diff-generated.py > mant-diff.json
"$(cat gcc.path)" -O2 E/measure.c -o measure
sed -e "s/'exponent','merged'/'mantissa','both'/g" E/numeric-stage-fusion/fusion-trials.py > mant-trials.py
sed -e "s/'exponent'/'mantissa'/g;s/'merged'/'both'/g" E/numeric-stage-fusion/fusion-score.py > mant-score.py
python mant-trials.py > mant-a.jsonl
python mant-trials.py > mant-b.jsonl
python mant-score.py mant-a.jsonl mant-b.jsonl > mant-scores.jsonl
sed 's/for v in exponent merged/for v in mantissa both/' E/numeric-stage-fusion/check-fusion.sh > check-mant.sh
bash check-mant.sh
python E/numeric-stage-fusion/exp-fusion.py
python gap-build.py merged
python "$here/prior-holdout.py"
python prior-holdout-generated.py > mant-holdout.jsonl
