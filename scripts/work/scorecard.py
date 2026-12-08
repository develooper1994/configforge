"""Print the checks published by OpenSSF Scorecard for ConfigForge."""

import argparse
import json
import sys
from pathlib import Path
from urllib.request import urlopen

URL = "https://api.scorecard.dev/projects/github.com/develooper1994/configforge"
LIMIT = 1024 * 1024


def lines(result):
    if not isinstance(result, dict):
        raise TypeError("not a Scorecard result")
    overall = result.get("score")
    checks = result.get("checks")
    if (
        type(overall) not in (int, float)
        or not 0 <= overall <= 10
        or not isinstance(checks, list)
        or not checks
    ):
        raise ValueError("no published checks")
    rows = []
    for check in checks:
        if not isinstance(check, dict):
            raise TypeError("invalid check row")
        name, score, reason = (check.get(key) for key in ("name", "score", "reason"))
        if (
            not isinstance(name, str)
            or name.splitlines() != [name]
            or type(score) is not int
            or not -1 <= score <= 10
            or not isinstance(reason, str)
            or not reason.splitlines()
        ):
            raise TypeError("invalid check row")
        rows.append((score, name, reason.splitlines()[0]))
    return [f"{score}/10  {name}  {reason}" for score, name, reason in sorted(rows)] + [
        f"overall: {overall}"
    ]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--file", type=Path, help="read an existing JSON result")
    args = parser.parse_args()
    try:
        with args.file.open("rb") if args.file else urlopen(URL, timeout=30) as source:
            data = source.read(LIMIT + 1)
        if len(data) > LIMIT:
            raise ValueError("result exceeds 1 MiB")
        output = lines(json.loads(data))
    except (OSError, TypeError, ValueError) as exc:
        print(f"scorecard: {exc}", file=sys.stderr)
        return 1
    print("\n".join(output))
    return 0


if __name__ == "__main__":
    sys.exit(main())
