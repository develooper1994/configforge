"""The Python binding: the same contract; cf.Error on a refusal."""

import sys

import configforge as cf


def main() -> int:
    # start:1
    builder = cf.Builder.app("myapp").define("server.port", 8080, min=1, max=65535)
    try:
        cfg = builder.create()
    except cf.Error as e:
        print(e, file=sys.stderr)
        return 1
    print("port", cfg["server.port"])
    print(cfg.explain("server.port"), end="")
    # end:1
    return 0


if __name__ == "__main__":
    sys.exit(main())
