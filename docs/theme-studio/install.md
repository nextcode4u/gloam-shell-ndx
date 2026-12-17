---
title: Install & recover
---

<div class="walk sd-guide" markdown="1">

<p class="walk-kicker">THEME STUDIO &nbsp; / &nbsp; 08 OF 08</p>

# Try Night Tide on your DSi

Save the project and back up your SD card. Choose **one** installation method. You can practice the first method in an empty PC folder.

## Install from Studio

Under **Publish → Install theme on SD**, click **Browse…** and select the SD drive itself, for example `E:\`. For practice, select an empty folder outside the project. Click **Install this theme** and confirm the destination.

[![Install theme on SD with a folder picker, optional replacement checkbox and Install this theme button](../images/theme-studio/install.png)](../images/theme-studio/install.png)

If the ID is already installed, pick a different **Folder ID** to keep both themes. **Replace existing theme** saves the previous copy in your PC project under `exports/backups`. Installing leaves the active theme choice unchanged.

## Or use the ZIP

Extract the ZIP on your PC. Find **night-tide**, the folder directly containing `theme.ini`. Use [SD Setup → Themes → Import theme folder…](../sd-setup/themes.md) or copy **night-tide** into `_nds/dsi-frontend/themes/` on your card.

Check the path ends in `night-tide/theme.ini`. An extra folder between those names can hide the theme.

<section class="walk-step" markdown="1">
<div markdown="1">

## Try it on the console

1. Eject the card through Windows. Put it back in the DSi and start Gloam.
2. Open **START → Appearance → Theme**. Highlight **Night Tide** and press **X**. Wait for **Preview ready**.
3. Press **A** to apply, then **B** to return. To cancel during preview, press **B** instead.
4. Try moving through **Games**, switching tabs and opening Settings. Check the cursor, small text and audio. For the intro, set **Startup splash** to **Theme** and choose **Preview splash**.

The picture shows Night Tide in Gloam’s PC renderer. If you see a list on your DSi, [change the current tab’s view](../walkthrough/views.md) to **Grid**. Set **Top screen** to **Theme** for Spotlight.

</div>

[![Native Gloam renderer showing Night Tide with a grid of sample folders](../images/theme-studio/native.png)](../images/theme-studio/native.png)

</section>

## If something looks wrong

- **Old background or layout** — check personal wallpapers and [appearance overrides](../walkthrough/themes.md). Confirm you installed the newest export.
- **Hard to read** — preview and apply **Built-in**. If Gloam won’t start normally, hold **SELECT** while starting it to skip the custom theme.
- **Studio won’t resume** — reopen the original working folder in one instance. If you see a recovery prompt, back up the folder before restoring saved settings. **Reload project** reads the disk copy, so save pending work first.

Want to share it? Read the [community submission guide](https://github.com/nextcode4u/gloam-shell-theme-directory/blob/main/CONTRIBUTING.md) for preview and credit requirements.

<nav class="walk-next" markdown="1" aria-label="Theme Studio chapters">

[← Checks & export](export.md)

[First project →](index.md)

</nav>
</div>
