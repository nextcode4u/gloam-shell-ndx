# Building and packaging

## Requirements

- BlocksDS **2.1.0** for release builds (1.25.0 also supported), with Wonderful Toolchain and ARM tools on PATH.
- `patch` and Make for the pinned Mbed TLS **3.6.8** build. The first `make`
  downloads its verified source; later builds reuse local libraries.
  Use `make MBEDTLS_OFFLINE=1` with a populated source cache for offline builds.
- GNU Make, Git and Python **3.11+**.
- For checks/asset authoring: a host C compiler, Bash and the Python dependencies
  in `requirements-dev.txt`. Pillow is not needed for a normal frontend build.

Follow the [official BlocksDS setup](https://blocksds.skylyrac.net/docs/setup/).
SDK-specific integration details are in [TOOLCHAIN.md](TOOLCHAIN.md).

```sh
make -j4
python3 tools/build_release.py
# Optional audited emulator/player overlay:
python3 tools/build_addons.py  # checks/refreshes upstream pins before building
```

Use `make dev` in a Git checkout for hardware tests. About and diagnostics show the short commit ID. Build from a clean checkout so the ID matches the code. A normal `make` restores the release label.

The release script builds by default. `--skip-build` packages an already built
frontend after verifying its build manifest. `--offline` prohibits downloads and
requires all verified dependencies/source checkouts in the cache.

## Outputs

| File | Contents |
| --- | --- |
| `dist/BOOT.NDS` | Frontend-only update, byte-identical to `BOOT.NDS` in the SD ZIP. |
| `dist/licenses.zip` | Required license texts, dependency notices, credits and asset attribution. |
| `dist/sd.zip` | Root `BOOT.NDS`, themes/profiles, official nds-bootstrap, Slot-1 helper, forwarder and matching TMD; SD runtime files and per-collection README.txt files. |
| `dist/source.zip` | Gloam source, build tools, docs, licenses and tests; exact backend/helper sources, submodules and revision manifest under `dependencies/`. |
| `dist/addons.zip` (optional) | Reviewed emulator/player binaries and collection setup notes; produced by the add-on builder. |
| `dist/SHA256SUMS` | SHA-256 of `BOOT.NDS` and every produced release archive. |

Publish `BOOT.NDS`, the three base ZIPs and checksums together for every release.
When including `addons.zip`, publish its matching updated `licenses.zip`,
`source.zip` and checksums too. Keep
source and license downloads beside both binary download options. The forwarder
and its TMD are included in `sd.zip` under `/_nds/dsi-frontend/install/`;
installation is optional. Guides and development docs stay in the repository
and `source.zip`. `sd.zip` contains no `docs/`, root documentation, package
manifest or license/credit copies; those notices accompany it in `licenses.zip`.
Requested per-system `roms/**/README.txt` files are the setup-note exception;
they list formats, argv behavior and BIOS requirements beside the content.
The manifest is retained in `source.zip`. Dependency source is part of `source.zip`, so there
is no separate dependency-source artifact. Replacing only `BOOT.NDS` preserves
personal settings, themes, backends and libraries; document any required
asset/backend migrations in the release notes. A standalone binary
does not remove the requirement to distribute its notices and matching source.
Source for linked SDK/runtime libraries is identified under
`third_party/blocksds`; modified bundled libraries/loaders are included in Gloam source. Upstream backend build instructions remain in each
source tree: nds-bootstrap uses devkitARM, while Gloam and Slot-1 use BlocksDS.

`config/release-dependencies.json` pins official release URLs, tags, exact source
commits, ZIP hashes and installed file hashes. The builder fails on mismatches,
missing inputs or unsafe archive paths. It installs only listed backend members;
no unrelated CIA/TAD variants enter the SD ZIP. It does not patch downloaded
backends or modify an SD card/emulator. Cache lives under `build/release-cache`
and `build/release-sources`; outputs and downloads are ignored by Git.

Online add-on release builds run `tools/prepare_addons_release.py` before
packaging. It checks upstream releases, refreshes unchanged-layout recipes,
validates source/notices and hashes, regenerates collection notes, runs the
Python checks and then builds. `make addons-check` prepares a report only;
`make addons-pinned` reproduces the existing lock. Complex/changed recipes stop
for review. Reports and validation logs are under ignored `build/addon-updates/`.
Use the project virtualenv or install `requirements-dev.txt` for the checks.
GitHub CLI is optional but avoids unauthenticated API limits when authenticated.

The add-on ZIP also carries the Windows graphical setup tool, its XAML and
background worker. `setup.ps1` retrieves those scripts from the checked release
archive; it does not require a separate release artifact. The GUI uses the same
reviewed downloader and catalog as the console installer.

The optional [add-on builder](../guides/ADDONS.md) uses
`config/addon-dependencies.json`. `python3 tools/build_addons.py --list` lists
all audited entries without downloading. The default bundles ten applications
with established distribution terms. `--noncommercial` adds five with no-profit
terms. Apps with unconfirmed permission are excluded from every bundled
binary/source/notice collection, including explicit `--only` selections.

Every add-on ZIP also contains `addon-installer/`, with Python and standalone PowerShell
scripts, a Windows double-click menu launcher, a generated download manifest and
usage notes.
The scripts download the remaining pinned applications directly from upstream
to an explicitly selected SD root. They support selection, dry runs, caching,
offline use, reviewed-catalog updates and preserving existing configs. Update
recipes also cover bundled apps, and pair the SNEmulDS shim/payload. See [the add-on guide](../guides/ADDONS.md).
`--only dsxp gameyob-dsi` restricts bundled applications; the installer catalog
is generated for everything outside that selection. Packaging never embeds download-only binaries/source archives. The online
preflight may fetch upstream files into the ignored cache to verify prospective
pins; those remain excluded from release payloads.

`--offline` and `--skip-build` retain the main builder meanings. `make addons`
is a convenience target; `tools/build_release.py --addons` supports the same
noncommercial option. Permitted bundled source stays under `dependencies/addons/`
in `source.zip`; cached build dependencies remain ignored under `build/`.

To update a dependency, review its upstream release, license and source revision,
refresh the lock and notices, and validate the actual launch route. Do not resolve
“latest” silently during a build. Build identity is distinct from compatibility;
see [current support](../CURRENT_SUPPORT.md).

Documentation screenshots can be regenerated with
`.venv/bin/python tools/make_screenshots.py` after the host renderer is built.
They use the actual renderer, supplied themes and authored example content.

`config/package-inputs.json` explicitly lists reviewed SD and source inputs.
New public files must be added there. `python3 tools/check_tree.py` checks the
catalog, local documentation links and unwanted public inputs. Git status is
not an inventory of ignored build output.

The frontend and forwarder share `forwarder/icon.png`. The approved full-size
artwork is retained as `forwarder/icon-source.png`. To regenerate the native
32×32, 16-color banner asset, run:

```sh
.venv/bin/python tools/pack_banner_icon.py forwarder/icon-source.png forwarder/icon.png
make -j4
```

The icon exporter trims transparent outer padding before scaling the tile to
fill the banner. The full-size source remains unchanged.

Rebuilding also regenerates the forwarder TMD to match the changed binary.

## Checks

```sh
python3 -m venv .venv
.venv/bin/pip install -r requirements-dev.txt
FRONTEND_TEST_PYTHON=.venv/bin/python tools/check-all.sh
python3 tools/check_tree.py
```

After building both CPUs, run `python3 tests/wifi_lock_check.py` with
`unicorn` 2.x installed and `arm-none-eabi-objdump` on PATH. This optional
check interleaves the linked Wi-Fi routines at the atomic exchange. It
doesn't model bus timing or association with an access point.

Host suites use sanitizers and synthetic fixtures; they are developer tools,
not a shipped test environment or a substitute for physical hardware validation.
`tools/stage_sd.py` can merge the template and built frontend into `dist/sdroot`;
this lightweight staging command does not download the release backends.
It finishes each copied file before replacing its destination, so an interrupted
asset copy can be retried without retaining a partial file.

## Source layout

`arm9`, `arm7`, `common` and `forwarder` hold application source. `sdroot` contains
checked-in assets/configuration, `third_party` holds dependency sources/notices,
and `tools`/`tests` support building and checking contributions. The
[source map](../SOURCE_MAP.md) describes ownership within these directories.

## Shared-extension profile migration

Folder-aware association releases require the matching frontend `BOOT.NDS` and
updated profile INIs. In particular, `dslibris-documents.ini` and
`picodrivetwl.ini` share `.md` with different `content_root` values. Older frontends
ignore this field and can select the first global match. The SD/add-on templates
carry the new rules; Python/PowerShell updates preserve existing custom profiles,
so merge these fields into preserved files rather than replacing user settings.

GitHub build checks and the manually triggered draft-release workflow are
described in [releasing](RELEASING.md). Verify local artifacts with
`python3 tools/verify_release.py --addons` before uploading the complete set.

## Repeatable host profiling

After `tools/host-check.sh`, run:

```sh
python3 tools/profile_frontend.py --items 10000
```

This creates an isolated authored library in system temporary storage, profiles preparation
and 300 rendered frames for Phosphor, Eclipse and Prism, and removes the fixture.
`build/frontend-profile.json` records timings, the retained browser batch and
static App/framebuffer sizes. These are host CPU/filesystem measurements, not
DSi boot times or total peak RAM (decoded assets, heap, stacks and SDK allocations
are additional). Compare runs on the same machine/build; physical-console
profiling is still required. The tool accepts no existing SD-card target.

## Release-check identity

Before preparing a release, set `GLOAM_VERSION` in
`arm9/include/update_checker.h` to the intended tag and rebuild. The release
workflow rejects a mismatched tag so an installed release does not advertise
itself as an update. Source packages retain the same identity for rebuilds.

For existing installations updated using only BOOT.NDS, also install
`/_nds/dsi-frontend/update-ca.pem` from the SD package to enable HTTPS checks.
Without that trust bundle, checks fail quietly and browsing still works.

External-script-font builds require the matching `sdroot/_nds/dsi-frontend/fonts/`
files on existing cards, including BOOT.NDS-only upgrades from embedded-font
versions. SD packages include both packs. Theme fonts are unchanged. Generate
and verify packs using `tools/make_japanese_font.py` and `tools/pack_script_fonts.py`;
font licenses/source notices remain in the combined source and license archives.

## On-console measurements

Cold boot the DSi, wait for the folder to finish loading, then use Advanced
settings → Maintenance → Export diagnostics. Keep the report with the build,
console, boot method and SD model. Repeat cold boots to compare like-for-like runs.
`boot_total_ms` covers Gloam initialization through its first complete browser
frame, including its splash; it excludes the preceding bootloader and power-on
sequence. Named `boot_*_ms` fields show measured startup phases.

`heap_in_use`, `heap_reserved` and `heap_free` are export-time allocator snapshots.
They do not measure peak RAM, stack use or VRAM. Reports from emulators are not
physical-console timing results. Frame-time and peak-memory claims still need
separate hardware measurements.

## Optional cold-path size profile

`make SIZE_OPTIMIZE_COLD=1` applies `-Os` only to the explicit configuration,
launch and maintenance modules listed in the Makefile. Drawing, image decoding,
font/text work and sorting keep speed optimization; linked SDK libraries are
unchanged. Default `0` remains the release baseline. Profile stamps force the
selected objects to rebuild when changing modes, including switching back.
Diagnostics record `cold_size_profile` alongside the observed frontend version.
Measure boot and launch latency on hardware before adopting a size profile.
This flag reduces code size; it does not establish a boot-time improvement.

## Host transition profiling

For mixed suffixes, sidecar artwork and nested folders in a transition soak, use `tools/profile_frontend.py --items 10000 --mixed
--cycles 960`. The profiler verifies real preview/apply/cancel and language
transitions, reloads audio and alternates icon labels. Compare retained heap
samples only when `heap_comparable` is true: snapshots then share theme, language,
label and selection phases. Allocator/cache variance remains possible. These are
host CPU/filesystem observations, not DSi timings or total peak RAM/VRAM.

Pass `--top-content context`, `neighbors`, `folder`, `activity` or `smart` to
exercise a top-screen content preset in the same isolated profiling run. Mixed
fixtures include optional metadata sidecars. Compare the baseline `theme` mode
on the same host; preparation time is not DSi boot time.

## Early display

The ARM9 entry in `boot_display.s` sets a black backdrop before the standard
CRT clears BSS. The vramDefault wrapper keeps both displays on while the SDK
initializes VRAM. Recheck the ELF entry, the wrapper, cold startup and warm
return when changing SDKs. The first App uses zeroed BSS. Reload and recovery
still clear their state explicitly.
