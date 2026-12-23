"""The fixtures of query_cost.py (Y-46, D-246): the pilot's services at scale.

usage: python3 scripts/bench/query_fixtures.py <configforge-codec> <directory> <services>

Writes services.yaml, services.toml, services.cbor and inventory.db. Of every
hundred services one is registered on another port, one is not registered and
one is registered with no port, as in tests/query/data; the rest agree.
"""

import os
import sqlite3
import subprocess
import sys


def name(i):
    return f"service-{i:06d}"


def registration(i):
    """The service's row in the inventory, or None."""
    kind = i % 100
    if kind == 2:
        return None
    return (name(i), {1: 444, 3: None}.get(kind, 443))


def expected(count):
    """What the pilot's statement gives, in its order."""
    rows = []
    for i in range(count):
        row = registration(i)
        if row is None or row[1] != 443:
            rows.append(
                {
                    "name": name(i),
                    "configured_port": 443,
                    "registered_port": None if row is None else row[1],
                }
            )
    return rows


def write(codec, where, count):
    os.makedirs(where, exist_ok=True)
    with open(os.path.join(where, "services.yaml"), "w", encoding="utf-8") as f:
        f.write("services:\n")
        f.writelines(f"  - name: {name(i)}\n    port: 443\n" for i in range(count))
    toml = os.path.join(where, "services.toml")
    with open(toml, "w", encoding="utf-8") as f:
        f.writelines(
            f'[[services]]\nname = "{name(i)}"\nport = 443\n' for i in range(count)
        )
    # From the typed document: YAML's would hold the ports as text.
    cbor = os.path.join(where, "services.cbor")
    subprocess.run([codec, "convert", toml, "--to", "cbor", "--out", cbor], check=True)
    db = os.path.join(where, "inventory.db")
    if os.path.exists(db):
        os.remove(db)
    con = sqlite3.connect(db)
    con.execute("CREATE TABLE registrations(name TEXT NOT NULL UNIQUE, port INTEGER)")
    rows = (registration(i) for i in range(count))
    con.executemany("INSERT INTO registrations VALUES (?, ?)", (r for r in rows if r))
    con.commit()
    con.close()


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    write(sys.argv[1], sys.argv[2], int(sys.argv[3]))
