#!/usr/bin/env bash
# Use scratch, exact worktree and pinned yyjson; see mantissa-cursor evidence.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
test "$(git -C src rev-parse HEAD)" = 392629ed6b0db3a57bf08cb5dec13270787b725b
grep -E '^(d2d58|ef803)' E/array-cursor/cursor-environment.txt | sha256sum -c
sed -n '/git -C src restore/,/python E\/evolution-lexer\/lexer-variants.py/p' E/array-cursor/reproduce-cursor.sh | bash -e
python E/array-cursor/array-cursor.py
python E/mantissa-cursor/mantissa-cursor.py
for n in build-warm.py warm-typed.cpp early-int.py; do
 test "$here" = "$PWD" || cp "$here/$n" .
done
bash "$here/build-early.sh"
cp E/evolution-lexer/lexer-diff.cpp .
python "$here/early-diff.py"
python early-diff-generated.py > early-diff.json
python "$here/warm-panels.py" > warm-a.jsonl
python "$here/warm-panels.py" > warm-b.jsonl
python "$here/warm-score.py" warm-a.jsonl warm-b.jsonl > early-score.jsonl
python "$here/radix-limits.py" > radix-limits.jsonl
python "$here/toml-radix.py"
python "$here/radix-build.py"
python "$here/radix-controls.py" > radix-controls.json
test "$here" = "$PWD" || cp "$here/warm-panels.py" .
python "$here/toml-panels.py"
python toml-panels-generated.py > radix-a.jsonl
python toml-panels-generated.py > radix-b.jsonl
python "$here/radix-score.py" radix-a.jsonl radix-b.jsonl > radix-score.jsonl
bash "$here/check-early-radix.sh"
