MSX
========================================

SD folder: /roms/MSX/

Content: .msx, compatible .dsk

Application: ColecoDS, for MSX1

Argv in the audited upstream build: direct.

Firmware: ColecoVision requires coleco.rom; Sord M5 requires sordm5.rom (JP)
or sordm5p.rom (PAL). MSX1 has built-in C-BIOS for cartridges, without
BASIC/cassette/disk support. Additional machine BIOS files are user-supplied.

Add-on package: available; terms: Noncommercial redistribution with retained
author/component notices.

Upstream: https://github.com/wavemotion-dave/ColecoDS
Release: https://github.com/wavemotion-dave/ColecoDS/releases/tag/11.1

ColecoDS accepts 360 KiB and 720 KiB raw MSX1 disk images. For .cas tapes, use
the emulator browser or a per-file override.

Keep required companion files and saves together. Other emulator-supported
formats may need its own browser or a per-file application choice. Changing an
extension is not a file-format conversion.

Full setup and compatibility audit:
https://github.com/nextcode4u/gloam-shell-ndx/blob/main/docs/guides/ADDONS.md
