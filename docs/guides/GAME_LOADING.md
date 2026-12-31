# Game loading and nds-bootstrap

The release package includes official nds-bootstrap at
`/_nds/nds-bootstrap-release.nds`, plus its homebrew variant and version file.
Exact versions and source are identified in [the dependency lock](../../config/release-dependencies.json).
Gloam selects native homebrew, retail and DSiWare adapters from validated headers.

Retail DS launch, gameplay, save/reload and Quit/return have passed reported DSi
hardware tests. Compatibility still depends on the title and boot environment;
see [current support](../CURRENT_SUPPORT.md) for tested routes and limits. Backend
first-run cache/preparation work may take longer than subsequent launches.
Gloam uses BlocksDS; upstream nds-bootstrap has its own devkitARM build system.
No private test patches are applied by the release builder.

In Advanced settings, START → Games & Apps → Game defaults opens global options. SELECT → Title
options opens overrides for a selected DS title. Up/Down selects, Left/Right
or A changes the selected row. Y resets all options in the open editor.
B/START saves and returns to the menu that opened the editor. A failed save keeps the editor
open. Per-title `Use default` resolves through global defaults, then built-in
Auto values. Effective options are captured during launch preflight.

Missing option records use defaults. Saved records can recover from a valid
matching backup. If neither copy can be loaded, launch and editing stop instead
of silently applying defaults. Check SD access or restore the affected record under
`/_nds/dsi-frontend/games/`; saves are separate. Editing also stops if the current
record cannot be inspected, even when an older backup is readable. A fully read,
damaged record can still recover from a matching backup.

Options are mode, CPU/VRAM boosts, DMA/asynchronous reads, language, save slot,
save size, the nds-bootstrap in-game menu hotkey, menu language, screen-swap hotkey and sidecar manuals. These options apply to the
backend route, not arbitrary applications launched directly.

For DSi-enhanced games, **Run mode → Auto** checks the DSi binaries before
launch. If either appears missing or incomplete, Gloam asks what to do.

- **Y** launches in DS mode once.
- **X** saves DS mode for this game and launches it. To undo this, choose
  **SELECT → Title options → Run mode → Auto**.
- **B** goes back without launching or saving a change.

DS mode retains animated icons. DSi features require a complete dump.
Both **DSi** and **Forced DSi** stop on incomplete DSi data. **DS**
skips the check. SD read errors stop the launch so you can retry.

For retail and SD DSiWare, nds-bootstrap's in-game menu →
**Quit Game** requests return to Gloam using `QUIT_PATH=sd:/BOOT.NDS`. Each
launch replaces any previous loader's quit target. Keep Gloam's `BOOT.NDS` at
the SD root; the game's own Quit command may only return to its title screen.

**Menu language** controls the backend overlay independently of the game's
language; it offers the 31 language codes supported by the backend. **Screen
swap** offers L+R+Up+X (the backend default), L+R+Up or L+R+X. These two controls
apply to retail/SD DSiWare only. Their initial **Keep INI** value leaves existing
`GUI_LANGUAGE`/`SCREEN_SWAP_HOTKEY` entries intact, including custom values;
selecting an explicit option replaces that key on launch. Keep INI deliberately
retains the last written value rather than resetting the backend. Global options
and per-title inheritance use the same rules. Native homebrew launches are unchanged.

To read a manual before launching, open **SELECT → Launch options → Launch
settings** and press **Y** or tap **Y: manual**. For `/roms/nds/Title.nds`,
Gloam checks `/roms/nds/manuals/Title.epub`, then PDF and TXT, then the same
names beside the ROM. Install a compatible reader through Add-ons. Layout and
illustration support depend on the reader. The bundled PDF handler reads text.
Reading a manual launches the reader and leaves the ROM's save slot alone.

For reading text in nds-bootstrap’s in-game menu, **Game manual** offers **Sidecar .txt**, **Off** and **Keep INI**. Sidecar uses
`Game.txt` beside `Game.nds` (also `.dsi`/`.srl`) and passes its SD path through
`MANUAL_PATH` to the backend's manual viewer. A missing, empty or non-file sidecar
clears the previous manual instead of showing another title's document. Off also
clears the path; Keep INI preserves a manually configured path. An SD I/O error
stops preparation without replacing the backend INI. This does not affect native
homebrew routes or add a document viewer to Gloam; text display and encoding
support belong to nds-bootstrap.

**Game region** can use the ROM's region, the console's region, or a region
you choose. It does not change the console or the game's language setting.
**Sound frequency** requests 32 kHz or 48 kHz for sound and microphone where
the backend supports it. Both apply to retail DS and SD DSiWare, not the
homebrew backend. **Keep INI** leaves shared settings in effect and restores
them after a Gloam title override. A title can inherit the global default.

A correct quit target does not guarantee a successful backend handoff. If
confirming Quit Game resumes the game or leaves black screens, record the
backend version and title, and distinguish that failure from a missing
`BOOT.NDS`.

## Forced DSi and experimental WPA Wi-Fi

Leave **Run mode** on **Auto** for normal use. To try a standard DS ROM in
DSi mode, select **SELECT → Title options → Run mode → Forced DSi**.
This requests `DSI_MODE=2` for that ROM. DSi-enhanced ROMs use normal DSi
mode and still need their DSi binaries.

**WPA Wi-Fi (NTR)** defaults to **Off**. The bundled nds-bootstrap v2.17.0
doesn't support this feature. Leave it off with that release.
On a compatible backend, enable it alongside **Forced DSi** for a standard
DS ROM. Turning it on alone leaves the run mode unchanged.

Gloam checks for the backend's Wi-Fi resource and looks up the ROM's ARM7
CRC16 in `/_nds/nds-bootstrap/dsiWifi/`. A missing resource or invalid set
stops launch before save creation. Turn WPA off to retry, or use
[SD Setup](WINDOWS_SETUP.md#experimental-wpa-files) to import trusted files.
The launch summary shows the request. File checks can't verify patch safety,
predict donor selection or guarantee a connection.

## Troubleshoot one title

Under **SELECT → Launch options**, **Launch settings** shows the preflight result,
requested settings, save paths, selected cheats and the installed version file.
Title options are marked separately from inherited defaults. The backend can
still choose its own values for automatic settings; a request is not proof of
how the game ran.

**Launch once with logging** is available for retail DS and SD DSiWare. On return
to Gloam, the root log is moved to `/_nds/dsi-frontend/last-bootstrap.log` after
browsing settles, or before the next bootstrap launch. An older log is kept as
`previous-bootstrap.log`. If the game never reaches the backend logger, no new
log is created. The next Gloam bootstrap launch restores normal logging, including
the previous INI setting when **Auto** is selected. No preference is changed.

## Capture an nds-bootstrap log

1. In Advanced settings, open **START → Games & Apps → Bootstrap logging** and
   select **On**.
2. Exit Settings and launch the affected game again. If nds-bootstrap reaches
   its logging setup, it writes `NDSBTSRP.LOG` at the SD root.
3. Copy the log before another nds-bootstrap launch. The backend can overwrite
   or remove it. Review any file paths before sharing it.
4. Set **Bootstrap logging** to **Off** when done. On and Off set the shared INI
   value on the next nds-bootstrap launch. The default **Auto** leaves it as
   is, including the last value written by Gloam or another launcher.

This applies to games and homebrew launched through nds-bootstrap, including
DSiWare files on SD. It does not log direct homebrew or installed NAND titles.
Gloam's **Export diagnostics** report is separate. Its `bootstrap_version_file`
field uses the same `/_nds/release-bootstrap.ver` marker as **Launch settings**.
If you replaced the loader manually, mention the build you installed when
reporting a problem. The version file may still describe the previous build.

## Saves

Highlight the ROM and open **SELECT → Launch options → Save slots**. The
manager uses the same checks as nds-bootstrap launch preparation. It requires
a working backend, a readable title and a valid active save path. It covers
retail DS titles and DSiWare launched from SD. Installed NAND titles, Slot-1,
homebrew and emulators manage their own saves.

| Control | What happens |
| --- | --- |
| Up / Down | Move one slot. Left / Right jumps five. |
| A | Select this slot for this ROM. An empty slot starts fresh on launch. |
| X | Open the QWERTY keyboard to name the highlighted slot. |
| Y | Copy a used slot. Choose a different destination and confirm with A. |
| R | Toggle the launch prompt for this ROM. It starts off. |
| B | Back out or cancel the copy before installation. |

The star marks the active slot. **Used** shows the byte count and last
modification time when available. A DSiWare pair shows the combined size and
the newer timestamp. **Check** means Gloam could not safely use that slot.
Check the card, file sizes and both halves of a DSiWare pair before retrying.
If the current slot blocks preflight, inspect the files first. You can still
switch slots in **Title options → Save slot**.

### Naming a slot

Tap the keyboard or use the D-pad and A. Gloam capitalizes the first letter
and the letter after a space. Tap Shift or press X to change case.
Tap the name or use L/R to move the cursor. Y deletes the character to
its left. Choose **Save** or press START to keep the name. Press B to cancel.

Names accept up to 15 letters, digits, spaces or hyphens. Save a blank
name to remove it. Names stay with the slot when you copy progress.

The launch prompt remembers the last choice.
Press B at the prompt to cancel launch. In the browser, press Y for the
current number and name.

### Copying and backups

Copying stages and verifies the new files before installing them. Replacing
a used slot always retains its previous files beside the save, for example
`Title.sav1.bak1`. Gloam picks the first free suffix through `.bak99` and
stops if all are taken. DSiWare public and private volumes share a backup
number. Keep the card inserted until the copy finishes.

A power cut can interrupt a multi-file replacement. If that happens, back up
the folder on a computer before launching again. Check for `.gloam-tmp`
files and numbered backups. To restore, keep a copy of the current files,
then copy the matching backups to their original names without the final
`.bakN`. Restore both volumes together when the title uses a pair.

### Save paths

Moving from TWiLight Menu++? Check which save your old menu actually used.
For example, if the ROM is `/roms/nds/Title.nds` and the save is in
`/_nds/TWiLightMenu/saves/Title.sav`, Gloam won't select that shared
file automatically. Back up both folders, then copy the intended save to
`/roms/nds/saves/Title.sav` for slot 0. If a save already exists there,
keep it and use a free numbered slot instead. Verify the path in
**SELECT → Launch options → Launch settings** before playing.

Slot 0 recognizes adjacent `Title.sav`, `Title.nds.sav` or `saves/Title.sav`.
If more than one exists, preflight stops with an ambiguity message. No choice
is silently overwritten. Missing slot-0 saves default to `saves/Title.sav`.
If any save location cannot be inspected, launch stops instead of choosing a
different path. DSiWare public/private saves and numbered slots follow the same rule.
Slots 1–9 use `saves/Title.sav1` through `.sav9`; they are independent files,
not copied over the base save. The editor never moves, deletes or resizes a save.

Auto creation uses the vendored game-code/save-memory table. Unknown games
require an explicit size, or an existing save. Existing nonempty saves are
reused when their size agrees with the configured/known size; mismatches stop
before handoff. New saves are filled with erased bytes through a separate
exclusive temporary file, then renamed only after the entire file is closed.
A failure stops the handoff and leaves any existing save unchanged. Sizes range
from no save through the database's 64 MiB maximum. This describes file
preparation; actual in-game saving and slot persistence depend on a successful backend launch.

## Shared configuration

Preflight is read-only. Commit happens after frontend preferences are saved,
immediately before platform handoff. The writer removes only the fields it
manages inside `[NDS-BOOTSTRAP]`, retains donor paths/other keys, comments and
other sections, and appends its effective values in that section. The pinned
backend's INI parser merges duplicate same-named sections. Input is bounded
at 64 KiB with 2 KiB lines; malformed section headers fail without replacing it.

The previous shared configuration is retained at
`_nds/dsi-frontend/bootstrap-previous.ini`; the next configuration is prepared
in `bootstrap-next.ini` and rename failure attempts restoration. A successful
backend handoff leaves the last launch configuration in place, as expected by
other frontends. No promise is made that their current launch selection is
retained. Other launchers are expected to write their own next request.

Active foreign `cheatData.bin` or `wideCheatData.bin` blocks this
route rather than applying an unrelated title's cheats or deleting another
launcher's payload. Our own previous payload is recognized by an exact private
snapshot and can be replaced. Revision-matched selection, exclusive groups and owned-payload preparation are supported; see CHEATS.md. Cheat effects and backend compatibility remain title-specific.

Per-title and global options are sparse, versioned records under
`_nds/dsi-frontend/games/<FNV64 identity>.ini`. `content=sd:/...` is verified
against the full normalized identity; global defaults use `content=defaults`.
A matching backup recovers damaged records and remains available when saving
later edits. Unreadable records, different identities and unsupported versions
are not overwritten. See retained third-party notices for the database's exact
revision and GPL terms.


## DSiWare

DSi-only/DSiWare headers select the separate DSiWare adapter. It reads public
and private save sizes from the extended header, enforces DSi mode/CPU/VRAM
requirements and Auto save sizing, and retains the selected slot. Existing
adjacent `Title.pub`/`Title.prv`, `Title.nds.pub`/`.prv` and `saves/` files are
recognized independently. Ambiguous paths or mismatching sizes stop preflight.
No save is moved or resized. New files default to `saves/Title.pub` and `.prv`;
slots 1–9 use `.pub1`/`.prv1` through `.pub9`/`.prv9`.

New public/private saves are separate empty FAT12 volumes with initialized
reserved FAT entries, two FAT copies and bounded cluster geometry. Supported
new sizes are powers of two from 4 KiB through 32 MiB. An exclusive staging
file is fully written before rename. Existing correctly sized saves are reused
without rewriting their contents. A later preparation failure can leave a
newly created valid save available for retry; it never replaces an existing one.

The adapter obtains actual 8.3 names for every existing FAT path component via
BlocksDS `FAT_getShortNameFor`. It supplies `APP_PATH`, public `SAV_PATH` and
`PRV_PATH` to nds-bootstrap, with the full selected `NDS_PATH` retained. Aliases
must fit its 62-byte buffers. Excessive folder nesting fails with a clear
message instead of truncating a path. Optional banner-save and Slot-1-mode
fields are explicitly cleared/disabled in this route.

## Auto VRAM and damaged configuration

VRAM Auto removes `BOOST_VRAM` from the shared INI.
The v2.17.0 parser converts this field directly to bool, so -1 incorrectly
enabled boosting. Explicit Off/On still write 0/1, and the DSiWare adapter's
required On remains explicit. CPU/DMA/async settings retain their own backend
Auto semantics. The exact backend source revision is recorded in the dependency lock.

Commit validates the existing INI before C-string parsing. Binary control bytes,
read failures, malformed records and oversized input stop the operation without
replacing configuration or handing off. Ordinary UTF-8, tabs and CR/LF remain supported.

## Compatibility controls and recovery

| Capability | Current contract |
| --- | --- |
| Retail mode, boosts, DMA, asynchronous reads, language, save slots/sizing, hotkey | Explicit global/per-title editors; effective values are written for that launch. |
| Donor ROM paths | Existing backend donor fields are preserved. Gloam does not identify a suitable donor, extract its code or supply donor games. A configured path alone does not prove suitability. |
| Legacy homebrew RAM disks | Not currently selectable. The homebrew route explicitly clears `RAM_DRIVE_PATH` and `RAM_DRIVE_SIZE` to prevent stale cross-application reuse. Editing the shared INI is not a working override for this route. |
| SD DSiWare | Official nds-bootstrap route with header-derived public/private saves; no selectable alternate Unlaunch SD-DSiWare route. Installed NAND titles use native requests separately. |
| AP patches and title-specific backend behavior | The packaged backend provides its own built-in handling. Gloam does not expose a separate external AP-patch picker or promise compatibility from the frontend alone. |
| Return | The selected backend/application owns the return contract. `QUIT_PATH` is a request; it cannot fix a backend that does not reach its exit path. |

Missing retail/homebrew backends can be repaired with desktop **Setup → Update
Gloam + backends**, or by restoring the matching files from `sd.zip`. For a
missing emulator/player, use **Add-ons**, then check the file handler's path.
BIOS requirements vary by application: use the installer's BIOS column and
selected-app details. Gloam cannot determine every emulator's internal firmware
failure from a successful handoff.

For save ambiguity or size conflicts, back up the files first and choose the
intended save/slot and correct title options. Gloam never silently resizes or
replaces an existing save. For a launch that reaches a black screen, record the
route, backend version, boot environment and exact title revision; try defaults
before changing multiple options. Do not treat this as proof the save is bad.

Older homebrew requiring a RAM disk needs a separately verified launch route;
donor auto-configuration and alternate SD DSiWare routes remain explicit gaps,
not controls hidden in Simple settings. Flashcart/DLDI loader work is outside
this DSi-SD launcher's current scope.
