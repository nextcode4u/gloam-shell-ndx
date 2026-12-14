#!/usr/bin/env python3
"""Build an SD package with pinned upstream backends and a combined source archive."""

import argparse
import json
import os
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
from pathlib import Path

if __package__:
    from .download_addons import cached_download, write_atomic
    from .package_development import json_bytes, package, relative_path, sha256, write_archive
else:
    from download_addons import cached_download, write_atomic
    from package_development import json_bytes, package, relative_path, sha256, write_archive

ROOT = Path(__file__).resolve().parents[1]
LOCK = "config/release-dependencies.json"
MAX_DOWNLOAD = 64 * 1024 * 1024


def git(directory: Path, *arguments: str) -> str:
    return subprocess.check_output(["git", "-C", str(directory), *arguments], text=True).strip()


def download(dependency: dict, cache: Path, offline: bool) -> Path:
    download_bytes(dependency, cache, offline)
    return cache / dependency["asset"]


def download_bytes(dependency: dict, cache: Path, offline: bool) -> bytes:
    """Verify cached or downloaded bytes before parsing any archive members."""
    cache.mkdir(parents=True, exist_ok=True)
    name = relative_path(dependency["asset"])
    if len(name.parts) != 1:
        raise ValueError("Expected a dependency filename")
    destination = cache / name
    if destination.is_symlink():
        raise ValueError(f"Dependency cache entry is a symlink: {destination}")
    expected = dependency["sha256"]
    if destination.exists():
        data = cached_download(destination)
        if data is not None and sha256(data) == expected:
            return data
        if offline:
            raise ValueError(f"Dependency cache hash mismatch: {destination}")
        print(f"Refreshing damaged dependency cache: {destination.name}")
    if offline:
        raise ValueError(f"Offline cache missing: {destination}")
    if not dependency["url"].startswith("https://"):
        raise ValueError("Release downloads require HTTPS")
    request = urllib.request.Request(dependency["url"], headers={"User-Agent": "Gloam-build"})
    with urllib.request.urlopen(request, timeout=60) as response:
        data = response.read(MAX_DOWNLOAD + 1)
    if len(data) > MAX_DOWNLOAD or sha256(data) != expected:
        raise ValueError(f"Downloaded dependency hash mismatch: {dependency['id']}")
    write_atomic(destination, data)
    return data


def release_files(archive: Path, dependency: dict) -> dict[str, bytes]:
    """Install only reviewed members, never extract an upstream ZIP to disk."""
    result = {}
    with zipfile.ZipFile(archive) as source:
        seen = set()
        for info in source.infolist():
            relative_path(info.filename.rstrip("/"))
            name = info.filename.casefold()
            if name in seen:
                raise ValueError("Duplicate dependency archive member")
            seen.add(name)
            if info.file_size > MAX_DOWNLOAD or (info.external_attr >> 28) == 0xA:
                raise ValueError("Oversized or symlink dependency archive member")
        destinations = set()
        for item in dependency["files"]:
            relative_path(item["member"])
            relative_path(item["destination"])
            if item["member"] not in source.NameToInfo:
                raise ValueError(f"Missing dependency member: {item['member']}")
            data = source.read(item["member"])
            if sha256(data) != item["sha256"]:
                raise ValueError(f"Installed member hash mismatch: {item['member']}")
            key = item["destination"].casefold()
            if key in destinations:
                raise ValueError("Duplicate installed destination")
            destinations.add(key)
            result[item["destination"]] = data
    return result


def source_checkout(dependency: dict, cache: Path, offline: bool) -> Path:
    """Keep exact, unmodified upstream source independent of private references."""
    destination = cache / dependency["id"]
    if not destination.exists():
        if offline:
            raise ValueError(f"Offline source checkout missing: {destination}")
        destination.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(
            ["git", "clone", "--depth", "1", "--branch", dependency["tag"],
             "--recurse-submodules", "--shallow-submodules", dependency["repository"],
             str(destination)], check=True,
        )
    if destination.is_symlink() or git(destination, "rev-parse", "HEAD") != dependency["commit"]:
        raise ValueError(f"Source revision mismatch: {destination}; use a fresh cache")
    if git(destination, "status", "--porcelain", "--untracked-files=all"):
        raise ValueError(f"Source checkout changed: {destination}; use a fresh cache")
    return destination


def core_asset(dependency: dict, cache: Path, offline: bool) -> Path:
    """Reuse a verified flat cache entry or isolate the newly selected bytes."""
    name = relative_path(dependency["asset"])
    if len(name.parts) != 1:
        raise ValueError("Expected a dependency filename")
    legacy = cache / name
    if legacy.is_file() and not legacy.is_symlink():
        data = cached_download(legacy)
        if data is not None and sha256(data) == dependency["sha256"]:
            return legacy
    return download(dependency, cache / dependency["sha256"], offline)


def core_source(dependency: dict, cache: Path, offline: bool) -> Path:
    """Keep previous source revisions available for offline release rebuilds."""
    legacy = cache / dependency["id"]
    if (legacy.is_dir() and not legacy.is_symlink() and (legacy / ".git").exists()
            and git(legacy, "rev-parse", "HEAD") == dependency["commit"]):
        return source_checkout(dependency, cache, offline)
    return source_checkout(dependency, cache / dependency["commit"], offline)


def export_source(directory: Path, prefix: str, modes: dict[str, int] | None = None) -> tuple[dict[str, bytes], dict[str, str]]:
    """Include every tracked file and initialized submodule at its recorded revision."""
    if modes is None:
        modes = {}
    files = {}
    revisions = {prefix: git(directory, "rev-parse", "HEAD")}
    records = subprocess.check_output(["git", "-C", str(directory), "ls-files", "--stage", "-z"])
    for record in records.decode().split("\0"):
        if not record:
            continue
        metadata, name = record.split("\t", 1)
        mode, commit, stage = metadata.split()
        relative_path(name)
        if stage != "0":
            raise ValueError("Unmerged dependency source")
        target = directory / name
        output = prefix + "/" + name
        if mode == "160000":
            if not target.is_dir() or git(target, "rev-parse", "HEAD") != commit:
                raise ValueError(f"Missing or changed source submodule: {target}")
            child_files, child_revisions = export_source(target, output, modes)
            files.update(child_files)
            revisions.update(child_revisions)
        elif mode in ("100644", "100755"):
            if target.is_symlink():
                raise ValueError(f"Unexpected source symlink: {target}")
            modes[output] = int(mode, 8)
            files[output] = target.read_bytes()
        else:
            raise ValueError(f"Unsupported source mode {mode}: {target}")
    return files, revisions


def archive_files(path: Path) -> tuple[dict[str, bytes], list[str]]:
    with zipfile.ZipFile(path) as source:
        return ({n: source.read(n) for n in source.namelist() if not n.endswith("/")},
                [n.rstrip("/") for n in source.namelist() if n.endswith("/")])


def release_notices(sd: dict[str, bytes], dependencies: list[dict]) -> dict[str, bytes]:
    """Keep the update-only download accompanied by the same release notices."""
    required = {"LICENSE", "CREDITS.md", "THIRD_PARTY.md"}
    if not required <= sd.keys():
        raise ValueError("Release is missing its license or attribution documents")
    notices = {
        name: data for name, data in sd.items()
        if name in required or name.startswith("docs/notices/")
        or (name.startswith("_nds/dsi-frontend/themes/")
            and Path(name).name.upper() in {"CREDITS.MD", "LICENSE.TXT", "COPYING", "MUSIC.MD", "MUSIC-LICENSE.TXT"})
        or name == "_nds/dsi-frontend/loaders/slot1launch.txt"
    }
    for name, data in notices.items():
        if not data.strip():
            raise ValueError(f"Empty release notice: {name}")
    for dependency in dependencies:
        prefix = f"docs/notices/third_party/{dependency['id']}/"
        if not any(name.startswith(prefix) and any(
            term in Path(name).name.lower() for term in ("license", "copying")
        ) for name in notices):
            raise ValueError(f"Missing dependency license: {dependency['id']}")
    return notices


def build_release(root: Path, offline: bool = False, *, addons: bool = False,
                  noncommercial: bool = False, only_addons: list[str] | None = None) -> None:
    lock = json.loads((root / LOCK).read_text())
    if lock["format"] != 1:
        raise ValueError("Unsupported dependency lock format")
    installed, sources, provenance = {}, {}, []
    source_modes = {}
    for dependency in lock["dependencies"]:
        print(f"Preparing {dependency['id']} {dependency['tag']}", flush=True)
        asset = core_asset(dependency, root / "build/release-cache", offline)
        members = release_files(asset, dependency)
        if set(installed) & set(members):
            raise ValueError("Dependencies install overlapping paths")
        installed.update(members)
        checkout = core_source(dependency, root / "build/release-sources", offline)
        source, revisions = export_source(checkout, "dependencies/" + dependency["id"], source_modes)
        sources.update(source)
        provenance.append({**dependency, "source_revisions": revisions, "local_changes": []})
    if __package__:
        from .build_mbedtls import source_archive
    else:
        from build_mbedtls import source_archive
    tls_archive, tls_pin = source_archive(root, offline)
    build_info = json.loads((root / "dist/build-info.json").read_text())
    linked_tls = build_info.get("mbedtls", {})
    if (not isinstance(linked_tls, dict) or linked_tls.get("version") != tls_pin["version"]
            or linked_tls.get("source_sha256") != tls_pin["sha256"]):
        raise ValueError("Build manifest does not match the pinned Mbed TLS source; rebuild first")
    sources["dependencies/mbedtls/" + tls_pin["archive"]] = tls_archive.read_bytes()
    sources["dependencies/source-manifest.json"] = json_bytes({"format": 1, "dependencies": provenance, "linked_libraries": [tls_pin]})
    sources["dependencies/README.md"] = (
        "# Gloam launch dependencies\n\nExact unmodified upstream source for the binaries in sd.zip.\n"
        "Revisions, releases and hashes: source-manifest.json.\n"
        "Each tree retains its own build instructions, licenses and notices.\n"
        "nds-bootstrap uses devkitARM; Slot-1 Launcher uses BlocksDS.\n"
        "Mbed TLS source archive is under mbedtls/; the frontend includes its port patch and builder.\n"
        "Other SDK/runtime source references are retained in Gloam's third_party documentation.\n"
    ).encode()
    dist = root / "dist"
    dist.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".release-", dir=dist) as temporary:
        output = Path(temporary)
        base = package(root, output / "base", "0.1.0-dev")
        sd, directories = archive_files(base / "gloam-shell-ndx-0.1.0-dev-sd.zip")
        frontend, _ = archive_files(base / "gloam-shell-ndx-0.1.0-dev-source.zip")
        sd.pop("package-manifest.json", None)
        frontend.pop("package-manifest.json", None)
        if set(installed) & set(sd):
            raise ValueError("Backend files conflict with the checked-in template")
        required_forwarder = {
            "_nds/dsi-frontend/install/gloam-forwarder.dsi",
            "_nds/dsi-frontend/install/gloam-forwarder.tmd",
        }
        if not required_forwarder <= sd.keys():
            raise ValueError("Release SD package is missing the forwarder or its TMD")
        sd.update(installed)
        if set(sources) & set(frontend):
            raise ValueError("Dependency sources conflict with frontend source paths")
        frontend.update(sources)
        notices = release_notices(sd, lock["dependencies"])
        notices["DEPENDENCY_SOURCES.txt"] = (
            "Matching source: source.zip, alongside this SD download.\n"
            "Backend/helper source is under dependencies/ in that archive.\n"
            "See source.zip/package-manifest.json for exact revisions, hashes and upstream URLs.\n"
            "Redistributors must make that matching source available with the binaries.\n"
        ).encode()
        # The SD download contains runtime files only. Keep all original notices
        # in the companion license archive and all guides in the source archive.
        sd = {
            name: data for name, data in sd.items()
            if name not in notices and not name.startswith("docs/")
            and not name.lower().endswith(".md")
            and (Path(name).name.lower() not in {"read me.txt", "readme.txt"}
                 or (name.startswith("roms/") and Path(name).name == "README.txt"))
        }
        addon_runtime, addon_report = {}, None
        if addons:
            if __package__:
                from .build_addons import addon_files
            else:
                from build_addons import addon_files
            addon_runtime, addon_sources, addon_notices, addon_report = addon_files(
                root, offline, noncommercial, only_addons
            )
            if __package__:
                from .download_addons import ADDON_PROFILES
            else:
                from download_addons import ADDON_PROFILES
            overlap = set(addon_runtime) & set(sd)
            if (any(name not in ADDON_PROFILES or addon_runtime[name] != sd[name] for name in overlap)
                    or set(addon_sources) & set(frontend)):
                raise ValueError("Add-ons conflict with the base release")
            if set(addon_notices) & set(notices):
                raise ValueError("Add-on notices conflict with the base release")
            addon_runtime.update({n: b for n, b in sd.items()
                                  if n.startswith("roms/") and Path(n).name == "README.txt"})
            addon_report["runtime_files"] = {n: sha256(b) for n, b in sorted(addon_runtime.items())}
            addon_sources["dependencies/addons/manifest.json"] = json_bytes(addon_report)
            frontend.update(addon_sources)
            notices.update(addon_notices)
            write_archive(output / "addons.zip", addon_runtime, [])
        (output / "BOOT.NDS").write_bytes(sd["BOOT.NDS"])
        write_archive(output / "licenses.zip", notices, [])
        manifest = {
            "format": 1, "status": "development; physical hardware validation pending",
            "build": json.loads((root / "dist/build-info.json").read_text()),
            "dependencies": provenance,
            "update_artifact": {"file": "BOOT.NDS", "sha256": sha256(sd["BOOT.NDS"])},
            "license_archive": {"file": "licenses.zip",
                                "sha256": sha256((output / "licenses.zip").read_bytes())},
            "source_archive": {"file": "source.zip", "dependency_directory": "dependencies/"},
            "sd_files": {n: sha256(data) for n, data in sorted(sd.items())},
            "source_files": {n: sha256(data) for n, data in sorted(frontend.items())},
        }
        if addons:
            manifest["addons"] = {
                "file": "addons.zip", "sha256": sha256((output / "addons.zip").read_bytes()),
                "noncommercial": addon_report["noncommercial"],
                "download_only": addon_report.get("download_only", []),
                "applications": [a["id"] for a in addon_report["applications"]],
            }
        frontend["package-manifest.json"] = json_bytes(manifest)
        write_archive(output / "sd.zip", sd, directories)
        write_archive(output / "source.zip", frontend, [], source_modes)
        names = ["BOOT.NDS", "sd.zip", "licenses.zip", "source.zip"]
        if addons:
            names.append("addons.zip")
        sums = "".join(f"{sha256((output / n).read_bytes())}  {n}\n" for n in names)
        (output / "SHA256SUMS").write_text(sums)
        for name in [*names, "SHA256SUMS"]:
            os.replace(output / name, dist / name)
        # Remove the superseded output so release uploads cannot pick it up.
        (dist / "dependencies-source.zip").unlink(missing_ok=True)
        if not addons:
            (dist / "addons.zip").unlink(missing_ok=True)
    print(f"Built SD and combined source archives in {dist}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--skip-build", action="store_true", help="Use the current verified frontend build")
    parser.add_argument("--offline", action="store_true", help="Require all dependencies in the local cache")
    parser.add_argument("--addons", action="store_true", help="Build the reviewed optional overlay too")
    parser.add_argument("--pinned-addons", action="store_true", help="With --addons, reuse existing add-on pins")
    parser.add_argument("--noncommercial", action="store_true",
                        help="With --addons, include reviewed no-profit-only applications")
    args = parser.parse_args()
    if args.noncommercial and not args.addons:
        parser.error("--noncommercial requires --addons")
    if args.pinned_addons and not args.addons:
        parser.error("--pinned-addons requires --addons")
    try:
        if args.addons and not args.pinned_addons and not args.offline:
            command = [sys.executable, str(ROOT / "tools/prepare_addons_release.py")]
            if args.skip_build:
                command.append("--skip-build")
            if args.noncommercial:
                command.append("--noncommercial")
            subprocess.run(command, cwd=ROOT, check=True)
            return
        if not args.skip_build:
            subprocess.run(["make", "-j4"], cwd=ROOT, check=True)
            subprocess.run(["python3", "tools/write_build_info.py"], cwd=ROOT, check=True)
        build_release(ROOT, args.offline, addons=args.addons, noncommercial=args.noncommercial)
    except (OSError, ValueError, KeyError, tarfile.TarError, zipfile.BadZipFile, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Release package not created: {error}\n")


if __name__ == "__main__":
    main()
