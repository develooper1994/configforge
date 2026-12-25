#!/usr/bin/env python3
"""The recipes of the package registries (M-27, M-28).

    packaging.py release --version V --archive FILE --source FILE
        writes the version and the hashes of a release into the recipes of
        this tree: FILE are its amalgamation archive and GitHub's source
        archive of its tag
    packaging.py stage DIR
        the recipes as a registry would hold them, for the version and the
        sources of this checkout, with the archives beside them: what CI
        builds (DIR/meson, DIR/bazel, DIR/conda, DIR/esp-idf, DIR/platformio)
    packaging.py device DIR
        the library as two files with a device's options: JSON and CBOR, no
        operating system, one thread
    packaging.py check
        the recipes agree with each other, and a device's options exist
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import io
import json
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
URL = "https://github.com/develooper1994/configforge"

WRAP = "packaging/meson/configforge.wrap"
MESON = "packaging/meson/configforge/meson.build"
MODULE = "packaging/bazel/MODULE.bazel"
SOURCE = "packaging/bazel/source.json"
METADATA = "packaging/bazel/metadata.json"
CONDA = "packaging/conda/meta.yaml"
BREW = "packaging/homebrew/configforge.rb"
ESP = "packaging/esp-idf/idf_component.yml"
PIO = "packaging/platformio/library.json"

# The one pattern in each recipe whose group is the version.
VERSIONS = {
    WRAP: r"(?m)^directory = configforge-(\S+)$",
    MESON: r"(?m)^  version: '([^']+)',$",
    MODULE: r'(?m)^    version = "([^"]+)",$',
    CONDA: r'(?m)^{% set version = "([^"]+)" %}$',
    BREW: r"archive/refs/tags/v([0-9.]+[0-9])\.tar\.gz",
    ESP: r'(?m)^version: "([^"]+)"$',
    PIO: r'(?m)^  "version": "([^"]+)",$',
}


class RecipeError(Exception):
    """A recipe is not what this script knows."""


def set_one(text: str, pattern: str, value: str, name: str) -> str:
    """`text` with the group of its one match of `pattern` made `value`."""
    found = list(re.finditer(pattern, text))
    if len(found) != 1:
        raise RecipeError(f"{name}: {len(found)} matches of {pattern!r}, expected one")
    a, b = found[0].span(1)
    return text[:a] + value + text[b:]


def read(root: Path, name: str) -> str:
    return (root / name).read_text(encoding="utf-8")


def write(root: Path, name: str, text: str) -> None:
    with (root / name).open("w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def sri(data: bytes) -> str:
    """A hash as the Bazel registry writes one."""
    return "sha256-" + base64.b64encode(hashlib.sha256(data).digest()).decode("ascii")


def source_json(root: Path, version: str, archive: bytes, url: str) -> str:
    """Bazel's source.json: the archive, and the two files laid over it."""
    overlay = {
        name: sri((root / "packaging/bazel" / name).read_bytes())
        for name in ("BUILD.bazel", "MODULE.bazel")
    }
    return (
        json.dumps(
            {
                "integrity": sri(archive),
                "strip_prefix": f"configforge-{version}",
                "url": url,
                "overlay": overlay,
            },
            indent=4,
        )
        + "\n"
    )


def release(root: Path, version: str, archive: bytes, source: bytes) -> None:
    """Writes a release's version and hashes into the recipes under `root`."""
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
        raise RecipeError(f"not a version: {version}")
    texts = {name: read(root, name) for name in VERSIONS}
    for name, pattern in VERSIONS.items():
        texts[name] = set_one(texts[name], pattern, version, name)
    digest, source_digest = (hashlib.sha256(x).hexdigest() for x in (archive, source))
    file = f"configforge-{version}-amalgamation.tar.gz"
    url = f"{URL}/releases/download/v{version}/{file}"
    wrap = set_one(texts[WRAP], r"(?m)^source_url = (.*)$", url, WRAP)
    wrap = set_one(wrap, r"(?m)^source_filename = (.*)$", file, WRAP)
    texts[WRAP] = set_one(wrap, r"(?m)^source_hash = (.*)$", digest, WRAP)
    texts[CONDA] = set_one(
        texts[CONDA], r"(?m)^  sha256: ([0-9a-f]+)$", source_digest, CONDA
    )
    texts[BREW] = set_one(
        texts[BREW], r'(?m)^  sha256 "([0-9a-f]+)"$', source_digest, BREW
    )
    meta = json.loads(read(root, METADATA))
    if version not in meta["versions"]:
        meta["versions"].append(version)
    texts[METADATA] = json.dumps(meta, indent=4, ensure_ascii=False) + "\n"
    for name, text in texts.items():
        write(root, name, text)
    write(root, SOURCE, source_json(root, version, archive, url))


def project_version(root: Path) -> str:
    text = read(root, "lib/config/include/configforge/cf_version.h")
    return ".".join(
        re.findall(r"(?m)^#define CF_VERSION_(?:MAJOR|MINOR|PATCH)[ \t]+([0-9]+)", text)
    )


def amalgamate(root: Path, out: Path) -> None:
    subprocess.run(
        [sys.executable, str(root / "scripts/generate/amalgamate.py"), str(root), str(out)],
        check=True,
        stdout=subprocess.DEVNULL,
    )


def pack(directory: Path) -> bytes:
    """`directory` as a .tar.gz with its name as the one directory in it."""
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w:gz") as tar:
        tar.add(directory, arcname=directory.name)
    return out.getvalue()


def device_options(root: Path, header: str) -> dict[str, str]:
    """The options of the embedded-json profile that the header knows, with
    CBOR beside JSON and no operating system."""
    profile = read(root, "cmake/profiles/embedded-json.cmake")
    out = {"CF_PLATFORM_NONE": "1"}
    for name, value in re.findall(r"(?m)^set\((CF_\w+) (\S+) CACHE", profile):
        if value in ("ON", "OFF"):
            value = "1" if value == "ON" else "0"
        if not value.isdigit():
            continue
        known = re.search(rf"(?m)^#[ ]*ifndef {name}$", header) is not None
        if known or (value == "1" and name in ("CF_SINGLE_THREADED", "CF_FORCE_PORTABLE")):
            out[name] = value
    out["CF_WITH_CBOR"] = "1"
    return out


def device(root: Path, out: Path) -> None:
    """The amalgamation under `out`, a device's options at the header's top."""
    amalgamate(root, out)
    path = out / "configforge" / "configforge.h"
    header = path.read_text(encoding="utf-8")
    guard = "#define CONFIGFORGE_AMALGAMATED_H\n"
    if header.count(guard) != 1:
        raise RecipeError("configforge.h: its include guard was not found")
    lines = [
        "",
        "/* A device's options (scripts/release/packaging.py). Change one for the",
        "   whole program, this library included: the types' sizes follow them. */",
    ]
    for name, value in sorted(device_options(root, header).items()):
        lines += [f"#ifndef {name}", f"#define {name} {value}", "#endif"]
    header = header.replace(guard, guard + "\n".join(lines) + "\n")
    with path.open("w", encoding="utf-8", newline="\n") as f:
        f.write(header)
    shutil.copy(root / "LICENSE", out / "LICENSE")


def stage(root: Path, out: Path) -> None:
    """Everything CI builds, from this checkout."""
    if out.exists():
        raise RecipeError(f"{out} already exists")
    out = out.resolve()
    version = project_version(root)
    name = f"configforge-{version}"
    with tempfile.TemporaryDirectory() as tmp:
        tree = Path(tmp) / "amalgamation" / name
        amalgamate(root, tree)
        shutil.copy(root / "LICENSE", tree / "LICENSE")
        archive = pack(tree)
        source = subprocess.run(
            ["git", "-C", str(root), "archive", "--format=tar.gz", f"--prefix={name}/", "HEAD"],
            check=True,
            capture_output=True,
        ).stdout
        copy = Path(tmp) / "tree"
        shutil.copytree(root / "packaging", copy / "packaging")
        release(copy, version, archive, source)
        recipes = copy / "packaging"
        program = recipes / "conan/test_package/package_test.c"
        file = f"{name}-amalgamation.tar.gz"
        out.mkdir(parents=True)
        (out / file).write_bytes(archive)
        (out / f"{name}.tar.gz").write_bytes(source)

        # A project whose subprojects/ is WrapDB's, the archive in its cache.
        shutil.copytree(recipes / "meson/test", out / "meson")
        shutil.copy(program, out / "meson")
        sub = out / "meson/subprojects"
        shutil.copytree(recipes / "meson/configforge", sub / "packagefiles/configforge")
        shutil.copy(recipes / "meson/configforge.wrap", sub)
        (sub / "packagecache").mkdir()
        (sub / "packagecache" / file).write_bytes(archive)

        # A registry with this one module, and a module that asks for it.
        registry = out / "bazel/registry"
        entry = registry / "modules/configforge" / version
        (entry / "overlay").mkdir(parents=True)
        write(registry, "bazel_registry.json", "{}\n")
        shutil.copy(recipes / "bazel/metadata.json", entry.parent)
        for f in ("MODULE.bazel", "BUILD.bazel"):
            shutil.copy(recipes / "bazel" / f, entry / "overlay")
        for f in ("MODULE.bazel", "presubmit.yml"):
            shutil.copy(recipes / "bazel" / f, entry)
        write(entry, "source.json", source_json(copy, version, archive, (out / file).as_uri()))
        shutil.copytree(recipes / "bazel/test", out / "bazel/consumer")
        shutil.copy(program, out / "bazel/consumer")
        module = read(out / "bazel/consumer", "MODULE.bazel").replace("@VERSION@", version)
        write(out / "bazel/consumer", "MODULE.bazel", module)

        shutil.copytree(recipes / "conda", out / "conda")
        shutil.copy(program, out / "conda")
        text = read(out / "conda", "meta.yaml")
        url = (out / f"{name}.tar.gz").as_uri()
        write(out / "conda", "meta.yaml", set_one(text, r"(?m)^  url: (.*)$", url, CONDA))
        # What conda-forge's own build gives every recipe.
        write(
            out / "conda",
            "conda_build_config.yaml",
            'c_compiler: [gcc]\nc_stdlib: [sysroot]\nc_stdlib_version: ["2.28"]\n',
        )

        for target, files in (
            ("esp-idf", ("CMakeLists.txt", "idf_component.yml")),
            ("platformio", ("library.json",)),
        ):
            tree = out / target / "configforge"
            device(root, tree)
            for f in files:
                shutil.copy(recipes / target / f, tree)
            if target == "platformio":
                shutil.copy(program, out / target)
        app = out / "esp-idf/app"
        shutil.copytree(recipes / "esp-idf/test", app)
        shutil.copy(program, app / "main")
        shutil.copytree(out / "esp-idf/configforge", app / "components/configforge")


def check(root: Path) -> list[str]:
    """What is wrong with the recipes in the tree."""
    wrong = []
    have = {}
    for name, pattern in VERSIONS.items():
        found = re.findall(pattern, read(root, name))
        if len(found) != 1:
            wrong.append(f"{name}: no one version")
        else:
            have[name] = found[0]
    if len(set(have.values())) > 1:
        wrong.append("the recipes name different releases: " + ", ".join(
            f"{name} {version}" for name, version in sorted(have.items())
        ))
    version = have.get(MODULE, "")
    if json.loads(read(root, METADATA))["versions"][-1:] != [version]:
        wrong.append(f"{METADATA}: its last version is not {version}")
    source = json.loads(read(root, SOURCE))
    digest = re.findall(r"(?m)^source_hash = ([0-9a-f]{64})$", read(root, WRAP))
    want = [base64.b64decode(source["integrity"].split("-", 1)[1]).hex()]
    if digest != want:
        wrong.append(f"{SOURCE} and {WRAP} name different archives")
    for f, integrity in source["overlay"].items():
        if sri((root / "packaging/bazel" / f).read_bytes()) != integrity:
            wrong.append(f"{SOURCE}: the hash of {f} is stale (packaging.py release)")
    hashes = re.findall(r"(?m)^  sha256:? \"?([0-9a-f]{64})\"?$", read(root, CONDA) + read(root, BREW))
    if len(hashes) != 2 or hashes[0] != hashes[1]:
        wrong.append(f"{CONDA} and {BREW} name different archives")
    if "name: configforge\n" not in read(root, "zephyr/module.yml"):
        wrong.append("zephyr/module.yml: no name")
    return wrong


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n", maxsplit=1)[0])
    parser.add_argument("--root", type=Path, default=ROOT)
    sub = parser.add_subparsers(dest="what", required=True)
    p = sub.add_parser("release")
    p.add_argument("--version", required=True)
    p.add_argument("--archive", type=Path, required=True)
    p.add_argument("--source", type=Path, required=True)
    for name in ("stage", "device"):
        sub.add_parser(name).add_argument("dir", type=Path)
    sub.add_parser("check")
    args = parser.parse_args(argv)
    try:
        if args.what == "release":
            release(args.root, args.version, args.archive.read_bytes(), args.source.read_bytes())
        elif args.what == "stage":
            stage(args.root, args.dir)
        elif args.what == "device":
            device(args.root, args.dir)
        else:
            wrong = check(args.root)
            for line in wrong:
                print(f"packaging: {line}", file=sys.stderr)
            return 1 if wrong else 0
    except RecipeError as e:
        print(f"packaging: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
