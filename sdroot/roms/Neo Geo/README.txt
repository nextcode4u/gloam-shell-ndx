Neo Geo
========================================

SD folder: /roms/Neo Geo/

Content: .neo

Application: NeoDS (argv-enabled BlocksDS build)

Argv in the audited upstream build: direct. Accepts argv[1], spaces and nested
folders. Reads DSi SD directly without nds-bootstrap or a RAM disk.

Firmware: NeoDSConvert embeds the owner-supplied BIOS in each .neo game. The
player reads no separate BIOS file. Convert original arcade ZIPs first.

Add-on package: direct upstream download with shared installer; terms:
Noncommercial NeoDS/Cyclone/DrZ80; retained SDK notices.

Experimental download; select this application explicitly using --only /
-Only. DSi-mode emulation passed direct launch, pause/resume and save/config
reload. Physical DSi, audio quality and loader return remain unverified. Use
Save before exiting.

Upstream: https://github.com/nextcode4u/NeoDS
Release: https://github.com/nextcode4u/NeoDS/releases/tag/v0.3.0-rc.1

Neo Geo arcade content; Neo Geo Pocket uses NGPDS separately. The emulator
writes .cfg saves/configuration beside the game.

Keep required companion files and saves together. Other emulator-supported
formats may need its own browser or a per-file application choice. Changing an
extension is not a file-format conversion.

Full setup and compatibility audit:
https://github.com/nextcode4u/gloam-shell-ndx/blob/main/docs/guides/ADDONS.md
