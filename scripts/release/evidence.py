"""Assemble a deterministic ConfigForge release evidence pack (M-20)."""

import argparse
import gzip
import hashlib
import io
import json
import os
import re
import stat
import subprocess
import tarfile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VERSION_HEADER = "lib/config/include/configforge/cf_version.h"
MAX_FILE = 32 * 1024 * 1024
MAX_PACK = 128 * 1024 * 1024
CORPUS = re.compile(r"corpus_[a-z0-9_]+")
COUNTER = re.compile(rb"CF_FUZZ_SECONDS=([0-9]{1,9})")
TRACKED = {
    "deviations": ("docs/compliance/deviations.txt",),
    "cert_matrix": ("docs/compliance/Cert.md",),
    "cwe_table": ("docs/compliance/cwe_table.md",),
    "known_weaknesses": ("docs/compliance/known_weaknesses.md",),
    "benchmark": ("docs/Performance.md", "bench/baseline/instructions.json"),
    "safety_manual": ("docs/compliance/safety-manual.md",),
}
GENERATED = {
    "misra_report": "build/misra/report.md",
    "mutation_score": "build/mutation/score.json",
    "reproducible_build": "build/repro/result.json",
}


def json_bytes(obj):
    return (json.dumps(obj, indent=2, sort_keys=True, ensure_ascii=True) + "\n").encode()


def git(root, *args):
    return subprocess.run(
        ["git", "-C", str(root), *args],
        capture_output=True,
        check=True,
    )


def checkout(root):
    commit = git(root, "rev-parse", "--verify", "HEAD").stdout.decode().strip()
    epoch = int(git(root, "show", "-s", "--format=%ct", commit).stdout)
    header = git(root, "show", commit + ":" + VERSION_HEADER).stdout.decode()
    parts = [
        re.findall(rf"^#define CF_VERSION_{part}[ \t]+([0-9]+)[ \t]*$", header, re.MULTILINE)
        for part in ("MAJOR", "MINOR", "PATCH")
    ]
    if any(len(part) != 1 for part in parts):
        raise ValueError("invalid version header in HEAD")
    return commit, epoch, ".".join(part[0] for part in parts)


def regular(info):
    return not (
        stat.S_ISLNK(info.st_mode)
        or getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
    )


def checked_stat(path):
    """Never follow links in a path, including a Windows reparse point."""
    path = Path(os.path.abspath(path))
    for part in (*reversed(path.parents), path):
        try:
            info = part.lstat()
        except (FileNotFoundError, NotADirectoryError):
            return None
        if not regular(info):
            raise ValueError("linked evidence path refused: " + part.name)
    return info


def evidence_file(path, limit=MAX_FILE):
    path = Path(os.path.abspath(path))
    info = checked_stat(path)
    if info is None:
        return None
    if not stat.S_ISREG(info.st_mode):
        raise ValueError("evidence is not a regular file: " + path.name)
    if info.st_nlink != 1 or info.st_size > limit:
        raise ValueError("linked or oversized evidence file: " + path.name)
    flags = (
        os.O_RDONLY
        | getattr(os, "O_BINARY", 0)
        | getattr(os, "O_NOFOLLOW", 0)
        | getattr(os, "O_NONBLOCK", 0)
    )
    with os.fdopen(os.open(path, flags), "rb") as src:
        opened = os.fstat(src.fileno())
        if not stat.S_ISREG(opened.st_mode) or not os.path.samestat(info, opened):
            raise ValueError("evidence file changed while opening: " + path.name)
        data = src.read(limit + 1)
        if len(data) != info.st_size or len(data) > limit:
            raise ValueError("evidence file changed or exceeded its limit: " + path.name)
    return data


def snapshot_file(root, commit, path):
    # Only named regular blobs in the immutable tree, never working-tree files.
    mode = git(root, "ls-tree", "--full-tree", commit, "--", path).stdout.split()
    if len(mode) < 3 or mode[0] not in (b"100644", b"100755") or mode[1] != b"blob":
        return None
    obj = mode[2].decode("ascii")
    if int(git(root, "cat-file", "-s", obj).stdout) > MAX_FILE:
        raise ValueError("oversized repository evidence: " + path)
    return git(root, "cat-file", "blob", obj).stdout


class Pack:
    def __init__(self, commit, version):
        self.members = {}
        self.manifest = {"schema": 1, "version": version, "commit": commit, "items": {}}
        self.total = 0

    def add(self, key, sources):
        files, missing = [], []
        for name, data, origin, lookup in sources:
            if data is None:
                missing.append(lookup)
                continue
            if name in self.members:
                raise ValueError("duplicate evidence archive member: " + name)
            self.total += len(data)
            if self.total > MAX_PACK:
                raise ValueError("evidence exceeds the pack size limit")
            self.members[name] = data
            files.append(
                {
                    "path": name,
                    "sha256": hashlib.sha256(data).hexdigest(),
                    "commit": self.manifest["commit"] if origin == "git-blob" else None,
                    "origin": origin,
                    "commit_verified": origin == "git-blob",
                }
            )
        if files:
            item = {"status": "present", "files": files}
            if missing:
                item["missing"] = [{"status": "absent", "reason": p} for p in missing]
        else:
            item = {"status": "absent", "reason": "not found: " + ", ".join(missing)}
        self.manifest["items"][key] = item

    def finish(self, out, epoch):
        out = Path(os.path.abspath(out))
        items = self.manifest["items"]
        self.members["MANIFEST.json"] = json_bytes(self.manifest)
        self.members["README.txt"] = "".join(
            f"{key}: {item['status']}"
            + (f" ({item['reason']})" if "reason" in item else "")
            + (
                " (not included: "
                + ", ".join(missing["reason"] for missing in item.get("missing", []))
                + ")"
                if item.get("missing")
                else ""
            )
            + "\n"
            for key, item in sorted(items.items())
        ).encode()
        # Check existing ancestors before creating anything through them.
        checked_stat(out)
        out.mkdir(parents=True, exist_ok=True)
        if not stat.S_ISDIR(checked_stat(out).st_mode):
            raise ValueError("output is not a directory")
        name = "configforge-" + self.manifest["version"] + "-evidence.tar.gz"
        try:
            with tempfile.NamedTemporaryFile(dir=out, delete=False) as tmp:
                draft = Path(tmp.name)
                gz = gzip.GzipFile(filename="", mode="wb", fileobj=tmp, mtime=0)
                with gz, tarfile.open(mode="w|", fileobj=gz, format=tarfile.PAX_FORMAT) as tar:
                    for member, data in sorted(self.members.items()):
                        info = tarfile.TarInfo(member)
                        info.size, info.mode, info.mtime = len(data), 0o644, epoch
                        tar.addfile(info, io.BytesIO(data))
            os.replace(draft, out / name)
            write_atomic(out / "MANIFEST.json", self.members["MANIFEST.json"])
        finally:
            if "draft" in locals() and draft.exists():
                draft.unlink()
        return out / name


def write_atomic(path, data):
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
            draft = Path(tmp.name)
            tmp.write(data)
        os.replace(draft, path)
    finally:
        if "draft" in locals() and draft.exists():
            draft.unlink()


def fuzz_metadata(directory, logs):
    """Read only explicit duration records and stat corpus files, never contents."""
    directory = Path(os.path.abspath(directory))
    measured = []
    info = checked_stat(directory)
    if info is not None and not stat.S_ISDIR(info.st_mode):
        raise ValueError("corpus path is not a directory")
    if info is not None:
        for corpus in sorted(directory.iterdir()):
            if not CORPUS.fullmatch(corpus.name):
                continue
            row = checked_stat(corpus)
            if row is None or not stat.S_ISDIR(row.st_mode):
                continue
            sizes = []
            for entry in corpus.iterdir():
                candidate = entry.lstat()
                if (
                    regular(candidate)
                    and stat.S_ISREG(candidate.st_mode)
                    and candidate.st_nlink == 1
                ):
                    sizes.append(candidate.st_size)
            measured.append({"directory": corpus.name, "files": len(sizes), "bytes": sum(sizes)})
    seconds = []
    for log in logs:
        content = evidence_file(log, 65536)
        if content is None:
            raise ValueError("duration record not found")
        rows = [COUNTER.fullmatch(row) for row in content.splitlines()]
        if not rows or any(row is None for row in rows):
            raise ValueError("expected a duration-counter-only file (CF_FUZZ_SECONDS=N)")
        seconds.extend(int(row[1]) for row in rows)
    if not measured and not seconds:
        return None
    return json_bytes(
        {
            "corpora": measured,
            "duration_seconds": sum(seconds) if seconds else None,
            "duration_hours": sum(seconds) / 3600 if seconds else None,
            "duration_status": "present" if seconds else "absent",
        }
    )


def coverage_generate(root, out):
    # The existing verify stage emits only a console coverage summary.
    # Refuse a reused build directory rather than mixing preexisting counters.
    build = root / "build-coverage"
    if checked_stat(build) is not None:
        raise ValueError("--coverage requires a fresh build-coverage directory")
    subprocess.run(
        ["cmake", "-DEXTRA=coverage", "-DMODE=quick", "-P", "scripts/verify.cmake"],
        cwd=root,
        check=True,
    )
    if checked_stat(build) is None:
        raise ValueError("coverage build did not run")
    subprocess.run(
        [
            "gcovr", "-r", ".", "--filter", "lib/[^/]*/src/",
            "--gcov-ignore-parse-errors=negative_hits.warn_once_per_file",
            "--html", str(out / "index.html"), "--cobertura", str(out / "cobertura.xml"),
            str(build),
        ],
        cwd=root,
        check=True,
    )


def attestation_file(path):
    if path is None:
        return None
    data = evidence_file(path)
    if data is None:
        return None
    try:
        records = [json.loads(line) for line in data.splitlines()]
        if not records:
            raise ValueError("empty bundle")
        for record in records:
            bundle = record.get("bundle", record)
            if (
                not bundle["mediaType"].startswith("application/vnd.dev.sigstore.bundle")
                or "verificationMaterial" not in bundle
                or not {"dsseEnvelope", "messageSignature"}.intersection(bundle)
            ):
                raise ValueError("not a bundle")
    except (AttributeError, KeyError, TypeError, ValueError) as error:
        raise ValueError("expected a public Sigstore attestation bundle (JSON lines)") from error
    return data


def assemble(root, args, coverage_dir, identity=None):
    commit, epoch, version = identity or checkout(root)
    pack = Pack(commit, version)
    for key, paths in TRACKED.items():
        pack.add(
            key,
            [(p, snapshot_file(root, commit, p), "git-blob", p) for p in paths],
        )
    for key, path in GENERATED.items():
        pack.add(key, [(path, evidence_file(root / path), "local-unverified", path)])
    coverage = []
    for name in ("index.html", "cobertura.xml", "index.css"):
        if name == "index.css" and (
            coverage_dir is None or checked_stat(coverage_dir / name) is None
        ):
            continue  # HTML can also be self-contained.
        data = evidence_file(coverage_dir / name) if coverage_dir is not None else None
        coverage.append(("coverage/" + name, data, "local-unverified", "--coverage-dir/" + name))
    pack.add("coverage", coverage)
    stats = fuzz_metadata(args.corpus_dir or root / "build-fuzz" / "tests" / "fuzz", args.fuzz_log)
    pack.add(
        "fuzzing",
        [("fuzzing/summary.json", stats, "metadata-only", "corpus directories or duration records")],
    )
    sbom = f"dist/configforge-{version}-linux-x86_64-musl.spdx.json"
    pack.add(
        "provenance",
        [
            (sbom, evidence_file(root / sbom), "local-unverified", sbom),
            (
                "provenance/attestation.jsonl",
                attestation_file(args.attestation),
                "supplied-unverified",
                "--attestation",
            ),
        ],
    )
    if git(root, "rev-parse", "--verify", "HEAD").stdout.decode().strip() != commit:
        raise ValueError("HEAD moved while collecting evidence")
    return pack.finish(args.out, epoch)


def release_notes(root, archive):
    commit, _, version = checkout(root)
    expected = f"configforge-{version}-evidence.tar.gz"
    info = checked_stat(archive)
    if archive.name != expected or info is None or not stat.S_ISREG(info.st_mode):
        raise ValueError("not the evidence archive for this version")
    if info.st_size > MAX_PACK + 1024 * 1024:
        raise ValueError("evidence archive exceeds the pack size limit")
    # The deterministic producer writes MANIFEST.json first. Read it as
    # bounded data; never expand archive members into the publish workspace.
    with tarfile.open(archive, mode="r|gz") as pack:
        member = pack.next()
        if (
            member is None
            or member.name != "MANIFEST.json"
            or not member.isreg()
            or not 0 < member.size <= 64 * 1024
        ):
            raise ValueError("missing or oversized evidence manifest")
        stream = pack.extractfile(member)
        if stream is None:
            raise ValueError("cannot read the evidence manifest")
        with stream:
            manifest = json.load(stream)
    items = manifest.get("items") if isinstance(manifest, dict) else None
    names = set(TRACKED) | set(GENERATED) | {"coverage", "fuzzing", "provenance"}
    if (
        not isinstance(items, dict)
        or set(items) != names
        or manifest.get("schema") != 1
        or manifest.get("commit") != commit
        or manifest.get("version") != version
    ):
        raise ValueError("evidence manifest does not match this checkout")
    lines = ["## Release evidence pack", ""]
    for name, item in sorted(items.items()):
        if not isinstance(item, dict) or item.get("status") not in ("present", "absent"):
            raise ValueError("invalid evidence status for " + name)
        status = item["status"]
        reasons = []
        if status == "absent":
            reasons.append(item.get("reason"))
        else:
            files = item.get("files")
            missing = item.get("missing", [])
            if not isinstance(files, list) or not files or not isinstance(missing, list):
                raise ValueError("invalid evidence inventory for " + name)
            for entry in missing:
                if not isinstance(entry, dict) or entry.get("status") != "absent":
                    raise ValueError("invalid missing evidence for " + name)
                reasons.append(entry.get("reason"))
        if any(not isinstance(reason, str) or not reason or not reason.isprintable() for reason in reasons):
            raise ValueError("invalid evidence reason for " + name)
        suffix = f" ({'; '.join(reasons)})" if reasons else ""
        lines.append(f"- {name.replace('_', ' ')}: {status}{suffix}")
    if items["deviations"]["status"] != "present":
        raise ValueError("the release evidence archive must contain deviations")
    return "\n".join(lines) + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--out", type=Path, help="assemble an evidence archive")
    mode.add_argument("--notes", type=Path, help="read release notes from this checkout's archive")
    coverage = parser.add_mutually_exclusive_group()
    coverage.add_argument("--coverage", action="store_true", help="generate fresh gcovr evidence")
    coverage.add_argument("--coverage-dir", type=Path, help="directory with index.html and cobertura.xml")
    parser.add_argument("--corpus-dir", type=Path, help="inspect corpus counts and sizes only")
    parser.add_argument(
        "--fuzz-log", type=Path, action="append", default=[],
        help="duration-only record: CF_FUZZ_SECONDS=N on each line (not a raw fuzz log)",
    )
    parser.add_argument("--attestation", type=Path, help="explicitly supplied public attestation bundle")
    args = parser.parse_args(argv)
    try:
        if args.notes:
            if any((args.coverage, args.coverage_dir, args.corpus_dir, args.fuzz_log, args.attestation)):
                parser.error("--notes does not collect new evidence")
            print(release_notes(ROOT, args.notes), end="")
            return 0
        if args.coverage:
            # Refuse tracked and untracked source edits before building.
            # Ignored inputs may still affect a local build; its artifacts remain
            # unverified rather than claiming the pack's commit as provenance.
            if git(ROOT, "status", "--porcelain", "--untracked-files=normal").stdout:
                raise ValueError("--coverage requires a clean checkout")
            identity = checkout(ROOT)
            with tempfile.TemporaryDirectory() as folder:
                generated = Path(folder).resolve()
                coverage_generate(ROOT, generated)
                archive = assemble(ROOT, args, generated, identity)
        else:
            archive = assemble(ROOT, args, args.coverage_dir)
    except (OSError, subprocess.SubprocessError, tarfile.TarError, ValueError) as error:
        parser.exit(2, f"evidence: {error}\n")
    print(archive)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
