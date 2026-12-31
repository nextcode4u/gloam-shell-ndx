# Current support

See [the latest release notes](https://github.com/nextcode4u/gloam-shell-ndx/releases/latest)
for published features. Hardware results below are user-reported. A listed route
does not guarantee compatibility with every title, boot method or application build.

| Area | Support and limits |
| --- | --- |
| Browser | Classic, Extended, List, Grid and a centered horizontal cover Shelf and Library Index; per-tab view/icon size/labels, optional PC-indexed library search, small/medium/large icons, folder tabs, touch, looping labels, native banners, custom icons and covers. |
| Themes | Versioned palette/font packs, wallpapers, distinct icon packs with native-banner priority, translucent nine-slice components, audio cues/music, bounded layout defaults and personal presets. Theme faces share external Latin Extended-A, Greek, Cyrillic and Japanese fallback glyphs. |
| Localization | External UTF-8 catalogs for Japanese, Spanish, French, German, Italian, Brazilian Portuguese and Dutch. All registered navigation, settings, help, value and dialog keys are translated. Runtime messages outside the catalogs retain English; translations still benefit from native-speaker review. Language selection is independent of themes, title banners and game language. Other CJK scripts, RTL shaping and complete UI translation remain future work. |
| Homebrew | Native DSi-SD handoff and argv; return requires a compatible application. Direct ROM associations, saves and supported return routes were reported working for the tested homebrew/emulators on the hardware setup below. Flashcart/DLDI and DS-mode behavior are not general compatibility claims. |
| Retail DS | nds-bootstrap adapter, options, saves and cheats. The unmodified official backend has reached retail gameplay, its menu, Quit, warm relaunch and cold save readback in a development emulator composition. Retail launch, gameplay, save, cold save reload and Quit/return were also reported working on the hardware setup below; broader title and console compatibility remain unverified. The packaged official binary contains no private experimental patches. |
| Title cheats | Revision-matched R4 database selection, exclusive groups and owned nds-bootstrap payloads. Super Mario 64 DS (USA) passes live effects, cold selection persistence and disable/relaunch controls in development emulation. Physical-device cheat effects and broader code/title coverage remain unverified; see [title cheats](guides/CHEATS.md). |
| SD DSiWare | Separate nds-bootstrap adapter with public/private save preparation and short aliases. Broad title, private-save and return compatibility remain open. Tested public-save and private-only samples pass cold readback. In-game menu and return support depend on nds-bootstrap and the title. |
| Installed DSiWare | Read-only NAND discovery, localized banners and native title requests; needs an appropriate boot environment. Launch and save persistence across restart were reported working for the tested installed title on the hardware setup below. No installation or NAND save manipulation. |
| System apps | Native Settings, Camera, Sound, PictoChat and Download Play requests, plus system-menu return. Settings carries its discovered title request through the installed DSi Menu; the other apps retain direct Unlaunch title boot. Menu discovery can fall back to one structurally valid, title-ID-matched Launcher executable when its TMD is unavailable or modified. Both Settings and system-menu return prefer a validated `nand:/launcher.dsi` when present (DSi Language Patcher); an invalid patched menu blocks stock fallback. Settings and patched-menu return have worked on a Japanese DSi LL with Unlaunch and a language-patched menu. Both can show a blank white screen until a button is pressed; this matches the reported Unlaunch launcher-patch error wait described below. Patched-menu return uses only the explicit Unlaunch path, without a second numeric menu request. Available titles, warm launches and wireless behavior depend on the environment. |
| Slot-1 | Cartridge banner/title discovery and external helper launch. The tested physical cartridge passed icon/title display, launch and save-load checks on the hardware setup below. Boot-chain SCFG/key availability can limit icons; broader cartridge compatibility remains unverified. |
| Add-ons | Shared Python/PowerShell installers, reviewed update pins, and read-only BIOS/support-file checks. GameYob argv launch, state save, cold state restore and Quit-to-launcher pass development-emulator checks with the tested build/title. Experimental ScummVM remains an explicit selection; its dynamic Lure and Beneath a Steel Sky save, cold restore and Quit/return routes pass development-emulator checks, with broader engines and physical devices unverified. |
| Save/return | No universal return hook. Backends and applications own their save/exit contracts; configuration alone does not establish successful persistence. |
| Home collections | Up to eight named shortcut groups sharing 32 targets; desktop editing, Home/back navigation and configuration interchange. No content moves or invented playtime. |
| Configuration | On-console editors, checked imports/exports, scoped reset, early recovery and diagnostics. Standard hardware SD write commands resolved reported I/O errors on one DSi LL; this is not a broad card-compatibility claim. |

Initial hardware results above are user-reported on one Japanese DSi LL with Unlaunch
and an English-patched menu, using preview 25 plus the update-checker fix in
`53527a0`. Theme, music, icon-size and tab preferences persisted across restart.
Lid sleep/resume passed while browsing and playing theme music, including input,
display and audio afterward. Settings and menu return passed with the new notice
and button-press workaround. The repeated-update-request crash was reported
resolved. Exact game, cartridge and emulator names were not recorded, so these
results apply to the tested samples rather than every supported application.

Additional development-emulator checks cover Mario Kart DS (Europe, AMCP) and
Tetris DS (Europe, ATRP): gameplay, cold readback of changed profile/options,
and Quit back to Gloam. They exercised 256 KiB and 8 KiB saves respectively,
using the official pinned nds-bootstrap build. Littlest Pet Shop (USA, KLPE)
also passes launch, room interaction and cold reload of its private-only 16 KiB
save volume. These are not new hardware results.

After the 2026-11-23 SD update (`4fc28ce`), the user reported the suggested
language/help, retail save/reload/return and private-save checks working on hardware.
Console/boot details and numeric performance measurements were not supplied
for this run.

A 2026-11-27 hardware pass on a large SD library reported much faster browsing,
nearly instant DS cover previews, and fresh embedded MP3 artwork around three
seconds after the decoding/redraw changes. These are approximate user timings,
not guarantees for every image or card. Diagnostics export also completed.

A subsequent user test on a separate Japanese DSi without the English language
patch passed Return to DSi Menu, System Settings and installed Flipnote Studio
launches from Gloam. Together with the stock-menu comparisons on the original
console, this supports a language-patch interaction behind the earlier launch
failures. The patched-menu workaround remains applicable to affected consoles.

Still pending on that setup: extended browsing/theme switching, completion of an
uninterrupted update check and one while browsing, an unavailable-access-point
check. The crash fix alone does not establish successful
release retrieval or offline handling.

On language-patched consoles, a blank screen that continues after input can be
Unlaunch waiting after a failed launcher patch. This is
[documented by the Safe Unlaunch installer developer](https://gbatemp.net/threads/release-dsi-language-patcher.582836/post-10862020)
and was reproduced with a private NAND copy. It should not be described as a
confirmed hidden Health and Safety prompt. Disabling launcher patches removed
the cold/manual launch wait in an emulator comparison, but the warm-return
comparison remains unresolved. That option changes Unlaunch behavior beyond
Gloam and has not been validated on the tested physical console. Gloam does not
modify Unlaunch, rewrite the patched menu's title ID or simulate confirmation
input; pressing a button remains the tested workaround. Before Settings or menu
return through a validated `nand:/launcher.dsi`, Gloam shows a confirmation
notice. A continues after release and B cancels. If the screen goes white after
launch, wait a moment, then press any button. The notice has no timeout.
Stock-menu launches and direct system-title launches have no added delay.

[Astronaut v0.3.0](https://github.com/Vickerinox/Astronaut/releases/tag/v0.3.0)
accepts Unlaunch-style file requests and falls back to the stock Launcher for
valid DSi Menu warmboot requests. Gloam has not confirmed either route on this
version. In an earlier report with an unknown Astronaut version, opening
`nand:/launcher.dsi` failed both from Gloam and directly from Astronaut. The
Unlaunch input-wait workaround does not address that failure.

The release script packages unmodified upstream nds-bootstrap and Slot-1 Launcher
releases identified in [the dependency lock](../config/release-dependencies.json).
Hash verification establishes artifact identity, not launch compatibility.

Remaining hardware validation includes boot performance, display readability, peak
memory, SD removal, power controls, audio/microphone quality and wireless on
physical DSi hardware; broaden the initial sleep/resume and cartridge checks. Broader title and save/return coverage is also
needed. Arbitrary dashboard widgets, 3D/coverflow and CJK/RTL fonts are
potential future work, not supported package features.

Theme packages support right/left navigation rails, artwork-led Poster and
illustrated Scene layouts. Navigation can use labels, numbered tabs, icon docks,
icon tiles or a category pager, with independent tab artwork. Full-strength
wallpapers, a preblended reading surface, optional minimal chrome and separate
selected-label/tab text colors are supported. See [theme packages](guides/THEME_PACKAGES.md).

### Background release notices

Gloam can check the latest published GitHub release (including previews) using
the console's saved Wi-Fi configuration. Checks are enabled by default and
can be disabled in Settings. They start only in DSi mode, at least 30 seconds
after startup and after two seconds without selection movement. No network
connection is initialized during startup or in recovery mode. A successful
check is cached for 24 hours; offline failures are quiet and get no automatic
retry in the same session. Settings can queue another check.

A status-bar arrow means a newer version is available. Settings shows its tag;
use the PC setup tool or the project's GitHub Releases page to update. Nothing
is automatically installed or launched. Missing trust certificates, incorrect
console dates, network errors and oversized/unsupported responses fail closed.
The cache is disposable `_nds/dsi-frontend/update-cache.txt`. Missing, empty or
oversized trust bundles fail before radio initialization; PEM bundles are limited
to 64 KiB, and TLS still validates their contents before resolving the server.

The transport uses nonblocking sockets, a 96 KiB response ceiling and 512-byte
read steps, yielding between TLS handshake steps. Network waiting is bounded
by a 45-second deadline after SDK initialization; the radio disconnects and
TLS/response buffers are released afterward and before launching a title.
Gloam reuses the SDK network context between checks. SDK initialization/shutdown
still relies on the ARM7 service responding; this is not a hard real-time bound.
Cryptographic steps still consume CPU, and adding network libraries increases ROM size. Zero boot-time or frame-time cost is not
claimed: real DSi timings, WPA2 connectivity and power use need hardware checks.

Preference-save failures identify the operation and filesystem error on the
console (for example, opening `state.tmp` or rotating `state.ini`). Failed backup
rotation stops the save; failed installation attempts restore the previous
state, and a lone `state.bak` recovery copy survives retries. Settings load only
after a complete, bounded read; unreadable or binary-corrupted state falls back
to the backup. Overlong records are skipped as a whole; malformed or overflowing
numeric fields are ignored without discarding other valid settings. A failed save
blocks launching rather than silently losing changes. These checks do not
establish the cause of an individual SD write failure without its error details.

## Switching launchers and paused games

Gloam uses the official nds-bootstrap release. **Save slots are ordinary save
files.** Gloam cannot resume a game paused by Porchlight. Save in the game
and close paused sessions before changing launchers. [Porchlight's
guide](https://kostudiosllc.github.io/Porchlight/guide.html) covers removal.

[Porchlight 0.3 beta 2](https://github.com/KOStudiosLLC/Porchlight/tree/b31e95e/source)
combines a modified loader, an in-game supervisor and a menu that understands
a [switch request](https://github.com/KOStudiosLLC/Porchlight/blob/b31e95e/source/loader/retail/common/include/home_switch.h).
Its installer uses the same release loader filename as Gloam. Launching
that file directly or changing SAV_PATH cannot provide Quick Swap. Gloam
does not read or write the suspended game images.

An external provider would need a separate installation path, a versioned
capability check, a documented return target and explicit handling of stale
sessions after a ROM, save slot or loader changes. Until those are available,
use separate cards or follow the removal guide before installing Gloam.
