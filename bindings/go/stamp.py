"""stamp.py - native_stamp.h: the digest of the amalgamation in native/.

Go rebuilds a cgo package when a file of the package's own directory
changes, not when one in native/ does. native.c includes this header, so a
new amalgamation is compiled and never answered from the build cache.
"""
import hashlib
import pathlib

here = pathlib.Path(__file__).resolve().parent
digest = hashlib.sha256()
for path in sorted((here / "native").rglob("*.[ch]")):
    digest.update(path.read_bytes())
(here / "native_stamp.h").write_text(
    f"/* Written by stamp.py: sha256 of native/. */\n/* {digest.hexdigest()} */\n",
    encoding="ascii", newline="\n")
