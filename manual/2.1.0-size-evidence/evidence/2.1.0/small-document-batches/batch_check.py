"""Linux-only scratch adapter: bounded NUL-delimited paths to codec check."""
import argparse
import os
import subprocess
import sys

MAX_PATH = 4096
MAX_BYTES = 48 * 1024
MAX_FILES = 100_000
PATHS_PER_BATCH = 64


def manifest(stream):
    pending = bytearray()
    count = 0
    while True:
        block = stream.read(MAX_PATH)
        if not block:
            if pending:
                raise ValueError("expected a final NUL")
            return
        terms = block.split(b'\0')
        for part in terms[:-1]:
            pending.extend(part)
            if not pending or len(pending) > MAX_PATH:
                raise ValueError("empty path or path exceeds byte limit")
            count += 1
            if count > MAX_FILES:
                raise ValueError("file count exceeds limit")
            yield bytes(pending)
            pending.clear()
        pending.extend(terms[-1])
        if len(pending) > MAX_PATH:
            raise ValueError("path exceeds byte limit")


def run(codec, stream):
    worst, size, batch = 0, 0, []
    for raw in manifest(stream):
        # Relative path components such as - or --as are never parsed as options.
        path = raw if raw.startswith(b'/') else b'./' + raw
        cost = len(path) + 1
        if batch and (len(batch) == PATHS_PER_BATCH or size + cost > MAX_BYTES):
            worst = max(worst, decode(codec, batch))
            batch, size = [], 0
        batch.append(path)
        size += cost
    return max(worst, decode(codec, batch)) if batch else worst


def decode(codec, batch):
    result = subprocess.run([codec, b'check', *batch], stdin=subprocess.DEVNULL, timeout=30)
    return result.returncode if result.returncode >= 0 else 2


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('codec', help='explicit path to configforge-codec')
    args = parser.parse_args()
    if os.name != 'posix':
        parser.error('this proof supports POSIX byte paths only')
    try:
        return run(os.fsencode(os.path.abspath(args.codec)), sys.stdin.buffer)
    except (ValueError, OSError, subprocess.TimeoutExpired) as exc:
        print(f'batch-check: {exc}; earlier groups may already have completed', file=sys.stderr)
        return 2


if __name__ == '__main__':
    sys.exit(main())
