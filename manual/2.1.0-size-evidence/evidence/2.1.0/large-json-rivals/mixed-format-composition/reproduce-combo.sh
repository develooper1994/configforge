#!/usr/bin/env bash
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
test "$(git -C src rev-parse HEAD)" = 392629ed6b0db3a57bf08cb5dec13270787b725b
sed -n '/git -C src restore/,/python E\/evolution-lexer\/lexer-variants.py/p' E/array-cursor/reproduce-cursor.sh | bash -e
python E/array-cursor/array-cursor.py
python E/mantissa-cursor/mantissa-cursor.py
python E/first-warm-radix/early-int.py
python E/first-warm-radix/toml-radix.py
test "$here" = "$PWD" || cp "$here/combine-sources.py" .
bash "$here/configure-combo.sh"
python "$here/build-combo.py"
ln -s numeric.o shared.o
for v in both wide; do ln -s "json-$v.o" "$v-json.o"; done
cp E/evolution-lexer/lexer-diff.cpp .
python "$here/combo-diff-py.py"
python combo-diff-generated.py > combo-diff.json
python "$here/capacity-controls.py" > capacity-controls.json
python "$here/mixed-panels.py" > mixed-a.jsonl
python "$here/mixed-panels.py" > mixed-b.jsonl
bash "$here/check-combo.sh"
python "$here/build-safe-combo.py"
sed "s/\['ref','json','toml','combined','capacity'\]/['ref','toml','combined','capacity','safecap']/" \
    "$here/mixed-panels.py" > mixed-holdout.py
python mixed-holdout.py > mixed-holdout.jsonl
python "$here/mixed-score.py" mixed-a.jsonl mixed-b.jsonl mixed-holdout.jsonl > mixed-score-all.jsonl
