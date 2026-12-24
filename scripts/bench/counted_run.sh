#!/bin/bash
# The run of ci that counted the instructions of a commit's tree, for the job
# `history` of .github/workflows/bench.yml (D-111): `run=<id>`, or nothing and a
# notice when there is none.
#
#   scripts/bench/counted_run.sh <commit>
#
# Needs gh, GITHUB_REPOSITORY and the commit's history. Only a full run counts. A
# push to main is seldom one: it is a merge whose second parent was fully run, and
# that run counts for the merge when both have one tree.
set -euo pipefail

if [ "$#" -ne 1 ]; then
  echo "usage: counted_run.sh <commit>" >&2
  exit 2
fi
head=$(git rev-parse --verify "$1^{commit}")
merged=$(git rev-parse --verify --quiet "$head^2" || true)

for sha in "$head" "$merged"; do
  if [ -z "$sha" ] || ! git diff --quiet "$head" "$sha"; then
    continue
  fi
  # A fork's run of the same commit is not ours to trust.
  runs=$(gh api "repos/$GITHUB_REPOSITORY/actions/runs?head_sha=$sha&status=success&per_page=100" \
    --jq ".workflow_runs[] | select(.path == \".github/workflows/ci.yml\"
          and .head_repository.full_name == \"$GITHUB_REPOSITORY\") | .id")
  for run in $runs; do
    found=$(gh api "repos/$GITHUB_REPOSITORY/actions/runs/$run/artifacts?name=bench-quick" \
      --jq '[.artifacts[] | select(.expired | not)] | length')
    if [ "$found" -gt 0 ]; then
      echo "run=$run"
      exit 0
    fi
  done
done
echo "::notice::no full run of ci counted the tree of $head; nothing is added" >&2
