#!/usr/bin/env bash
# Run from scratch, with E (evidence directory symlink), product worktree
# src at 392629ed, 09290466 available, GCC/G++16.2, and pinned rival sources.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
test "$(git -C src rev-parse HEAD)" == 392629ed6b0db3a57bf08cb5dec13270787b725b
test "$(git -C rival/rapid rev-parse HEAD)" == f54b0e47a08782a6131cc3d60f94d038fa6e0a51
grep -E '^(d2d58|ef803|f2287|c2bd7)' E/array-cursor/cursor-environment.txt | sha256sum -c
sed -n '/git -C src restore/,/python E\/evolution-lexer\/lexer-variants.py/p' E/array-cursor/reproduce-cursor.sh | bash -e
for name in prepare-build.sh unroll-digits.py prepare-panels.py build-runs.py digit-run-bench.cpp; do
  test "$here" = "$PWD" || cp "$here/$name" .
done
bash prepare-build.sh
bash E/shared-lexical/build-shared-rivals.sh
python build-runs.py
python prepare-panels.py
python unroll-diff.py
python "$here/digit-run-panels.py" > digit-run-pairs.jsonl
python unroll-e2e.py > unroll-a.jsonl
python unroll-e2e.py > unroll-b.jsonl
python "$here/unroll-score.py" unroll-a.jsonl unroll-b.jsonl > unroll-scores.jsonl
