---
title: Add-ons
---

<div class="walk sd-guide" markdown="1">

<p class="walk-kicker">WINDOWS SD SETUP &nbsp; / &nbsp; 02 OF 08</p>

# Install an emulator or player

Start with [your card selected](index.md). Open **Add-ons** to see what’s already installed. You can skip this page for regular Nintendo DS games.

## Pick just the apps you need

1. Click **Clear** to untick the list. This keeps installed apps.
2. Click an app’s **name** to read its file types, folders and requirements on the right. For example, **GBARunner3** runs Game Boy Advance games. **GameYob (DSi)** is for Game Boy and Game Boy Color.
3. Tick **Get** beside the apps you want. Highlighting the row alone won’t select an app for installation.

[![GBARunner3 checked in the Get column with its installation status and required BIOS on the right](../images/sd-setup/addons.png)](../images/sd-setup/addons.png)

**Recommended** selects a starting set. **Select all** includes experimental apps. Read the terms before checking **Allow noncommercial apps** for apps that require it.

## Install or update

- **Install selected** adds missing files. Start here for a new app.
- **Check updates** compares the selected apps with the versions offered by Setup. **Update selected** replaces changed app files while keeping settings and saves. Updating Gloam itself skips this step.

Wait for **Activity** to finish. If it says **Completed with failures**, look for the failed names, click **Clear**, tick just those apps and retry.

## Check for missing BIOS files

A BIOS is system software some emulators need. **Installed** tells you the app is present. Read the **BIOS** column separately.

1. Click **Check installed BIOS / support**. This checks all installed apps, even unchecked rows.
2. For **Required - missing**, select that app and check the exact filename, size and folder. For the GBARunner3 example, put your own 16 KiB GBA BIOS at `_gba/bios.bin` on the card.
3. Run the check again. **Optional - missing** means you can try the app without that file.

[Look up BIOS requirements by system](../guides/ADDONS.md#free-replacements-and-remaining-firmware). Once ready, copy a compatible game into the app’s suggested folder and open it from **Games** on the DSi.

<nav class="walk-next" markdown="1" aria-label="SD Setup chapters">

[← First install](index.md)

[Library →](library.md)

</nav>
</div>
