"""Check the compiled POSIX adapter's macOS sync decision on Linux."""

import json
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile


def main():
    build = Path(sys.argv[1]).resolve()
    here = Path(__file__).resolve().parent
    database = json.loads((build / "compile_commands.json").read_text())
    entry = next(e for e in database if e["file"].endswith("/posix/file.c"))
    command = shlex.split(entry["command"])
    cmd = command[: command.index("-o")]
    fake = "-DF_FULLFSYNC=55"
    with tempfile.TemporaryDirectory() as work:
        obj = Path(work) / "fake-macos.o"
        run = Path(work) / "test-sync-policy"
        subprocess.run(
            [*cmd, "-D__APPLE__", fake, "-ffunction-sections", "-c",
             entry["file"], "-o", str(obj)],
            cwd=entry["directory"], check=True,
        )
        include = next(p for p in cmd if p.endswith("/lib/port/include"))
        subprocess.run(
            [cmd[0], "-std=c99", fake, include, str(here / "test-sync-policy.c"),
             str(obj), "-Wl,--gc-sections", "-Wl,--wrap=fcntl", "-Wl,--wrap=fsync",
             "-o", str(run)], check=True,
        )
        subprocess.run([str(run)], check=True)


if __name__ == "__main__":
    main()
