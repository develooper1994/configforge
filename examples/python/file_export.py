"""Read and export a document using the public Python builder."""

from pathlib import Path
from tempfile import TemporaryDirectory

from configforge import Builder


def main() -> None:
    with TemporaryDirectory() as folder:
        directory = Path(folder)
        source = directory / "input"
        path = directory / "export.json"
        source.write_text('{"port":9090}', encoding="utf-8")
        cfg = Builder().read(str(source)).create()
        for bad_path, fmt, field in (("\0", None, "path"), (str(path), "\0", "format")):
            try:
                cfg.write_file(bad_path, fmt)
            except ValueError as error:
                assert field in str(error) and "NUL" in str(error)
            else:
                raise AssertionError(f"accepted a malformed {field}")
        assert not path.exists()
        cfg.write_file(str(path))
        assert Builder().read(str(path)).create()["port"] == 9090
    print("file export checks passed")


if __name__ == "__main__":
    main()
