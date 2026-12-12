"""Portable configuration must never import apps, games, saves or redirected paths."""

import importlib.util
import json
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
spec = importlib.util.spec_from_file_location("configuration", ROOT / "tools/configuration.py")
config = importlib.util.module_from_spec(spec)
spec.loader.exec_module(config)


class ConfigurationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.source = self.root / "source"
        self.target = self.root / "target"
        self.source.mkdir()
        self.target.mkdir()
        self.private = config.private_directory(self.source)
        (self.private / "state.ini").write_text("version=1\nicon_size=1\n")
        (self.private / "games").mkdir()
        (self.private / "games/0123456789abcdef.ini").write_text("version=1\nmode=0\n")
        (self.source / "roms").mkdir()
        (self.source / "roms/save.sav").write_bytes(b"untouched game save")
        (self.private / "themes").mkdir()
        (self.private / "themes/music.wav").write_bytes(b"not configuration")
        self.archive = self.root / "configuration.zip"
        self.assertEqual(config.export_configuration(self.source, self.archive), 2)

    def test_native_import_bounds_the_read_without_reopening_the_file(self):
        source = self.root / "bounded.dsconfig"
        config.export_configuration(self.source, source)
        expected = source.read_bytes()
        with patch.object(Path, "read_bytes", side_effect=AssertionError("archive reopened")):
            self.assertEqual(len(config.read_archive(source)), 2)
        with patch("native_configuration.MAX_ARCHIVE_BYTES", len(expected) - 1):
            with self.assertRaisesRegex(ValueError, "Oversized native configuration"):
                config.read_archive(source)

    def test_bucketed_item_round_trip(self):
        bucket = self.private / "items/01"
        bucket.mkdir(parents=True)
        record = "items/01/0123456789abcdef.ini"
        (self.private / record).write_text("version=1\ncontent=sd:/roms/Moon.nds\n")
        (self.private / "item-storage.ini").write_text("version=1\nbuckets=1\n")
        archive = self.root / "grouped.dsconfig"
        self.assertEqual(config.export_configuration(self.source, archive), 4)
        config.import_configuration(self.target, archive)
        target = config.private_directory(self.target)
        self.assertEqual((target / record).read_bytes(), (self.private / record).read_bytes())
        for name in ["items/ff/0123456789abcdef.ini", "items/01/../state.ini", "items/01/01/0123456789abcdef.ini"]:
            self.assertFalse(config.allowed_record(name))

    def test_round_trip_and_verified_original_backup(self):
        target = config.private_directory(self.target)
        original = b"version=1\nicon_size=0\n"
        (target / "state.ini").write_bytes(original)
        backup = config.import_configuration(self.target, self.archive)
        self.assertEqual(
            (target / "state.ini").read_bytes(), (self.private / "state.ini").read_bytes()
        )
        self.assertEqual((backup / "old/state.ini").read_bytes(), original)
        self.assertEqual(json.loads((backup / "transaction.json").read_text())["state"], "complete")
        with zipfile.ZipFile(self.archive) as archive:
            self.assertEqual(
                set(archive.namelist()),
                {"manifest.json", "state.ini", "games/0123456789abcdef.ini"},
            )
        self.assertEqual((self.source / "roms/save.sav").read_bytes(), b"untouched game save")

    def test_export_requires_a_directory_as_the_sd_root(self):
        path = self.target / "regular-file"
        path.write_bytes(b"fixture")
        output = self.root / "invalid-sd.zip"
        with self.assertRaises(NotADirectoryError):
            config.export_configuration(path, output)
        self.assertFalse(output.exists())

    def test_export_from_blank_sd_does_not_create_directories_on_it(self):
        output = self.root / "blank.zip"
        self.assertEqual(config.export_configuration(self.target, output), 0)
        self.assertEqual(list(self.target.iterdir()), [])
        self.assertEqual(config.read_archive(output), {})

    def test_import_preserves_identical_records_without_writing(self):
        target = config.private_directory(self.target)
        state = target / "state.ini"
        state.write_bytes((self.private / "state.ini").read_bytes())
        backup = config.import_configuration(self.target, self.archive)
        journal = json.loads((backup / "transaction.json").read_text())
        self.assertEqual([item["path"] for item in journal["files"]],
                         ["games/0123456789abcdef.ini"])
        with patch.object(config, "atomic_write") as write:
            self.assertIsNone(config.import_configuration(self.target, self.archive))
        write.assert_not_called()

    def test_reject_paths_checksum_duplicates_and_non_configuration(self):
        for name in [
            "../state.ini",
            "roms/game.sav",
            "/state.ini",
            "items/../state.ini",
            "state.ini/",
            "plugins/user/../../state.ini",
        ]:
            self.assertFalse(config.allowed_record(name))
        with zipfile.ZipFile(self.archive) as source:
            original = {name: source.read(name) for name in source.namelist()}
        for variant in ["checksum", "traversal", "duplicate", "undeclared"]:
            bad = self.root / f"{variant}.zip"
            content = original.copy()
            if variant == "checksum":
                content["state.ini"] = b"corrupted"
            if variant == "traversal":
                manifest = json.loads(content["manifest.json"])
                manifest["files"][0]["path"] = "../state.ini"
                content["manifest.json"] = json.dumps(manifest).encode()
            if variant == "undeclared":
                content["roms/game.sav"] = b"forbidden"
            with zipfile.ZipFile(bad, "w") as archive:
                for name, data in content.items():
                    archive.writestr(name, data)
                if variant == "duplicate":
                    archive.writestr("STATE.INI", content["state.ini"])
            with self.assertRaises(ValueError):
                config.import_configuration(self.target, bad)
            self.assertFalse((self.target / config.OWNER / "state.ini").exists())

    def test_archive_without_manifest_has_a_clear_error(self):
        missing = self.root / "missing-manifest.zip"
        with zipfile.ZipFile(missing, "w") as archive:
            archive.writestr("state.ini", b"version=1\n")
        with self.assertRaisesRegex(ValueError, "missing manifest.json"):
            config.import_configuration(self.target, missing)
        self.assertEqual(list(self.target.iterdir()), [])

    def test_malformed_manifest_shapes_leave_the_target_untouched(self):
        with zipfile.ZipFile(self.archive) as archive:
            original = {name: archive.read(name) for name in archive.namelist()}
        valid = json.loads(original["manifest.json"])
        invalid = [[], None, 1, dict(valid, version=True), dict(valid, files=[None]),
                   dict(valid, files=[{}]),
                   dict(valid, files=[dict(valid["files"][0], bytes=True)]),
                   dict(valid, files=[dict(valid["files"][0], sha256=[])])]
        for manifest in invalid:
            with self.subTest(manifest=manifest):
                bad = self.root / "malformed.zip"
                with zipfile.ZipFile(bad, "w") as archive:
                    for name, data in original.items():
                        archive.writestr(name, json.dumps(manifest) if name == "manifest.json" else data)
                with self.assertRaises(ValueError):
                    config.import_configuration(self.target, bad)
                self.assertEqual(list(self.target.iterdir()), [])

    def test_failed_import_rolls_back_all_records(self):
        target = config.private_directory(self.target)
        original = b"version=1\nicon_size=0\n"
        (target / "state.ini").write_bytes(original)
        real_write = config.atomic_write
        failed = False

        def fail_second_record(path, data):
            nonlocal failed
            if not failed and path == target / "state.ini":
                failed = True
                raise OSError("simulated SD write failure")
            return real_write(path, data)

        with patch.object(config, "atomic_write", side_effect=fail_second_record):
            with self.assertRaises(OSError):
                config.import_configuration(self.target, self.archive)
        self.assertEqual((target / "state.ini").read_bytes(), original)
        self.assertFalse((target / "games/0123456789abcdef.ini").exists())

    def test_interrupted_import_recovery_and_external_edit_protection(self):
        target = config.private_directory(self.target)
        (target / "state.ini").write_text("version=1\nold=1\n")
        backup = config.import_configuration(self.target, self.archive)
        journal = json.loads((backup / "transaction.json").read_text())
        journal["state"] = "prepared"  # Simulate power loss before completion marker.
        config.write_journal(backup, journal)
        (target / "state.ini").write_text("external edit\n")
        with self.assertRaises(ValueError):
            config.recover_configuration(self.target)
        self.assertEqual((target / "state.ini").read_text(), "external edit\n")
        (target / "state.ini").write_bytes((self.private / "state.ini").read_bytes())
        self.assertEqual(config.recover_configuration(self.target), 1)
        self.assertEqual((target / "state.ini").read_text(), "version=1\nold=1\n")
        self.assertFalse((target / "games/0123456789abcdef.ini").exists())

    def recovery_fixture(self):
        target = config.private_directory(self.target)
        (target / "state.ini").write_bytes(b"version=1\noriginal=1\n")
        backup = config.import_configuration(self.target, self.archive)
        journal = json.loads((backup / "transaction.json").read_text())
        journal["state"] = "prepared"
        config.write_journal(backup, journal)
        return target, backup, journal

    def test_duplicate_recovery_record_cannot_erase_restored_settings(self):
        target, backup, journal = self.recovery_fixture()
        before = (target / "state.ini").read_bytes()
        record = next(item for item in journal["files"] if item["path"] == "state.ini")
        journal["files"].append(dict(record, old_sha256=None))
        config.write_journal(backup, journal)
        with self.assertRaises(ValueError):
            config.recover_configuration(self.target)
        self.assertEqual((target / "state.ini").read_bytes(), before)
        self.assertTrue((target / "games/0123456789abcdef.ini").exists())

    def test_malformed_recovery_journals_are_rejected_before_writes(self):
        target, backup, valid = self.recovery_fixture()
        before = (target / "state.ini").read_bytes()
        invalid = [[], None, dict(valid, version=True), dict(valid, state="unknown"),
                   dict(valid, files=[None]), dict(valid, files=[{}]),
                   dict(valid, files=[dict(valid["files"][0], new_sha256=[])]),
                   dict(valid, files=[dict(valid["files"][0], old_sha256="bad")])]
        for journal in invalid:
            with self.subTest(journal=journal):
                config.write_journal(backup, journal)
                with self.assertRaises(ValueError):
                    config.recover_configuration(self.target)
                self.assertEqual((target / "state.ini").read_bytes(), before)

    def test_recovery_can_resume_after_a_second_interruption(self):
        target, backup, journal = self.recovery_fixture()
        real_write = config.atomic_write
        def interrupted(path, data):
            if path == target / "state.ini":
                raise OSError("Recovery interrupted after removing a new record")
            return real_write(path, data)
        with patch.object(config, "atomic_write", side_effect=interrupted):
            with self.assertRaises(OSError):
                config.recover_configuration(self.target)
        self.assertFalse((target / "games/0123456789abcdef.ini").exists())
        self.assertEqual(config.recover_configuration(self.target), 1)
        self.assertEqual((target / "state.ini").read_bytes(), b"version=1\noriginal=1\n")
        self.assertEqual(config.recover_configuration(self.target), 0)

    def test_recovery_does_not_rewrite_records_already_restored(self):
        target, backup, _ = self.recovery_fixture()
        record = target / "state.ini"
        record.write_bytes((backup / "old/state.ini").read_bytes())
        with patch.object(config, "atomic_write", wraps=config.atomic_write) as write:
            self.assertEqual(config.recover_configuration(self.target), 1)
        self.assertEqual([call.args[0] for call in write.call_args_list],
                         [backup / "transaction.json"])
        self.assertFalse((target / "games/0123456789abcdef.ini").exists())

    def test_import_rejects_a_directory_in_place_of_a_record(self):
        target = config.private_directory(self.target)
        (target / "state.ini").mkdir()
        with self.assertRaisesRegex(ValueError, "not a regular file"):
            config.import_configuration(self.target, self.archive)
        self.assertFalse((target / "configuration-backups").exists())

    def test_redirected_record_is_rejected(self):
        target = config.private_directory(self.target)
        outside = self.root / "outside.ini"
        outside.write_text("leave me alone\n")
        (target / "state.ini").symlink_to(outside)
        with self.assertRaises(ValueError):
            config.import_configuration(self.target, self.archive)
        self.assertEqual(outside.read_text(), "leave me alone\n")
