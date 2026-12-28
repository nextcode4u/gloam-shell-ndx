# Toolchain and SDK integration

Release builds use BlocksDS 2.1.0. The minimum native SDK is 1.25.0. Recorded build packages are listed in
`toolchain-packages.txt`; the default paths are `/opt/wonderful` and
`/opt/blocksds/core`. The Makefile accepts `BLOCKSDS` and ARM tool path overrides.
For installation follow [BlocksDS setup](https://blocksds.skylyrac.net/docs/setup/).

After an SDK update, clean-build, run host checks and review both version-pinned
integrations below. Successful compilation does not establish hardware compatibility.

## ARM7 clock

On BlocksDS 2.1.0 and later, ARM7 starts the system counter before Wi-Fi
and uses a system task for the clock. Keep timers 2 and 3 available for
the SDK. Earlier builds use the dedicated RTC timer.

## SD driver override

`third_party/libnds/sdmmc_compat.twl.c` and its internal header match BlocksDS
libnds revision `e478cc660a8c7254fbffc54bda3ce0b93ab14c15` (SDK 1.25.0).
Local changes select multi-block SD writes for the compatibility option and
initialize internal NAND block length with CMD16. DMA and NAND write command
selection remain upstream. The modified source retains its Zlib license.

`MELONDS_SD_COMPAT=0` is the hardware/release default and selects upstream SD
write commands. BlocksDS 2.x links its own SD driver in this mode. `make MELONDS_SD_COMPAT=1` explicitly enables historical
emulator workarounds for local diagnosis only. Switching
between `0` and `1` invalidates both custom ARM7 objects automatically, including
switching back without cleaning. CI builds both modes and restores `0` before packaging.
Review the source/API and repeat read/write checks before carrying this override
to a different SDK. This is an application dependency, not an emulator build.

## Native directory metadata ABI

`third_party/fatfs-headers` contains unmodified headers matching the FatFs in
BlocksDS 1.25.0, 2.0.2 and 2.1.0. `directory_scan.c` uses the SDK's `libnds_f_*` directory symbols
to collect names, attributes, sizes and timestamps without per-entry pathname
searches. No separate filesystem implementation is built. This optimization
is version-gated to SDK 1.25.0, 2.0.2 and 2.1.0; other SDKs fall back to POSIX. Review the exact
FatFs revision, configuration and symbol namespace when updating the SDK.
The POSIX fallback skips entries removed mid-scan; other entry-metadata errors
abort the snapshot rather than silently hiding files.

## HTTPS library

The frontend builds Mbed TLS 3.6.8 locally, independently of the SDK's optional
`blocksds-mbedtls` package. `make` runs `tools/build_mbedtls.py`, which verifies
its pinned archive, applies the retained BlocksDS port patch and caches ARM9
libraries under `build/mbedtls`. Compiler/SDK identity, headers and library hashes
control reuse. No system package is replaced.

Pins, license and port attribution are under `third_party/mbedtls`. Release source
packages include the exact upstream archive; license packages include its notice.
Run `python3 tools/check_tls_transport.py --offline` after populating the source
cache. It uses authored loopback DNS/TLS servers and the actual transport with
sanitizers; no external requests are made by the client. It checks trust/hostname
failures, success, malformed responses, cancellation and deadlines. DSi Wi-Fi,
entropy and timing still need hardware checks.

### DSi SD and Wi-Fi scheduling

In BlocksDS 2.1.0, aligned SD reads use NDMA 1 and DSi Wi-Fi uses NDMA 3.
The controllers have separate interrupt handlers. Wi-Fi packet processing still
runs on ARM7, so separate channels alone cannot rule out delays.
See [SD transfers](https://github.com/blocksds/libnds/blob/0a32e336bf76f08b1e8dfd55d7fda7365d031dff/source/arm7/storage/storage_fifo.twl.c#L242-L260)
and [Wi-Fi DMA](https://github.com/blocksds/dswifi/blob/6fa25cba647588d51a2511c3772609d1b8546ae0/source/arm7/twl/ndma.h).

Gloam waits for idle time before automatic update checks. Manual checks
take priority over speculative folder reads. The worker yields at checkpoints
during navigation and foreground scans. This cannot interrupt an SDK call
already in progress. Leave the ARM7 interrupt masks and SDK drivers intact.

On hardware, compare browsing with update checks disabled and during a manual
check. Watch battery and SD status while moving between tabs. Export diagnostics
after returning to Games to check folder_preloaded, folder_hits and folder_promoted.
Run the SD speed test separately once the check finishes.
