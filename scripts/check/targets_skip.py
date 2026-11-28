#!/usr/bin/env python3
"""The tests CI's `targets` job leaves out under qemu-user (L-17, D-156).

    targets_skip.py <ctest -N output> [skip-list]

Reads `targets-skip.txt` (one entry a line, `<regex> | <reason>`, `#` comments
and blank lines ignored), prints the `|`-joined regex of the entries for
`ctest -E` (`^$` when the list is empty) and exits 1 naming the entry when
one matches no test of the listing, has no reason, or matches the byte-order
and image tests (`cbor`, `tlv`, `image`): those run on every target, the
point of the job.
"""

import os
import re
import sys

PROTECTED = ("cbor", "tlv", "image")


def protected(regex):
    """Return the protected word an entry names, else None."""
    low = regex.lower()
    for word in PROTECTED:
        if word in low:
            return word
    return None


def read_entries(path):
    """Return [(regex, reason)]; raise ValueError naming a bad line."""
    entries = []
    with open(path, encoding="utf-8") as f:
        for number, raw in enumerate(f, 1):
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            regex, bar, reason = line.partition(" | ")
            regex = regex.strip()
            if not bar or not reason.strip():
                raise ValueError(
                    "%s:%d: '%s' has no reason (`<regex> | <reason>`)"
                    % (path, number, regex)
                )
            word = protected(regex)
            if word:
                raise ValueError(
                    "%s:%d: '%s' names %s, whose tests run on every target"
                    % (path, number, regex, word)
                )
            try:
                re.compile(regex)
            except re.error as err:
                raise ValueError("%s:%d: '%s': %s" % (path, number, regex, err))
            entries.append((regex, reason.strip()))
    return entries


def test_names(path):
    """Return the test names of a `ctest -N` listing."""
    names = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            m = re.match(r"\s*Test\s+#\d+:\s+(\S+)", line)
            if m:
                names.append(m.group(1))
    return names


def main(argv):
    if not argv or len(argv) > 2:
        sys.stderr.write("usage: targets_skip.py <ctest -N output> [skip-list]\n")
        return 2
    here = os.path.dirname(os.path.abspath(__file__))
    skip = argv[1] if len(argv) > 1 else os.path.join(here, "targets-skip.txt")
    try:
        entries = read_entries(skip)
    except ValueError as err:
        sys.stderr.write("targets_skip: %s\n" % err)
        return 1
    names = test_names(argv[0])
    for regex, _ in entries:
        if not any(re.search(regex, name) for name in names):
            sys.stderr.write(
                "targets_skip: entry '%s' matches no test of the listing\n" % regex
            )
            return 1
    print("|".join(regex for regex, _ in entries) or "^$")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
