"""Keep the default associations complete and within runtime bounds."""

import configparser
import json
import re
import unittest
from pathlib import Path

from tools.make_emulator_presets import CATALOG, PROJECT_ROOT, generate


class EmulatorPresetTests(unittest.TestCase):
    def test_generated_profiles_preserve_configured_fields(self):
        catalog = json.loads(CATALOG.read_text())
        profiles = catalog["profiles"]
        limits = (PROJECT_ROOT / "arm9/include/types.h").read_text()
        capacity = int(re.search(r"#define ASSOCIATION_CAP (\d+)", limits).group(1))
        self.assertLessEqual(len(profiles), capacity)
        seen = set()
        scopes = {}
        for profile in profiles:
            parser = configparser.ConfigParser(interpolation=None)
            path = PROJECT_ROOT / "sdroot/_nds/dsi-frontend/plugins" / (profile["id"] + ".ini")
            parser.read(path)
            fields = parser["plugin"]
            extensions = fields["extensions"].split(",")
            self.assertEqual(extensions, profile["extensions"])
            for extension in extensions:
                scope = profile["settings"].get("content_root", "")
                if extension in scopes:
                    self.assertTrue(scope)
                    self.assertNotIn(scope, scopes[extension])
                    self.assertNotIn("", scopes[extension])
                scopes.setdefault(extension, []).append(scope)
            seen.update(extensions)
            self.assertLess(len(fields["extensions"].encode()), 128)
            for key, value in profile["settings"].items():
                output_key = "application" if key == "path" else key
                expected = "sd:/" + value if key in ("path", "dsipath", "ntrpath", "content_root") else value
                self.assertEqual(fields[output_key], expected)
            for key in ("path", "dsipath", "ntrpath"):
                if key in profile["settings"]:
                    relative = profile["settings"][key]
                    self.assertNotIn("..", Path(relative).parts)
        self.assertEqual(len(seen), 79)
        self.assertIn("mx2", seen)
        self.assertIn("mxd", seen)
        self.assertIn("epub", seen)
        self.assertIn("fb2.zip", seen)
        self.assertIn("opf", seen)
        self.assertIn("pmlz", seen)
        self.assertIn("tcr", seen)
        self.assertNotIn("bin", seen)

    def test_shared_disk_images_are_scoped_and_ti_disks_are_manual(self):
        profiles = json.loads(CATALOG.read_text())["profiles"]
        rules = {p["settings"].get("content_root"): p["settings"]
                 for p in profiles if "dsk" in p["extensions"]}
        self.assertEqual(set(rules), {
            "roms/Amstrad CPC", "roms/ColecoVision", "roms/MSX", "roms/Tandy CoCo", "roms/TI99",
        })
        self.assertEqual(rules["roms/TI99"]["disabled"], "1")
        self.assertNotIn("path", rules["roms/TI99"])

    def test_neo_geo_arcade_is_separate_from_pocket(self):
        catalog = json.loads(CATALOG.read_text())
        profiles = {p["id"]: p for p in catalog["profiles"]}
        self.assertEqual(profiles["neods"]["extensions"], ["neo"])
        self.assertEqual(profiles["neods"]["settings"]["argv"], "1")
        self.assertEqual(profiles["neods"]["settings"]["bootstrap"], "0")
        self.assertTrue(profiles["neods"]["settings"]["path"].endswith("/NeoDS.nds"))
        self.assertNotIn("neo", profiles["ngpds"]["extensions"])
        self.assertIn("roms/Neo Geo", catalog["rom_directories"])

    def test_plugin_apps_share_directory_and_scummvm_keeps_collection_root(self):
        presets = json.loads(CATALOG.read_text())
        addons = json.loads((PROJECT_ROOT / "config/addon-dependencies.json").read_text())
        directory = "_nds/dsi-frontend/plugins/apps"
        self.assertEqual(presets["application_directory"], directory)
        self.assertEqual(addons["application_directory"], directory)
        for profile in presets["profiles"]:
            for key in ("path", "dsipath", "ntrpath"):
                if key in profile["settings"]:
                    self.assertEqual(str(Path(profile["settings"][key]).parent), directory)
        for application in addons["applications"]:
            for item in application.get("package", {}).get("files", []):
                if application["id"] == "scummvm":
                    self.assertEqual(item["destination"], "roms/ScummVM/scummvm.nds")
                    startup = PROJECT_ROOT / "sdroot/_nds/dsi-frontend/plugins/startup/scummvm.ini"
                    self.assertIn("application=/" + item["destination"], startup.read_text())
                    continue
                if item["destination"].endswith((".nds", ".srl", ".ini")):
                    self.assertEqual(str(Path(item["destination"]).parent), directory)
                elif item["destination"] == "roms/bios/gbc_bios.bin":
                    self.assertEqual(application["id"], "gameyob-dsi")
                else:
                    self.assertEqual(application["id"], "dslibris")
                    self.assertTrue(item["destination"].startswith("data/dslibris/font/"))

    def test_template_matches_catalog_without_old_collection_aliases(self):
        generate(check=True)
        catalog = json.loads(CATALOG.read_text())
        expected_profiles = {p["id"] + ".ini" for p in catalog["profiles"]}
        actual = {p.name for p in (PROJECT_ROOT / "sdroot/_nds/dsi-frontend/plugins").glob("*.ini")}
        self.assertEqual(actual, expected_profiles)
        for relative in catalog["rom_directories"]:
            self.assertTrue((PROJECT_ROOT / "sdroot" / relative).is_dir(), relative)
        for old in ("gb", "gba", "nds", "Homebrew", "DS(i) Homebrew", "Music", "Videos"):
            self.assertFalse((PROJECT_ROOT / "sdroot/roms" / old).exists(), old)


if __name__ == "__main__":
    unittest.main()
