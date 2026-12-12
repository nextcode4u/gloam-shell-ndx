#!/usr/bin/env python3
"""Verify a complete release set before uploading or distributing its files."""
import argparse
import hashlib
from pathlib import Path, PurePosixPath
import re
import stat
import zipfile

BASE_FILES = {'BOOT.NDS', 'sd.zip', 'source.zip', 'licenses.zip'}


def checksum(stream):
    value = hashlib.sha256()
    for block in iter(lambda: stream.read(1024 * 1024), b''):
        value.update(block)
    return value.hexdigest()


def checked_archive(path):
    archive = zipfile.ZipFile(path)
    try:
        names = set()
        for item in archive.infolist():
            name = item.filename
            plain = name[:-1] if item.is_dir() else name
            normalized = PurePosixPath(plain)
            key = plain.casefold()
            if (not plain or plain == '.' or normalized.as_posix() != plain
                    or normalized.is_absolute() or '..' in normalized.parts
                    or '\\' in plain or ':' in plain or key in names
                    or plain != item.orig_filename.removesuffix('/' if item.is_dir() else '')
                    or stat.S_ISLNK(item.external_attr >> 16)):
                raise ValueError('Unsafe or duplicate archive member: ' + name)
            names.add(key)
        failed = archive.testzip()
        if failed:
            raise ValueError('Archive CRC mismatch: ' + failed)
    except Exception:
        archive.close()
        raise
    return archive


def verify(directory, addons=False):
    directory = Path(directory)
    expected = BASE_FILES | ({'addons.zip'} if addons else set())
    hashes = {}
    for line in (directory / 'SHA256SUMS').read_text().splitlines():
        match = re.fullmatch(r'([0-9a-f]{64})  ([A-Za-z0-9_.-]+)', line)
        if not match or match[2] not in expected or match[2] in hashes:
            raise ValueError('Invalid or unexpected checksum entry')
        hashes[match[2]] = match[1]
    if hashes.keys() != expected:
        raise ValueError('Incomplete release: binaries, source and licenses must accompany each other')
    for name, digest in hashes.items():
        with (directory / name).open('rb') as source:
            if checksum(source) != digest:
                raise ValueError('Release checksum mismatch: ' + name)
    if (directory / 'BOOT.NDS').stat().st_size < 512:
        raise ValueError('Truncated frontend binary')
    with checked_archive(directory / 'sd.zip') as sd:
        with sd.open('BOOT.NDS') as source:
            if checksum(source) != hashes['BOOT.NDS']:
                raise ValueError('Standalone and SD frontend binaries differ')
        required = {'_nds/dsi-frontend/install/gloam-forwarder.dsi',
                    '_nds/dsi-frontend/install/gloam-forwarder.tmd',
                    '_nds/nds-bootstrap-release.nds',
                    '_nds/dsi-frontend/loaders/slot1launch.nds'}
        available = {entry.filename for entry in sd.infolist()
                     if not entry.is_dir() and entry.file_size > 0}
        if not required <= available:
            raise ValueError('SD package is missing required launch/install files or a file is empty')
        if ('_nds/dsi-frontend/state.ini' in sd.namelist()
                or any(name.startswith(('docs/', 'licenses/')) for name in sd.namelist())):
            raise ValueError('SD package contains personal state or repository documentation')
    with checked_archive(directory / 'source.zip') as source:
        if not {'LICENSE', 'package-manifest.json', 'config/package-inputs.json'} <= set(source.namelist()):
            raise ValueError('Source package is incomplete')
        for dependency in ['nds-bootstrap', 'slot1launcher']:
            if not any(entry.filename.startswith('dependencies/' + dependency + '/')
                       and not entry.is_dir() and entry.file_size > 0 for entry in source.infolist()):
                raise ValueError('Missing dependency source: ' + dependency)
    with checked_archive(directory / 'licenses.zip') as notices:
        if not {'LICENSE', 'CREDITS.md', 'THIRD_PARTY.md'} <= set(notices.namelist()):
            raise ValueError('Missing release license/attribution')
    if addons:
        with checked_archive(directory / 'addons.zip') as archive:
            required = {'addon-installer/Start Add-on Installer.cmd',
                        'addon-installer/download-addons.py', 'addon-installer/download-addons.ps1',
                        'addon-installer/downloads.json'}
            if not required <= set(archive.namelist()):
                raise ValueError('Add-on installer is incomplete')
            if 'addon-installer/gloam-setup.ps1' in archive.namelist():
                gui = {'addon-installer/gloam-setup.xaml', 'addon-installer/gloam-setup-core.ps1',
                       'addon-installer/gloam-setup-worker.ps1', 'addon-installer/Start Gloam Setup.cmd'}
                if not gui <= set(archive.namelist()):
                    raise ValueError('Graphical setup tool is incomplete')
                settings = {'addon-installer/gloam-setup-settings.ps1',
                            'addon-installer/gloam-setup-settings-ui.ps1',
                            'addon-installer/gloam-setup-configuration.ps1'}
                if settings & set(archive.namelist()) and not settings <= set(archive.namelist()):
                    raise ValueError('Graphical settings/backup modules are incomplete')
                health = 'addon-installer/gloam-setup-health.ps1'
                settings_file = 'addon-installer/gloam-setup-settings.ps1'
                if settings_file in archive.namelist() and b'gloam-setup-health.ps1' in archive.read(settings_file) and health not in archive.namelist():
                    raise ValueError('Graphical setup health module is missing')
                artwork = {'addon-installer/gloam-setup-artwork.ps1', 'addon-installer/gloam-setup-artwork-ui.ps1'}
                uses_artwork = b'gloam-setup-artwork.ps1' in archive.read('addon-installer/gloam-setup.ps1')
                if (uses_artwork or artwork & set(archive.namelist())) and not artwork <= set(archive.namelist()):
                    raise ValueError('Graphical artwork modules are incomplete')
                identification = {'addon-installer/gloam-setup-identification.ps1', 'addon-installer/gloam-dat.cs'}
                uses_identification = b'gloam-setup-identification.ps1' in archive.read('addon-installer/gloam-setup.ps1')
                if uses_identification and not identification <= set(archive.namelist()):
                    raise ValueError('DAT identification modules are incomplete')
                themes = {'addon-installer/gloam-setup-themes.ps1', 'addon-installer/gloam-setup-themes-ui.ps1'}
                if b'gloam-setup-themes.ps1' in archive.read('addon-installer/gloam-setup.ps1') and not themes <= set(archive.namelist()):
                    raise ValueError('Graphical theme directory modules are incomplete')
                organizer = {'addon-installer/gloam-setup-organizer.ps1',
                             'addon-installer/gloam-setup-organizer-ui.ps1'}
                uses_organizer = b'gloam-setup-organizer.ps1' in archive.read('addon-installer/gloam-setup.ps1')
                if (uses_organizer or organizer & set(archive.namelist())) and not organizer <= set(archive.namelist()):
                    raise ValueError('Graphical ROM organizer modules are incomplete')
    print('Verified complete release set: ' + ', '.join(sorted(expected)))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--directory', type=Path, default=Path('dist'))
    parser.add_argument('--addons', action='store_true')
    args = parser.parse_args()
    try:
        verify(args.directory, args.addons)
    except (OSError, KeyError, ValueError, zipfile.BadZipFile) as error:
        raise SystemExit(str(error))
