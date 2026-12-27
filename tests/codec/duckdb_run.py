"""The scripts of `convert --to sql --dialect duckdb` run by DuckDB, and the document
made again of its tables by what _configforge says, held against the one there was.

duckdb_run.py <configforge-codec> <tests/codec/data> <directory> [<documents>]"""
import json
import math
import pathlib
import random
import struct
import subprocess
import sys

import duckdb

CODEC, DATA, WORK = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
COUNT = int(sys.argv[4]) if len(sys.argv) > 4 else 30


def script(document, *how):
    made = subprocess.run([CODEC, "convert", str(document), "--to", "sql", "--dialect",
                           "duckdb", *how], capture_output=True, check=False)
    if made.returncode != 0:
        raise SystemExit(f"{document} {how}: exit {made.returncode}\n{made.stderr.decode()}")
    return made.stdout.decode()


def spelt(value):
    """Values that are one only where type, sign and digits are."""
    return json.dumps(value, sort_keys=True, ensure_ascii=False)


def same(what, got, want):
    if spelt(got) != spelt(want):
        raise SystemExit(f"{what}:\n{spelt(got)[:4000]}\nis not\n{spelt(want)[:4000]}")


def put(record, path, value):
    """`path` is a dotted one; a name with a dot in it is quoted."""
    names = json.loads("[" + path + "]") if path.startswith('"') else path.split(".")
    for name in names[:-1]:
        record = record.setdefault(name, {})
    record[names[-1]] = value


def quoted(name):
    return '"' + name.replace('"', '""') + '"'


def tables(db):
    """The document of the `records` shape."""
    about = {}
    for table, column, path, _, made, null in db.execute(
            "SELECT * FROM _configforge_columns").fetchall():
        about.setdefault(table, []).append((column, path, made, null))
    document, records = {}, {}
    for _, name, _, parent, path, key in db.execute("SELECT * FROM _configforge").fetchall():
        rows = db.execute(f"SELECT * FROM {quoted(name)} ORDER BY _pos").fetchall()
        names = [column[0] for column in db.description]
        mine, lists = {}, {}
        for row in rows:
            cell = dict(zip(names, row))
            record = {}
            for column, path_in, made, null in about[name]:
                if made or (cell[column] is None and null == "absent"):
                    continue
                if path_in == "":
                    record = cell[column]
                else:
                    put(record, path_in, cell[column])
            mine[cell[key]] = record
            lists.setdefault(cell.get("_parent"), []).append(record)
        records[name] = mine
        if parent is None:
            put(document, path, lists[None])
            continue
        empty = next(null for column, _, _, null in about[name] if column == "_parent")
        for key_of, record in records[parent].items():
            if key_of in lists or empty == "empty":
                put(record, path, lists.get(key_of, []))
    return document


def nodes(value, path=""):
    """The rows of the `nodes` shape, without their numbers."""
    if isinstance(value, dict):
        yield path, "table", None
        for name, inner in value.items():
            yield from nodes(inner, f"{path}.{name}" if path else name)
    elif isinstance(value, list):
        yield path, "array", None
        for i, inner in enumerate(value):
            yield from nodes(inner, f"{path}[{i}]")
    elif value is None:
        yield path, "null", None
    elif isinstance(value, bool):
        yield path, "bool", str(int(value))
    elif isinstance(value, int):
        yield path, "int", str(value)
    elif isinstance(value, float):
        yield path, "real", value
    else:
        yield path, "string", value


TEXTS = ["", "it's", 'say "x"', "a\\nb", "a\r\nb\r", "\t", "İzmir", "\U0001f600", "'); DROP",
         "$$", "--", "/*", "NULL", "0.10", "\u2028", "x" * 3000]


def real(r):
    while True:
        x = r.choice([0.0, -0.0, 5e-324, 1.7976931348623157e308, 0.1, 79.0116619, 1e22,
                      round(r.uniform(-1e6, 1e6), r.randint(1, 12)),
                      struct.unpack("<d", r.randbytes(8))[0]])
        if math.isfinite(x):
            return float(x)


def column(r):
    kind = r.randrange(4)
    make = [lambda: r.choice([0, -1, 2**63 - 1, -2**63, r.getrandbits(40)]), lambda: real(r),
            lambda: r.random() < 0.5, lambda: r.choice(TEXTS)][kind]
    gap = r.choice(["", "", "null", "absent"])
    return make, gap


def listed(r, depth=0):
    """Records of the columns there are, one gap a column, and lists in them."""
    columns = {f"c{i}": column(r) for i in range(r.randint(1, 5))}
    records = []
    for _ in range(r.choice([1, 2, 7, 600 if depth == 0 else 3])):
        record = {"at": len(records)}
        for name, (make, gap) in columns.items():
            if gap and r.random() < 0.4:
                if gap == "null":
                    record[name] = None
            else:
                record[name] = make()
        records.append(record)
    for i in range(r.randint(0, 2) if depth < 2 else 0):
        gap = r.choice(["", "empty", "absent"])
        for record in records:
            if gap and r.random() < 0.4:
                if gap == "empty":
                    record[f"l{i}"] = []
            else:
                record[f"l{i}"] = [r.randint(0, 9) for _ in range(r.randint(1, 3))]
    return records


def main():
    out = pathlib.Path(WORK)
    related = ["--key", "people=id", "--key", "orders=no", "--ref", "orders.buyer=people.id",
               "--ref", "people.boss=people.id"]
    records = DATA / "sql-records.json"
    db = duckdb.connect()
    db.execute(script(records, *related))
    same("sql-records", tables(db), json.loads(records.read_text(encoding="utf-8")))

    r = random.Random(12)
    path = out / "d.json"
    for i in range(COUNT):
        document = {f"t{k}": listed(r) for k in range(r.randint(1, 2))}
        path.write_text(json.dumps(document, ensure_ascii=r.random() < 0.5), encoding="utf-8")
        db = duckdb.connect()
        db.execute(script(path))
        same(f"document {i}, its tables", tables(db), document)
        db = duckdb.connect()
        db.execute(script(path, "--shape", "nodes", "--table", "n"))
        got = [(p, t, float(v) if t == "real" else v) for _, p, t, v in
               db.execute("SELECT * FROM n ORDER BY seq").fetchall()]
        same(f"document {i}, its nodes", got, list(nodes(document)))

    # A number of more digits than a double, and an integer past 64 bits, by their digits.
    path.write_text('{"a": 18446744073709551616, "b": [0.12345678901234567890123]}')
    db = duckdb.connect()
    db.execute(script(path, "--shape", "nodes", "--table", "n"))
    same("digits", [v for (v,) in db.execute("SELECT value FROM n WHERE value IS NOT NULL "
                                             "ORDER BY seq").fetchall()],
         ["18446744073709551616", "0.12345678901234567890123"])

    # A table that is there stops the script, and nothing of it stays.
    path.write_text('{"a": [{"x": 1}], "b": [{"x": 1}]}')
    db = duckdb.connect()
    db.execute("CREATE TABLE b(mine INTEGER)")
    for statement in script(path).split(";\n"):
        try:
            db.execute(statement)
        except duckdb.Error:
            pass
    same("a table that is there", [db.execute("SELECT table_name FROM duckdb_tables()").fetchall(),
                                   db.execute("SELECT count(*) FROM b").fetchall()],
         [[["b"]], [[0]]])

    # The way back is DuckDB's own.
    text = db.execute(f"COPY (SELECT 1 AS x, 'it''s' AS y) TO '{(out / 'back.csv').as_posix()}'")
    del text
    back = subprocess.run([CODEC, "convert", str(out / "back.csv"), "--to", "json", "--compact"],
                          capture_output=True, check=True)
    same("the way back", json.loads(back.stdout), {"rows": [{"x": "1", "y": "it's"}]})
    print(f"DuckDB {duckdb.__version__}: {COUNT} documents, each by both shapes")


main()
