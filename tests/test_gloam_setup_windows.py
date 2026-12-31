"""Native Windows setup checks with authored SD fixtures; no games or downloads."""
import hashlib
import json
import os
import re
import struct
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import zipfile

try:
    from .library_search_fixture import fnv, blocked_package, package
except ImportError:  # unittest discovery imports this file as a top-level module.
    from library_search_fixture import fnv, blocked_package, package

ROOT = Path(__file__).resolve().parents[1]
PS = shutil.which('powershell.exe') or '/mnt/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe'
AVAILABLE = Path(PS).is_file()


def win(path):
    if os.name == 'nt':
        return str(path)
    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


def literal(value):
    return "'" + str(value).replace("'", "''") + "'"


def shared_font(identifier):
    code = 0x672c if identifier == 'japanese' else 0x100
    data = struct.pack('<IB12H', code, 12 if identifier == 'japanese' else 7, 1, *([0] * 11))
    checksum = 2166136261
    for byte in data:
        checksum = ((checksum ^ byte) * 16777619) & 0xffffffff
    return struct.pack('<8sIIBB2x', b'GSFONT01', 1, checksum, 12, 1) + data


@unittest.skipUnless(AVAILABLE, 'Requires native Windows PowerShell')
class GloamSetupTests(unittest.TestCase):
    def setUp(self):
        (ROOT / 'build').mkdir(exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(prefix='gui setup ', dir=ROOT / 'build')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.sd = self.root / 'sd'
        self.sd.mkdir()
        self.installer = self.root / 'installer'
        self.installer.mkdir()
        for original, output in [('gloam_setup_identification.ps1','gloam-setup-identification.ps1'),
                                 ('gloam_dat.cs','gloam-dat.cs'),('gloam_setup_artwork.ps1','gloam-setup-artwork.ps1'),
                                 ('gloam_setup_artwork_ui.ps1','gloam-setup-artwork-ui.ps1'),('gloam_setup_core.ps1', 'gloam-setup-core.ps1'),
                                 ('gloam_setup_themes.ps1','gloam-setup-themes.ps1'),
                                 ('gloam_setup_themes_ui.ps1','gloam-setup-themes-ui.ps1'),
                                 ('gloam_setup_organizer.ps1', 'gloam-setup-organizer.ps1'),
                                 ('gloam_setup_organizer_ui.ps1', 'gloam-setup-organizer-ui.ps1'),
                                 ('gloam_setup_settings.ps1', 'gloam-setup-settings.ps1'),
                                 ('gloam_setup_health.ps1', 'gloam-setup-health.ps1'),
                                 ('gloam_setup_settings_ui.ps1', 'gloam-setup-settings-ui.ps1'),
                                 ('gloam_setup_configuration.ps1', 'gloam-setup-configuration.ps1'),
                                 ('gloam_setup_worker.ps1', 'gloam-setup-worker.ps1'),
                                 ('gloam_setup_search.ps1', 'gloam-setup-search.ps1'),
                                 ('gloam_library_index.cs', 'gloam-library-index.cs'),
                                 ('gloam_setup.ps1', 'gloam-setup.ps1'),
                                 ('gloam_setup.xaml', 'gloam-setup.xaml'),
                                 ('download_addons.ps1', 'download-addons.ps1')]:
            shutil.copyfile(ROOT / 'tools' / original, self.installer / output)
        app = {'id': 'demo', 'version': 'v1', 'terms': 'Authored fixture', 'noncommercial': False,
               'repository': 'https://example.invalid/demo', 'files': []}
        (self.installer / 'downloads.json').write_text(json.dumps(
            {'format': 1, 'applications': [app], 'updates': [app], 'manual': []}))
        self.preamble = '. ' + literal(win(self.installer / 'gloam-setup-core.ps1')) + '; $root = ' + literal(win(self.sd)) + '; '
        self.preamble += '. ' + literal(win(self.installer / 'gloam-setup-settings.ps1')) + '; . ' + literal(win(self.installer / 'gloam-setup-configuration.ps1')) + '; '

        self.preamble += '. ' + literal(win(self.installer / 'gloam-setup-search.ps1')) + '; '
        self.preamble += '. ' + literal(win(self.installer / 'gloam-setup-organizer.ps1')) + '; '
        self.preamble += '. ' + literal(win(self.installer / 'gloam-setup-artwork.ps1')) + '; '
        self.preamble += '. ' + literal(win(self.installer / 'gloam-setup-identification.ps1')) + '; '

    def run_ps(self, code, success=True):
        import base64
        encoded = base64.b64encode((self.preamble + code).encode('utf-16-le')).decode()
        result = subprocess.run([PS, '-NoProfile', '-STA', '-ExecutionPolicy', 'Bypass',
                                 '-EncodedCommand', encoded], capture_output=True, timeout=60)
        output = result.stdout.decode('utf-8', errors='replace') + result.stderr.decode('utf-8', errors='replace')
        self.assertEqual(result.returncode == 0, success, output)
        return output

    def read_search_index(self):
        data = (self.sd / '_nds/dsi-frontend/cache/library.gli').read_bytes()
        magic, count, payload, built, flags, check = struct.unpack('<8sIIQII', data[:32])
        self.assertIn(magic, (b'GLIDX001', b'GLIDX002'))
        self.assertEqual(check, fnv(data[:28]))
        self.assertEqual(flags, (count+63)//64 if magic == b'GLIDX002' else 0)
        self.assertEqual(payload+32+flags*276, len(data))
        self.assertGreater(built, 0)
        rows = []
        at = 32 + flags*276
        for _ in range(count):
            size, attr, digest = struct.unpack('<HHI', data[at:at+8])
            path = data[at+8:at+8+size]
            self.assertEqual(digest, fnv(struct.pack('<H', attr) + path))
            self.assertLessEqual(attr, 3)
            rows.append((path.decode('utf-8'), attr))
            at += 8 + size
        self.assertEqual(at, len(data))
        if magic == b'GLIDX002':
            self.assertEqual(data[32:], blocked_package(rows)[32:])
        return rows

    def test_search_index_builds_configured_roots_and_rotates_only_derived_cache(self):
        state = self.sd / '_nds/dsi-frontend'
        state.mkdir(parents=True)
        (state / 'tabs.ini').write_text('[tabs]\nversion=1\n[roots]\ngames=/roms\n'
                                      '[tab.overlap]\npath=roms/Nintendo DS\n'
                                      '[tab.extra]\npath=sd:/custom\n')
        files = ['roms/Nintendo DS/Original.nds', 'roms/Nintendo DS/Original.nds.png',
                 'roms/Nintendo DS/saves/Original.sav', 'roms/bios/authored.bin',
                 'roms/cover.png', 'roms/Nintendo DS/Icon.PNG', 'roms/README.txt', 'media/books/Überblick.txt',
                 'media/books/Volume One.png',
                 'apps/Player.nds', 'custom/日本語.txt']
        for name in files:
            path = self.sd / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'Original non-runnable fixture, no ROM or firmware.')
        (self.sd / 'media/books/Volume One').mkdir()
        (state / 'state.ini').write_text('version=1\nfuture_option=keep\n')
        before = {name: (self.sd / name).read_bytes() for name in files}
        work = self.root / 'index work'
        command = 'Build-GloamSearchIndex $root ' + literal(win(work))
        output = self.run_ps(command)
        self.assertIn('4 indexed files', output)
        self.assertEqual({p for p, _ in self.read_search_index()},
                         {'roms/Nintendo DS/Original.nds', 'media/books/Überblick.txt',
                          'apps/Player.nds', 'custom/日本語.txt'})
        self.assertEqual({name: (self.sd / name).read_bytes() for name in files}, before)
        self.assertEqual((state / 'state.ini').read_text(), 'version=1\nfuture_option=keep\n')
        index = state / 'cache/library.gli'
        previous = index.read_bytes()
        (self.sd / 'custom/Additional.txt').write_text('Another authored fixture')
        self.run_ps(command)
        self.assertEqual(len(self.read_search_index()), 5)
        self.assertEqual((state / 'cache/library.gli.bak').read_bytes(), previous)
        self.assertFalse(list(work.glob('*.gli')))
        self.assertFalse((state / 'setup-backups').exists())

    def test_search_index_large_payload_preserves_offsets_and_filters(self):
        folder = self.sd / 'roms/Test collection'
        folder.mkdir(parents=True)
        for index in range(2200):
            (folder / f'Entry{index:04}.nds').write_bytes(b'Authored non-runnable fixture')
        self.run_ps('Build-GloamSearchIndex $root ' + literal(win(self.root / 'index work')))
        rows = self.read_search_index()  # Independent encoder checks the entire table/payload.
        self.assertEqual(len(rows), 2200)
        data = (self.sd / '_nds/dsi-frontend/cache/library.gli').read_bytes()
        self.assertGreater(struct.unpack_from('<I', data, 12)[0], 65536)
        self.assertEqual(rows[0][0], 'roms/Test collection/Entry0000.nds')
        self.assertEqual(rows[-1][0], 'roms/Test collection/Entry2199.nds')

    def test_search_index_cancel_and_invalid_header_keep_normal_setup_usable(self):
        (self.sd / 'roms').mkdir()
        (self.sd / 'roms/Fixture.txt').write_text('Authored text')
        work = self.root / 'index work'
        command = 'Build-GloamSearchIndex $root ' + literal(win(work))
        self.run_ps(command)
        index = self.sd / '_nds/dsi-frontend/cache/library.gli'
        before = index.read_bytes()
        cancel = self.root / 'cancel'
        cancel.touch()
        self.run_ps('$script:GloamCancelFile=' + literal(win(cancel)) + '; ' + command, success=False)
        self.assertEqual(index.read_bytes(), before)
        self.assertFalse(list(work.glob('*.gli')))
        index.write_bytes(b'Invalid optional cache')
        output = self.run_ps('Get-GloamSearchIndexStatus $root')
        self.assertIn('browsing still works', output)
        # Even a correctly checksummed, unreasonable date remains an optional-cache warning.
        header = struct.pack('<8sIIQI', b'GLIDX001', 0, 0, 0xffffffffffffffff, 0)
        index.write_bytes(header + struct.pack('<I', fnv(header)))
        output = self.run_ps('Get-GloamSearchIndexStatus $root')
        self.assertIn('browsing still works', output)

    def test_gui_search_index_worker_preserves_pending_settings(self):
        (self.sd / 'roms').mkdir()
        (self.sd / 'roms/Fixture.txt').write_text('Authored search fixture')
        gui = literal(win(self.installer / 'gloam-setup.ps1'))
        output = self.run_ps('& ' + gui + ' -Target $root -Offline -SmokeTest '
                             '-SmokeAction BuildSearchIndex -ScreenshotPage Library -SmokeDirtySettings '
                             '-JobDirectory ' + literal(win(self.root / 'jobs')))
        self.assertIn('GUI worker exit: 0', output)
        self.assertEqual(self.read_search_index(), [('roms/Fixture.txt', 0)])
        self.assertFalse((self.sd / '_nds/dsi-frontend/state.ini').exists())

    def test_search_index_worker_reports_cancel_without_replacing_cache(self):
        (self.sd / 'roms').mkdir()
        (self.sd / 'roms/Fixture.txt').write_text('Authored text')
        index = self.sd / '_nds/dsi-frontend/cache/library.gli'
        index.parent.mkdir(parents=True)
        previous = package([])
        index.write_bytes(previous)
        jobdir = self.root / 'cancel job'
        jobdir.mkdir()
        (jobdir / 'cancel').touch()
        request = jobdir / 'request.json'
        request.write_text(json.dumps({'Action':'BuildSearchIndex','Target':win(self.sd),
                                      'Offline':True,'ReleaseDirectory':win(self.root)}))
        command = [PS, '-NoProfile', '-STA', '-ExecutionPolicy', 'Bypass', '-File',
                   win(self.installer / 'gloam-setup-worker.ps1'), '-Request', win(request)]
        result = subprocess.run(command, capture_output=True, timeout=60)
        self.assertEqual(result.returncode, 3, result.stdout + result.stderr)
        self.assertEqual(index.read_bytes(), previous)
        self.assertFalse(list(jobdir.glob('*.gli')))

    def test_import_wifi_patch_sets(self):
        source = self.root / "WPA patches"
        source.mkdir()
        command = "Import-GloamWifiPatches $root " + literal(win(source))
        target = self.sd / "_nds/nds-bootstrap/dsiWifi"
        (source / "ABCD.ini").write_text("1,2\n", encoding="ascii")
        self.run_ps(command, success=False)
        self.assertFalse(target.exists())
        (source / "ABCD.bin").write_bytes(b"test")
        (source / "ignore.txt").write_bytes(b"unused")
        self.assertIn("2", self.run_ps(command))
        self.assertEqual(sorted(p.name for p in target.iterdir()), ["ABCD.bin", "ABCD.ini"])
        self.assertIn("0", self.run_ps(command))
        (source / "BEEF.ini").write_text("1,2\n", encoding="ascii")
        (source / "7FBD.bin").write_bytes(bytes(0x25DB0))
        for name in ("BEEF.off", "7FBD.off"):
            (source / name).write_text("1\n" * 115, encoding="ascii")
        (source / "ABCD.bin").write_bytes(b"changed")
        self.run_ps(command, success=False)
        self.assertEqual((target / "ABCD.bin").read_bytes(), b"test")
        self.assertFalse((target / "BEEF.ini").exists())
        (source / "ABCD.bin").write_bytes(b"test")
        (target / "BEEF.bin").write_bytes(b"other")
        self.run_ps(command, success=False)
        self.assertFalse((target / "BEEF.ini").exists())
        (target / "BEEF.bin").unlink()
        self.assertIn("4", self.run_ps(command))
        for invalid in ("invalid", "0x0000,1", "1,2\n" * 64, "1,2\0"):
            (source / "CAFE.ini").write_bytes(invalid.encode("ascii"))
            (source / "CAFE.bin").write_bytes(b"test")
            self.run_ps(command, success=False)
            self.assertFalse((target / "CAFE.bin").exists())

    def test_install_preserves_file_created_during_staging(self):
        self.run_ps(r"""
$target = Get-GloamPath $root 'roms/new.txt'
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target)) | Out-Null
$script:pathChecks = 0
function Test-Path {
    param([string]$LiteralPath, [string]$PathType)
    if ($LiteralPath -eq $target) {
        $script:pathChecks++
        if ($script:pathChecks -eq 3) { [IO.File]::WriteAllText($target, 'Created by another writer') }
    }
    Microsoft.PowerShell.Management\Test-Path @PSBoundParameters
}
$result = Write-GloamFile $root 'roms/new.txt' ([Text.Encoding]::UTF8.GetBytes('Installer default')) $false
if ($result) { throw 'Install claimed to replace a newly appeared file' }
if ([IO.File]::ReadAllText($target) -cne 'Created by another writer') { throw 'Existing file was overwritten' }
if (@(Get-ChildItem ([IO.Path]::GetDirectoryName($target)) -Filter '*.tmp').Count) { throw 'Staging file leaked' }
""")

    def test_addon_details_check_bios_without_requiring_installation(self):
        output = self.run_ps(r"""
$app = [pscustomobject]@{ id='example'; content_guidance='roms/Example: .rom'; bios='User supplies BIOS'; support_requirements=@(
    [pscustomobject]@{label='Example BIOS'; scope='required'; any_of=@(@('roms/bios/example.bin')); sizes=[pscustomobject]@{'example.bin'=4}}
) }
$before = Get-GloamAddonDetails $app $root
if ($before -notmatch 'Missing or wrong size' -or $before -notmatch '\.rom') { throw $before }
$folder = Join-Path $root 'roms/bios'
[IO.Directory]::CreateDirectory($folder) | Out-Null
[IO.File]::WriteAllBytes((Join-Path $folder 'example.bin'), [byte[]](1,2))
if ((Get-GloamAddonDetails $app $root) -notmatch 'Missing or wrong size') { throw 'Accepted wrong BIOS size' }
[IO.File]::WriteAllBytes((Join-Path $folder 'example.bin'), [byte[]](1,2,3,4))
if ((Get-GloamAddonDetails $app $root) -notmatch 'required\]: Found') { throw 'Did not detect BIOS' }
if ((Get-GloamAddonDetails $app '') -notmatch 'Not checked') { throw 'No-target result misleading' }
""")

    def test_organizer_discovers_systems_from_selected_sd(self):
        for folder in ('roms/NES', 'roms/Atari/2600', 'roms/Atari/Lynx',
                       'roms/bios', 'roms/saves', 'roms/ScummVM/titles',
                       'roms/NES/A', 'collections/SNES'):
            (self.sd / folder).mkdir(parents=True, exist_ok=True)
        config = self.sd / '_nds/dsi-frontend/tabs.ini'
        config.parent.mkdir(parents=True)
        config.write_text('[roots]\ngames=collections\n')
        self.run_ps(r"""
$folders = @(Get-GloamOrganizerFolders $root)
$expected = @('roms/Atari/2600','roms/Atari/Lynx','roms/NES','collections/SNES')
if (Compare-Object $expected $folders) { throw ($folders -join ', ') }
""")

    def test_addon_columns_refresh_install_and_firmware_status(self):
        self.run_ps(r"""
$app = [pscustomobject]@{ id='example'; files=@([pscustomobject]@{destination='apps/one.nds'}, [pscustomobject]@{destination='apps/two.nds'}); bios_mode='required'; support_requirements=@(
    [pscustomobject]@{ label='BIOS'; scope='required'; any_of=@(@('roms/bios/test.bin')); sizes=[pscustomobject]@{'test.bin'=4} }
) }
$status = Get-GloamAddonStatus $app $root
if ($status.Installation -ne 'Not installed' -or $status.BiosStatus -ne 'Required - missing') { throw 'Empty card status' }
[IO.Directory]::CreateDirectory((Join-Path $root 'apps')) | Out-Null
[IO.File]::WriteAllBytes((Join-Path $root 'apps/one.nds'), [byte[]](1))
if ((Get-GloamAddonStatus $app $root).Installation -ne 'Partial install') { throw 'Partial install status' }
[IO.File]::WriteAllBytes((Join-Path $root 'apps/two.nds'), [byte[]](1))
[IO.Directory]::CreateDirectory((Join-Path $root 'roms/bios')) | Out-Null
[IO.File]::WriteAllBytes((Join-Path $root 'roms/bios/test.bin'), [byte[]](1,2,3,4))
$status = Get-GloamAddonStatus $app $root
if ($status.Installation -ne 'Installed' -or $status.BiosStatus -ne 'Present') { throw 'Installed status' }
$app.bios_mode='optional'; $app.support_requirements[0].scope='optional'
if ((Get-GloamAddonStatus $app $root).BiosStatus -ne 'Optional - present') { throw 'Optional present status' }
Remove-Item -LiteralPath (Join-Path $root 'roms/bios/test.bin')
if ((Get-GloamAddonStatus $app $root).BiosStatus -ne 'Optional - missing') { throw 'Optional missing status' }
$app.support_requirements=@(); $app.bios_mode='embedded'
if ((Get-GloamAddonStatus $app $root).BiosStatus -ne 'Embedded in app') { throw 'Embedded status' }
$app.bios_mode='none'
if ((Get-GloamAddonStatus $app $root).BiosStatus -ne 'Not needed') { throw 'No BIOS status' }
if ((Get-GloamAddonStatus $app '').Installation -ne 'Not checked') { throw 'No card status' }
""")

    def artwork_png(self):
        import struct, zlib
        def chunk(kind, data):
            return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
        return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 2, 2, 8, 6, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress((b'\0' + b'\x90\x40\xff\xff' * 2) * 2)) + chunk(b'IEND', b''))

    def test_artwork_import_preserves_originals_and_application(self):
        folder = self.sd / 'media/books'
        folder.mkdir(parents=True)
        (folder / 'Example.md').write_text('Authored book fixture')
        image = self.root / 'sample.png'
        image.write_bytes(self.artwork_png())
        self.run_ps("$source=" + literal(win(image)) + r"""
$content='media/books/Example.md'
$rows=@(Get-GloamArtworkLibrary $root 'media/books' $false)
if ($rows.Count -ne 1 -or $rows[0].Status -ne 'Missing') { throw 'Scan status' }
$record=Read-GloamArtworkRecord $root $content
$record.Values['application']='sd:/apps/reader.nds'
Save-GloamArtworkRecord $root $record
$png=ConvertTo-GloamArtworkPng ([IO.File]::ReadAllBytes($source))
[IO.File]::WriteAllBytes($source,$png)
$hash=Get-GloamHash $source
Set-GloamArtwork $root $content $source $hash 'Authored fixture' $false
$state=Get-GloamArtworkState $root $content
if ($state.Status -ne 'Present' -or $state.Kind -ne 'Assigned') { throw 'Missing assignment' }
$original=Get-GloamHash $state.Image
$refused=$false
try { Set-GloamArtwork $root $content $source $hash 'Authored fixture' $false } catch { $refused=$true }
if (-not $refused) { throw 'Replaced existing art without opt-in' }
Set-GloamArtwork $root $content $source $hash 'Authored fixture' $true
Clear-GloamArtwork $root $content
$record=Read-GloamArtworkRecord $root $content
if ($record.Values['application'] -ne 'sd:/apps/reader.nds' -or $record.Values['cover']) { throw 'Lost per-file application' }
if ((Get-GloamHash $state.Image) -ne $original) { throw 'Original image changed' }
if ((Get-GloamArtworkState $root $content).Status -ne 'Missing') { throw 'Assignment not cleared' }
""")
        self.assertEqual((folder / 'Example.md').read_text(), 'Authored book fixture')

    def test_artwork_urls_and_embedded_music(self):
        import struct
        folder = self.sd / 'media/music'
        folder.mkdir(parents=True)
        payload = b'\0image/png\0\x03\0' + self.artwork_png()
        frame = b'APIC' + struct.pack('>I', len(payload)) + b'\0\0' + payload
        size = bytes((len(frame) >> shift) & 127 for shift in (21, 14, 7, 0))
        (folder / 'Example.mp3').write_bytes(b'ID3\x03\0\0' + size + frame + b'authored audio fixture')
        ds = self.sd / 'roms/DS'
        ds.mkdir(parents=True)
        (ds / 'Example.nds').write_bytes(b'AuthoredTest' + b'ASME')
        self.run_ps(r"""
$url=Get-GloamArtworkUrl $root 'roms/DS/Example.nds' 'Nintendo DS (GameTDB ID)' '' 'US'
if ($url -ne 'https://art.gametdb.com/ds/coverS/US/ASME.png') { throw $url }
$url=Get-GloamArtworkUrl $root 'media/music/Example.mp3' 'Nintendo - Game Boy' 'Example & Test (USA)'
if ($url -notmatch 'Example%20_%20Test%20') { throw $url }
$state=Get-GloamArtworkState $root 'media/music/Example.mp3'
if ($state.Status -ne 'Embedded') { throw $state.Status }
$png=ConvertTo-GloamArtworkPng (Get-GloamEmbeddedArtwork $state.Image)
if (-not $png.Length) { throw 'No embedded image' }
$refused=$false
try { Get-GloamArtworkDownload 'file:///C:/private.png' } catch { $refused=$true }
if (-not $refused) { throw 'Accepted non-HTTPS URL' }
""")

    def test_artwork_rejects_mismatched_record_and_invalid_image(self):
        (self.sd / 'roms').mkdir()
        (self.sd / 'roms/demo.nds').write_bytes(b'Authored fixture')
        self.run_ps(r"""
$record=Read-GloamArtworkRecord $root 'roms/demo.nds'
$record.Values['content']='sd:/roms/different.nds'
Save-GloamArtworkRecord $root $record
$refused=$false
try { Clear-GloamArtwork $root 'roms/demo.nds' } catch { $refused=$true }
if (-not $refused) { throw 'Overwrote mismatched identity' }
$refused=$false
try { ConvertTo-GloamArtworkPng ([Text.Encoding]::UTF8.GetBytes('<html>not an image</html>')) } catch { $refused=$true }
if (-not $refused) { throw 'Accepted HTML as image' }
$rows=@(Get-GloamArtworkLibrary $root 'roms' $false)
if ($rows[0].Status -ne 'Check record') { throw 'Invalid record was hidden' }
""")

    def test_artwork_worker_continues_after_bad_preview(self):
        folder = self.sd / 'roms/NES'
        folder.mkdir(parents=True)
        for name in ('First.nes', 'Second.nes'):
            (folder / name).write_bytes(b'authored fixture')
        image = self.root / 'preview.png'
        image.write_bytes(self.artwork_png())
        rows = []
        for name in ('First.nes', 'Second.nes'):
            rows.append(dict(Content='roms/NES/' + name, Candidate=win(image),
                             CandidateHash='0'*64 if name.startswith('First') else hashlib.sha256(image.read_bytes()).hexdigest(),
                             Source='Authored fixture', Result='', Status='Missing', Kind='', Image='', Selected=True))
        request = self.root / 'request.json'
        request.write_text(json.dumps(dict(Action='ArtworkApply', Target=win(self.sd),
                                          ReleaseDirectory=win(self.root), Offline=True,
                                          Options=dict(Items=rows, Replace=False))))
        self.run_ps('& ' + literal(win(self.installer / 'gloam-setup-worker.ps1')) + ' -Request ' + literal(win(request)), success=False)
        results = json.loads((self.root / 'artwork-results.json').read_text(encoding='utf-8-sig'))
        self.assertIn('preview changed', results[0]['Result'])
        self.assertEqual(results[1]['Result'], 'Applied')
        self.assertEqual((folder / 'First.nes').read_bytes(), b'authored fixture')

    def test_artwork_cancel_keeps_sd_and_retry_clears_stale_identification(self):
        (self.sd/'roms').mkdir()
        rom=self.sd/'roms/Example.nes'; rom.write_bytes(b'authored fixture')
        request=self.root/'request.json'
        row=dict(Content='roms/Example.nes', Candidate='old.png', CandidateHash='old',
                 Source='old URL', Identification='old match', Result='', Selected=True)
        job=dict(Action='ArtworkFetch', Target=win(self.sd), ReleaseDirectory=win(self.root),
                 Offline=False, Options=dict(Items=[row], Url='http://example.invalid/refused'))
        request.write_text(json.dumps(job))
        command='& '+literal(win(self.installer/'gloam-setup-worker.ps1'))+' -Request '+literal(win(request))
        self.run_ps(command,success=False)
        result=json.loads((self.root/'artwork-results.json').read_text(encoding='utf-8-sig'))[0]
        self.assertEqual(result['Identification'],'')
        self.assertEqual(result['Candidate'],'')
        (self.root/'cancel').write_text('')
        output=self.run_ps(command,success=False)
        self.assertIn('Cancelled',output)
        job['Action']='ArtworkScan';job['Options']=dict(Folder='roms',Recursive=True)
        request.write_text(json.dumps(job))
        self.assertIn('cancelled',self.run_ps(command,success=False))
        self.assertEqual(rom.read_bytes(),b'authored fixture')
        self.assertFalse((self.sd/'_nds').exists())

    def test_gui_artwork_scan_uses_selected_card(self):
        (self.sd / 'roms').mkdir()
        (self.sd / 'roms/Example.nds').write_bytes(b'authored fixture')
        output = self.run_ps('& ' + literal(win(self.installer / 'gloam-setup.ps1'))
                             + ' -Target $root -Offline -SmokeTest -SmokeAction ArtworkScan -ScreenshotPage Artwork')
        self.assertIn('GUI worker exit: 0', output)
        self.assertFalse((self.sd / '_nds/dsi-frontend/items').exists())

    def test_path_fast_checks_reject_junctions_and_file_parents(self):
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-identification.ps1'))+'; Initialize-GloamDat; '+r"""
$outside=Join-Path ([IO.Directory]::GetParent($root).FullName) 'outside'
[IO.Directory]::CreateDirectory($outside) | Out-Null
[IO.File]::WriteAllText((Join-Path $outside 'private.txt'),'authored fixture')
$link=Join-Path $root 'linked'
New-Item -ItemType Junction -Path $link -Value $outside | Out-Null
try {
    $refused=$false
    try { Get-GloamPath $root 'linked/private.txt' | Out-Null } catch { $refused=$true }
    if (-not $refused) { throw 'Accepted linked SD path' }
    $refused=$false
    try { Get-GloamRoot $link | Out-Null } catch { $refused=$true }
    if (-not $refused) { throw 'Accepted linked root' }
} finally { [IO.Directory]::Delete($link) }
[IO.File]::WriteAllText((Join-Path $root 'file'),'authored fixture')
$refused=$false
try { Get-GloamPath $root 'file/child' | Out-Null } catch { $refused=$true }
if (-not $refused) { throw 'Accepted file as parent' }
if ((Get-GloamPath $root 'new/missing.txt') -ne (Join-Path $root 'new/missing.txt')) { throw 'Refused legitimate missing path' }
""")

    def test_dat_identifies_renamed_rom_from_xml_and_clrmamepro(self):
        import zlib
        folder=self.sd/'roms/Game Boy'
        folder.mkdir(parents=True)
        data=b'Authored ROM identification fixture'
        (folder/'renamed.gb').write_bytes(data)
        sha=hashlib.sha1(data).hexdigest()
        md5=hashlib.md5(data).hexdigest()
        crc=f'{zlib.crc32(data):08x}'
        xml=self.root/'tosec.dat'
        xml.write_text(f'<?xml version="1.0"?><!DOCTYPE datafile SYSTEM "https://example.invalid/never-fetch.dtd"><datafile><game name="Example (1994)(Author)"><rom name="Example.gb" size="{len(data)}" crc="{crc}" md5="{md5}" sha1="{sha}"/></game></datafile>')
        text=self.root/'nointro.dat'
        text.write_text(f'clrmamepro ( name "Nintendo - Game Boy" )\ngame ( name "Example (USA)" rom ( name "Example (USA).gb" size {len(data)} crc {crc} md5 {md5} sha1 {sha} ) )')
        self.run_ps('$xml='+literal(win(xml))+'; $dat='+literal(win(text))+r"""
Initialize-GloamDat
$rom=Get-GloamPath $root 'roms/Game Boy/renamed.gb'
$fingerprint=[GloamDat]::Fingerprint($rom)
$entries=[GloamDat]::Read($xml)
if ([GloamDat]::Match($entries[0],$fingerprint) -ne 'SHA-1 + size') { throw 'XML fingerprint mismatch' }
$cache=Join-Path $root 'dat-cache'
Import-GloamDat $cache 'Nintendo - Game Boy' $xml | Out-Null
Import-GloamDat $cache 'Nintendo - Game Boy' $dat | Out-Null
$names=@(Find-GloamDatNames $root 'roms/Game Boy/renamed.gb' 'Nintendo - Game Boy' $cache)
if ($names.Count -ne 2 -or 'Example (USA)' -notin $names.Name) { throw 'DAT aliases missing' }
$folder=Get-GloamDatFolder $cache 'Nintendo - Game Boy'
[IO.File]::WriteAllText((Join-Path $folder 'corrupt.dat'),'not a DAT')
$names=@(Find-GloamDatNames $root 'roms/Game Boy/renamed.gb' 'Nintendo - Game Boy' $cache)
if ($names.Count -ne 2) { throw 'A damaged DAT prevented valid metadata lookup' }
if ($script:GloamDatRecords.Count -gt 2) { throw 'Unbounded retained DAT indexes' }
$entries[0].Sha1='0000000000000000000000000000000000000000'
if ([GloamDat]::Match($entries[0],$fingerprint)) { throw 'Fell back to CRC despite SHA-1 mismatch' }
$entries[0].Sha1=''; $entries[0].Md5=''
if ([GloamDat]::Match($entries[0],$fingerprint) -ne 'CRC32 + size (weaker)') { throw 'CRC not labeled' }
""")
        self.assertEqual((folder/'renamed.gb').read_bytes(),data)

    def test_dat_index_preserves_aliases_and_strong_hash_precedence(self):
        self.run_ps(r"""
Initialize-GloamDat
$f=[GloamFingerprint]::new(); $f.Size=3; $f.Sha1='a'*40; $f.Md5='b'*32; $f.Crc='12345678'
$records=[Collections.Generic.List[GloamDatEntry]]::new()
foreach ($i in 0..24999) {
    $e=[GloamDatEntry]::new(); $e.Name='Other '+$i; $e.Size=3; $e.Sha1=$i.ToString('x40'); $e.Md5=''; $e.Crc=$f.Crc
    $records.Add($e)
}
foreach ($name in @('Alias A','Alias B')) {
    $e=[GloamDatEntry]::new(); $e.Name=$name; $e.Size=3; $e.Sha1=$f.Sha1; $e.Md5=''; $e.Crc=''
    $records.Add($e)
}
$index=[GloamDatIndex]::new($records.ToArray())
$matches=@($index.Find($f))
if ($matches.Count -ne 2 -or $matches[0].Name -ne 'Alias A' -or $matches[1].Name -ne 'Alias B') { throw 'Index returned unrelated CRC rows or lost aliases' }
$f.Size=4
if (@($index.Find($f)).Count) { throw 'Index ignored file size' }
""")

    def test_dat_archive_and_header_variants_are_read_only_and_bounded(self):
        payload=b'Authored payload!'*2048
        header=bytearray(16); header[:4]=b'NES\x1a'; header[6]=4
        nes=self.sd/'example.nes'; nes.write_bytes(header+bytes(512)+payload)
        snes=self.sd/'example.smc'; snes.write_bytes(bytes(512)+payload)
        single=self.sd/'single.zip'
        with zipfile.ZipFile(single,'w',zipfile.ZIP_DEFLATED) as z:
            z.writestr('../nested/example.nes',nes.read_bytes())
            z.writestr('README.txt','Authored fixture')
        multiple=self.sd/'multiple.zip'
        with zipfile.ZipFile(multiple,'w') as z:
            z.writestr('one.gb',b'one'); z.writestr('two.gb',b'two')
        huge=self.sd/'ratio.zip'
        with zipfile.ZipFile(huge,'w',zipfile.ZIP_DEFLATED) as z:
            z.writestr('zero.gb',bytes(8*1024*1024))
        before={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in self.sd.iterdir()}
        self.run_ps('$expected='+literal(hashlib.sha1(payload).hexdigest())+r"""
Initialize-GloamDat
foreach ($name in @('example.nes','example.smc','single.zip')) {
    $variants=[GloamDat]::Identify((Join-Path $root $name))
    if ($variants.Count -ne 2 -or $variants[1].Sha1 -ne $expected) { throw ('Wrong payload digest: '+$name) }
    if ($variants[1].Description -notlike '*excluded*') { throw 'Header variant not labeled' }
}
$members=@([GloamDat]::ArchiveMembers((Join-Path $root 'multiple.zip')))
if ($members.Count -ne 2) { throw 'Missing archive choices' }
$selected=[GloamDat]::Identify((Join-Path $root 'multiple.zip'),'two.gb')
if ($selected.Count -ne 1 -or $selected[0].Size -ne 3 -or $selected[0].Description -ne 'ZIP member: two.gb') { throw 'Wrong selected member' }
foreach ($name in @('multiple.zip','ratio.zip')) {
    $refused=$false
    try { [GloamDat]::Identify((Join-Path $root $name)) | Out-Null } catch { $refused=$true }
    if (-not $refused) { throw ('Unsafe or ambiguous archive accepted: '+$name) }
}
""")
        self.assertEqual(before,{p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in self.sd.iterdir()})
        self.assertFalse((self.root/'nested').exists())

    def test_dat_rejects_xml_entities_and_bad_hash_records(self):
        entity=self.root/'entity.dat'
        entity.write_text('<!DOCTYPE datafile [<!ENTITY secret SYSTEM "file:///C:/private.txt">]><datafile><game name="&secret;"><rom size="1" crc="00000000"/></game></datafile>')
        malformed=self.root/'bad.dat'
        malformed.write_text('game ( name "Example" rom (size 3 sha1 "invalid") )')
        self.run_ps('$entity='+literal(win(entity))+'; $bad='+literal(win(malformed))+r"""
Initialize-GloamDat
foreach ($path in @($entity,$bad)) {
    $refused=$false
    try { [GloamDat]::Read($path) | Out-Null } catch { $refused=$true }
    if (-not $refused) { throw 'Accepted invalid DAT' }
}
""")

    def test_dat_ambiguous_names_require_explicit_choice(self):
        folder=self.sd/'roms/Game Boy'; folder.mkdir(parents=True)
        data=b'Authored ambiguous fixture'; (folder/'Unknown.gb').write_bytes(data)
        dat=self.root/'aliases.dat'
        dat.write_text('\n'.join(f'game ( name "{name}" rom ( size {len(data)} sha1 {hashlib.sha1(data).hexdigest()} ) )' for name in ('First title','Second title')))
        self.run_ps('$dat='+literal(win(dat))+r"""
$cache=Join-Path $root 'dat-cache'; $folder=Get-GloamDatFolder $cache 'Nintendo - Game Boy'
[IO.Directory]::CreateDirectory($folder) | Out-Null
Copy-Item -LiteralPath $dat -Destination (Join-Path $folder 'libretro.dat')
function Get-GloamArtworkDownload([string]$Url) { throw 'Should not download before choice' }
$choices=@()
try { Get-GloamIdentifiedCover $root 'roms/Game Boy/Unknown.gb' 'Automatic by folder' 'Unknown' 'US' $true $cache | Out-Null }
catch { $choices=@($_.Exception.Data['Choices']) }
if ($choices.Count -ne 2) { throw 'Ambiguity not returned to chooser' }
function Get-GloamArtworkDownload([string]$Url) { return ,([byte[]](1,2,3)) }
$result=Get-GloamIdentifiedCover $root 'roms/Game Boy/Unknown.gb' 'Automatic by folder' 'Unknown' 'US' $true $cache '' 'Second title'
if ($result.Name -ne 'Second title' -or $result.Identification -notlike 'User-selected*') { throw 'Choice not used' }
""")

    def test_dat_cover_lookup_prefers_hash_name_and_falls_back_without_editing_rom(self):
        folder=self.sd/'roms/Game Boy'
        folder.mkdir(parents=True)
        data=b'Authored renamed ROM fixture'
        rom=folder/'Unknown.gb'; rom.write_bytes(data)
        dat=self.root/'catalog.dat'
        dat.write_text(f'game ( name "Canonical Title (USA)" rom ( size {len(data)} sha1 {hashlib.sha1(data).hexdigest()} ) )')
        self.run_ps('$dat='+literal(win(dat))+r"""
$cache=Join-Path $root 'dat-cache'
$folder=Get-GloamDatFolder $cache 'Nintendo - Game Boy'
[IO.Directory]::CreateDirectory($folder) | Out-Null
Copy-Item -LiteralPath $dat -Destination (Join-Path $folder 'libretro.dat')
function Get-GloamCoverCatalog { New-GloamCoverCatalogIndex @('Canonical Title (USA)','Unknown') }
function Get-GloamArtworkDownload([string]$Url) { return ,([byte[]](1,2,3)) }
$result=Get-GloamIdentifiedCover $root 'roms/Game Boy/Unknown.gb' 'Automatic by folder' 'Unknown' 'US' $true $cache
if ($result.Name -ne 'Canonical Title (USA)' -or $result.Identification -ne 'SHA-1 + size / Libretro DAT') { throw 'Did not prefer checksum identity' }
function Get-GloamArtworkDownload([string]$Url) {
    if ($Url -match 'Canonical') { throw 'Synthetic missing cover' }
    return ,([byte[]](1,2,3))
}
$result=Get-GloamIdentifiedCover $root 'roms/Game Boy/Unknown.gb' 'Automatic by folder' 'Unknown' 'US' $true $cache
if ($result.Name -ne 'Unknown' -or $result.Identification -notlike 'Filename*') { throw 'No filename fallback' }
""")
        self.assertEqual(rom.read_bytes(),data)

    def archive(self, name, members):
        path = self.root / name
        with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as archive:
            for member, content in members.items():
                archive.writestr(member, content)
        return path

    def app(self, name='reader.nds'):
        path = self.sd / '_nds/dsi-frontend/plugins/apps' / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b'Authored non-runnable executable fixture'.ljust(512, b'\0'))
        return 'sd:/_nds/dsi-frontend/plugins/apps/' + name

    def organizer_file(self, relative, data=b'Authored fixture'):
        path = self.sd / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path

    def organize(self, mode='Alphabetize', folder='roms/Nintendo DS'):
        plan = self.root / 'plan.json'
        self.run_ps('$plan = New-GloamOrganizerPlan $root ' + literal(folder) + ' ' + mode
                    + '; Write-GloamOrganizerJson ' + literal(win(plan)) + ' $plan; '
                    + 'Invoke-GloamOrganization $root ' + literal(win(plan))
                    + ' (Get-GloamHash ' + literal(win(plan)) + ')')
        return json.loads(plan.read_text(encoding='utf-8'))

    def test_organizer_preserves_companions_and_undo_restores_exact_configuration(self):
        old = 'sd:/roms/Nintendo DS/Moon.nds'
        new = 'sd:/roms/Nintendo DS/M/Moon.nds'
        def identity_hash(text):
            value = 14695981039346656037
            for byte in text.encode():
                value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
            return f'{value:016x}'
        snapshots = {}
        for name in ['Moon.nds', 'Moon.sav', 'Moon.nds.png', 'Moon.pub', 'saves/Moon.sav2', 'saves/Moon.prv3']:
            path = self.organizer_file('roms/Nintendo DS/' + name, name.encode())
            snapshots[path.relative_to(self.sd).as_posix()] = path.read_bytes()
        for name, content in {
            'state.ini': 'version=1\nfavorite=' + old + '\nfavorite=sd:/roms/Other.nds\nselected_path=' + old + '\n',
            'collections.ini': '[collections]\nversion=1\n[collection.weekend]\nlabel=Weekend\nitem0=' + old + '\nitem1=system:sound\n',
            'recent.ini': 'request=123,' + old + '\n',
            'items/' + identity_hash(old) + '.ini': 'content=' + old + '\ncover=' + old + '.png\n',
            'games/' + identity_hash(old) + '.ini': 'content=' + old + '\ncpu_boost=1\n',
            'games/' + identity_hash(old) + '.cheats.bak': 'content=' + old + '\nselected=123\n',
        }.items():
            path = self.organizer_file('_nds/dsi-frontend/' + name, content.encode())
            snapshots[path.relative_to(self.sd).as_posix()] = path.read_bytes()
        plan = self.organize()
        self.assertEqual(len(plan['Moves']), 6)
        self.assertEqual(len(plan['Edits']), 6)
        collection = (self.sd / '_nds/dsi-frontend/collections.ini').read_text()
        self.assertIn('item0=' + new + '\nitem1=system:sound', collection)
        self.assertIn(new, (self.sd / '_nds/dsi-frontend/state.ini').read_text())
        self.assertTrue((self.sd / ('_nds/dsi-frontend/games/' + identity_hash(new) + '.ini')).is_file())
        for move in plan['Moves']:
            self.assertFalse((self.sd / move['Source']).exists())
            self.assertEqual((self.sd / move['Destination']).read_bytes(), snapshots[move['Source']])
        journal = next((self.sd / '_nds/dsi-frontend/organizer').iterdir()).name
        self.run_ps('Undo-GloamOrganization $root ' + literal(journal))
        for name, data in snapshots.items():
            self.assertEqual((self.sd / name).read_bytes(), data)
        self.assertFalse((self.sd / ('_nds/dsi-frontend/games/' + identity_hash(new) + '.ini')).exists())

    def test_bucketed_artwork_export_and_organizer(self):
        old = 'sd:/roms/Nintendo DS/Moon.nds'
        self.organizer_file('roms/Nintendo DS/Moon.nds')
        self.organizer_file('_nds/dsi-frontend/item-storage.ini', b'version=1\nbuckets=1\n')
        code = ("$record = Read-GloamArtworkRecord $root 'roms/Nintendo DS/Moon.nds'; "
                "Save-GloamArtworkRecord $root $record; "
                "$record.Relative | ConvertTo-Json -Compress")
        relative = json.loads(self.run_ps(code).splitlines()[0])
        self.assertRegex(relative, r'/items/([0-9a-f]{2})/\1[0-9a-f]{14}\.ini$')
        before = (self.sd / relative).read_bytes()
        self.run_ps("Export-GloamConfiguration $root (Join-Path $root 'grouped.dsconfig')")
        plan = self.organize()
        edit = next(e for e in plan['Edits'] if e['Source'] == relative)
        self.assertNotEqual(edit['Destination'], relative)
        self.assertRegex(edit['Destination'], r'/items/([0-9a-f]{2})/\1[0-9a-f]{14}\.ini$')
        self.assertIn('sd:/roms/Nintendo DS/M/Moon.nds', (self.sd / edit['Destination']).read_text())
        journal = next((self.sd / '_nds/dsi-frontend/organizer').iterdir()).name
        self.run_ps('Undo-GloamOrganization $root ' + literal(journal))
        self.assertEqual((self.sd / relative).read_bytes(), before)
        self.run_ps("$r = Read-GloamConfigurationArchive (Join-Path $root 'grouped.dsconfig'); if (-not $r.Contains('item-storage.ini')) { throw 'Missing layout' }")

    def test_organizer_skips_collisions_shared_saves_and_multifile_folders(self):
        for name in ['Moon.nds', 'Moon.sav', 'M/Moon.nds', 'Dual.nds', 'Dual.dsi', 'Dual.sav',
                     'Game Folder/data.nds', 'README.md', 'BIOS.nds', '.hidden.nds', '2 Games.nds']:
            self.organizer_file('roms/Nintendo DS/' + name)
        plan = self.organize()
        self.assertEqual([m['Source'] for m in plan['Moves']], ['roms/Nintendo DS/2 Games.nds'])
        self.assertEqual(len(plan['Skipped']), 3)
        for name in ['Moon.nds', 'Moon.sav', 'Dual.nds', 'Dual.dsi', 'Dual.sav', 'Game Folder/data.nds', 'README.md']:
            self.assertTrue((self.sd / 'roms/Nintendo DS' / name).exists())
        self.assertTrue((self.sd / 'roms/Nintendo DS/#/2 Games.nds').is_file())

    def test_organizer_flatten_preserves_bucket_save_folder(self):
        self.organizer_file('roms/Nintendo DS/m/Moon.nds')
        self.organizer_file('roms/Nintendo DS/m/saves/Moon.sav')
        self.organizer_file('roms/Nintendo DS/m/multifile/extra.nds')
        plan = self.organize('Flatten')
        self.assertEqual(len(plan['Moves']), 2)
        self.assertTrue((self.sd / 'roms/Nintendo DS/Moon.nds').is_file())
        self.assertTrue((self.sd / 'roms/Nintendo DS/saves/Moon.sav').is_file())
        self.assertTrue((self.sd / 'roms/Nintendo DS/m/multifile/extra.nds').is_file())

    def test_organizer_stale_preview_refuses_before_moving(self):
        rom = self.organizer_file('roms/Nintendo DS/Moon.nds')
        plan = self.root / 'plan.json'
        command = 'Write-GloamOrganizerJson ' + literal(win(plan)) + " (New-GloamOrganizerPlan $root 'roms/Nintendo DS' Alphabetize)"
        self.run_ps(command)
        rom.write_bytes(b'Changed file after preview')
        self.run_ps('Invoke-GloamOrganization $root ' + literal(win(plan))
                    + ' (Get-GloamHash ' + literal(win(plan)) + ')', success=False)
        self.assertTrue(rom.exists())
        self.assertFalse((self.sd / 'roms/Nintendo DS/M').exists())
        self.assertFalse((self.sd / '_nds').exists())

    def test_organizer_undo_preserves_new_save_changes(self):
        self.organizer_file('roms/Nintendo DS/Moon.nds')
        self.organizer_file('roms/Nintendo DS/Moon.sav')
        self.organize()
        save = self.sd / 'roms/Nintendo DS/M/Moon.sav'
        save.write_bytes(b'New save progress')
        journal = next((self.sd / '_nds/dsi-frontend/organizer').iterdir()).name
        self.run_ps('Undo-GloamOrganization $root ' + literal(journal), success=False)
        self.assertEqual(save.read_bytes(), b'New save progress')
        self.assertTrue((save.parent / 'Moon.nds').is_file())

    def test_organizer_unicode_names_and_interrupted_metadata_recovery(self):
        self.organizer_file('roms/Nintendo DS/Étoile.nds')
        state = self.organizer_file('_nds/dsi-frontend/state.ini',
                                    'version=1\nfavorite=sd:/roms/Nintendo DS/Étoile.nds\n'.encode())
        original = state.read_bytes()
        plan = self.root / 'plan.json'
        self.run_ps("$plan = New-GloamOrganizerPlan $root 'roms/Nintendo DS' Alphabetize; "
                    + 'Write-GloamOrganizerJson ' + literal(win(plan)) + ' $plan; '
                    + '$script:originalWriter = ${function:Write-GloamOrganizerJson}; '
                    + '$script:injected = $false; '
                    + 'function Write-GloamOrganizerJson($Path,$Value) { '
                    + "if ($Path.EndsWith('status.json') -and $Value.State -eq 'complete' -and -not $script:injected) { "
                    + "$script:injected = $true; throw 'Injected completion failure' }; "
                    + '& $script:originalWriter $Path $Value }; '
                    + 'Invoke-GloamOrganization $root ' + literal(win(plan))
                    + ' (Get-GloamHash ' + literal(win(plan)) + ')', success=False)
        self.assertEqual(state.read_bytes(), original)
        self.assertTrue((self.sd / 'roms/Nintendo DS/Étoile.nds').is_file())
        journal = next((self.sd / '_nds/dsi-frontend/organizer').iterdir())
        self.assertEqual(json.loads((journal / 'status.json').read_text(encoding='utf-8'))['State'], 'undone')
        self.organize()
        self.assertTrue((self.sd / 'roms/Nintendo DS/#/Étoile.nds').is_file())
        self.assertIn('sd:/roms/Nintendo DS/#/Étoile.nds', state.read_text(encoding='utf-8'))

    def test_gui_organizer_preview_uses_worker_and_leaves_sd_unchanged(self):
        rom = self.organizer_file('roms/Nintendo DS/Éditions/Moon.nds')
        jobs = self.root / 'jobs'
        gui = literal(win(self.installer / 'gloam-setup.ps1'))
        output = self.run_ps('& ' + gui + ' -Target $root -Offline -SmokeTest -SmokeAction PreviewOrganization '
                             + "-ScreenshotPage Organizer -SmokeOrganizerFolder 'roms/Nintendo DS/Éditions' -JobDirectory " + literal(win(jobs)))
        self.assertIn('GUI worker exit: 0', output)
        plan = json.loads(next(jobs.rglob('organizer-plan.json')).read_text())
        self.assertEqual(len(plan['Moves']), 1)
        self.assertTrue(rom.is_file())
        self.assertFalse((self.sd / '_nds').exists())

    def test_organizer_recovers_a_partially_moved_journal(self):
        self.organizer_file('roms/Nintendo DS/Moon.nds')
        self.organizer_file('roms/Nintendo DS/Moon.sav')
        # Model process termination after the first rename, before completion.
        journal = '0123456789abcdef0123456789abcdef'
        self.run_ps("$plan = New-GloamOrganizerPlan $root 'roms/Nintendo DS' Alphabetize; "
                    + "$folder = Get-GloamPath $root '_nds/dsi-frontend/organizer/" + journal + "'; "
                    + '[IO.Directory]::CreateDirectory($folder) | Out-Null; '
                    + "Write-GloamOrganizerJson (Join-Path $folder 'plan.json') $plan; "
                    + '$move = $plan.Moves[0]; $target = Get-GloamPath $root $move.Destination; '
                    + '[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target)) | Out-Null; '
                    + '[IO.File]::Move((Get-GloamPath $root $move.Source),$target); '
                    + 'Undo-GloamOrganization $root ' + literal(journal))
        self.assertTrue((self.sd / 'roms/Nintendo DS/Moon.nds').is_file())
        self.assertTrue((self.sd / 'roms/Nintendo DS/Moon.sav').is_file())

    def test_organizer_rejects_library_roots_and_support_folders(self):
        for folder in ['roms', 'apps', 'roms/ScummVM', 'roms/SNES/bios', 'roms/NDS/saves', '../escape']:
            self.run_ps('Get-GloamOrganizerFolder $root ' + literal(folder), success=False)
        self.organizer_file('_nds/dsi-frontend/tabs.ini', b'[roots]\ngames=sd:/roms/My Games\n')
        self.organizer_file('roms/My Games/NDS/Example.nds')
        self.run_ps("Get-GloamOrganizerFolder $root 'roms/My Games'", success=False)
        self.run_ps("Get-GloamOrganizerFolder $root 'roms/My Games/NDS'")

    def test_safe_install_preserves_user_files_and_backs_up_boot(self):
        state = self.sd / '_nds/dsi-frontend/state.ini'
        state.parent.mkdir(parents=True)
        state.write_bytes(b'personal settings')
        (self.sd / 'BOOT.NDS').write_bytes(b'old boot')
        archive = self.archive('sd.zip', {'BOOT.NDS': b'new boot', '_nds/': b'',
            '_nds/dsi-frontend/themes/': b'', '_nds/dsi-frontend/themes/demo/theme.ini': b'new theme',
            'roms/SNES/README.txt': b'Authored notes'})
        self.run_ps('Install-GloamArchive $root ' + literal(win(archive)))
        self.assertEqual(state.read_bytes(), b'personal settings')
        self.assertEqual((self.sd / 'BOOT.NDS').read_bytes(), b'new boot')
        backups = list((self.sd / '_nds/dsi-frontend/setup-backups').rglob('BOOT.NDS'))
        self.assertEqual([p.read_bytes() for p in backups], [b'old boot'])
        self.assertEqual((self.sd / 'roms/SNES/README.txt').read_bytes(), b'Authored notes')

    def test_backend_identity_matches_release_pins(self):
        package = json.loads((ROOT / 'config/release-dependencies.json').read_text())
        backend = next(d for d in package['dependencies'] if d['id'] == 'nds-bootstrap')
        loaders = {f['destination']: f['sha256'] for f in backend['files'] if f['destination'].endswith('.nds')}
        self.assertEqual(len(loaders), 2)
        for name in loaders:
            (self.sd / name).parent.mkdir(exist_ok=True)
            (self.sd / name).write_bytes(b'fixture')
        script = '$pins=@{' + ';'.join(literal(Path(name).name) + '=' + literal(digest)
                                      for name, digest in loaders.items()) + '}'
        self.run_ps(script + r"""
function Get-GloamHash($path) { $pins[[IO.Path]::GetFileName($path)] }
$id = Get-GloamBackendIdentity $root
if ($id.Message -or $id.Verified.Count -ne 2 -or $id.Version -ne """ + literal(backend['tag']) + r""") { throw 'Release pins differ' }
$rows = @(Get-GloamSetupHealth $root | Where-Object { $_.Area -eq 'Loaders' -and $_.Status -eq 'Verified' })
if ($rows.Count -ne 2) { throw 'Missing verification rows' }
""")

    def test_shared_loader_preflight(self):
        receipt = self.sd / '_nds/TWiLightMenu/setup/made.json'
        hop = self.sd / '_nds/nds-bootstrap/home/homehop.bin'
        loader = self.sd / '_nds/nds-bootstrap-release.nds'
        receipt.parent.mkdir(parents=True)
        hop.parent.mkdir(parents=True)
        receipt.write_bytes(b'{}')
        hop.write_bytes(b'fixture')
        loader.write_bytes(b'custom loader')
        (self.sd / '_nds/release-bootstrap.ver').write_text('v2.17.0')
        package = self.archive('guard.zip', {'apps/first.txt':b'first','BOOT.NDS':b'boot',
            '_nds/nds-bootstrap-release.nds':b'new loader'})
        self.run_ps("$zip=" + literal(win(package)) + r"""
$id=Get-GloamBackendIdentity $root
if (-not $id.Blocked -or $id.Message -notmatch 'BOOT[.]NDS and nds-bootstrap') { throw 'Detection failed' }
try { Install-GloamArchive $root $zip $true $id.Fingerprint; throw 'Expected stop' }
catch { if ($_.Exception.Message -notmatch 'BOOT[.]NDS and nds-bootstrap') { throw } }
Write-Output 'Shared loader files protected'
""")
        receipt.unlink()
        self.run_ps("if ((Get-GloamBackendIdentity $root).Blocked) { throw 'One marker is inconclusive' }")
        hop.unlink()
        self.run_ps("$zip=" + literal(win(package)) + r"""
$id=Get-GloamBackendIdentity $root
if ($id.Message -notmatch 'Different loader') { throw 'Trusted a stale version marker' }
try { Install-GloamArchive $root $zip $true; throw 'Expected stop' }
catch { if ($_.Exception.Message -notmatch 'Different loader') { throw } }
[IO.File]::WriteAllText((Join-Path $root '_nds/nds-bootstrap-release.nds'),'changed')
try { Install-GloamArchive $root $zip $true $id.Fingerprint; throw 'Expected stop' }
catch { if ($_.Exception.Message -notmatch 'changed since review') { throw } }
Write-Output 'Changed binary protected'
""")
        self.assertEqual(loader.read_bytes(), b'changed')
        self.assertFalse((self.sd / 'apps').exists())
        self.assertFalse((self.sd / 'BOOT.NDS').exists())

    def test_runtime_update_replaces_owned_backends_but_preserves_custom_files(self):
        backend = self.sd / '_nds/nds-bootstrap-release.nds'
        backend.parent.mkdir()
        backend.write_bytes(b'old backend')
        theme = self.sd / '_nds/dsi-frontend/themes/custom/theme.ini'
        theme.parent.mkdir(parents=True)
        theme.write_bytes(b'personal theme')
        path = self.archive('update.zip', {'BOOT.NDS': b'new frontend',
            '_nds/nds-bootstrap-release.nds': b'new backend',
            '_nds/dsi-frontend/themes/custom/theme.ini': b'packaged defaults'})
        self.run_ps('Install-GloamArchive $root ' + literal(win(path)) + ' $true (Get-GloamBackendIdentity $root).Fingerprint')
        self.assertEqual(backend.read_bytes(), b'new backend')
        self.assertEqual(theme.read_bytes(), b'personal theme')
        self.assertEqual([p.read_bytes() for p in (self.sd / '_nds/dsi-frontend/setup-backups').rglob('nds-bootstrap-release.nds')], [b'old backend'])

    def test_runtime_update_keeps_homebrew_backend_and_version_in_step(self):
        homebrew = self.sd / '_nds/nds-bootstrap-hb-release.nds'
        homebrew.parent.mkdir()
        homebrew.write_bytes(b'previous homebrew backend')
        version = self.sd / '_nds/release-bootstrap.ver'
        version.write_bytes(b'old version')
        archive = self.archive('backend-update.zip', {
            '_nds/nds-bootstrap-hb-release.nds': b'updated homebrew backend',
            '_nds/release-bootstrap.ver': b'new version'})
        self.run_ps('Install-GloamArchive $root ' + literal(win(archive)))
        self.assertEqual(homebrew.read_bytes(), b'previous homebrew backend')
        self.assertEqual(version.read_bytes(), b'old version')
        self.run_ps('Install-GloamArchive $root ' + literal(win(archive)) + ' $true (Get-GloamBackendIdentity $root).Fingerprint')
        self.assertEqual(homebrew.read_bytes(), b'updated homebrew backend')
        self.assertEqual(version.read_bytes(), b'new version')
        backups = self.sd / '_nds/dsi-frontend/setup-backups'
        self.assertEqual([p.read_bytes() for p in backups.rglob(homebrew.name)], [b'previous homebrew backend'])
        self.assertEqual([p.read_bytes() for p in backups.rglob(version.name)], [b'old version'])

    def local_theme_fixture(self):
        source = self.root / 'local-theme'
        source.mkdir()
        (source / 'theme.ini').write_bytes(b'[theme]\nversion=2\nname=Local fixture\n')
        (source / 'CREDITS.md').write_bytes(b'Original fixture credits')
        return source, self.sd / '_nds/dsi-frontend/themes/local-theme'

    def test_failed_local_theme_import_leaves_no_partial_pack(self):
        source, target = self.local_theme_fixture()
        self.run_ps(
            "$script:writer=${function:Write-GloamFile}; $script:copies=0; "
            "function Write-GloamFile {param($Root,$Relative,$Data,$Replace=$false); "
            "$script:copies++; if($script:copies -eq 2){throw 'Interrupted local import'}; "
            "& $script:writer $Root $Relative $Data $Replace}; "
            'Import-GloamTheme $root ' + literal(win(source)), success=False)
        self.assertFalse(target.exists())
        self.assertFalse(list((self.sd / '_nds/dsi-frontend').glob('.theme-import-*')))
        self.run_ps('Import-GloamTheme $root ' + literal(win(source)))
        self.assertEqual((target / 'theme.ini').read_bytes(), (source / 'theme.ini').read_bytes())

    def test_local_theme_import_preserves_a_destination_created_during_copy(self):
        source, target = self.local_theme_fixture()
        self.run_ps(
            "$script:writer=${function:Write-GloamFile}; $script:appeared=$false; "
            "function Write-GloamFile {param($Root,$Relative,$Data,$Replace=$false); "
            "if(-not $script:appeared){$script:appeared=$true; "
            "$other=Get-GloamPath $Root '_nds/dsi-frontend/themes/local-theme'; "
            "[IO.Directory]::CreateDirectory($other)|Out-Null; "
            "[IO.File]::WriteAllText((Join-Path $other 'theme.ini'),'Keep this theme')}; "
            "& $script:writer $Root $Relative $Data $Replace}; "
            'Import-GloamTheme $root ' + literal(win(source)), success=False)
        self.assertEqual((target / 'theme.ini').read_text(), 'Keep this theme')
        self.assertEqual([p.name for p in target.iterdir()], ['theme.ini'])
        self.assertFalse(list((self.sd / '_nds/dsi-frontend').glob('.theme-import-*')))

    def test_local_theme_import_revalidates_the_staged_manifest(self):
        source, target = self.local_theme_fixture()
        self.run_ps(
            "$script:writer=${function:Write-GloamFile}; "
            "function Write-GloamFile {param($Root,$Relative,$Data,$Replace=$false); "
            "if($Relative.EndsWith('/theme.ini')){$Data=[Text.Encoding]::UTF8.GetBytes('[theme]'+[Environment]::NewLine+'version=99')}; "
            "& $script:writer $Root $Relative $Data $Replace}; "
            'Import-GloamTheme $root ' + literal(win(source)), success=False)
        self.assertFalse(target.exists())
        self.assertFalse(list((self.sd / '_nds/dsi-frontend').glob('.theme-import-*')))
        self.assertIn(b'version=2', (source / 'theme.ini').read_bytes())

    def test_local_theme_import_matches_frontend_folder_id_limit(self):
        source, _ = self.local_theme_fixture()
        too_long = self.root / ('x' * 64)
        source.rename(too_long)
        self.run_ps('Import-GloamTheme $root ' + literal(win(too_long)), success=False)
        self.assertFalse((self.sd / '_nds/dsi-frontend/themes').exists())
        valid = self.root / ('x' * 63)
        too_long.rename(valid)
        self.run_ps('Import-GloamTheme $root ' + literal(win(valid)))
        installed = self.sd / '_nds/dsi-frontend/themes' / valid.name
        self.assertEqual((installed / 'theme.ini').read_bytes(), (valid / 'theme.ini').read_bytes())

    def test_archive_preflight_rejects_escapes_and_parent_collisions_without_writes(self):
        for members in [{'roms/good.txt': b'good', '../escape': b'bad'},
                        {'roms/good.txt': b'good', 'apps/block': b'file', 'apps/block/child': b'bad'},
                        {'roms/good.txt': b'good', 'roms/GOOD.txt': b'collision'},
                        {'BOOT.NDS': b'new', 'licenses/not-on-sd.txt': b'bad'}]:
            with self.subTest(members=members):
                path = self.archive('bad.zip', members)
                self.run_ps('Install-GloamArchive $root ' + literal(win(path)), success=False)
                self.assertEqual(list(self.sd.iterdir()), [])

    def test_profile_capacity_allows_48_and_health_reports_overflow(self):
        app = self.app()
        folder = self.sd / '_nds/dsi-frontend/plugins'
        data = '[plugin]\nversion=1\nextensions=bin\napplication=' + app + '\n'
        for index in range(47):
            (folder / f'profile-{index:02}.ini').write_text(data)
        self.run_ps('Save-GloamProfile $root last Last bin ' + literal(app) + " 'roms/Test'")
        self.assertEqual(len(list(folder.glob('*.ini'))), 48)
        self.run_ps('Save-GloamProfile $root overflow Overflow bin ' + literal(app) + " 'roms/Test'", success=False)
        self.assertFalse((folder / 'overflow.ini').exists())
        (folder / 'overflow.ini').write_text(data)
        self.run_ps('. ' + literal(win(self.installer / 'gloam-setup-health.ps1')) +
                    "; $row=@(Get-GloamSetupHealth $root | Where-Object Area -eq 'File handlers'); "
                    "if ($row[0].Status -ne 'Warning' -or $row[0].Details -notmatch '48 profiles') { throw 'Overflow was not reported' }")

    def test_profiles_keep_metadata_and_separate_mode_paths_with_folder_scope(self):
        app = self.app()
        other = self.app('reader-ds.nds')
        profile = self.sd / '_nds/dsi-frontend/plugins/reader.ini'
        profile.write_text('[plugin]\nversion=1\nname=Old\nextensions=txt\napplication=' + app + '\nicon=sd:/data/custom.png\nfuture_option=keep\n')
        self.run_ps("Save-GloamProfile $root reader Reader 'md,txt,fb2.zip' " + literal(app)
                    + " 'media/books' $false $false " + literal(other))
        data = profile.read_text()
        self.assertIn('content_root=sd:/media/books', data)
        self.assertIn('ntrpath=' + other, data)
        self.assertIn('dsipath=' + app, data)
        self.assertIn('future_option=keep', data)
        self.assertIn('icon=sd:/data/custom.png', data)
        self.assertTrue((self.sd / 'media/books').is_dir())
        self.assertEqual(len(list((self.sd / '_nds/dsi-frontend/setup-backups').rglob('reader.ini'))), 1)
        before = profile.read_bytes()
        for ext in ['nds', 'argv', 'bad=value', 'waytoolongextension']:
            self.run_ps('Save-GloamProfile $root reader Reader ' + literal(ext) + ' ' + literal(app) + " 'media/books'", success=False)
            self.assertEqual(profile.read_bytes(), before)

    def test_folder_tabs_and_library_roots_preserve_unrelated_configuration(self):
        tabs = self.sd / '_nds/dsi-frontend/tabs.ini'
        tabs.parent.mkdir(parents=True)
        tabs.write_bytes((ROOT / 'sdroot/_nds/dsi-frontend/tabs.ini').read_bytes())
        self.run_ps("Save-GloamTab $root books Books 'media/books'; Save-GloamRoots $root 'roms/Games' apps media")
        data = tabs.read_text()
        self.assertIn('[tab.books]', data)
        self.assertIn('path=sd:/media/books', data)
        self.assertIn('games=sd:/roms/Games', data)
        before = tabs.read_bytes()
        for bad in ['../outside', 'C:/Windows', 'sd:/roms/../escape']:
            self.run_ps('Save-GloamTab $root test Test ' + literal(bad), success=False)
            self.assertEqual(tabs.read_bytes(), before)
        self.run_ps("Save-GloamTab $root games Games roms", success=False)

    def test_content_copy_preserves_existing_files_and_preflights_duplicates(self):
        first = self.root / 'book.txt'
        first.write_bytes(b'Authored document fixture')
        destination = self.sd / 'media/books/book.txt'
        destination.parent.mkdir(parents=True)
        destination.write_bytes(b'Existing personal file')
        other = self.root / 'notes.md'
        other.write_bytes(b'Original notes fixture')
        self.run_ps('Copy-GloamContent $root @(' + literal(win(first)) + ',' + literal(win(other)) + ") 'media/books'")
        self.assertEqual(destination.read_bytes(), b'Existing personal file')
        self.assertEqual((destination.parent / 'notes.md').read_bytes(), b'Original notes fixture')
        self.run_ps('Copy-GloamContent $root @(' + literal(win(first)) + ',' + literal(win(first)) + ") 'media/duplicate'", success=False)
        self.assertFalse((self.sd / 'media/duplicate').exists())

    def test_theme_updates_preserve_customized_packs_and_track_originals(self):
        base = '_nds/dsi-frontend/themes/'
        first = self.archive('first.zip', {base+'stock/theme.ini': b'original',
                            base+'personal/theme.ini': b'original',
                            base+'personal/background.png': b'old asset'})
        self.run_ps('Install-GloamArchive $root ' + literal(win(first)))
        personal = self.sd / (base+'personal/theme.ini')
        personal.write_bytes(b'my colors')
        newer = self.archive('newer.zip', {base+'stock/theme.ini': b'updated',
                            base+'personal/theme.ini': b'updated',
                            base+'personal/background.png': b'new asset',
                            base+'personal/icons/folder.png': b'new icon'})
        self.run_ps('Install-GloamArchive $root ' + literal(win(newer)) + ' $true')
        self.assertEqual((self.sd / (base+'stock/theme.ini')).read_bytes(), b'updated')
        self.assertEqual(personal.read_bytes(), b'my colors')
        self.assertEqual((personal.parent/'background.png').read_bytes(), b'old asset')
        self.assertFalse((personal.parent/'icons').exists())
        receipt = self.sd / '_nds/dsi-frontend/setup-theme-hashes.json'
        receipt.write_text('malformed')
        third = self.archive('third.zip', {base+'stock/theme.ini': b'next'})
        self.run_ps('Install-GloamArchive $root ' + literal(win(third)) + ' $true')
        self.assertEqual((self.sd / (base+'stock/theme.ini')).read_bytes(), b'updated')
        self.assertTrue(list((self.sd/'_nds/dsi-frontend/setup-backups').rglob('theme.ini')))
        legacy = self.sd / (base+'legacy/theme.ini')
        legacy.parent.mkdir(parents=True)
        legacy.write_bytes(b'known old manifest')
        newer = self.archive('legacy.zip', {base+'legacy/theme.ini': b'new manifest'})
        known = hashlib.sha256(legacy.read_bytes()).hexdigest()
        self.run_ps("function Get-GloamLegacyThemeHashes { return @{ '" + base + "legacy/theme.ini'='" + known + "' } }; Install-GloamArchive $root " + literal(win(newer)) + ' $true')
        self.assertEqual(legacy.read_bytes(), b'new manifest')


    def test_theme_import_keeps_existing_themes(self):
        theme = self.root / 'moon'
        theme.mkdir()
        (theme / 'theme.ini').write_text('[theme]\nversion=1\n')
        (theme / 'art').mkdir()
        (theme / 'art/bg.bin').write_bytes(b'Authored wallpaper fixture')
        command = 'Import-GloamTheme $root ' + literal(win(theme))
        self.run_ps(command)
        destination = self.sd / '_nds/dsi-frontend/themes/moon/art/bg.bin'
        self.assertEqual(destination.read_bytes(), b'Authored wallpaper fixture')
        self.run_ps(command, success=False)
        self.assertEqual(destination.read_bytes(), b'Authored wallpaper fixture')

    def test_sd_format_checks_filesystem_clusters_and_partition_geometry(self):
        output = self.run_ps(r"""
            $card = @{
                Drive = 'E:\'; IsRoot = $true; DriveType = 'Removable'; Bus = 'USB'
                FileSystem = 'FAT32'; ClusterBytes = 32768; PartitionStyle = 'MBR'
                PartitionCount = 1; DiskBytes = 64GB; LogicalSectorBytes = 512; ReadOnly = $false
            }
            $cases = @(
                @('recommended', @{}, 'Ready'),
                @('fixed USB card', @{DriveType='Fixed'}, 'Ready'),
                @('fixed SD slot subfolder', @{DriveType='Fixed'; Bus='SD'; IsRoot=$false}, 'Blocked'),
                @('card subfolder', @{IsRoot=$false}, 'Blocked'),
                @('exFAT', @{FileSystem='exFAT'}, 'Blocked'),
                @('GPT', @{PartitionStyle='GPT'}, 'Blocked'),
                @('large card with small clusters', @{ClusterBytes=4096}, 'Blocked'),
                @('small card with formatter defaults', @{DiskBytes=16GB; ClusterBytes=4096}, 'Warning'),
                @('oversized clusters', @{ClusterBytes=65536}, 'Blocked'),
                @('protected', @{ReadOnly=$true}, 'Blocked'),
                @('unknown layout', @{PartitionStyle=''; PartitionCount=0}, 'Warning'),
                @('unknown cluster size', @{ClusterBytes=0}, 'Warning'),
                @('multiple partitions', @{PartitionCount=2}, 'Warning'),
                @('nonstandard sectors', @{LogicalSectorBytes=4096}, 'Warning'),
                @('fixed USB staging', @{DriveType='Fixed'; FileSystem='NTFS'; IsRoot=$false}, 'Staging'),
                @('PC staging', @{DriveType='Fixed'; Bus='NVMe'; FileSystem='NTFS'; IsRoot=$false}, 'Staging')
            )
            foreach ($case in $cases) {
                $geometry = $card.Clone()
                foreach ($property in $case[1].Keys) { $geometry[$property] = $case[1][$property] }
                $result = Test-GloamSdGeometry ([pscustomobject]$geometry)
                if ($result.Status -cne $case[2]) { throw ("Incorrect result for " + $case[0] + ': ' + $result.Status) }
            }
            (Test-GloamSdGeometry ([pscustomobject]$card)).Geometry
        """)
        self.assertIn('FAT32 | 32 KiB clusters | MBR | 1 partition | 64 GiB | 512 byte logical sectors', output)

    def test_sd_format_worker_blocks_install_before_fetching_or_touching_card(self):
        health = self.installer / 'gloam-setup-health.ps1'
        with health.open('a') as script:
            script.write("""
function Get-GloamSdGeometry([string]$Root) {
    [pscustomobject]@{
        Drive='E:'; IsRoot=$true; DriveType='Removable'; Bus='USB'; FileSystem='exFAT'
        ClusterBytes=32768; PartitionStyle='MBR'; PartitionCount=1; DiskBytes=64GB
        LogicalSectorBytes=512; ReadOnly=$false
    }
}
""")
        request = self.root / 'job.json'
        job = {'Action': 'Install', 'Target': win(self.sd), 'Offline': True,
               'ReleaseDirectory': win(self.root / 'no package'), 'IncludeAddons': False}
        request.write_text(json.dumps(job))
        keep = self.sd / 'BOOT.NDS'
        keep.write_bytes(b'Existing fixture')
        command = '& ' + literal(win(self.installer / 'gloam-setup-worker.ps1')) + ' -Request ' + literal(win(request))
        output = self.run_ps(command, success=False)
        self.assertIn('Installation stopped before writing', output)
        self.assertIn('https://dsi.cfw.guide/sd-card-setup.html', output)
        self.assertEqual(json.loads((self.root / 'sd-format.json').read_text())['Status'], 'Blocked')
        job['Action'] = 'CheckSdFormat'
        request.write_text(json.dumps(job))
        self.assertIn('exFAT', self.run_ps(command))
        self.assertEqual(list(self.sd.iterdir()), [keep])
        self.assertEqual(keep.read_bytes(), b'Existing fixture')

    def test_gui_sd_format_check_allows_pc_staging_without_writes(self):
        gui = literal(win(self.installer / 'gloam-setup.ps1'))
        jobs = self.root / 'format jobs'
        output = self.run_ps('& ' + gui + ' -Target $root -Offline -SmokeTest -SmokeAction CheckSdFormat -JobDirectory '
                             + literal(win(jobs)))
        self.assertIn('GUI worker exit: 0', output)
        self.assertEqual(json.loads(next(jobs.rglob('sd-format.json')).read_text())['Status'], 'Staging')
        self.assertEqual(list(self.sd.iterdir()), [])

    def test_worker_installs_verified_offline_release_and_rejects_changed_asset(self):
        package = self.root / 'release'
        package.mkdir()
        for name, members in [('sd.zip', {'BOOT.NDS': b'Original authored boot fixture'}),
                              ('addons.zip', {'_nds/dsi-frontend/plugins/apps/demo.nds': b'Original app fixture'}),
                              ('licenses.zip', {'LICENSE': b'Original license fixture'})]:
            shutil.move(self.archive(name, members), package / name)
        sums = ''.join(hashlib.sha256(p.read_bytes()).hexdigest() + '  ' + p.name + '\n' for p in package.iterdir())
        (package / 'SHA256SUMS').write_text(sums)
        job = {'Action': 'Install', 'Target': win(self.sd), 'ReleaseDirectory': win(package),
               'IncludeAddons': True, 'Offline': True}
        request = self.root / 'job.json'
        request.write_text(json.dumps(job))
        worker = literal(win(self.installer / 'gloam-setup-worker.ps1'))
        self.run_ps('& ' + worker + ' -Request ' + literal(win(request)))
        self.assertEqual((self.sd / 'BOOT.NDS').read_bytes(), b'Original authored boot fixture')
        (package / 'sd.zip').write_bytes(b'altered')
        self.run_ps('& ' + worker + ' -Request ' + literal(win(request)), success=False)
        self.assertEqual((self.sd / 'BOOT.NDS').read_bytes(), b'Original authored boot fixture')

    def test_worker_installs_bundled_catalog_app_and_preserves_existing_files(self):
        payload = b'Authored A7800DS installer fixture'
        digest = hashlib.sha256(payload).hexdigest()
        cache = self.root / 'cache'
        cache.mkdir()
        (cache / 'a7800-fixture.nds').write_bytes(payload)
        app = dict(id='a7800ds', version='fixture', terms='Authored', noncommercial=False,
                   repository='https://example.invalid', files=[{
                       'format': 'raw', 'destination': '_nds/dsi-frontend/plugins/apps/A7800DS.nds',
                       'sha256': digest, 'download': {'asset': 'a7800-fixture.nds',
                       'url': 'https://example.invalid/a7800-fixture.nds', 'sha256': digest}}])
        manifest = self.installer / 'downloads.json'
        manifest.write_text(json.dumps({'format': 1, 'applications': [], 'updates': [app], 'manual': []}))
        before = manifest.read_bytes()
        job = dict(Action='InstallAddons', Target=win(self.sd), ReleaseDirectory=win(self.root),
                   Manifest=win(manifest), Cache=win(cache), Selected=['a7800ds'],
                   Noncommercial=False, Offline=True)
        request = self.root / 'job.json'
        request.write_text(json.dumps(job))
        command = '& ' + literal(win(self.installer / 'gloam-setup-worker.ps1')) + ' -Request ' + literal(win(request))
        self.run_ps(command)
        installed = self.sd / app['files'][0]['destination']
        self.assertEqual(installed.read_bytes(), payload)
        installed.write_bytes(b'Keep the existing custom executable')
        self.run_ps(command)
        self.assertEqual(installed.read_bytes(), b'Keep the existing custom executable')
        self.assertEqual(manifest.read_bytes(), before)
        app['noncommercial'] = True
        manifest.write_text(json.dumps({'format': 1, 'applications': [], 'updates': [app], 'manual': []}))
        installed.unlink()
        self.run_ps(command, success=False)
        self.assertFalse(installed.exists())

    def test_worker_fresh_install_uses_online_fix_instead_of_packaged_pin(self):
        payload = b'Authored startup-fixed executable'
        digest = hashlib.sha256(payload).hexdigest()
        cache = self.root / 'cache'
        cache.mkdir()
        (cache / 'fixed.nds').write_bytes(payload)
        app = dict(id='demo', version='fixed', terms='Authored', noncommercial=False,
                   repository='https://example.invalid', files=[{
                       'format': 'raw', 'destination': '_nds/dsi-frontend/plugins/apps/demo.nds',
                       'sha256': digest, 'download': {'asset': 'fixed.nds',
                       'url': 'https://example.invalid/fixed.nds', 'sha256': digest}}])
        remote = self.root / 'remote.json'
        remote.write_text(json.dumps({'format': 1, 'updates': [app]}))
        request = self.root / 'job.json'
        request.write_text(json.dumps(dict(Action='InstallAddons', Target=win(self.sd),
            ReleaseDirectory=win(self.root), Manifest=win(self.installer / 'downloads.json'),
            Cache=win(cache), Selected=['demo'], Noncommercial=False, Offline=False)))
        command = ('function global:Invoke-RestMethod { Get-Content -Raw -LiteralPath ' +
                   literal(win(remote)) + ' | ConvertFrom-Json }; & ' +
                   literal(win(self.installer / 'gloam-setup-worker.ps1')) + ' -Request ' +
                   literal(win(request)))
        self.run_ps(command)
        self.assertEqual((self.sd / app['files'][0]['destination']).read_bytes(), payload)

    def test_gui_install_failure_log_is_plain_text(self):
        # This recommended app is present only in the complete GUI catalog.
        # Use an owned inline profile so the bad hash reaches integrity checking.
        app = dict(id='dslibris', version='fixture', terms='Authored', noncommercial=False,
                   repository='https://example.invalid', files=[{
                       'format': 'inline', 'content': 'Authored fixture', 'sha256': '0' * 64,
                       'destination': '_nds/dsi-frontend/plugins/dslibris-books.ini'}])
        (self.installer / 'downloads.json').write_text(json.dumps(
            {'format': 1, 'applications': [], 'updates': [app], 'manual': []}))
        jobs = self.root / 'jobs'
        gui = literal(win(self.installer / 'gloam-setup.ps1'))
        output = self.run_ps('& ' + gui + ' -Target $root -Offline -SmokeTest -SmokeAction InstallAddons -JobDirectory ' + literal(win(jobs)))
        self.assertIn('GUI worker exit: 2', output)
        log = ''.join(path.read_text(encoding='utf-8') for path in jobs.rglob('*.log'))
        self.assertIn('Member hash mismatch', log)
        self.assertIn('dslibris: FAILED', log)
        self.assertNotIn('No pinned download', log)
        self.assertNotIn('CLIXML', log)
        self.assertNotIn('<Objs', log)
        self.assertFalse((self.sd / '_nds/dsi-frontend/plugins/dslibris-books.ini').exists())

    def test_bootstrap_extracts_only_verified_setup_files(self):
        names = ['gloam-setup-search.ps1','gloam-library-index.cs','gloam-setup.ps1','gloam-setup.xaml','gloam-setup-core.ps1','gloam-setup-worker.ps1','gloam-setup-themes.ps1','gloam-setup-themes-ui.ps1','download-addons.ps1','downloads.json']
        members = {'addon-installer/' + name: b'Authored inert setup fixture' for name in names}
        members['roms/not-extracted.txt'] = b'Runtime file'
        package = self.archive('addons.zip', members)
        (self.root / 'SHA256SUMS').write_text(hashlib.sha256(package.read_bytes()).hexdigest() + '  addons.zip\n')
        code = '& ' + literal(win(ROOT / 'setup.ps1')) + ' -NoLaunch -ReleaseDirectory ' + literal(win(self.root))
        self.run_ps(code)
        for name in names:
            self.assertEqual((self.root / 'addon-installer' / name).read_bytes(), b'Authored inert setup fixture')
        self.assertFalse((self.root / 'roms').exists())
        package.write_bytes(b'Changed archive')
        self.run_ps(code, success=False)

    def test_checkbox_labels_have_explicit_readable_colors(self):
        xaml = literal(win(self.installer / 'gloam-setup.xaml'))
        self.run_ps('Add-Type -AssemblyName PresentationFramework; '
                    + '$window = [Windows.Markup.XamlReader]::Parse([IO.File]::ReadAllText(' + xaml + ')); '
                    + "$window.FindName('PageSetup').Visibility = 'Collapsed'; "
                    + "$window.FindName('PageSettings').Visibility = 'Visible'; "
                    + 'function Check-Labels($node) { '
                    + 'if ($node -is [Windows.Controls.CheckBox] -and $node.Content) { '
                    + 'foreach ($enabled in @($true,$false)) { $node.IsEnabled=$enabled; '
                    + 'foreach ($checked in @($true,$false)) { $node.IsChecked=$checked; $node.UpdateLayout(); '
                    + '$expected = if ($enabled) { "#FFE7E9F0" } else { "#FFB4C0D2" }; '
                    + 'if ($node.Foreground.ToString() -ne $expected) { throw "Unreadable checkbox: $($node.Name)" } '
                    + '} }; $node.IsEnabled=$true }; '
                    + 'foreach ($child in [Windows.LogicalTreeHelper]::GetChildren($node)) { '
                    + 'if ($child -is [Windows.DependencyObject]) { Check-Labels $child } } }; '
                    + 'try { $window.Show(); $window.UpdateLayout(); Check-Labels $window } '
                    + 'finally { $window.Close() }')

    def test_disabled_dropdown_keeps_display_name_and_text_field_value(self):
        xaml = literal(win(self.installer / 'gloam-setup.xaml'))
        self.run_ps('Add-Type -AssemblyName PresentationFramework; '
                    + '$window = [Windows.Markup.XamlReader]::Parse([IO.File]::ReadAllText(' + xaml + ')); '
                    + "$window.FindName('PageSetup').Visibility = 'Collapsed'; "
                    + "$window.FindName('PageLibrary').Visibility = 'Visible'; "
                    + "$combo = $window.FindName('Profiles'); "
                    + "$combo.ItemsSource = @([pscustomobject]@{Name='Example player';Id='internal-id'}); "
                    + '$combo.SelectedIndex = 0; '
                    + "$field = $window.FindName('ProfileName'); $field.Text = 'Example player'; "
                    + 'function Read-RenderedText($node) { '
                    + 'if ($node -is [Windows.Controls.TextBlock]) { $node.Text }; '
                    + 'for ($i=0; $i -lt [Windows.Media.VisualTreeHelper]::GetChildrenCount($node); $i++) { '
                    + 'Read-RenderedText ([Windows.Media.VisualTreeHelper]::GetChild($node,$i)) } }; '
                    + 'try { $window.Show(); foreach ($enabled in @($false,$true)) { '
                    + '$combo.IsEnabled=$enabled; $field.IsEnabled=$enabled; $window.UpdateLayout(); '
                    + "if ('Example player' -notin @(Read-RenderedText $combo)) { throw 'Dropdown lost its display name' }; "
                    + "if ($field.Text -cne 'Example player') { throw 'Text field value changed' } "
                    + '} } finally { $window.Close() }')

    def test_gui_loads_every_page_and_runs_read_only_worker_without_blocking(self):
        gui = literal(win(self.installer / 'gloam-setup.ps1'))
        for page in ['Setup', 'Addons', 'Library', 'Organizer', 'Settings', 'Themes', 'Maintenance']:
            screenshot = self.root / (page + '.png')
            output = self.run_ps('& ' + gui + ' -Target $root -SmokeTest -ScreenshotPage ' + page
                                + ' -ScreenshotPath ' + literal(win(screenshot)))
            self.assertIn('GUI loaded:', output)
            self.assertGreater(screenshot.stat().st_size, 5000)
        # GameYob is selected by Recommended; the installed demo is not. BIOS
        # checks must still inspect the demo, independently of those checkboxes.
        manifest = self.installer / 'downloads.json'
        data = json.loads(manifest.read_text())
        demo = data['updates'][0]
        installed = self.app('demo.nds')
        demo['files'] = [{'destination': installed[4:]}]
        demo['bios'] = 'Authored BIOS requirement'
        demo['support_requirements'] = [{'label': 'Demo BIOS', 'scope': 'required',
            'any_of': [['roms/bios/fixture.bin']]}]
        data['updates'].append(dict(id='gameyob-dsi', version='fixture', terms='Authored',
            noncommercial=False, files=[], repository='https://example.invalid'))
        manifest.write_text(json.dumps(data))
        before = {p.relative_to(self.sd).as_posix(): p.read_bytes() for p in self.sd.rglob('*') if p.is_file()}
        jobs = self.root / 'jobs'
        output = self.run_ps('& ' + gui + ' -Target $root -Offline -SmokeTest -SmokeAction CheckSupport -JobDirectory ' + literal(win(jobs)))
        self.assertIn('GUI worker exit: 0', output)
        request = json.loads(next(jobs.rglob('request.json')).read_text())
        self.assertEqual(request['Selected'], [])
        log = next(jobs.rglob('output.log')).read_text()
        self.assertIn('MISSING', log)
        self.assertIn('Demo BIOS', log)
        self.assertEqual(before, {p.relative_to(self.sd).as_posix(): p.read_bytes() for p in self.sd.rglob('*') if p.is_file()})

    def test_health_reports_broken_and_missing_languages_separately(self):
        folder = self.sd / '_nds/dsi-frontend/languages'
        folder.mkdir(parents=True)
        (folder.parent / 'state.ini').write_bytes(b'version=1\ninterface_language=fr\n')
        (folder / 'fr.ini').write_bytes(b'broken')
        (folder / 'de.ini').write_bytes(b'version=1\nhome=Start\n')
        self.run_ps(r"""
$rows=@(Get-GloamSetupHealth $root | Where-Object Area -eq 'Language')
if ($rows.Count -ne 7) { throw 'Incomplete starter report' }
if (($rows | Where-Object Item -eq 'fr').Status -ne 'Invalid') { throw 'Bad catalog missed' }
if (($rows | Where-Object Item -eq 'de').Status -ne 'Ready') { throw 'Custom translation rejected' }
if (($rows | Where-Object Item -eq 'es').Action -ne 'Repair shared assets') { throw 'Missing repair advice' }
""")
        self.assertEqual((folder / 'fr.ini').read_bytes(), b'broken')
        self.assertFalse((folder / 'es.ini').exists())

    def test_setup_health_missing_invalid_fonts_and_startup_summary(self):
        folder = self.sd / '_nds/dsi-frontend'
        (folder / 'fonts').mkdir(parents=True)
        (folder / 'fonts/extended.gsf').write_bytes(b'broken')
        (folder / 'diagnostics.txt').write_text('Gloam Shell NDX diagnostics v1\nboot_complete=1\nboot_total_ms=750\nboot_theme_ms=210\n')
        self.run_ps(r"""
$before=@(Get-ChildItem -LiteralPath $root -Recurse -File | ForEach-Object { $_.FullName + (Get-GloamHash $_.FullName) })
$rows=@(Get-GloamSetupHealth $root)
if (($rows | Where-Object { $_.Area -eq 'Shared fonts' -and $_.Item -eq 'japanese' }).Status -ne 'Missing') { throw 'Missing font not reported' }
if (($rows | Where-Object { $_.Area -eq 'Shared fonts' -and $_.Item -eq 'extended' }).Status -ne 'Invalid') { throw 'Bad font not reported' }
if (($rows | Where-Object Item -eq 'Theme preparation').Details -notmatch '210 ms') { throw 'Startup summary missing' }
$after=@(Get-ChildItem -LiteralPath $root -Recurse -File | ForEach-Object { $_.FullName + (Get-GloamHash $_.FullName) })
if (Compare-Object $before $after) { throw 'Read-only health changed SD content' }
""")

    def test_setup_health_catalog_bom_and_hidden_binary(self):
        good=self.root/'bom.ini'
        good.write_bytes(b'\xef\xbb\xbfversion=1\r\nhome=Home\r\n')
        self.run_ps('Test-GloamLanguageBytes ([IO.File]::ReadAllBytes(' + literal(win(good)) + ')) | Out-Null')
        good.write_bytes(b'version=1\nhome=Home\x00hidden')
        self.run_ps('Test-GloamLanguageBytes ([IO.File]::ReadAllBytes(' + literal(win(good)) + ')) | Out-Null', success=False)

    def test_setup_health_font_validator_matches_real_japanese_pack(self):
        path = literal(win(ROOT / 'sdroot/_nds/dsi-frontend/fonts/japanese.gsf'))
        self.run_ps('$count=Test-GloamScriptFontBytes ([IO.File]::ReadAllBytes(' + path + ")) 'japanese'; if ($count -ne 6817) { throw 'Font validator disagrees' }")

    def test_setup_health_import_validates_whole_selection_and_backs_up(self):
        good = self.root / 'custom.ini'
        bad = self.root / 'broken.ini'
        good.write_text('version=1\nhome=Custom\n')
        bad.write_text('version=9\n')
        self.run_ps('Import-GloamLanguagePack $root @(' + literal(win(good)) + ',' + literal(win(bad)) + ')', success=False)
        target = self.sd / '_nds/dsi-frontend/languages/custom.ini'
        self.assertFalse(target.exists())
        self.run_ps('Import-GloamLanguagePack $root @(' + literal(win(good)) + ')')
        good.write_text('version=1\nhome=Changed\n')
        self.run_ps('Import-GloamLanguagePack $root @(' + literal(win(good)) + ')')
        self.assertIn('home=Changed', target.read_text())
        backups=list((self.sd / '_nds/dsi-frontend/setup-backups').rglob('custom.ini'))
        self.assertEqual(len(backups), 1)
        self.assertIn('home=Custom', backups[0].read_text())

    def test_setup_health_repair_preserves_custom_catalog_and_boot(self):
        archive = self.archive('assets.zip', {
            '_nds/dsi-frontend/fonts/japanese.gsf': shared_font('japanese'),
            '_nds/dsi-frontend/fonts/extended.gsf': shared_font('extended'),
            '_nds/dsi-frontend/languages/ja.ini': b'version=1\nhome=Bundled\n',
            '_nds/dsi-frontend/languages/es.ini': b'version=1\nhome=Inicio\n',
            'BOOT.NDS': b'Do not install this', 'roms/untouched.txt': b'Do not install this'})
        folder=self.sd / '_nds/dsi-frontend'
        (folder / 'languages').mkdir(parents=True)
        (folder / 'fonts').mkdir()
        (folder / 'fonts/extended.gsf').write_bytes(b'broken old font')
        (folder / 'languages/ja.ini').write_text('version=1\nhome=Customized\n')
        (self.sd / 'BOOT.NDS').write_bytes(b'Original boot')
        self.run_ps('Repair-GloamSharedAssets $root ' + literal(win(archive)))
        self.assertEqual((self.sd / 'BOOT.NDS').read_bytes(), b'Original boot')
        self.assertFalse((self.sd / 'roms/untouched.txt').exists())
        self.assertIn('Customized', (folder / 'languages/ja.ini').read_text())
        self.assertEqual((folder / 'fonts/extended.gsf').read_bytes(), shared_font('extended'))
        self.assertEqual(len(list((folder / 'setup-backups').rglob('extended.gsf'))), 1)
        self.run_ps("$rows=@(Get-GloamSetupHealth $root); if (@($rows | Where-Object { $_.Area -eq 'Shared fonts' -and $_.Status -ne 'Ready' }).Count) { throw 'Fonts not repaired' }")

    def test_new_shipped_catalogs_repair_and_have_readable_choices(self):
        locales = {'de': 'German', 'es': 'Spanish', 'fr': 'French', 'it': 'Italian',
                   'ja': 'Japanese', 'nl': 'Dutch', 'pt-BR': 'Portuguese (Brazil)'}
        files = {'_nds/dsi-frontend/fonts/japanese.gsf': shared_font('japanese'),
                 '_nds/dsi-frontend/fonts/extended.gsf': shared_font('extended'),
                 'BOOT.NDS': b'Do not install this'}
        for locale in locales:
            relative = '_nds/dsi-frontend/languages/' + locale + '.ini'
            files[relative] = (ROOT / 'sdroot' / relative).read_bytes()
        archive = self.archive('languages.zip', files)
        folder = self.sd / '_nds/dsi-frontend/languages'
        folder.mkdir(parents=True)
        customized = 'version=1\nhome=My French override\n'
        (folder / 'fr.ini').write_text(customized)
        (self.sd / 'BOOT.NDS').write_bytes(b'Original boot')
        self.run_ps('Repair-GloamSharedAssets $root ' + literal(win(archive)))
        self.assertEqual((self.sd / 'BOOT.NDS').read_bytes(), b'Original boot')
        self.assertEqual((folder / 'fr.ini').read_text(), customized)
        for locale in locales.keys() - {'fr'}:
            self.assertEqual((folder / (locale + '.ini')).read_bytes(),
                             files['_nds/dsi-frontend/languages/' + locale + '.ini'])
        expected = literal(json.dumps(locales))
        self.run_ps("$expected = ConvertFrom-Json " + expected + r"""
$choices = @(Get-GloamLanguageCatalogs $root)
foreach ($entry in $expected.PSObject.Properties) {
    $found = @($choices | Where-Object Id -ceq $entry.Name)
    if ($found.Count -ne 1 -or $found[0].Name -cne $entry.Value) { throw ('Wrong locale choice: ' + $entry.Name) }
}
""")

    def test_setup_health_incomplete_repair_archive_cannot_write(self):
        archive=self.archive('missing.zip', {'_nds/dsi-frontend/fonts/japanese.gsf': shared_font('japanese')})
        self.run_ps('Repair-GloamSharedAssets $root ' + literal(win(archive)), success=False)
        self.assertFalse((self.sd / '_nds/dsi-frontend/fonts/japanese.gsf').exists())

    def test_setup_health_offline_package_miss_never_contacts_network(self):
        folder=self.root / 'empty-cache'
        folder.mkdir()
        self.run_ps(r"""
$script:network=0
function Get-GloamRelease { $script:network++; throw 'Unexpected network access' }
try { Get-GloamPackage """ + literal(win(folder)) + r""" 'sd.zip' -Offline; throw 'Expected cache failure' }
catch { if ($_.Exception.Message -notmatch 'Offline') { throw } }
if ($script:network) { throw 'Offline mode accessed the network' }
Write-Output 'Offline cache miss checked.'
""")

    def test_theme_minimum_frontend_is_reported_and_validated(self):
        theme = self.root / 'future-theme'
        theme.mkdir()
        (theme / 'theme.ini').write_text('[theme]\nversion=1\nmin_frontend=v9.0.0\n')
        self.run_ps("$report=Test-GloamTheme " + literal(win(theme)) +
                    "; if (@($report.Errors).Count -or ($report.Warnings -join ';') -notmatch 'v9.0.0') { throw 'Minimum version missing' }")
        (theme / 'theme.ini').write_text('[theme]\nversion=1\nmin_frontend=v01.0.0\n')
        self.run_ps("$report=Test-GloamTheme " + literal(win(theme)) +
                    "; if (-not @($report.Errors).Count) { throw 'Invalid minimum accepted' }")

    def test_external_language_choices_preserve_missing_selection(self):
        folder = self.sd / '_nds/dsi-frontend/languages'
        folder.mkdir(parents=True)
        (folder / 'ja.ini').write_text('version=1\nhome=Home\n')
        (folder / 'custom.ini').write_text('version=1\nhome=Custom\n')
        self.run_ps(r"""
$items = @(Get-GloamLanguageCatalogs $root 'missing')
if (@($items | ForEach-Object Id) -join ',' -cne 'auto,en,custom,ja,missing') { throw 'Language discovery/preservation failed' }
if (($items | Where-Object Id -eq 'ja').Name -cne 'Japanese') { throw 'Missing readable name' }
$state = Read-GloamState $root
Save-GloamSettings $root @{interface_language='custom'} $state.Hash
if ((Read-GloamState $root).Values.interface_language -cne 'custom') { throw 'Language not saved' }
""")

    def test_settings_edit_preserves_repeated_records_and_unknown_fields(self):
        state = self.sd / '_nds/dsi-frontend/state.ini'
        state.parent.mkdir(parents=True)
        state.write_text('version=1\nsettings_mode=advanced\nfavorite=sd:/roms/one.nds\n'
                         'favorite=sd:/apps/two.nds\nlocation=1,2,3,sd:/roms\n'
                         'tab_location=books,1,0,sd:/media/books\nfuture_option=keep\n'
                         'tab_display=games,3,2,1\ntab_display=books,2,0,1\n'
                         'simple_settings_lock=0\nmusic_volume=70\n')
        self.run_ps("$state = Read-GloamState $root; Save-GloamSettings $root @{simple_settings_lock='1';music_volume='35';show_icon_labels='0'} $state.Hash")
        data = state.read_text()
        self.assertTrue(data.startswith('version=1\n'))
        self.assertIn('settings_mode=simple', data)
        self.assertIn('simple_settings_lock=1', data)
        self.assertEqual(data.count('favorite='), 2)
        self.assertIn('tab_location=books,1,0,sd:/media/books', data)
        self.assertIn('future_option=keep', data)
        self.assertIn('music_volume=35', data)
        self.assertIn('show_icon_labels=0', data)
        self.assertIn('tab_display=games,3,2,0', data)
        self.assertIn('tab_display=books,2,0,0', data)
        self.assertEqual(len(list((self.sd / '_nds/dsi-frontend/setup-backups').rglob('state.ini'))), 1)
        self.run_ps("$state = Read-GloamState $root; Save-GloamSettings $root @{simple_settings_lock='0';settings_mode='advanced';browser_style='2';icon_size='1'} $state.Hash")
        self.assertIn('settings_mode=advanced', state.read_text(encoding='utf-8'))
        self.assertIn('simple_settings_lock=0', state.read_text(encoding='utf-8'))
        self.assertIn('tab_display=games,2,1,0', state.read_text(encoding='utf-8'))
        self.assertIn('tab_display=books,2,1,0', state.read_text(encoding='utf-8'))

    def test_grid_zoom_and_bootstrap_logging_round_trip(self):
        folder = self.sd / '_nds/dsi-frontend'
        folder.mkdir(parents=True)
        (folder / 'tabs.ini').write_text('[tab.books]\nlabel=Books\npath=media/books\n')
        self.run_ps("$s=Read-GloamState $root; Save-GloamSettings $root @{bootstrap_logging='1';tab_grid_zoom=@{games=5;books=3;media=0}} $s.Hash")
        state = folder / 'state.ini'
        first = state.read_text()
        self.assertIn('tab_grid_zoom=games,5', first)
        self.assertIn('tab_grid_zoom=books,3', first)
        self.assertIn('tab_grid_zoom=apps,2', first)
        self.assertNotIn('tab_grid_zoom=media', first)
        self.assertIn('bootstrap_logging=1', first)
        self.run_ps("$s=Read-GloamState $root; if ($s.GridZoom.games -ne 5) {throw 'lost size'}; Save-GloamSettings $root @{tab_grid_zoom=@{games=0};bootstrap_logging='2'} $s.Hash")
        second = state.read_text()
        self.assertNotIn('tab_grid_zoom=games', second)
        self.assertIn('tab_grid_zoom=books,3', second)
        self.assertIn('bootstrap_logging=2', second)
        for bad in ('@{games=6}', '@{missing=1}'):
            self.run_ps('$s=Read-GloamState $root; Save-GloamSettings $root @{tab_grid_zoom=' + bad + '} $s.Hash', success=False)
            self.assertEqual(state.read_text(), second)

    def test_settings_defaults_validation_and_conflict_detection(self):
        self.run_ps("$s=Read-GloamState $root; if ($s.Values.settings_mode -ne 'simple' -or $s.Values.simple_settings_lock -ne '0') {throw 'Wrong defaults'}; Save-GloamSettings $root (Get-GloamSetupPreset 'Quiet') $s.Hash")
        state = self.sd / '_nds/dsi-frontend/state.ini'
        before = state.read_bytes()
        for values in ["@{music_volume='101'}", "@{settings_mode='unknown'}", "@{theme_id='../escape'}", "@{favorite='deleted'}"]:
            self.run_ps('$s=Read-GloamState $root; Save-GloamSettings $root ' + values + ' $s.Hash', success=False)
            self.assertEqual(state.read_bytes(), before)
        self.run_ps("$s=Read-GloamState $root; [IO.File]::AppendAllText((Join-Path $root '_nds/dsi-frontend/state.ini'), 'external=keep'); Save-GloamSettings $root @{settings_mode='advanced'} $s.Hash", success=False)
        self.assertTrue(state.read_text().endswith('external=keep'))

    def test_native_configuration_interoperates_with_python_and_preserves_saves(self):
        import sys
        sys.path.insert(0, str(ROOT / 'tools'))
        from native_configuration import decode_records, encode_records
        private = self.sd / '_nds/dsi-frontend'
        private.mkdir(parents=True)
        (private / 'state.ini').write_bytes(b'version=1\nsettings_mode=simple\n')
        (private / 'appearance-1.ini').write_bytes(b'')
        save = self.sd / 'roms/saves/personal.sav'
        save.parent.mkdir(parents=True)
        save.write_bytes(b'Authored save fixture')
        export = self.root / 'export.dsconfig'
        self.run_ps('Export-GloamConfiguration $root ' + literal(win(export)))
        decoded = decode_records(export.read_bytes())
        self.assertEqual(decoded['state.ini'], (private / 'state.ini').read_bytes())
        self.assertEqual(decoded['appearance-1.ini'], b'')
        self.assertEqual(len(decoded), 2)
        imported = self.root / 'import.dsconfig'
        imported.write_bytes(encode_records({'state.ini': b'version=1\nsimple_settings_lock=1\n', 'tabs.ini': b'[tabs]\nversion=1\n'}))
        self.run_ps('Import-GloamConfiguration $root ' + literal(win(imported)) + ' (Get-GloamHash ' + literal(win(imported)) + ')')
        self.assertEqual((private / 'state.ini').read_bytes(), b'version=1\nsimple_settings_lock=1\n')
        self.assertEqual(save.read_bytes(), b'Authored save fixture')
        original = (private / 'state.ini').read_bytes()
        corrupt = bytearray(imported.read_bytes())
        corrupt[-1] ^= 1
        imported.write_bytes(corrupt)
        self.run_ps('Import-GloamConfiguration $root ' + literal(win(imported)) + ' (Get-GloamHash ' + literal(win(imported)) + ')', success=False)
        self.assertEqual((private / 'state.ini').read_bytes(), original)
        self.assertEqual(save.read_bytes(), b'Authored save fixture')

    def test_named_collections_preserve_content_and_other_groups(self):
        original = self.sd / 'title.nds'; original.write_bytes(b'authored fixture')
        self.run_ps("Save-GloamCollection $root evening Evening 'sd:/title.nds'; Save-GloamCollection $root tools Tools 'system:settings'; Save-GloamCollection $root evening Games 'sd:/missing.nds'; $groups=@(Get-GloamCollections $root); if ($groups.Count -ne 2) { throw 'Lost a group' }")
        path=self.sd/'_nds/dsi-frontend/collections.ini'; before=path.read_bytes()
        self.assertIn('label=Games', path.read_text(encoding='utf-8-sig'))
        self.assertIn('system:settings', path.read_text(encoding='utf-8-sig'))
        self.run_ps("Save-GloamCollection $root unsafe Unsafe '../outside.nds'",success=False)
        self.assertEqual(path.read_bytes(),before)
        self.run_ps("Remove-GloamCollection $root tools; if (@(Get-GloamCollections $root).Count -ne 1) { throw 'Remove failed' }")
        self.assertEqual(original.read_bytes(),b'authored fixture')

    def test_folder_icon_validation_and_fallback(self):
        source = self.root / 'theme-folders'
        shutil.copytree(ROOT / 'sdroot/_nds/dsi-frontend/themes/ember', source)
        folder = source / 'icons/folders'
        folder.mkdir(exist_ok=True)
        shutil.copyfile(source / 'icons/game.png', folder / 'gba.png')
        (folder / 'SNES.PNG').write_bytes(b'bad PNG')
        command = '$r=Test-GloamTheme ' + literal(win(source))
        self.run_ps(command + '; if (-not $r.Valid -or $r.Icons.Name -notcontains "icons/folders/gba" -or $r.Warnings.Count -ne 1) { throw "Folder sprite handling failed" }')

    def test_theme_inspection_previews_icons_and_blocks_unsafe_import(self):
        source = self.root / 'theme-check'
        shutil.copytree(ROOT / 'sdroot/_nds/dsi-frontend/themes/ember', source)
        command = '$r=Test-GloamTheme ' + literal(win(source))
        self.run_ps(command + '; if (-not $r.Valid -or $r.Icons.Count -ne 59 -or $r.Warnings.Count) { throw ($r | ConvertTo-Json) }')
        (source / 'icons/folder.png').write_bytes(b'broken')
        self.run_ps(command + '; if (-not $r.Valid -or $r.Icons.Count -ne 58 -or $r.Warnings.Count -ne 1) { throw "fallback missing" }')
        (source / 'components/card.png').write_bytes(b'broken')
        self.run_ps(command + '; if (-not $r.Valid -or $r.Icons.Count -ne 57 -or $r.Warnings.Count -ne 2) { throw "component fallback missing" }')
        manifest = source / 'theme.ini'
        original = manifest.read_text()
        manifest.write_text(re.sub(r'^header=.*$', 'header=' + 'x' * 64, original, flags=re.M))
        self.run_ps(command + '; if ($r.Valid) { throw "oversized header accepted" }')
        expanded = re.sub(r'^(top_layout|chrome|content_opacity|tab_style|tab_highlight|tab_visible|tab_gap|tabs_position)=.*\n', '', original, flags=re.M).replace('[layout]', '[layout]\ntop_layout=poster\nchrome=minimal\ncontent_opacity=40\ntab_style=icons\ntab_highlight=outline\ntab_visible=5\ntab_gap=8')
        manifest.write_text(expanded)
        self.run_ps(command + '; if (-not $r.Valid) { throw "expanded theme rejected" }')
        for old, new in [('tab_style=icons', 'tab_style=unknown'),
                         ('tab_highlight=outline', 'tab_highlight=unknown'),
                         ('tab_visible=5', 'tab_visible=6'), ('tab_gap=8', 'tab_gap=9')]:
            manifest.write_text(expanded.replace(old, new))
            self.run_ps(command + '; if ($r.Valid) { throw "bad tab presentation accepted" }')
        manifest.write_text(expanded.replace('content_opacity=40', 'content_opacity=101'))
        self.run_ps(command + '; if ($r.Valid) { throw "bad opacity accepted" }')
        manifest.write_text(expanded.replace('top_layout=poster', 'top_layout=unknown'))
        self.run_ps(command + '; if ($r.Valid) { throw "bad composition accepted" }')
        manifest.write_text(re.sub(r'^border=.*$', 'border=13', original, flags=re.M))
        self.run_ps(command + '; if ($r.Valid) { throw "bad border accepted" }')
        manifest.write_text(original.replace('directory=components', 'directory=../outside'))
        self.run_ps(command + '; if ($r.Valid) { throw "unsafe component path accepted" }')
        manifest.write_text(original.replace('directory=icons', 'directory=../outside'))
        self.run_ps(command + '; if ($r.Valid) { throw "unsafe path accepted" }')
        self.run_ps('Import-GloamTheme $root ' + literal(win(source)), success=False)
        self.assertFalse((self.sd / '_nds/dsi-frontend/themes/theme-check').exists())

    def test_version_two_theme_materials_and_layout_validation(self):
        source = self.root / 'theme-v2'
        source.mkdir()
        manifest = source / 'theme.ini'
        original = ('[theme]\nversion=2\n[layout]\ntop_layout=journal\n'
                    'tabs_position=bottom\ntop_content_opacity=80\nbottom_content_opacity=100\n'
                    '[fonts]\nui=builtin\nheading=builtin\n[components]\nalpha=coverage\ncontrols=on\n'
                    '[motion]\nlaunch=curtain\nfocus=pulse\nambient_ticks=12\n'
                    '[backgrounds]\ntop_surface=paper.png\n')
        manifest.write_text(original)
        command = '$r=Test-GloamTheme ' + literal(win(source))
        self.run_ps(command + '; if (-not $r.Valid -or $r.Warnings.Count -ne 1) { throw ($r | ConvertTo-Json) }')
        for layout in ('panorama', 'dossier', 'portrait'):
            manifest.write_text(original.replace('top_layout=journal', 'top_layout=' + layout + '\nicon_size=medium'))
            self.run_ps(command + '; if (-not $r.Valid) { throw ($r | ConvertTo-Json) }')
        manifest.write_text(original)
        (source / 'paper.png').write_bytes(b'broken PNG')
        self.run_ps(command + '; if (-not $r.Valid -or $r.Warnings.Count -ne 1) { throw "surface fallback missing" }')
        for old, new in [('version=2', 'version=1'), ('alpha=coverage', 'alpha=unknown'),
                         ('top_layout=journal', 'top_layout=sidebar'),
                         ('top_content_opacity=80', 'top_content_opacity=101'),
                         ('ambient_ticks=12', 'ambient_ticks=1'), ('focus=pulse','focus=unknown'), ('launch=curtain','launch=unknown'),
                         ('controls=on', 'controls=unknown'),
                         ('paper.png', '../outside.png')]:
            manifest.write_text(original.replace(old, new))
            self.run_ps(command + '; if ($r.Valid) { throw "invalid version-2 theme accepted" }')

    def test_optional_theme_chrome_inks_are_validated(self):
        source = self.root / 'chrome-theme'
        source.mkdir()
        manifest = source / 'theme.ini'
        original = '[theme]\nversion=2\n[colors]\nheader_text=#ffffff\nfooter_text=#f4f7ff\nheader_link_text=#ffffff\n'
        manifest.write_text(original)
        command = '$r=Test-GloamTheme ' + literal(win(source))
        self.run_ps(command + '; if (-not $r.Valid -or $r.Warnings.Count) { throw "valid chrome inks rejected" }')
        for key in ('header_text', 'footer_text', 'header_link_text'):
            manifest.write_text(re.sub(r'^' + key + '=.*$', key + '=invalid', original, flags=re.M))
            self.run_ps(command + '; if ($r.Valid) { throw "invalid chrome ink accepted" }')

    def test_material_import_requires_safe_paths_and_supported_version(self):
        source = self.root / 'material-theme'
        source.mkdir()
        shutil.copyfile(ROOT / 'sdroot/_nds/dsi-frontend/themes/ember/components/material.png', source / 'paper.png')
        manifest = source / 'theme.ini'
        original = '[theme]\nversion=2\n[components]\nfill=stretch\nmaterial=paper.png\nfocus_material=paper.png\n'
        manifest.write_text(original)
        command = '$r=Test-GloamTheme ' + literal(win(source))
        self.run_ps(command + '; if (-not $r.Valid -or $r.Warnings.Count) { throw ($r | ConvertTo-Json) }')
        for old, new in [('version=2', 'version=1'), ('fill=stretch', 'fill=unknown'),
                         ('material=paper.png', 'material=../outside.png')]:
            manifest.write_text(original.replace(old, new))
            self.run_ps(command + '; if ($r.Valid) { throw "unsafe material accepted" }')
        manifest.write_text(original.replace('fill=stretch', 'fill=tile'))
        (source / 'paper.png').write_bytes(b'broken PNG')
        self.run_ps(command + '; if (-not $r.Valid -or $r.Warnings.Count -ne 2) { throw "material fallback missing" }')

    def test_legacy_theme_without_navigation_icons_keeps_its_fallbacks(self):
        source = self.root / 'legacy-theme'
        shutil.copytree(ROOT / 'sdroot/_nds/dsi-frontend/themes/copper', source)
        for icon in (source / 'icons').glob('tab-*.png'):
            icon.unlink()
        self.run_ps('$r=Test-GloamTheme ' + literal(win(source)) +
                    '; if (-not $r.Valid -or $r.Icons.Count -ne 52 -or $r.Warnings.Count) { throw "legacy fallback failed" }')

    def test_theme_selection_and_music_match_launcher_constraints(self):
        import wave
        theme = self.sd / '_nds/dsi-frontend/themes/test/theme.ini'
        theme.parent.mkdir(parents=True)
        theme.write_text('[theme]\nversion=1\n[layout]\nview=grid\nicon_size=large\n')
        self.run_ps("$s=Read-GloamState $root; Save-GloamSettings $root (Get-GloamThemeSettings $root test $true) $s.Hash")
        state = self.sd / '_nds/dsi-frontend/state.ini'
        self.assertIn('browser_style=3', state.read_text(encoding='utf-8'))
        self.assertIn('icon_size=1', state.read_text(encoding='utf-8'))
        theme.write_text('[theme]\nversion=2\n[layout]\nview=grid\nicon_size=medium\n')
        self.run_ps("$s=Read-GloamState $root; Save-GloamSettings $root (Get-GloamThemeSettings $root test $true) $s.Hash")
        self.assertIn('icon_size=2', state.read_text(encoding='utf-8'))
        theme.write_text('[theme]\nversion=1\n[layout]\nview=shelf\n')
        self.run_ps("$s=Read-GloamState $root; Save-GloamSettings $root (Get-GloamThemeSettings $root test $true) $s.Hash")
        self.assertIn('browser_style=4', state.read_text(encoding='utf-8'))
        theme.write_text('[theme]\nversion=1\n[layout]\nview=index\n')
        self.run_ps("$s=Read-GloamState $root; Save-GloamSettings $root (Get-GloamThemeSettings $root test $true) $s.Hash")
        self.assertIn('browser_style=5', state.read_text(encoding='utf-8'))
        wav = self.sd / 'media/music/fixture.wav'
        wav.parent.mkdir(parents=True)
        with wave.open(str(wav), 'wb') as output:
            output.setnchannels(1); output.setsampwidth(2); output.setframerate(8000)
            output.writeframes(b'\0\0' * 32)
        self.run_ps("$s=Read-GloamState $root; Save-GloamSettings $root @{music_mode='2';music_path='sd:/media/music/fixture.wav'} $s.Hash")
        before = state.read_bytes()
        import struct
        malformed = bytearray(wav.read_bytes() + b'JUNK' + struct.pack('<I', 1) + b'x')
        struct.pack_into('<I', malformed, 4, len(malformed) - 8)
        wav.write_bytes(malformed)
        self.run_ps("$s=Read-GloamState $root; Save-GloamSettings $root @{music_mode='2'} $s.Hash", success=False)
        self.assertEqual(state.read_bytes(), before)
        wav.write_bytes(b'Not audio')
        self.run_ps("$s=Read-GloamState $root; Save-GloamSettings $root @{music_mode='2'} $s.Hash", success=False)
        self.assertEqual(state.read_bytes(), before)

    def test_gui_stages_and_saves_the_simple_locked_preset(self):
        state = self.sd / '_nds/dsi-frontend/state.ini'
        state.parent.mkdir(parents=True)
        state.write_text('version=1\nsettings_mode=advanced\nfavorite=sd:/roms/one.nds\nfavorite=sd:/roms/two.nds\n')
        gui = literal(win(self.installer / 'gloam-setup.ps1'))
        output = self.run_ps('& ' + gui + ' -Target $root -SmokeTest -SmokeAction SaveSettings')
        self.assertIn('GUI settings save completed.', output)
        self.assertIn('simple_settings_lock=1', state.read_text(encoding='utf-8'))
        self.assertIn('settings_mode=simple', state.read_text(encoding='utf-8'))
        self.assertEqual(state.read_text().count('favorite='), 2)

    def test_pending_recovery_blocks_settings_edits_and_state_backup_is_validated(self):
        state = self.sd / '_nds/dsi-frontend/state.ini'
        state.parent.mkdir(parents=True)
        state.write_bytes(b'version=1\nmusic_volume=70\n')
        backup = state.with_suffix('.bak')
        backup.write_bytes(b'version=1\nmusic_volume=25\n')
        pending = state.parent / 'configuration/pending.dsconfig'
        pending.parent.mkdir()
        pending.write_bytes(b'Authored recovery marker')
        self.run_ps("$s=Read-GloamState $root; Save-GloamSettings $root @{music_volume='40'} $s.Hash", success=False)
        self.assertEqual(state.read_bytes(), b'version=1\nmusic_volume=70\n')
        pending.unlink()
        self.run_ps('Restore-GloamStateBackup $root')
        self.assertEqual(state.read_bytes(), b'version=1\nmusic_volume=25\n')
        backup.write_bytes(b'Invalid backup')
        self.run_ps('Restore-GloamStateBackup $root', success=False)
        self.assertEqual(state.read_bytes(), b'version=1\nmusic_volume=25\n')

    def test_failed_import_rolls_back_and_terminated_import_keeps_native_journal(self):
        import sys
        sys.path.insert(0, str(ROOT / 'tools'))
        from native_configuration import decode_records, encode_records
        private = self.sd / '_nds/dsi-frontend'
        private.mkdir(parents=True)
        old = b'version=1\nmusic_volume=70\n'
        new = b'version=1\nmusic_volume=20\n'
        (private / 'state.ini').write_bytes(old)
        archive = self.root / 'incoming.dsconfig'
        archive.write_bytes(encode_records({'state.ini': new, 'tabs.ini': b'[tabs]\nversion=1\n'}))
        wrapper = "$script:writer=${function:Write-GloamFile}; function Write-GloamFile {param($Root,$Relative,$Data,$Replace=$false); if ($Relative -eq '_nds/dsi-frontend/tabs.ini') { ACTION }; & $script:writer $Root $Relative $Data $Replace }; "
        command = 'Import-GloamConfiguration $root ' + literal(win(archive)) + ' (Get-GloamHash ' + literal(win(archive)) + ')'
        self.run_ps(wrapper.replace('ACTION', "throw 'Authored write failure'") + command, success=False)
        self.assertEqual((private / 'state.ini').read_bytes(), old)
        self.assertFalse((private / 'configuration/pending.dsconfig').exists())
        self.run_ps(wrapper.replace('ACTION', 'exit 42') + command, success=False)
        self.assertEqual((private / 'state.ini').read_bytes(), new)
        self.assertEqual(decode_records((private / 'configuration/pending.dsconfig').read_bytes())['state.ini'], new)
        self.assertEqual(decode_records((private / 'configuration/rollback.dsconfig').read_bytes())['state.ini'], old)
        self.run_ps("$s=Read-GloamState $root; Save-GloamSettings $root @{music_volume='50'} $s.Hash", success=False)
        self.assertEqual((private / 'state.ini').read_bytes(), new)

    def test_read_only_setup_check_retains_unsaved_settings(self):
        gui = literal(win(self.installer / 'gloam-setup.ps1'))
        output = self.run_ps('& ' + gui + ' -Target $root -Offline -SmokeTest -SmokeAction CheckSetup -SmokeDirtySettings -JobDirectory ' + literal(win(self.root / 'jobs')))
        self.assertRegex(output, r"Setup health rows: (?:[2-9]|[1-9]\d+) / [1-9]\d* items need attention")
        self.assertIn('GUI worker exit: 0', output)
        self.assertEqual(list(self.sd.iterdir()), [])


    def test_gui_release_lookup_requests_a_fresh_listing(self):
        directory = self.root / 'release-lookup'
        code = "function Invoke-RestMethod { param($Uri,$UserAgent,$TimeoutSec); if ($Uri -notmatch 'setup_refresh=[0-9]+') { throw 'Cached release listing used' }; return @([pscustomobject]@{draft=$false; tag_name='v0.1.0-preview.8'; published_at='2026-11-10T00:00:00Z'; assets=@([pscustomobject]@{name='addons.zip'})}) }; "
        self.run_ps(code + '$release=Get-GloamRelease ' + literal(win(directory)) + "; if ($release.tag_name -ne 'v0.1.0-preview.8') { throw 'Wrong release' }")

    def test_title_metadata_utf8_roundtrip_limits_and_external_edit_guard(self):
        content = self.sd / 'roms/Example.nds'
        content.parent.mkdir(parents=True)
        content.write_bytes(b'Authored content, not a game')
        self.run_ps("$record=Read-GloamTitleMetadata $root 'roms/Example.nds'; "
                    "$values=[ordered]@{title='星の図書館';developer='Example studio';genre='Adventure';year='2026';description='Readable optional details.'}; "
                    "$null=Save-GloamTitleMetadata $root 'roms/Example.nds' $values $record.Hash; "
                    "$read=Read-GloamTitleMetadata $root 'roms/Example.nds'; "
                    "if ($read.Values.title -cne $values.title -or $read.Values.year -cne '2026') {throw 'Roundtrip failed'}; "
                    "$null=Save-GloamTitleMetadata $root 'roms/Example.nds' $values $read.Hash; "
                    "$bad=@(@{year='20xx'},@{unknown='x'},@{title=('x'*96)},@{description=\"line`nbreak\"}); "
                    "foreach ($item in $bad) {$failed=$false;try {$null=Save-GloamTitleMetadata $root 'roms/Example.nds' $item $read.Hash} catch {$failed=$true};if(-not $failed){throw 'Invalid metadata accepted'}}; "
                    "$failed=$false;try {$null=Save-GloamTitleMetadata $root 'roms/Example.nds' $values 'stale'} catch {$failed=$true};if(-not $failed){throw 'External edit overwritten'}")
        sidecar = content.with_name(content.name + '.gloam.ini')
        self.assertIn('title=星の図書館', sidecar.read_text(encoding='utf-8'))
        self.assertFalse(sidecar.read_bytes().startswith(b'\xef\xbb\xbf'))
        self.assertEqual(content.read_bytes(), b'Authored content, not a game')
        for bad in (b'version=1\ntitle=One\ntitle=Two', b'version=1\ntitle=bad\x00hidden', b'version=2', b'x'*2049):
            sidecar.write_bytes(bad)
            self.run_ps("Read-GloamTitleMetadata $root 'roms/Example.nds'", success=False)

    def test_title_metadata_organizer_companion_and_top_setting(self):
        self.organizer_file('roms/Nintendo DS/Moon.nds', b'Authored content')
        sidecar = self.organizer_file('roms/Nintendo DS/Moon.nds.gloam.ini', b'version=1\ntitle=Moon\n')
        self.organize()
        moved = self.sd / 'roms/Nintendo DS/M/Moon.nds.gloam.ini'
        self.assertFalse(sidecar.exists())
        self.assertEqual(moved.read_bytes(), b'version=1\ntitle=Moon\n')
        self.run_ps("$state=Read-GloamState $root; Save-GloamSettings $root @{top_content='5'} $state.Hash; "
                    "if((Read-GloamState $root).Values.top_content -cne '5'){throw 'Top content lost'}; "
                    "foreach($id in 7..16){$value=[string]$id;$current=Read-GloamState $root; "
                    "Save-GloamSettings $root @{top_content=$value} $current.Hash; "
                    "if((Read-GloamState $root).Values.top_content -cne $value){throw 'Layout lost'}}; "
                    "if(Test-GloamSetting 'top_content' '17'){throw 'Out of bounds content accepted'}")

    def test_retired_top_content_settings_migrate_without_changing_other_state(self):
        state = self.sd / '_nds/dsi-frontend/state.ini'
        state.parent.mkdir(parents=True, exist_ok=True)
        for old, expected in (('1', '5'), ('3', '5'), ('4', '5'), ('6', '0')):
            original = 'version=1\ntop_content=' + old + '\nfavorite=sd:/roms/Keep.nds\n'
            state.write_text(original)
            self.run_ps("$state=Read-GloamState $root; "
                        "if($state.Values.top_content -cne '" + expected + "'){throw 'Legacy choice not mapped'}; "
                        "Save-GloamSettings $root @{top_content='" + old + "'} $state.Hash; "
                        "if((Read-GloamState $root).Values.top_content -cne '" + expected + "'){throw 'Migration not retained'}")
            self.assertIn('top_content=' + expected, state.read_text())
            self.assertIn('favorite=sd:/roms/Keep.nds', state.read_text())

    def test_organizer_never_treats_metadata_as_a_rom_with_custom_ini_filter(self):
        self.organizer_file('roms/Nintendo DS/Moon.nds', b'Authored content')
        self.organizer_file('roms/Nintendo DS/Moon.nds.gloam.ini', b'version=1\ntitle=Moon\n')
        self.run_ps("New-GloamOrganizerPlan $root 'roms/Nintendo DS' Alphabetize 'nds,ini'", success=False)
        self.run_ps("$plan=New-GloamOrganizerPlan $root 'roms/Nintendo DS' Alphabetize 'nds'; "
                    "if($plan.Skipped.Count -or $plan.Moves.Count -ne 2){throw 'Metadata became a second ROM group'}; "
                    "if(@($plan.Moves | Where-Object Destination -eq 'roms/Nintendo DS/M/Moon.nds.gloam.ini').Count -ne 1){throw 'Metadata companion was lost'}")

    def test_title_metadata_dialog_saves_from_its_script_scope(self):
        self.organizer_file('roms/Example.nds', b'Authored content')
        # Keep the functions in a child script scope, matching the standalone GUI.
        self.preamble = '& { ' + self.preamble
        ui_source = literal(win(self.installer / 'gloam-setup-artwork-ui.ps1'))
        markup = literal(win(self.installer / 'gloam-setup.xaml'))
        self.run_ps('Add-Type -AssemblyName PresentationFramework; Add-Type -AssemblyName System.Windows.Forms; '
                    '$window=[Windows.Markup.XamlReader]::Parse([IO.File]::ReadAllText(' + markup + ')); '
                    '$tokens=$null;$parseErrors=$null;$ast=[Management.Automation.Language.Parser]::ParseFile(' + ui_source + ',[ref]$tokens,[ref]$parseErrors); '
                    '$definition=$ast.Find({param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq "Open-GloamTitleEditor"},$true); '
                    '. ([ScriptBlock]::Create($definition.Extent.Text)); function Write-Activity($Message) {} '
                    '$result=[pscustomobject]@{Clicked=$false;Error=""}; '
                    'function Ui-Nodes($node) { $node; foreach($child in [Windows.LogicalTreeHelper]::GetChildren($node)) {if($child -is [Windows.DependencyObject]){Ui-Nodes $child}} }; '
                    '$timer=[Windows.Threading.DispatcherTimer]::new();$timer.Interval=[TimeSpan]::FromMilliseconds(300); '
                    '$timer.Add_Tick({ $dialog=@($window.OwnedWindows | Where-Object Title -eq "Title details");if(-not $dialog.Count){return}; '
                    '$timer.Stop(); $nodes=@(Ui-Nodes $dialog[0]);$boxes=@($nodes | Where-Object {$_ -is [Windows.Controls.TextBox]}); '
                    '$boxes[0].Text="Edited in the dialog"; $save=@($nodes | Where-Object {$_ -is [Windows.Controls.Button] -and $_.Content -eq "Save details"})[0]; '
                    '$save.RaiseEvent([Windows.RoutedEventArgs]::new([Windows.Controls.Button]::ClickEvent));$result.Clicked=$true; '
                    'if($dialog[0].IsVisible){$result.Error=(@($nodes | Where-Object {$_ -is [Windows.Controls.TextBlock]} | ForEach-Object Text) -join " / ");$dialog[0].Close()} }); '
                    'try {$window.Show();$timer.Start();Open-GloamTitleEditor $root "roms/Example.nds"} finally {$timer.Stop();$window.Close()}; '
                    'if(-not $result.Clicked -or $result.Error){throw ("Dialog save failed: " + $result.Error)}; '
                    'if((Read-GloamTitleMetadata $root "roms/Example.nds").Values.title -cne "Edited in the dialog"){throw "Dialog did not save its fields"} }')

    def test_cover_catalog_matching_preserves_hacks_and_resolves_dump_names(self):
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-artwork.ps1'))+'; . '+literal(win(self.installer/'gloam-setup-identification.ps1'))+r"""
$catalog=New-GloamCoverCatalogIndex @('Example - Game (USA)', 'Example - Game (Europe)', 'The Book (USA)', 'Other Game (Japan)')
if ((Find-GloamCatalogCoverNames $catalog '0001 - Example - Game (USA) [!]') -cne 'Example - Game (USA)') { throw 'Release/dump alias failed' }
if ((Find-GloamCatalogCoverNames $catalog 'Example - Game (1987)(Publisher)[Part 1 of 2]') -cne 'Example - Game (USA)') { throw 'TOSEC title failed' }
if ((Find-GloamCatalogCoverNames $catalog 'Book, The (Europe)') -cne 'The Book (USA)') { throw 'Article alias failed' }
if (@(Find-GloamCatalogCoverNames $catalog 'Example - Game (Hack)').Count) { throw 'Guessed original artwork for hack' }
if (@(Find-GloamCatalogCoverNames $catalog 'Completely different title').Count) { throw 'Unrelated title matched' }
$ambiguous=New-GloamCoverCatalogIndex @('Foo-Bar (USA)','Foo Bar (USA)')
$refused=$false
try { Find-GloamCatalogCoverNames $ambiguous 'Foo_Bar (USA)' | Out-Null } catch { $refused=$_.Exception.Data.Contains('Choices') }
if (-not $refused) { throw 'Ambiguous punctuation match was guessed' }
""")

    def test_cover_catalog_reuses_cache_and_routes_color_handhelds(self):
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-artwork.ps1'))+'; . '+literal(win(self.installer/'gloam-setup-identification.ps1'))+r"""
$cache=Join-Path $root 'metadata'
$folder=Get-GloamDatFolder $cache 'Nintendo - Game Boy Advance'
[IO.Directory]::CreateDirectory($folder) | Out-Null
$saved=@{Version=2;System='Nintendo - Game Boy Advance';Fetched=[DateTime]::UtcNow.ToString('o');Names=@('Example (USA)','../refused','bad/name')}
[IO.File]::WriteAllText((Join-Path $folder 'boxart-names.json'),($saved|ConvertTo-Json))
$catalog=Get-GloamCoverCatalog 'Nintendo - Game Boy Advance' $cache
if (-not $catalog.Exact.Contains('Example (USA)') -or $catalog.Exact.Count -ne 1) { throw 'Invalid cached paths accepted' }
[IO.File]::Delete((Join-Path $folder 'boxart-names.json'))
$again=Get-GloamCoverCatalog 'Nintendo - Game Boy Advance' $cache
if (-not [object]::ReferenceEquals($catalog,$again)) { throw 'Platform index rebuilt per ROM' }
if ((Resolve-GloamArtworkSystem 'roms/WonderSwan/Example.wsc' 'Automatic by folder') -ne 'Bandai - WonderSwan Color') { throw 'Color WS routing' }
if ((Resolve-GloamArtworkSystem 'roms/Neo Geo Pocket/Example.ngp' 'Automatic by folder') -ne 'SNK - Neo Geo Pocket') { throw 'Monochrome NGP routing' }
""")

    def test_bulk_covers_continue_after_failure_and_preserve_existing_art(self):
        from PIL import Image
        folder=self.sd/'roms/NES'
        folder.mkdir(parents=True)
        for name in ('Broken','Kept','New'):
            (folder/(name+'.nes')).write_bytes(b'authored fixture')
        Image.new('RGB',(2,2),(100,150,200)).save(folder/'Kept.nes.png')
        Image.new('RGB',(2,2),(50,70,90)).save(self.root/'candidate.png')
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-artwork.ps1'))+'; . '+literal(win(self.installer/'gloam-setup-identification.ps1'))+r"""
$work=[IO.Directory]::GetParent($root).FullName
function Get-GloamIdentifiedCover($Root,$Content) {
    if ($Content -like '*Broken*') { throw 'Authored missing artwork fixture' }
    return @{Bytes=[IO.File]::ReadAllBytes((Join-Path $work 'candidate.png'));Url='https://example.invalid/authored.png';Identification='Authored fixture'}
}
$counts=Install-GloamMissingCovers $root 'roms/NES' $true 'Automatic by folder' 'US' $false (Join-Path $work 'metadata') $work
if ($counts.Applied -ne 1 -or $counts.Kept -ne 1 -or $counts.Unmatched -ne 1) { throw 'Bulk stopped early or replaced existing artwork' }
if ((Get-GloamArtworkState $root 'roms/NES/New.nes').Status -eq 'Missing') { throw 'Missing applied artwork' }
if (@([IO.File]::ReadAllLines((Join-Path $work 'cover-results.jsonl'))).Count -ne 3) { throw 'Incomplete PC report' }
""")
        self.assertEqual((folder/'Kept.nes').read_bytes(),b'authored fixture')
        self.assertTrue((self.root/'cover-results.jsonl').is_file())
        self.assertFalse((self.sd/'cover-results.jsonl').exists())

    def test_bulk_cover_cancel_retains_completed_items(self):
        from PIL import Image
        folder=self.sd/'roms/NES';folder.mkdir(parents=True)
        for name in ('A','B','C'):
            (folder/(name+'.nes')).write_bytes(b'authored fixture')
        Image.new('RGB',(2,2),(50,70,90)).save(self.root/'candidate.png')
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-artwork.ps1'))+'; . '+literal(win(self.installer/'gloam-setup-identification.ps1'))+r"""
$work=[IO.Directory]::GetParent($root).FullName
$script:GloamCancelFile=Join-Path $work 'cancel'
function Get-GloamIdentifiedCover($Root,$Content) {
    if ($Content -like '*B.nes') { [IO.File]::WriteAllText($script:GloamCancelFile,'') }
    return @{Bytes=[IO.File]::ReadAllBytes((Join-Path $work 'candidate.png'));Url='https://example.invalid/authored.png';Identification='Authored fixture'}
}
$cancelled=$false
try { Install-GloamMissingCovers $root 'roms/NES' $true 'Automatic by folder' 'US' $false (Join-Path $work 'metadata') $work | Out-Null }
catch { $cancelled=$_.Exception -is [OperationCanceledException] }
if (-not $cancelled) { throw 'Cancellation not propagated' }
if ((Get-GloamArtworkState $root 'roms/NES/A.nes').Status -eq 'Missing') { throw 'Completed artwork was lost' }
if ((Get-GloamArtworkState $root 'roms/NES/B.nes').Status -ne 'Missing') { throw 'Wrote cancelled artwork' }
if (Test-Path -LiteralPath (Join-Path $work 'cover-candidate.png')) { throw 'Candidate cleanup failed' }
""")

    def test_artwork_streaming_scan_retains_bounded_preview_mode(self):
        folder=self.sd/'roms/NES';folder.mkdir(parents=True)
        for name in ('A','B','C'):
            (folder/(name+'.nes')).write_bytes(b'authored fixture')
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-artwork.ps1'))+r"""
$refused=$false
try { Get-GloamArtworkLibrary $root 'roms/NES' $true 2 | Out-Null } catch { $refused=$true }
if (-not $refused) { throw 'Preview limit bypassed' }
$rows=@(Get-GloamArtworkLibrary $root 'roms/NES' $true 0)
if ($rows.Count -ne 3) { throw 'Streaming scan lost entries' }
""")

    def test_identical_covers_share_one_managed_image(self):
        from PIL import Image
        folder=self.sd/'roms/NES';folder.mkdir(parents=True)
        for name in ('First','Second'):
            (folder/(name+'.nes')).write_bytes(b'authored fixture')
        Image.new('RGB',(2,2),(50,70,90)).save(self.root/'candidate.png')
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-artwork.ps1'))+r"""
$candidate=Join-Path ([IO.Directory]::GetParent($root).FullName) 'candidate.png'
foreach ($name in @('First','Second')) { Set-GloamArtwork $root ('roms/NES/'+$name+'.nes') $candidate (Get-GloamHash $candidate) 'Authored fixture' $false }
$first=Read-GloamArtworkRecord $root 'roms/NES/First.nes'
$second=Read-GloamArtworkRecord $root 'roms/NES/Second.nes'
if ($first.Values['cover'] -cne $second.Values['cover']) { throw 'Identical covers were duplicated' }
if (@([IO.Directory]::EnumerateFiles((Get-GloamPath $root '_nds/dsi-frontend/covers'),'*.png',[IO.SearchOption]::AllDirectories)).Count -ne 1) { throw 'Extra managed image written' }
""")

    def test_cover_catalog_uses_complete_subtree_and_skips_git_symlinks(self):
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-artwork.ps1'))+'; . '+literal(win(self.installer/'gloam-setup-identification.ps1'))+r"""
$script:reads=0
function Read-GloamCoverTree($Repository,$Revision) {
    $script:reads++
    if ($Revision -eq 'master') { return @{tree=@(@{path='Named_Boxarts';type='tree';sha=('a'*40)})} }
    return @{tree=@(@{path='Example.png';type='blob';mode='120000'},@{path='Example (1987)(Publisher).png';type='blob';mode='100644'},@{path='nested/refused.png';type='blob';mode='100644'})}
}
$cache=Join-Path $root 'metadata'
$catalog=Get-GloamCoverCatalog 'Nintendo - Game Boy' $cache
if ($script:reads -ne 2 -or $catalog.Exact.Count -ne 1) { throw 'Incorrect subtree/index filtering' }
if ((Find-GloamCatalogCoverNames $catalog 'Example') -cne 'Example (1987)(Publisher)') { throw 'Real artwork alias not resolved' }
$again=Get-GloamCoverCatalog 'Nintendo - Game Boy' $cache
if ($script:reads -ne 2) { throw 'Repeated catalog request' }
""")

    def test_artwork_aliases_stay_inside_trusted_catalog_folder(self):
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-artwork.ps1'))+r"""
$url='https://raw.githubusercontent.com/libretro-thumbnails/Example/master/Named_Boxarts/A.png'
$bytes=[Text.Encoding]::UTF8.GetBytes('Real Game (USA).png')
$expected=$url.Substring(0,$url.LastIndexOf('/')+1)+[Uri]::EscapeDataString('Real Game (USA).png')
if ((Resolve-GloamArtworkAlias $url $bytes 0) -cne $expected) { throw 'Known image alias rejected' }
foreach ($bad in @('../outside.png','https://example.invalid/x.png',"bad`nname.png")) {
    if (Resolve-GloamArtworkAlias $url ([Text.Encoding]::UTF8.GetBytes($bad)) 0) { throw 'Alias escaped its image folder' }
}
if (Resolve-GloamArtworkAlias $url $bytes 4) { throw 'Alias loop limit bypassed' }
if (Resolve-GloamArtworkAlias 'https://example.invalid/image.png' $bytes 0) { throw 'Untrusted alias accepted' }
""")

    def test_arcade_cover_identification_uses_neods_header_set_name(self):
        folder=self.sd/'roms/Neo Geo';folder.mkdir(parents=True)
        header=bytearray(44)
        struct.pack_into('<I',header,0,0x7e0116e0)
        header[28:35]=b'fixture'
        rom=folder/'Renamed.neo';rom.write_bytes(header)
        dat=self.root/'arcade.dat'
        dat.write_text('game ( name "Authored Neo Test (set 1)" rom ( name fixture.zip size 8 crc 12345678 ) )')
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-artwork.ps1'))+'; . '+literal(win(self.installer/'gloam-setup-identification.ps1'))+'; $dat='+literal(win(dat))+r"""
$cache=Join-Path $root 'metadata'
Import-GloamDat $cache 'SNK - Neo Geo' $dat | Out-Null
$matches=@(Find-GloamDatNames $root 'roms/Neo Geo/Renamed.neo' 'SNK - Neo Geo' $cache)
if ($matches.Count -ne 1 -or $matches[0].Name -ne 'Authored Neo Test (set 1)' -or $matches[0].Method -notlike '*not a checksum*') { throw 'NeoDS set metadata missing/mislabeled' }
""")
        self.assertEqual(rom.read_bytes(),header)

    def test_atari_cover_repository_uses_upstream_main_branch(self):
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-artwork.ps1'))+'; . '+literal(win(self.installer/'gloam-setup-identification.ps1'))+r"""
function Get-GloamCoverCatalog { New-GloamCoverCatalogIndex @('Authored Test') }
function Get-GloamArtworkDownload($Url) {
    if ($Url -cne 'https://raw.githubusercontent.com/libretro-thumbnails/Atari_-_8-bit/main/Named_Boxarts/Authored%20Test.png') { throw ('Wrong repository: '+$Url) }
    return ,([byte[]](1,2,3))
}
$match=Get-GloamIdentifiedCover $root 'roms/Atari/8-bit/Authored Test.atr' 'Automatic by folder' 'Authored Test' 'US' $false (Join-Path $root 'metadata')
if ($match.Bytes.Length -ne 3) { throw 'No artwork returned' }
$chosen=Get-GloamIdentifiedCover $root 'roms/Atari/8-bit/Authored Test.atr' 'Automatic by folder' 'Authored Test' 'US' $false (Join-Path $root 'metadata') '' 'Authored Test'
if ($chosen.Bytes.Length -ne 3 -or $chosen.Identification -notlike 'User-selected*') { throw 'Manual artwork choice used the wrong source' }
""")

    def test_same_named_covers_do_not_cross_known_release_years(self):
        self.run_ps('. '+literal(win(self.installer/'gloam-setup-artwork.ps1'))+'; . '+literal(win(self.installer/'gloam-setup-identification.ps1'))+r"""
$catalog=New-GloamCoverCatalogIndex @('Example (1984)(Publisher A)','Example (1990)(Publisher B)')
if ((Find-GloamCatalogCoverNames $catalog 'Example (1990)(Publisher B)[a]') -cne 'Example (1990)(Publisher B)') { throw 'Wrong release year chosen' }
if (@(Find-GloamCatalogCoverNames $catalog 'Example (1987)(Unknown)').Count) { throw 'Known mismatching year accepted' }
$refused=$false
try { Find-GloamCatalogCoverNames $catalog 'Example'|Out-Null }catch{$refused=$_.Exception.Data.Contains('Choices')}
if (-not $refused) { throw 'Different-year games were guessed' }
""")
