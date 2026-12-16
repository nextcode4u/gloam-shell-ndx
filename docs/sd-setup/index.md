---
title: First install
---

<div class="walk sd-guide" markdown="1">

<p class="walk-kicker">WINDOWS SD SETUP &nbsp; / &nbsp; 01 OF 08</p>

# Set up a DSi SD card on Windows

Prefer the short version? [Quick install](../INSTALL.md).

Already using Gloam? [Update your card](maintenance.md) or jump to a task below. For a first install, you only need this page.

<details markdown="1">
<summary>What would you like to do?</summary>

<div class="walk-topics" markdown="1">

[Install an emulator or player](addons.md)

[Add games, tabs and search](library.md)

[Find or replace covers](artwork.md)

[Sort games into A–Z folders](organizer.md)

[Change views, sound or Simple lock](settings.md)

[Download and apply a theme](themes.md)

[Update, back up or fix a card](maintenance.md)

[Use Gloam on your DSi](../walkthrough/index.md)

</div>
</details>

## Before you start

Your DSi needs to be able to run homebrew from the SD card. If it can’t yet, start with the [DSi homebrew guide](https://dsi.cfw.guide/). SD Setup won’t install Unlaunch.

Turn off the DSi, insert the card in your PC and open **This PC**. Note the card’s letter and capacity. **Back up the whole card**, especially saves and any existing `BOOT.NDS`. Setup replaces that file.

## Open SD Setup

Open **Windows PowerShell** from Start. This command downloads and runs the [Gloam setup script](https://raw.githubusercontent.com/nextcode4u/gloam-shell-ndx/main/setup.ps1). Paste it and press **Enter**. Keep the window open while the installer starts.

```powershell
irm https://raw.githubusercontent.com/nextcode4u/gloam-shell-ndx/main/setup.ps1 | iex
```

<details markdown="1">
<summary>Prefer to download the tool yourself?</summary>

Download **addons.zip** from the [latest release](https://github.com/nextcode4u/gloam-shell-ndx/releases/latest). Right-click it, choose **Extract All**, then open **addon-installer → Start Gloam Setup.cmd**. Keep the extracted files together. You’ll still need internet for downloads.

For a manual install with **sd.zip**, follow [Install without the tool](../INSTALL.md#without-the-setup-tool).

</details>

## Select the card and check it

1. Click **Choose folder…** and select the drive itself, for example `E:\`. Use the letter you saw in **This PC**.
2. Click **Use folder** and check the path at the top. Every page uses that destination.
3. On **Setup**, click **Check SD format**. Read the message under the path.

The picture uses a **staging folder** on a PC so you can practice. For a real install, expect your SD drive here. Select any picture to enlarge it. On a phone, swipe across the enlarged picture to see the rest.

[![SD Setup with the folder picker above the format result and the install and update buttons](../images/sd-setup/format.png)](../images/sd-setup/format.png)

**Ready?** Continue below. If you see a warning or a blocked card, check the drive letter and adapter lock. Aim for FAT32, one MBR partition and 32 KiB clusters. Cards up to 32 GB can use smaller default clusters. Follow the [SD card guide](https://dsi.cfw.guide/sd-card-setup.html) before changing the format. Formatting erases the card. SD Setup never formats it.

<details markdown="1">
<summary>What does “Staging folder” mean?</summary>

You can practice in an empty folder on your PC. The checks here don’t tell you whether the SD card is formatted correctly. When ready, select the actual card and check it. For a blank card, copy the **contents** of the prepared folder onto the drive so `BOOT.NDS` sits at the top level. For an existing Gloam card, [update it directly](maintenance.md) to keep your settings.

</details>

## Install and try it

1. Leave **Include the bundled emulator and player pack** checked for a first setup. You can add more apps later. Games and proprietary BIOS files are separate.
2. Click **Install / repair setup** once. Watch **Activity** at the bottom. Wait until it finishes. If anything failed, [check the results](maintenance.md) before ejecting.
3. Click **Open SD folder**. You should see `BOOT.NDS` alongside `_nds`, `roms`, `apps` and `media`. [Copy a game and prepare search](library.md) now if you like.
4. Close Setup, wait for Windows to finish copying, then right-click the card in **This PC** and choose **Eject**. Put it back in the DSi and start **BOOT.NDS** using your homebrew launcher.

[Follow the illustrated DSi walkthrough →](../walkthrough/index.md)

<nav class="walk-next" markdown="1" aria-label="SD Setup chapters">

[← Quick install](../INSTALL.md)

[Add-ons →](addons.md)

</nav>
</div>
