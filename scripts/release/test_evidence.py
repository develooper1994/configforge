"""Normal, offline fixtures for the evidence pack; no corpus content is read."""

import argparse
import contextlib
import hashlib
import io
import json
import subprocess
import tarfile
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

try:
    from . import evidence
except ImportError:
    import evidence


class EvidenceTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve() / "repo"
        self.root.mkdir()
        self.args = argparse.Namespace(
            out=Path(temp.name).resolve() / "out",
            corpus_dir=None,
            fuzz_log=[],
            attestation=None,
        )
        self.git("init", "-q")
        self.git("config", "user.name", "Fixture")
        self.git("config", "user.email", "fixture@example.invalid")
        self.git("config", "commit.gpgSign", "false")
        self.write(
            evidence.VERSION_HEADER,
            b"#define CF_VERSION_MAJOR 2\n#define CF_VERSION_MINOR 1\n#define CF_VERSION_PATCH 0\n",
        )
        self.write("docs/compliance/deviations.txt", b"synthetic record\n")
        self.git("add", ".")
        self.git("commit", "-qm", "release fixture")
        self.commit, self.epoch, _ = evidence.checkout(self.root)

    def git(self, *args):
        return evidence.git(self.root, *args)

    def write(self, relative, data):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path

    def pack(self, coverage_dir=None):
        archive = evidence.assemble(self.root, self.args, coverage_dir)
        manifest = json.loads((self.args.out / "MANIFEST.json").read_bytes())
        return archive, manifest

    def test_missing_producers_use_reasons(self):
        archive, manifest = self.pack()
        self.assertEqual(archive.name, "configforge-2.1.0-evidence.tar.gz")
        self.assertEqual(manifest["commit"], self.commit)
        for key, item in manifest["items"].items():
            if key == "deviations":
                self.assertEqual(item["status"], "present")
                continue
            self.assertEqual(item["status"], "absent", key)
            self.assertTrue(item["reason"])
            self.assertNotIn("files", item)
        with tarfile.open(archive) as tar:
            self.assertEqual(
                tar.getnames(), ["MANIFEST.json", "README.txt", "docs/compliance/deviations.txt"]
            )
            self.assertEqual(
                tar.extractfile("MANIFEST.json").read(),
                (self.args.out / "MANIFEST.json").read_bytes(),
            )
            self.assertEqual(
                len(tar.extractfile("README.txt").read().splitlines()), len(manifest["items"])
            )

    def test_release_notes_use_the_manifest_without_extracting_files(self):
        archive, _ = self.pack(self.write("coverage/index.html", b"coverage").parent)
        before = sorted(archive.parent.iterdir())
        notes = evidence.release_notes(self.root, archive)
        self.assertIn("deviations: present", notes)
        self.assertIn("coverage: present (--coverage-dir/cobertura.xml)", notes)
        self.assertIn("mutation score: absent (not found:", notes)
        self.assertEqual(sorted(archive.parent.iterdir()), before)
        self.git("commit", "--allow-empty", "-qm", "another commit")
        with self.assertRaisesRegex(ValueError, "does not match this checkout"):
            evidence.release_notes(self.root, archive)

    def test_release_notes_fail_without_deviations(self):
        self.git("rm", "docs/compliance/deviations.txt")
        self.git("commit", "-qm", "no deviations")
        archive, _ = self.pack()
        with self.assertRaisesRegex(ValueError, "must contain deviations"):
            evidence.release_notes(self.root, archive)

    def test_archive_is_reproducible_and_hashes_archived_bytes(self):
        a, manifest = self.pack()
        first = a.read_bytes()
        self.write("docs/compliance/deviations.txt", b"working tree edit not for HEAD\n")
        self.args.out = self.args.out.parent / "second"
        b, after = self.pack()
        self.assertEqual(first, b.read_bytes())
        self.assertEqual(first[4:8], bytes(4))  # Gzip timestamp.
        self.assertEqual(manifest, after)
        item = manifest["items"]["deviations"]["files"][0]
        with tarfile.open(b) as tar:
            for member in tar.getmembers():
                self.assertEqual((member.uid, member.gid, member.mode, member.mtime),
                                 (0, 0, 0o644, self.epoch))
            data = tar.extractfile(item["path"]).read()
            self.assertEqual(data, b"synthetic record\n")
            self.assertEqual(hashlib.sha256(data).hexdigest(), item["sha256"])
            self.assertEqual(item["commit"], self.commit)
            self.assertTrue(item["commit_verified"])

    def test_metadata_only_stats_and_supplied_artifacts(self):
        corpus = self.write("build-fuzz/tests/fuzz/corpus_fixture/unit", b"x").parent.parent
        self.args.corpus_dir = corpus
        self.args.fuzz_log = [self.write("counters.txt", b"CF_FUZZ_SECONDS=60\nCF_FUZZ_SECONDS=30\n")]
        self.args.attestation = self.write(
            "statement.jsonl",
            b'{"mediaType":"application/vnd.dev.sigstore.bundle+json;version=0.3",'
            b'"verificationMaterial":{},"dsseEnvelope":{}}' + b"\n",
        )
        coverage = self.write("coverage/index.html", b"<html>fixture</html>").parent
        self.write("coverage/cobertura.xml", b"<coverage/>")
        self.write("coverage/ignore-me.txt", b"not selected")
        archive, manifest = self.pack(coverage)
        self.assertEqual(manifest["items"]["coverage"]["status"], "present")
        provenance = manifest["items"]["provenance"]
        self.assertEqual(manifest["commit"], self.commit)
        self.assertEqual(provenance["files"][0]["origin"], "supplied-unverified")
        self.assertEqual(provenance["missing"][0]["status"], "absent")
        for key, origin in (
            ("coverage", "local-unverified"),
            ("fuzzing", "metadata-only"),
            ("provenance", "supplied-unverified"),
        ):
            for item in manifest["items"][key]["files"]:
                self.assertIsNone(item["commit"], key)
                self.assertFalse(item["commit_verified"], key)
                self.assertEqual(item["origin"], origin)
        with tarfile.open(archive) as tar:
            stats = json.load(tar.extractfile("fuzzing/summary.json"))
            self.assertEqual(stats["duration_seconds"], 90)
            self.assertEqual(stats["corpora"], [{"directory": "corpus_fixture", "files": 1, "bytes": 1}])
            self.assertNotIn("coverage/ignore-me.txt", tar.getnames())
            self.assertNotIn("build-fuzz/tests/fuzz/corpus_fixture/unit", tar.getnames())

    def test_supplied_non_bundle_does_not_become_evidence(self):
        self.args.attestation = self.write("non-bundle.txt", b'{"not":"evidence"}\n')
        with self.assertRaisesRegex(ValueError, "public Sigstore attestation bundle"):
            self.pack()
        self.assertFalse(self.args.out.exists())

    def test_counter_is_not_a_raw_log_format(self):
        self.args.fuzz_log = [self.write("counter.txt", b"unrecognized record\n")]
        with self.assertRaisesRegex(ValueError, "duration-counter-only"):
            self.pack()
        self.assertFalse(self.args.out.exists())

    def test_symlinked_artifact_and_output_ancestor_are_rejected(self):
        external = self.write("unrelated.txt", b"not evidence")
        path = self.root / "build/misra/report.md"
        path.parent.mkdir(parents=True)
        try:
            path.symlink_to(external)
        except (NotImplementedError, OSError) as error:
            self.skipTest(f"symlinks unavailable: {error}")
        with self.assertRaisesRegex(ValueError, "linked evidence path"):
            self.pack()
        path.unlink()
        # The actual open uses the same lexical path as the safety checks.
        external_dir = self.root / "external"
        external_dir.mkdir()
        (external_dir / "target").mkdir()
        (external_dir / "masked.txt").write_bytes(b"outside lexical path")
        (path.parent / "hop").symlink_to(external_dir / "target", target_is_directory=True)
        self.assertIsNone(evidence.evidence_file(path.parent / "hop" / ".." / "masked.txt"))
        link = self.root / "output-link"
        link.symlink_to(external.parent, target_is_directory=True)
        self.args.out = link / "new"
        with self.assertRaisesRegex(ValueError, "linked evidence path"):
            self.pack()
        self.assertFalse((external.parent / "new").exists())

    def test_coverage_refuses_an_untracked_checkout(self):
        self.write("untracked-config", b"fixture")
        with contextlib.ExitStack() as stack:
            stack.enter_context(patch.object(evidence, "ROOT", self.root))
            generate = stack.enter_context(patch.object(evidence, "coverage_generate"))
            stack.enter_context(contextlib.redirect_stderr(io.StringIO()))
            error = stack.enter_context(self.assertRaises(SystemExit))
            evidence.main(["--out", str(self.args.out), "--coverage"])
        self.assertEqual(error.exception.code, 2)
        generate.assert_not_called()
        self.assertFalse(self.args.out.exists())

    def test_oversized_or_changed_head_prevents_output(self):
        path = self.write("large.txt", b"abc")
        with self.assertRaisesRegex(ValueError, "oversized"):
            evidence.evidence_file(path, limit=2)
        real_git = evidence.git

        def moved_head(root, *args, **kwargs):
            if args[:2] == ("rev-parse", "--verify") and changed[0]:
                return subprocess.CompletedProcess([], 0, stdout=(b"0" * 40 + b"\n"))
            if args[:2] == ("rev-parse", "--verify"):
                changed[0] = True
            return real_git(root, *args, **kwargs)

        changed = [False]
        with patch.object(evidence, "git", side_effect=moved_head), self.assertRaisesRegex(
            ValueError, "HEAD moved"
        ):
            self.pack()
        self.assertFalse(self.args.out.exists())


if __name__ == "__main__":
    unittest.main()
