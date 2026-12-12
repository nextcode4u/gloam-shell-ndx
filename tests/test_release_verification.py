"""Keep complete release companions together and reject damaged upload sets."""
import hashlib
from pathlib import Path
import tempfile
import unittest
import zipfile

from tools.verify_release import verify


class ReleaseVerificationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.binary = bytes(512)
        (self.root / 'BOOT.NDS').write_bytes(self.binary)
        self.sd = {'BOOT.NDS': self.binary,
                   '_nds/dsi-frontend/install/gloam-forwarder.dsi': b'Authored fixture',
                   '_nds/dsi-frontend/install/gloam-forwarder.tmd': b'Authored fixture',
                   '_nds/nds-bootstrap-release.nds': b'Authored fixture',
                   '_nds/dsi-frontend/loaders/slot1launch.nds': b'Authored fixture'}
        self.archive('sd.zip', self.sd)
        self.archive('source.zip', {'LICENSE': b'Fixture license', 'package-manifest.json': b'{}',
                                   'config/package-inputs.json': b'{}',
                                   'dependencies/nds-bootstrap/source.tar.gz': b'Fixture source',
                                   'dependencies/slot1launcher/source.tar.gz': b'Fixture source'})
        self.archive('licenses.zip', {'LICENSE': b'Fixture license', 'CREDITS.md': b'Fixture credits',
                                     'THIRD_PARTY.md': b'Fixture notices'})
        self.sums()

    def archive(self, name, files):
        with zipfile.ZipFile(self.root / name, 'w') as archive:
            for path, value in files.items():
                archive.writestr(path, value)

    def sums(self):
        files = sorted(p for p in self.root.iterdir() if p.name != 'SHA256SUMS')
        (self.root / 'SHA256SUMS').write_text(''.join(
            hashlib.sha256(p.read_bytes()).hexdigest() + '  ' + p.name + '\n' for p in files))

    def test_incomplete_graphical_setup_cannot_be_distributed(self):
        self.archive('addons.zip', {'addon-installer/Start Add-on Installer.cmd': b'Fixture launcher',
                                   'addon-installer/download-addons.py': b'Fixture script',
                                   'addon-installer/download-addons.ps1': b'Fixture script',
                                   'addon-installer/downloads.json': b'{}',
                                   'addon-installer/gloam-setup.ps1': b'Fixture GUI'})
        self.sums()
        with self.assertRaisesRegex(ValueError, 'Graphical setup tool is incomplete'):
            verify(self.root, addons=True)

    def test_gui_referencing_the_organizer_requires_both_modules(self):
        files = {'addon-installer/' + name: b'Authored fixture'
                 for name in ('Start Add-on Installer.cmd', 'download-addons.py',
                              'download-addons.ps1', 'downloads.json', 'gloam-setup.xaml',
                              'gloam-setup-core.ps1', 'gloam-setup-worker.ps1', 'Start Gloam Setup.cmd')}
        files['addon-installer/gloam-setup.ps1'] = b'. gloam-setup-organizer.ps1'
        self.archive('addons.zip', files)
        self.sums()
        with self.assertRaisesRegex(ValueError, 'ROM organizer modules'):
            verify(self.root, addons=True)

    def test_theme_directory_modules_must_accompany_the_gui(self):
        files = {'addon-installer/' + name: b'Authored fixture'
                 for name in ('Start Add-on Installer.cmd', 'download-addons.py',
                              'download-addons.ps1', 'downloads.json', 'gloam-setup.xaml',
                              'gloam-setup-core.ps1', 'gloam-setup-worker.ps1', 'Start Gloam Setup.cmd')}
        files['addon-installer/gloam-setup.ps1'] = b'. gloam-setup-themes.ps1'
        self.archive('addons.zip', files)
        self.sums()
        with self.assertRaisesRegex(ValueError, 'theme directory modules'):
            verify(self.root, addons=True)
        for name in ('gloam-setup-themes.ps1', 'gloam-setup-themes-ui.ps1'):
            files['addon-installer/' + name] = b'Authored fixture'
        self.archive('addons.zip', files)
        self.sums()
        verify(self.root, addons=True)

    def test_complete_set_and_optional_addons(self):
        verify(self.root)
        self.archive('addons.zip', {'addon-installer/Start Add-on Installer.cmd': b'Fixture launcher',
                                   'addon-installer/download-addons.py': b'Fixture script',
                                   'addon-installer/download-addons.ps1': b'Fixture script',
                                   'addon-installer/downloads.json': b'{}'})
        self.sums()
        verify(self.root, addons=True)
        with self.assertRaisesRegex(ValueError, 'unexpected checksum'):
            verify(self.root)

    def test_corruption_and_missing_companions_fail(self):
        (self.root / 'BOOT.NDS').write_bytes(b'Damaged')
        with self.assertRaisesRegex(ValueError, 'checksum mismatch'):
            verify(self.root)
        (self.root / 'BOOT.NDS').write_bytes(self.binary)
        path = self.root / 'SHA256SUMS'
        path.write_text('\n'.join(line for line in path.read_text().splitlines()
                                  if not line.endswith('licenses.zip')) + '\n')
        with self.assertRaisesRegex(ValueError, 'Incomplete release'):
            verify(self.root)

    def test_standalone_and_sd_binaries_must_match(self):
        self.archive('sd.zip', {**self.sd, 'BOOT.NDS': b'Another binary'})
        self.sums()
        with self.assertRaisesRegex(ValueError, 'binaries differ'):
            verify(self.root)

    def test_empty_launch_payload_or_dependency_directory_is_incomplete(self):
        backend = '_nds/nds-bootstrap-release.nds'
        self.archive('sd.zip', {**self.sd, backend: b''})
        self.sums()
        with self.assertRaisesRegex(ValueError, 'launch/install files'):
            verify(self.root)
        self.archive('sd.zip', self.sd)
        self.archive('source.zip', {'LICENSE': b'Fixture license', 'package-manifest.json': b'{}',
                                   'config/package-inputs.json': b'{}',
                                   'dependencies/nds-bootstrap/': b'',
                                   'dependencies/slot1launcher/source.tar.gz': b'Fixture source'})
        self.sums()
        with self.assertRaisesRegex(ValueError, 'Missing dependency source: nds-bootstrap'):
            verify(self.root)

    def test_archive_names_must_be_distinct_on_fat_and_have_one_spelling(self):
        for path in ('boot.nds', './BOOT.NDS', '_nds//dummy', 'E:/dummy', 'BOOT.NDS/'):
            with self.subTest(path=path):
                self.archive('sd.zip', {**self.sd, path: b'Fixture'})
                self.sums()
                with self.assertRaisesRegex(ValueError, 'Unsafe or duplicate archive member'):
                    verify(self.root)

    def test_unsafe_members_and_personal_state_fail_even_with_correct_hashes(self):
        for path, message in [('../escape', 'Unsafe'), ('_nds/dsi-frontend/state.ini', 'personal state')]:
            self.archive('sd.zip', {**self.sd, path: b'Fixture'})
            self.sums()
            with self.assertRaisesRegex(ValueError, message):
                verify(self.root)


if __name__ == '__main__':
    unittest.main()
