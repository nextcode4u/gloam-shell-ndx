---
title: Updates & recovery
---

<div class="walk sd-guide" markdown="1">

<p class="walk-kicker">WINDOWS SD SETUP &nbsp; / &nbsp; 08 OF 08</p>

# Update or repair an existing card

Back up your card, then [open SD Setup and select the drive](index.md#select-the-card-and-check-it). Check its letter each time you reconnect it.

## Choose the right update

On **Setup**, click **Check SD format** first. For a normal update choose **Update Gloam + backends**. This updates Gloam, its game loaders and unchanged bundled themes. It keeps settings, saves and customized themes.

[![Setup showing the full update and BOOT.NDS-only buttons next to Install / repair setup](../images/sd-setup/format.png)](../images/sd-setup/format.png)

- **Update BOOT.NDS only** changes just the launcher. Use it when the [release notes](https://github.com/nextcode4u/gloam-shell-ndx/releases/latest) say that’s enough.
- **Install / repair setup** fills missing setup files and replaces `BOOT.NDS`.
- **Emulators and players** have a [separate update step in Add-ons](addons.md#install-or-update). Refresh [community themes](themes.md) separately too.

## Back up your choices

On **Maintenance**, click **Export configuration…** and save the `.dsconfig` file on your PC. Save pending settings first. This includes settings, favorites, tabs and game preferences. Keep a separate copy of games, saves, apps, emulator profiles, BIOS files, themes and music.

[![Maintenance controls for configuration backups, setup checks and restoring console settings](../images/sd-setup/maintenance.png)](../images/sd-setup/maintenance.png)

To transfer your choices, back up the destination, choose **Import configuration…** and select the saved file. Keep the same game paths on both cards so shortcuts work.

## Read the results

Click **Check setup** on **Maintenance**. This reads the card without changing it. Scroll through **Setup health** and read **Details** and **Action** for each issue.

[![Separate health rows for BOOT.NDS, retail and homebrew loaders, Slot-1 and shared fonts](../images/sd-setup/health.png)](../images/sd-setup/health.png)

**Using v1.6.1?** If the table shows `System.Object[]`, read the individual results in **Activity** at the bottom of the window. The screenshot shows the [fixed table](https://github.com/nextcode4u/gloam-shell-ndx/commit/092ff7d).

- **Missing loader** — run **Update Gloam + backends**, then check again.
- **Missing font or bundled language** — choose **Repair shared assets**. For a custom language, use **Import language pack…** with its original files, then select **Interface language** in Settings and save.
- **Optional** means some apps are absent. Install only those you need. **Not measured** means no console timing report was found. Neither requires a reinstall.

<details markdown="1">
<summary>What if a download fails?</summary>

Check your internet connection and free space on both the PC and SD card. Reopen SD Setup, select the card again and retry. If verification keeps failing, stop and save the exact message for support.

</details>

<details markdown="1">
<summary>How do I undo a settings change?</summary>

For unsaved changes use **Settings → Reload from SD**. For saved changes, **Restore last console settings** uses a previous console settings file if available. Confirm only if you want to replace the current settings. **Open setup backups** shows files backed up by Setup. [More about recovery](../guides/CONFIGURATION_BACKUPS.md).

</details>

Wait for **Activity** to finish, close Setup and eject through Windows. [Try Gloam on your DSi](../walkthrough/index.md) or [get help](../HELP.md).

<nav class="walk-next" markdown="1" aria-label="SD Setup chapters">

[← Themes](themes.md)

[First install →](index.md)

</nav>
</div>
