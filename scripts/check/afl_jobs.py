"""Run at most two existing AFL readers, stopping the others on failure."""

import contextlib
import os
import signal
import subprocess
import sys
import time


def stop(active):
    """Terminate whole reader groups, including afl-fuzz and its children."""
    for proc in active:
        with contextlib.suppress(ProcessLookupError):
            os.killpg(proc.pid, signal.SIGTERM)
    deadline = time.monotonic() + 3
    for proc in active:
        with contextlib.suppress(subprocess.TimeoutExpired):
            proc.wait(timeout=max(0, deadline - time.monotonic()))
    for proc in active:
        # The group may outlive the CMake process that started it.
        with contextlib.suppress(ProcessLookupError):
            os.killpg(proc.pid, signal.SIGKILL)
        proc.wait()


def main(cmake, script, build, seconds, *targets):
    pending = iter(targets)
    active = {}
    parent = os.getppid()
    interrupted = 0

    def on_signal(signum, _frame):
        nonlocal interrupted
        if not interrupted:
            interrupted = signum

    for sig in (signal.SIGINT, signal.SIGTERM):
        signal.signal(sig, on_signal)
    try:
        while True:
            if interrupted or os.getppid() != parent:
                return 128 + (interrupted or signal.SIGTERM)
            failed = False
            for proc, name in list(active.items()):
                code = proc.poll()
                if code == 0:
                    del active[proc]
                elif code is not None:
                    print(f"afl worker {name} exited {code}", file=sys.stderr)
                    failed = True
            if failed:
                return 1
            while len(active) < 2 and not interrupted:
                name = next(pending, None)
                if name is None:
                    break
                proc = subprocess.Popen(
                    [cmake, f"-DBUILD={build}", f"-DSECONDS={seconds}",
                     f"-D_AFL_TARGET={name}", "-P", script],
                    stdin=subprocess.DEVNULL,
                    start_new_session=True,
                )
                active[proc] = name
            if not active:
                return 128 + interrupted if interrupted else 0
            time.sleep(0.05)
    finally:
        stop(active)


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
