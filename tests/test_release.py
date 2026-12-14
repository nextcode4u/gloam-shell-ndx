"""Release integrity checks use synthetic archives, never game or BIOS fixtures."""

import hashlib
import io
from unittest.mock import patch
import subprocess
import tempfile
import unittest
import zipfile
from pathlib import Path

from tools.build_release import download, export_source, release_files, source_checkout


def digest(data):
    return hashlib.sha256(data).hexdigest()


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def archive(self, files):
        path = self.root / "backend.zip"
        with zipfile.ZipFile(path, "w") as archive:
            for name, data in files.items():
                archive.writestr(name, data)
        return path

    def dependency(self):
        return {"files": [{"member": "loader.nds", "destination": "_nds/loader.nds",
                           "sha256": digest(b"authored synthetic bytes")} ]}

    def test_only_reviewed_members_installed_and_bytes_verified(self):
        path = self.archive({"loader.nds": b"authored synthetic bytes", "unrelated.cia": b"omit"})
        self.assertEqual(release_files(path, self.dependency()),
                         {"_nds/loader.nds": b"authored synthetic bytes"})
        dependency = self.dependency()
        dependency["files"][0]["sha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "hash mismatch"):
            release_files(path, dependency)

    def test_archive_traversal_and_duplicate_names_rejected(self):
        for bad in ["../private", "/absolute", "C:\\private"]:
            path = self.archive({"loader.nds": b"authored synthetic bytes", bad: b"bad"})
            with self.assertRaises(ValueError):
                release_files(path, self.dependency())
        path = self.archive({"loader.nds": b"authored synthetic bytes", "LOADER.NDS": b"duplicate"})
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            release_files(path, self.dependency())

    def test_offline_cache_requires_correct_hash(self):
        dependency = {"asset": "backend.zip", "sha256": digest(b"expected")}
        with self.assertRaisesRegex(ValueError, "Offline cache missing"):
            download(dependency, self.root, True)
        (self.root / "backend.zip").write_bytes(b"wrong")
        with self.assertRaisesRegex(ValueError, "hash mismatch"):
            download(dependency, self.root, True)
        (self.root / "backend.zip").write_bytes(b"expected")
        self.assertEqual(download(dependency, self.root, True).read_bytes(), b"expected")

    def test_cache_refresh_is_verified_and_atomic(self):
        dependency = {"asset": "backend.zip", "sha256": digest(b"new"), "id": "demo",
                      "url": "https://example.invalid/backend.zip"}
        path = self.root / "backend.zip"
        path.write_bytes(b"old")
        with patch("urllib.request.urlopen", return_value=io.BytesIO(b"bad")):
            with self.assertRaisesRegex(ValueError, "hash mismatch"):
                download(dependency, self.root, False)
        self.assertEqual(path.read_bytes(), b"old")
        with patch("urllib.request.urlopen", return_value=io.BytesIO(b"new")), \
                patch("os.replace", side_effect=OSError("full")):
            with self.assertRaises(OSError):
                download(dependency, self.root, False)
        self.assertEqual(list(self.root.iterdir()), [path])
        self.assertEqual(path.read_bytes(), b"old")
        with patch("urllib.request.urlopen", return_value=io.BytesIO(b"new")):
            self.assertEqual(download(dependency, self.root, False).read_bytes(), b"new")

    def test_invalid_dependency_inputs(self):
        for name in ("../out", "a/b", "/tmp/out"):
            with self.assertRaises(ValueError):
                download({"asset": name}, self.root, False)
        with self.assertRaisesRegex(ValueError, "HTTPS"):
            download({"asset": "demo", "url": "http://example.invalid", "sha256": ""}, self.root, False)
        path = self.archive({"loader.nds": b"authored synthetic bytes"})
        dep = self.dependency()
        dep["files"].append({**dep["files"][0], "destination": "_NDS/LOADER.nds"})
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            release_files(path, dep)
        dep["files"][0]["member"] = "missing"
        with self.assertRaisesRegex(ValueError, "Missing dependency member"):
            release_files(path, dep)

    def test_exact_clean_source_and_build_script_modes(self):
        directory = self.root / "source"
        directory.mkdir()
        def git(*args):
            return subprocess.check_output(["git", "-C", str(directory), *args], text=True).strip()
        git("init", "-q")
        (directory / "LICENSE").write_text("Synthetic license fixture")
        (directory / "build.sh").write_text("#!/bin/sh\nexit 0\n")
        (directory / "build.sh").chmod(0o755)
        git("add", ".")
        git("-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid",
            "commit", "-qm", "Synthetic source fixture")
        commit = git("rev-parse", "HEAD")
        dependency = {"id": "source", "commit": commit}
        self.assertEqual(source_checkout(dependency, self.root, True), directory)
        modes = {}
        files, revisions = export_source(directory, "backend", modes)
        self.assertEqual(set(files), {"backend/LICENSE", "backend/build.sh"})
        self.assertEqual(revisions, {"backend": commit})
        self.assertEqual(modes["backend/build.sh"], 0o100755)
        dependency["commit"] = "0" * 40
        with self.assertRaisesRegex(ValueError, "revision mismatch"):
            source_checkout(dependency, self.root, True)
        dependency["commit"] = commit
        (directory / "LICENSE").write_text("changed")
        with self.assertRaisesRegex(ValueError, "checkout changed"):
            source_checkout(dependency, self.root, True)
