#!/usr/bin/env python3
"""Download optional Gloam applications directly from upstream onto an SD card."""

import argparse
import hashlib
from http.client import HTTPException
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
import zlib

MAX_DOWNLOAD = 64 * 1024 * 1024
CATALOG_URL = "https://raw.githubusercontent.com/nextcode4u/gloam-shell-ndx/main/config/addon-dependencies.json"


READER_FONTS = frozenset("data/dslibris/font/" + name for name in (
    "LiberationSerif-Regular.ttf", "LiberationSerif-Bold.ttf", "LiberationSerif-Italic.ttf",
    "LiberationSerif-BoldItalic.ttf", "LiberationSans-Regular.ttf"))


PROFILE_OWNERS = {
    "_nds/dsi-frontend/plugins/" + name: app
    for app, names in {
        # The reader also installs the scoped Genesis profile for shared .md.
        "dslibris": ("dslibris-books.ini", "dslibris-documents.ini", "picodrivetwl.ini"),
        "colecods": ("colecods-adam-disks.ini", "colecods-msx-disks.ini"),
        "dracods": ("dracods-coco-disks.ini",),
        "ds994a": ("ds994a-manual-disks.ini",),
        "sugards": ("sugards-cpc-disks.ini",),
    }.items() for name in names
}
ADDON_PROFILES = frozenset(PROFILE_OWNERS)


def runtime_path_allowed(name):
    application = name.startswith("_nds/dsi-frontend/plugins/apps/") and name.endswith((".nds", ".srl", ".ini"))
    config = re.fullmatch(r"_gba/configs/[A-Z0-9]{6}\.json", name)
    return bool(application or config or name in READER_FONTS or name in ADDON_PROFILES
                or name in {"roms/ScummVM/scummvm.nds", "roms/bios/gbc_bios.bin"})


def reviewed_apps(catalog):
    """Convert reviewed build recipes to portable runtime-only instructions."""
    if catalog["format"] != 1:
        raise ValueError("Unsupported update catalog")
    if "updates" in catalog:
        return catalog["updates"]
    result = []
    for app in catalog["applications"]:
        package = app.get("package", {})
        files = package.get("files", [])
        if not files or any(f["format"] not in {"raw", "zip", "tar.gz"} for f in files):
            continue
        # Older installers still update the binaries. They ignore the new
        # association field because they do not recognize these profile paths.
        profiles = (*package.get("defaults", ()), *package.get("association_defaults", ()))
        defaults = [{"format": "inline", "content": f["content"], "sha256": f["sha256"],
                     "destination": f["destination"]} for f in profiles]
        item = {"id": app["id"], "version": app["version"], "repository": app["repository"],
                "terms": app["license"], "noncommercial": app["redistribution"] == "noncommercial"
                or app.get("download_noncommercial", False), "files": [*files, *defaults]}
        item["bios"] = app.get("bios", "")
        item["bios_mode"] = app.get("bios_mode", "unknown")
        item["content_guidance"] = app.get("content_guidance", "")
        item["support_requirements"] = app.get("support_requirements", [])
        if app.get("compatibility_notes"):
            item["notes"] = app["compatibility_notes"]
        if app.get("experimental"):
            item.update(experimental=True, notes=app.get("compatibility_notes", "Experimental build"))
        if "game_configs" in package:
            item["game_configs"] = package["game_configs"]
        if app["id"] in {"snemulds", "snemulds-coprocessors", "snemulds-shim"}:
            item["requires"] = ["snemulds", "snemulds-shim"]
        release = app.get("release") or ""
        if "/releases/tag/" in release:
            item["release_tag"] = release.split("/releases/tag/", 1)[1]
        result.append(item)
    return result


def read_remote_json(url):
    if not url.startswith("https://"):
        raise ValueError("Update catalogs require HTTPS")
    request = urllib.request.Request(url, headers={"User-Agent": "Gloam-addon-installer"})
    with urllib.request.urlopen(request, timeout=30) as response:
        data = response.read(2 * 1024 * 1024 + 1)
    if len(data) > 2 * 1024 * 1024:
        raise ValueError("Oversized update response")
    return json.loads(data)


def update_manifest(manifest, catalog=None, offline=False):
    if catalog is not None:
        apps = reviewed_apps(json.loads(Path(catalog).read_text(encoding="utf-8")))
    elif offline:
        apps = manifest.get("updates", manifest["applications"])
    else:
        try:
            remote = read_remote_json(manifest.get("catalog_url", CATALOG_URL))
            apps = reviewed_apps(remote)
            if remote.get("reviewed", "") < manifest.get("reviewed", ""):
                print("Remote catalog is older than this package; keeping packaged reviewed pins.")
                apps = manifest.get("updates", manifest["applications"])
        except (OSError, HTTPException, json.JSONDecodeError) as error:
            print(f"Remote catalog unavailable ({error}); using packaged reviewed pins.")
            apps = manifest.get("updates", manifest["applications"])
    return {"format": 1, "applications": apps, "manual": manifest.get("manual", [])}


def select_apps(manifest, only, noncommercial):
    apps = {a["id"]: a for a in manifest["applications"]}
    if len(apps) != len(manifest["applications"]):
        raise ValueError("Duplicate application ID")
    wanted = list(dict.fromkeys(only)) if only else list(apps)
    selected = []
    for name in wanted:
        if name not in apps:
            raise ValueError(f"No pinned download for: {name}; use --list for manual entries")
        app = apps[name]
        if app.get("experimental") and not only:
            continue
        if app.get("noncommercial") and not noncommercial:
            if only:
                raise ValueError(f"{name} requires --noncommercial")
            continue
        selected.append(app)
        for required in app.get("requires", []):
            if required not in apps:
                raise ValueError(f"Missing paired application: {required}")
            if required not in wanted:
                wanted.append(required)
    return selected


def file_digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def support_present(path, expected_size=None):
    try:
        info = path.stat()
    except (FileNotFoundError, NotADirectoryError):
        return False
    return (stat.S_ISREG(info.st_mode) and info.st_size > 0
            and (not expected_size or info.st_size == expected_size))


def check_updates(manifest, target, only=None, noncommercial=False, upstream=False):
    root = Path(target).resolve(strict=True)
    if not root.is_dir():
        raise ValueError("Target must be an existing SD root or staging directory")
    for app in select_apps(manifest, only, noncommercial):
        all_files = application_files(app)
        files = [f for f in all_files if f["destination"].endswith((".nds", ".srl"))]
        paths = [destination(root, f["destination"]) for f in files]
        status = "not installed"
        if any(p.is_file() for p in paths):
            current = all(p.is_file() and file_digest(p) == f["sha256"]
                          for p, f in zip(paths, files))
            status = "up to date" if current else "differs from reviewed executable"
        support = [f for f in all_files if not f["destination"].endswith((".nds", ".srl"))]
        if status == "up to date" and any(not support_present(destination(root, f["destination"])) for f in support):
            status = "missing support files"
        print(f"{app['id']}: {status}; reviewed {app['version']}")
        if upstream and app.get("release_tag"):
            repository = app["repository"].removeprefix("https://github.com/").removesuffix(".git")
            if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", repository):
                raise ValueError("Invalid upstream repository")
            try:
                release = read_remote_json(f"https://api.github.com/repos/{repository}/releases/latest")
                if release["tag_name"] != app["release_tag"]:
                    print(f"  Other upstream release: {release['tag_name']} (not selected; review required).")
            except (OSError, HTTPException, ValueError, KeyError, TypeError) as error:
                print(f"  Upstream check unavailable: {error}")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def sd_path(root, name, ignore_case=False):
    """Resolve an SD-relative path without following a host filesystem link."""
    parts = PurePosixPath(name).parts
    if (not name or name.startswith("/") or "\\" in name or ":" in name
            or any(p in {"", ".", ".."} for p in name.split("/"))):
        raise ValueError(f"Unsafe destination: {name}")
    path = root
    for part in parts:
        candidate = path / part
        if ignore_case and not candidate.exists() and path.is_dir():
            matches = [entry for entry in path.iterdir() if entry.name.casefold() == part.casefold()]
            if len(matches) > 1:
                raise ValueError(f"Ambiguous SD filename: {name}")
            if matches:
                candidate = matches[0]
        path = candidate
        if path.is_symlink():
            raise ValueError(f"Destination contains a symlink: {path}")
    return path


def destination(root, name):
    if not runtime_path_allowed(name):
        raise ValueError(f"Destination outside add-on folders: {name}")
    return sd_path(root, name)


def check_support(manifest, target, only=None):
    """Inspect installed apps without reading firmware contents or changing files."""
    root = Path(target).resolve(strict=True)
    if not root.is_dir():
        raise ValueError("Target must be an existing SD root or staging directory")
    names = only if only else [a["id"] for a in installed_apps(manifest["applications"], root)]
    if not names:
        print("No matching applications are installed.")
        return 0
    missing = 0
    for app in select_apps(manifest, names, noncommercial=True):
        print(f"{app['id']}: {app.get('bios') or 'No firmware metadata in this catalog.'}")
        for item in application_files(app):
            if not item["destination"].endswith((".nds", ".srl")):
                path = destination(root, item["destination"])
                if not support_present(path):
                    print("  MISSING support file: " + item["destination"])
                    missing += 1
        for requirement in app.get("support_requirements", []):
            alternatives = requirement["any_of"]
            if not alternatives or any(not paths for paths in alternatives):
                raise ValueError("Empty firmware requirement")
            found = None
            for paths in alternatives:
                valid = True
                for name in paths:
                    path = sd_path(root, name, ignore_case=True)
                    size = requirement.get("sizes", {}).get(PurePosixPath(name).name)
                    if not support_present(path, size):
                        valid = False
                        break
                if valid:
                    found = paths
                    break
            if found:
                print(f"  FOUND {requirement['label']}: " + ", ".join(found))
            else:
                scope = requirement.get("scope", "required")
                print(f"  MISSING ({scope}) {requirement['label']}: "
                      + " or ".join(" + ".join(paths) for paths in alternatives))
                if requirement.get("sizes"):
                    print("    Expected sizes: " + ", ".join(
                        f"{name}={size} bytes" for name, size in requirement["sizes"].items()))
                missing += 1
        print("  Presence/size checks do not establish firmware authenticity or game compatibility.")
    return missing


def application_files(app):
    files = list(app["files"])
    configs = app.get("game_configs")
    if configs:
        files.extend({"download": configs["download"], "format": "zip", "member": name,
                      "destination": name, "sha256": checksum}
                     for name, checksum in configs["files"].items())
    return files


def write_atomic(path, data):
    """Publish a complete file, leaving the previous version intact on failure."""
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as output:
            temporary = Path(output.name)
            output.write(data)
            output.flush()
            os.fsync(output.fileno())
        os.replace(temporary, path)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def cached_download(path):
    """Bound cache reads too, including a file that grows after its size check."""
    if path.stat().st_size > MAX_DOWNLOAD:
        return None
    with path.open("rb") as stream:
        data = stream.read(MAX_DOWNLOAD + 1)
    return data if len(data) <= MAX_DOWNLOAD else None


def fetch(item, cache, offline):
    name = item["asset"]
    if not re.fullmatch(r"[A-Za-z0-9_.-]+", name) or name in {".", ".."}:
        raise ValueError("Unsafe cache filename")
    if not re.fullmatch(r"[0-9a-f]{64}", item["sha256"]):
        raise ValueError("Invalid download hash")
    if not item["url"].startswith("https://"):
        raise ValueError("Downloads require HTTPS")
    path = cache / (item["sha256"] + "-" + name)
    legacy = cache / name
    if not path.exists() and legacy.exists():
        if legacy.is_symlink():
            raise ValueError("Download cache entry is a symlink")
        cached = cached_download(legacy)
        if cached is not None and digest(cached) == item["sha256"]:
            return cached
        elif offline:
            raise ValueError(f"Download cache hash mismatch: {name}")
    if path.is_symlink():
        raise ValueError("Download cache entry is a symlink")
    if path.exists():
        data = cached_download(path)
        if data is not None and digest(data) == item["sha256"]:
            return data
        if offline:
            raise ValueError(f"Download cache hash mismatch: {name}")
        print(f"Replacing incomplete or corrupt cache: {name}")
    elif offline:
        raise ValueError(f"Offline cache missing: {name}")
    print(f"Downloading {item['asset']}...")
    request = urllib.request.Request(item["url"], headers={"User-Agent": "Gloam-addon-installer"})
    with urllib.request.urlopen(request, timeout=60) as response:
        data = response.read(MAX_DOWNLOAD + 1)
    if len(data) > MAX_DOWNLOAD or digest(data) != item["sha256"]:
        raise ValueError(f"Download size/hash mismatch: {name}")
    cache.mkdir(parents=True, exist_ok=True)
    write_atomic(path, data)
    return data


class PartialInstallError(ValueError):
    """Some apps failed after the installer attempted the rest of the selection."""

    def __init__(self, failed):
        self.failed = failed
        super().__init__("; ".join(f"{name}: {reason}" for name, reason in failed.items()))


def stage(manifest, target, cache, only=None, noncommercial=False, overwrite=False,
          offline=False, dry_run=False, update=False):
    if manifest["format"] != 1:
        raise ValueError("Unsupported download manifest")
    target = Path(target).resolve(strict=True)
    if not target.is_dir():
        raise ValueError("Target must be an existing SD root or staging directory")
    selected = select_apps(manifest, only, noncommercial)
    if update and not only:
        installed = {app["id"] for app in selected if any(
            destination(target, f["destination"]).is_file() for f in app["files"]
            if f["destination"].endswith((".nds", ".srl")))}
        selected = select_apps(manifest, list(installed), noncommercial) if installed else []
    planned, seen = [], set()
    for app in selected:
        if app.get("experimental"):
            print(f"Experimental {app['id']}: {app.get('notes', 'Experimental build')}")
        elif app.get("notes"):
            print(f"Note {app['id']}: {app['notes']}")
        for item in application_files(app):
            path = destination(target, item["destination"])
            key = item["destination"].casefold()
            if key in seen:
                raise ValueError("Applications have overlapping destinations")
            seen.add(key)
            planned.append((app["id"], item, path))
    installed = skipped = 0
    last_download = None
    archive = None
    failed, changed = {}, set()
    for name, item, path in planned:
        if name in failed:
            continue
        try:
            replace = overwrite or (update and path.suffix.lower() in {".nds", ".srl"})
            exists = path.exists()
            if exists and not path.is_file():
                raise ValueError("A folder occupies the file destination")
            if exists and update and replace and file_digest(path) == item["sha256"]:
                skipped += 1
                continue
            if exists and not replace:
                print(f"Keep existing: {item['destination']}")
                skipped += 1
                continue
            if dry_run:
                print(f"Would install {name}: {item['destination']}")
                continue
            inline = item["format"] == "inline"
            if inline:
                if (PROFILE_OWNERS.get(item["destination"]) != name
                        or len(item["content"].encode("utf-8")) > 4096):
                    raise ValueError("Unsupported inline add-on default")
                data = item["content"].encode("utf-8")
            else:
                download = item["download"]
                # Each archive supplies adjacent files (hundreds for GBARunner3).
                # Release its memory when switching downloads.
                if download != last_download:
                    if archive is not None:
                        archive.close()
                        archive = None
                    last_download = None
                    payload = fetch(download, Path(cache), offline)
                    last_download = download
                data = payload
            if item["format"] == "zip":
                if archive is None:
                    archive = zipfile.ZipFile(io.BytesIO(data))
                    if len(archive.NameToInfo) != len(archive.infolist()):
                        archive.close()
                        archive = None
                        raise ValueError("Duplicate archive member")
                member = archive.NameToInfo.get(item["member"])
                if (member is None or member.is_dir() or member.file_size > MAX_DOWNLOAD
                        or stat.S_ISLNK(member.external_attr >> 16) or member.flag_bits & 1):
                    raise ValueError("Missing, encrypted, non-regular or oversized archive member")
                data = archive.read(member)
            elif item["format"] == "tar.gz":
                found, total = [], 0
                with tarfile.open(fileobj=io.BytesIO(data), mode="r|gz") as tar:
                    for member in tar:
                        total += member.size
                        if total > 256 * 1024 * 1024:
                            raise ValueError("Oversized tar archive")
                        if member.name == item["member"]:
                            if not member.isfile() or member.size > MAX_DOWNLOAD:
                                raise ValueError("Non-regular or oversized archive member")
                            found.append(tar.extractfile(member).read())
                if len(found) != 1:
                    raise ValueError("Missing or duplicate archive member")
                data = found[0]
            elif item["format"] not in {"raw", "inline"}:
                raise ValueError("Unsupported download format")
            if digest(data) != item["sha256"]:
                raise ValueError(f"Member hash mismatch: {item['destination']}")
            if item["destination"].endswith(".json") and not isinstance(json.loads(data), dict):
                raise ValueError("Game config must be a JSON object")
            destination(target, item["destination"])
            if update and path.is_file():
                previous = cached_download(path)
                if previous is None:
                    raise ValueError("Existing file exceeds the backup size limit")
                previous_hash = digest(previous)
                backup = Path(cache) / "previous-files" / previous_hash / path.name
                backup.parent.mkdir(parents=True, exist_ok=True)
                if not backup.exists() or file_digest(backup) != previous_hash:
                    write_atomic(backup, previous)
            path.parent.mkdir(parents=True, exist_ok=True)
            temporary = None
            try:
                with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as output:
                    temporary = Path(output.name)
                    output.write(data)
                if path.exists() and not replace:
                    skipped += 1
                    continue
                os.replace(temporary, path)
                installed += 1
                changed.add(name)
            finally:
                if temporary is not None:
                    temporary.unlink(missing_ok=True)
        except (OSError, ValueError, KeyError, EOFError, NotImplementedError, HTTPException, zipfile.BadZipFile, tarfile.TarError, zlib.error) as error:
            failed[name] = f"{item['destination']}: {error}"
            print(f"FAILED {name}: {failed[name]}; continuing with other apps.")
    if archive is not None:
        archive.close()
    # A paired launcher/core is incomplete if either member failed, even when
    # this app's own files were written successfully. Keep those files for retry.
    while True:
        dependent = {app["id"]: "Required app failed: " + required
                     for app in selected if app["id"] not in failed
                     for required in app.get("requires", []) if required in failed}
        if not dependent:
            break
        failed.update(dependent)
    for app in selected:
        name = app["id"]
        status = ("FAILED: " + failed[name] if name in failed else
                  "previewed" if dry_run else "installed/updated" if name in changed else "preserved/current")
        print(f"{name}: {status}")
    print(f"Installed {installed} files; preserved {skipped} existing files.")
    if failed:
        raise PartialInstallError(failed)
    return installed, skipped


def removable_drives():
    """Suggest ready removable Windows drives; other targets can be entered."""
    if os.name != "nt":
        return []
    import ctypes
    drive_type = ctypes.windll.kernel32.GetDriveTypeW
    drive_type.argtypes = [ctypes.c_wchar_p]
    drive_type.restype = ctypes.c_uint
    drives = []
    for letter in "ABCDEFGHIJKLMNOPQRSTUVWXYZ":
        path = Path(letter + ":/")
        if drive_type(path.anchor) == 2 and path.is_dir():
            try:
                label = f"{shutil.disk_usage(path).free / 1024**3:.1f} GB free"
            except OSError:
                label = "removable drive"
            drives.append((path, label))
    return drives


def choose_target():
    drives = removable_drives()
    print("\nChoose the SD card root or an existing staging folder.")
    for number, (path, label) in enumerate(drives, 1):
        print(f"  {number}. {path} ({label})")
    while True:
        answer = input("Drive number or folder path (blank to go back): ").strip().strip('"')
        if not answer:
            return None
        if answer.isdigit():
            if not 1 <= int(answer) <= len(drives):
                print("Choose a listed drive number or enter a folder path.")
                continue
            path = drives[int(answer) - 1][0]
        else:
            if os.name == "nt" and re.fullmatch(r"[A-Za-z]:", answer):
                answer += "/"
            path = Path(answer).expanduser()
        try:
            path = path.resolve(strict=True)
            if path.is_dir():
                return path
        except OSError:
            pass
        print("That folder is unavailable. Choose an existing SD root or staging folder.")


def installed_apps(apps, target):
    return [app for app in apps if any(
        destination(target, item["destination"]).is_file() for item in app["files"]
        if item["destination"].endswith((".nds", ".srl")))]


def show_applications(apps, target=None):
    installed = {a["id"] for a in installed_apps(apps, target)} if target else set()
    for number, app in enumerate(apps, 1):
        labels = []
        if app["id"] in installed:
            labels.append("installed")
        if app.get("noncommercial"):
            labels.append("noncommercial")
        if app.get("experimental"):
            labels.append("experimental")
        suffix = " [" + ", ".join(labels) + "]" if labels else ""
        print(f"  {number:2}. {app['id']}  {app['version']}{suffix}")


def parse_selection(answer, apps):
    if answer.strip().lower() == "all":
        return [a["id"] for a in apps if not a.get("noncommercial") and not a.get("experimental")]
    names = {a["id"].casefold(): a["id"] for a in apps}
    selected = []
    for token in re.findall(r"[^,\s]+", answer):
        if token.isdigit() and 1 <= int(token) <= len(apps):
            token = apps[int(token) - 1]["id"]
        token = names.get(token.casefold())
        if token is None:
            raise ValueError("Choose listed numbers or application IDs, separated by spaces or commas.")
        if token not in selected:
            selected.append(token)
    if not selected:
        raise ValueError("Choose at least one application.")
    return selected


def choose_applications(apps, target):
    show_applications(apps, target)
    print("Enter numbers or IDs. 'all' selects standard apps, excluding noncommercial/experimental entries.")
    while True:
        answer = input("Applications (blank or 0 to go back): ").strip()
        if answer in {"", "0"}:
            return None
        try:
            return parse_selection(answer, apps)
        except ValueError as error:
            print(error)


def interactive_menu(manifest, args):
    """Collect choices, then use the same checked install/update paths as the CLI."""
    if manifest["format"] != 1:
        raise ValueError("Unsupported download manifest")
    target = args.target.expanduser().resolve(strict=True) if args.target else None
    while True:
        print("\nGloam Add-on Installer\n======================")
        print(f"Target: {target or 'not selected'}")
        print("1. Install applications\n2. Check installed apps for updates\n3. Update installed apps")
        print("4. Choose SD card or staging folder\n5. Show applications\n6. Check BIOS and support requirements\n0. Exit")
        action = input("Choose: ").strip()
        if action == "0":
            return
        if action == "4":
            target = choose_target() or target
            continue
        if action == "5":
            show_applications(sorted(manifest.get("updates", manifest["applications"]), key=lambda a: a["id"]), target)
            input("Press Enter to return to the menu...")
            continue
        if action not in {"1", "2", "3", "6"}:
            print("Choose a menu number.")
            continue
        if target is None:
            target = choose_target()
            if target is None:
                continue
        try:
            print("Reading reviewed application versions...")
            current = update_manifest(manifest, args.catalog, args.offline)
            apps = sorted(current["applications"], key=lambda a: a["id"])
            if action in {"2", "3", "6"}:
                apps = installed_apps(apps, target)
            if not apps:
                print("No matching applications are installed." if action != "1" else "No downloads are available.")
            elif action == "6":
                check_support(current, target, [a["id"] for a in apps])
            elif action == "2":
                check_updates(current, target, [a["id"] for a in apps], noncommercial=True,
                              upstream=getattr(args, "upstream", False) and not args.offline)
            else:
                names = choose_applications(apps, target)
                if names:
                    selected = select_apps(current, names, noncommercial=True)
                    print(f"\nTarget: {target}")
                    for app in selected:
                        print(f"  {app['id']} {app['version']}: {app['terms']}")
                        if app.get("experimental"):
                            print("  Experimental: " + app.get("notes", "Experimental build"))
                    allowed = args.noncommercial
                    if any(a.get("noncommercial") for a in selected) and not allowed:
                        allowed = input("Use selected noncommercial apps within their stated terms? [y/N]: ").strip().lower() in {"y", "yes"}
                        if not allowed:
                            print("Cancelled.")
                            input("Press Enter to return to the menu...")
                            continue
                    operation = "Update" if action == "3" else "Install"
                    if input(f"{operation} these applications? [y/N]: ").strip().lower() in {"y", "yes"}:
                        stage(current, target, args.cache, [a["id"] for a in selected], allowed,
                              args.overwrite, args.offline, args.dry_run, action == "3")
                    else:
                        print("Cancelled.")
        except PartialInstallError as error:
            print(f"Completed with failures; retry these apps: {error}")
        except (OSError, ValueError, KeyError, zipfile.BadZipFile, tarfile.TarError) as error:
            print(f"Operation stopped: {error}")
        input("Press Enter to return to the menu...")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--interactive", action="store_true", help="Open the interactive installer menu")
    parser.add_argument("--target", type=Path, help="Existing SD root or staging directory")
    parser.add_argument("--manifest", type=Path, default=Path(__file__).with_name("downloads.json"))
    parser.add_argument("--cache", type=Path, default=Path.home() / ".gloam-addons-cache")
    parser.add_argument("--only", nargs="+")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--noncommercial", action="store_true")
    parser.add_argument("--overwrite", action="store_true")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--check-updates", action="store_true", help="Compare installed apps with current reviewed pins")
    parser.add_argument("--check-support", action="store_true", help="Report missing BIOS and application support files")
    parser.add_argument("--update", action="store_true", help="Stage reviewed updates, backing up replaced files")
    parser.add_argument("--catalog", type=Path, help="Use a local reviewed catalog instead of refreshing online")
    parser.add_argument("--upstream", action="store_true", help="Also report other upstream release tags; never auto-install them")
    args = parser.parse_args()
    menu_mode = args.interactive or len(sys.argv) == 1
    try:
        manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
        if menu_mode:
            interactive_menu(manifest, args)
            return
        if args.list:
            for app in manifest["applications"]:
                suffix = "; needs --noncommercial" if app.get("noncommercial") else ""
                if app.get("experimental"):
                    suffix += f"; experimental, select with --only {app['id']}"
                print(f"{app['id']}: {app['version']}{suffix}; {app['terms']}")
            for app in manifest.get("manual", []):
                print(f"{app['id']}: manual setup; {app['reason']}; {app['url']}")
            return
        if args.target is None:
            parser.error("--target is required unless using --list")
        if sum((args.check_updates, args.check_support, args.update)) > 1:
            parser.error("choose one of --check-updates, --check-support or --update")
        if args.upstream and (not args.check_updates or args.offline):
            parser.error("--upstream requires --check-updates and online access")
        install_ids = {app["id"] for app in manifest["applications"]}
        manifest = update_manifest(manifest, args.catalog, args.offline)
        if not (args.check_updates or args.check_support or args.update or args.only):
            # Refresh versions without expanding the packaged default selection.
            manifest["applications"] = [app for app in manifest["applications"]
                                        if app["id"] in install_ids]
        if args.check_support:
            check_support(manifest, args.target, args.only)
            return
        if args.check_updates:
            check_updates(manifest, args.target, args.only, args.noncommercial, args.upstream)
            return
        stage(manifest, args.target, args.cache, args.only, args.noncommercial,
              args.overwrite, args.offline, args.dry_run, args.update)
    except PartialInstallError as error:
        parser.exit(2, f"Completed with failures; retry these apps: {error}\n")
    except (EOFError, KeyboardInterrupt):
        print("\nInstaller closed.")
    except (OSError, ValueError, KeyError, zipfile.BadZipFile, tarfile.TarError) as error:
        if menu_mode:
            print(f"Installation stopped: {error}")
            try:
                input("Press Enter to close...")
            except (EOFError, KeyboardInterrupt):
                pass
            raise SystemExit(1)
        parser.exit(1, f"Installation stopped: {error}\n")


if __name__ == "__main__":
    main()
