"""Compare callgrind function shares in two profile.py JSON reports."""

import argparse
import json
import sys
from decimal import Decimal, DecimalException
from pathlib import Path


def load(path):
    with path.open(encoding="utf-8") as stream:
        data = json.load(stream, parse_float=Decimal)
    if (
        not isinstance(data, dict)
        or type(data.get("schema")) is not int
        or data["schema"] != 1
        or not isinstance(data.get("tables"), list)
    ):
        raise ValueError("expected schema 1 with a tables list")
    tables = {}
    for table in data["tables"]:
        if not isinstance(table, dict) or not isinstance(table.get("title"), str):
            raise TypeError("invalid table title")
        title = table["title"]
        if not title.startswith("callgrind"):
            continue
        section, rows = table.get("section"), table.get("rows")
        if not isinstance(section, str) or not section or not isinstance(rows, list):
            raise ValueError("invalid callgrind section or rows")
        if (section, title) in tables:
            raise ValueError("duplicate callgrind section and title")
        shares = {}
        for row in rows:
            if (
                not isinstance(row, list)
                or len(row) < 2
                or not isinstance(row[0], str)
                or not row[0]
            ):
                raise ValueError("invalid callgrind row")
            name, value = row[:2]
            if type(value) not in (int, Decimal):
                raise ValueError("invalid callgrind share")
            share = Decimal(value)
            if not share.is_finite() or not 0 <= share <= 100:
                raise ValueError("invalid callgrind share")
            if name in shares:
                raise ValueError("duplicate callgrind function")
            shares[name] = share
        tables[section, title] = shares
    return tables


def text(value):
    number = str(value)
    return (
        number.rstrip("0").rstrip(".")
        if "." in number and "E" not in number
        else number
    )


def differences(old, new):
    for section, title in sorted(old.keys() | new.keys()):
        before = old.get((section, title), {})
        after = new.get((section, title), {})
        for name in sorted(before.keys() | after.keys()):
            if name not in before:
                change = f"appeared -> {text(after[name])}%"
            elif name not in after:
                change = f"{text(before[name])}% -> gone"
            else:
                delta = after[name] - before[name]
                if abs(delta) < 5:
                    continue
                sign = "+" if delta > 0 else "-"
                change = (
                    f"{text(before[name])}% -> {text(after[name])}% "
                    f"({sign}{text(abs(delta))} points)"
                )
            yield f"{section}: {name} {change}"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("old", type=Path)
    parser.add_argument("new", type=Path)
    args = parser.parse_args(argv)
    reports = []
    for path in (args.old, args.new):
        try:
            reports.append(load(path))
        except (OSError, TypeError, ValueError, DecimalException) as exc:
            print(f"profdiff: {path}: {exc}", file=sys.stderr)
            return 2
    for line in differences(*reports):
        print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
