"""start.py - docs/start/python.md: from the build to explain() (D-160).

    python start.py                     server.port = 8080, the default
    python start.py --server.port=7000  the command line overrides it
"""

import sys

import configforge as cf


def main() -> int:
    # start:2
    builder = cf.Builder.app("start").define("server.port", 8080, min=1, max=65535)
    # end:2
    # start:3
    try:
        cfg = builder.create()
    except cf.Error as e:
        print(e, file=sys.stderr)
        return 1
    print(f"server.port = {cfg['server.port']}")
    # end:3
    # start:5
    print(cfg.explain("server.port"), end="")
    # end:5
    return 0


if __name__ == "__main__":
    sys.exit(main())
