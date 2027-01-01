"""Check a decision's named CTest evidence and generate the trace table (D-234)."""

import argparse
import re
import sys
from pathlib import Path

HEADING = re.compile(r"^## D-([0-9]+)\b")
MARKER = "**Tests.**"
TEST_NAME = r"`([^`\s]+)`"
TEST_REF = rf"{TEST_NAME}(?: \[([a-z][a-z-]*)\])?"
TEST_LIST = re.compile(rf"{TEST_REF}(?:, {TEST_REF})*\.")
SCOPED_TESTS = {
    "gate.cversion": "non-msvc",
    "gate.headers": "non-msvc",
    "gate.amalgamation": "non-msvc",
    "gate.install": "non-msvc-unix",
    "gate.cwe": "unix",
    "gate.perfpage": "unix",
    "doctor.action": "unix-bash",
    "doctor.pull": "doctor-report",
    "doctor.pull.tcp": "doctor-report",
    "check.warning_flags": "native-gnu-warnings",
    "python.binding": "shared-python-ini",
    "gen.python": "shared-python-ini",
    "dotnet.test": "shared-dotnet",
    "dotnet.trim": "shared-dotnet",
    "unit.refused.field1": "native-gnu-warnings",
    "unit.test_c11": "c-eleven-nonportable",
    "unit.refused.define1.c11": "c-eleven-nonportable",
    "unit.refused.define3.c11": "c-eleven-nonportable",
    "unit.refused.key1.cxx11": "cxx-eleven",
    "unit.refused.key2.cxx11": "cxx-eleven",
    "conformance.properties_java": "properties-java",
    "platform.freestanding": "none-bare",
    "query.pilot": "query-sqlite",
    "query.path": "query-sqlite",
    "query.replay": "query-sqlite",
    "query.document": "query-sqlite",
    "query.update": "query-sqlite",
    "query.update_db": "query-sqlite",
    "query.files": "query-sqlite",
    "query.emit_c": "query-sqlite",
    "codec.sql_run": "sqlite",
    "query.remote": "postgres",
    "unit.test_compress": "compress",
    "unit.test_compress_stream": "compress",
    "unit.test_gzip": "compress",
    "unit.test_zstd": "compress",
    "unit.test_zstd_version": "compress",
    "unit.test_inflate": "compress",
    "unit.test_xz": "compress",
    "unit.test_xz_version": "compress",
    "unit.test_lz4": "compress",
    "unit.test_pack": "compress",
}
SCOPES = frozenset(SCOPED_TESTS.values())
TEST_RECORD = re.compile(r"^ *Test\s+#\d+:\s+(\S+)", re.MULTILINE)


def read(path):
    return path.read_text(encoding="utf-8")


def sections(paths):
    for path in paths:
        section = None
        for line in read(path).splitlines():
            heading = HEADING.match(line)
            if heading:
                if section is not None:
                    yield section
                section = (int(heading[1]), line.partition(" — ")[2], [])
            elif line.startswith(MARKER) and section is not None:
                section[2].append(line[len(MARKER) :])
        if section is not None:
            yield section


def todo_ids(path):
    try:
        content = read(path)
    except FileNotFoundError:
        return set()
    ids = set()
    for line in content.splitlines():
        entry = line.strip()
        if not entry or entry.startswith("#"):
            continue
        match = re.fullmatch(r"D-([0-9]+)", entry)
        if not match:
            raise ValueError(f"{path}: invalid to-do entry {entry!r}; expected D-<number>")
        ids.add(int(match[1]))
    return ids


def validate(decisions, registered, todo, active_scopes=SCOPES):
    errors = []
    rows = {}
    traced = none = 0
    seen = set()
    for number, title, lines in decisions:
        label = f"D-{number}"
        if number in seen:
            errors.append(f"{label}: duplicate decision heading")
            continue
        seen.add(number)
        if not title:
            errors.append(f"{label}: decision heading needs a title after ' — '")
        if not lines:
            if number not in todo:
                errors.append(f"{label}: missing {MARKER} line and not in the to-do list")
            rows[number] = (title, "to do")
            continue
        if number in todo:
            errors.append(f"{label}: stale to-do entry (already has a {MARKER} line)")
        if len(lines) != 1:
            errors.append(f"{label}: duplicate {MARKER} lines")
            continue
        line = lines[0]
        if line.startswith(" none: ") and line.endswith("."):
            if len(line[len(" none: ") : -1].strip()) < 12:
                errors.append(f"{label}: none reason must have at least 12 characters")
            none += 1
        elif line.startswith(" ") and TEST_LIST.fullmatch(line[1:]):
            for name, scope in re.findall(TEST_REF, line):
                if scope and SCOPED_TESTS.get(name) != scope:
                    errors.append(f"{label}: scope [{scope}] is not allowed for {name}")
                elif name not in registered and (not scope or scope in active_scopes):
                    errors.append(f"{label}: CTest has no test named {name}")
            traced += 1
        else:
            errors.append(f"{label}: malformed {MARKER} line")
        rows[number] = (title, line[1:])
    if not seen:
        errors.append("no decision headings found")
    for number in sorted(todo - seen):
        errors.append(f"D-{number}: stale to-do entry (no such decision)")
    return errors, rows, traced, none


def render(rows, traced, none):
    pending = len(rows) - traced - none
    table = [
        "# Decision-to-test trace",
        "",
        "<!-- generated by `scripts/check/trace.py`; edit docs/Decisions.md, not this page -->",
        "",
        f"{len(rows)} decisions, {traced} traced to tests, {none} with none, {pending} to do",
        "",
        "| Decision | Title | Tests |",
        "| --- | --- | --- |",
    ]
    for number, (title, tests) in sorted(rows.items()):
        title = title.replace("|", r"\|")
        tests = tests.replace("|", r"\|")
        table.append(f"| D-{number} | {title} | {tests} |")
    return "\n".join(table) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--ctest", type=Path, required=True)
    parser.add_argument("--decisions", type=Path)
    parser.add_argument("--todo", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--write", action="store_true")
    parser.add_argument(
        "--scopes",
        help="configured CTest scopes, comma-separated; omitted requires every scoped test",
    )
    args = parser.parse_args()
    scope_list = args.scopes.split(",") if args.scopes else []
    active_scopes = SCOPES if args.scopes is None else set(scope_list)
    if not active_scopes <= SCOPES or len(scope_list) != len(set(scope_list)):
        parser.error("--scopes must name distinct known scopes")

    decisions = args.decisions or args.root / "docs/Decisions.md"
    todo = args.todo or args.root / "scripts/check/trace_todo.txt"
    out = args.out or args.root / "docs/compliance/Trace.md"
    # The default input has its own link-index gate when the entries are split.
    # An explicit --decisions file always addresses only that file.
    split = decisions.parent / "decisions"
    paths = sorted(split.glob("D-*.md")) if args.decisions is None else []
    try:
        errors, rows, traced, none = validate(
            sections(paths or [decisions]),
            set(TEST_RECORD.findall(read(args.ctest))),
            todo_ids(todo),
            active_scopes,
        )
        if errors:
            print("\n".join(errors), file=sys.stderr)
            return 1
        if args.write:
            out.write_bytes(render(rows, traced, none).encode("utf-8"))
    except (OSError, ValueError) as exc:
        print(f"trace: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
