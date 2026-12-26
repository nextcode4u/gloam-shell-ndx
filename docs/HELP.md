---
hide:
  - navigation
---

# Need a hand?

[Get help installing, updating or repairing an SD card](sd-setup/maintenance.md)

## I can browse my ROMs but Search can’t find them

[Check the search index and the selected tab](walkthrough/search.md). After moving or adding ROMs, refresh the index so Search can see the changes.

## Browsing pauses or artwork takes a long time

In Advanced Settings, open **Maintenance → SD speed test** and press **A**.
Leave the card inserted. Press **B** to cancel. The test writes and verifies
a temporary 1 MiB file, then removes it. It runs only when you ask.

Compare **Read** and **Write** in KiB/s. Higher is faster. The last two
numbers show the average and slowest reads from 32 scattered 4 KiB blocks.
Lower is better. A single slow read can interrupt browsing even on a card
with fast large transfers. These timings depend on the console and card.

**Export diagnostics** includes the latest successful measurements and
folder cache counters. Use **Refresh metadata** to reread a changed folder.
If the test reports a data mismatch, back up the card before testing again.

## A game or file won't open

For ROMs from other consoles, books or videos, install the matching app through
**Add-ons** in the Windows setup tool. Its list also shows whether a BIOS is needed.

[Emulator and file-type guide](guides/EMULATORS.md) · [BIOS requirements](guides/ADDONS.md#free-replacements-and-remaining-firmware)

## Gloam won't start normally

Hold **SELECT** while starting Gloam to skip custom themes, audio and automatic
launching. This keeps your saved preferences.

## Japanese names show question marks

Update Gloam and its shared files using the Windows setup tool. Replacing
BOOT.NDS alone won't restore missing fonts.

## System Settings or menu return shows a blank screen

If the screen goes white on a language-patched console, wait a moment, then press any button.
[Known issues](CURRENT_SUPPORT.md) explains the affected setups.

## Something else?

Share feedback or compare setups in the [Gloam discussion on Discord](https://discord.com/channels/1289261839804272712/1572766220594319360).

[Report a problem](https://github.com/nextcode4u/gloam-shell-ndx/issues).
Include your Gloam version, console, how you started it and what happened.

---

[Glossary](GLOSSARY.md) · [Detailed guides](README.md) · [Backups and recovery](guides/CONFIGURATION_BACKUPS.md)
· [Credits](../CREDITS.md) · [For contributors](../CONTRIBUTING.md)
