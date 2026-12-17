---
title: First project
---

<div class="walk sd-guide" markdown="1">

<p class="walk-kicker">THEME STUDIO &nbsp; / &nbsp; 01 OF 08</p>

# Make your first Gloam theme

We’ll make **Night Tide**, a dark blue theme with lavender icons. You can make the artwork in Studio and try it on your PC before touching an SD card.

Just want to install an existing theme? [Start with Community themes](../THEMES.md).

<details markdown="1">
<summary>Jump to a task</summary>

<div class="walk-topics" markdown="1">

[Pick colors and a layout](layout.md)

[Make two wallpapers](backgrounds.md)

[Draw icons and style tabs](artwork.md)

[Add fonts and sound](sound.md)

[Animate the header or make a splash](motion.md)

[Check and export a ZIP](export.md)

[Install, test or recover](install.md)

</div>
</details>

## Launch on Windows

1. Create an empty folder on your PC, for example **Documents → Night Tide**. Keep this folder for future edits.
2. Open **Windows PowerShell**. Paste the command below and press **Enter**. It downloads and runs the [Theme Studio launcher](https://github.com/nextcode4u/gloam-shell-theme-directory/blob/main/theme.ps1).

    ```powershell
    irm https://raw.githubusercontent.com/nextcode4u/gloam-shell-theme-directory/main/theme.ps1 | iex
    ```

3. If prompted, choose Python 3.10–3.13 with Tk or follow the installation prompts. Allow the launcher to prepare Pillow for image editing.
4. Select your empty folder when the picker opens. Leave PowerShell running while you work. Studio opens in your browser and saves to your PC.

If the tab stops responding after you close PowerShell, run the command again and reopen the same working folder. Use one Studio window per project.

## Name your theme

Choose **Project** on the left. The middle shows an example DSi. Scroll down the right panel for more controls. In a narrow window, the controls appear below the preview. Click **Back to workspace** to return. Click any picture in this guide to enlarge it.

[![Theme Studio showing the project sidebar, two DSi screens and Night Tide project details](../images/theme-studio/project.png)](../images/theme-studio/project.png)

1. Set **Folder ID** to `night-tide`. This becomes the installed folder and ZIP name. Use letters, numbers, hyphens or underscores without spaces. If the field turns red, press **Escape** to restore the saved ID.
2. Enter your **Author** name and **Asset terms**. Both are required for export. For your own private practice artwork you could enter “Personal use”. For shared themes, record the actual permissions and sources.
3. Click **Save project details**. Scroll down to **name** and enter **Night Tide**. Press <kbd>Tab</kbd> to finish the edit. This is the name shown to users. **header** can display a different title.
4. Click **Save** or press <kbd>Ctrl</kbd> + <kbd>S</kbd>. Look for **Saved locally** at the top.

## Stop and resume

Save first. Close the browser tab and press <kbd>Ctrl</kbd> + <kbd>C</kbd> in PowerShell. Next time, run the same command and select the folder containing `theme-project.json`. Keep the whole folder together, including your layers and original imports. Use **Open working folder** in the lower left if you forget where you saved it.

<details markdown="1">
<summary>Can I start with an existing theme?</summary>

Start in a fresh working folder. Scroll to **Project → Start from another theme**. Choose **Import theme ZIP…** for a single theme or browse to the folder containing `theme.ini` and click **Import folder**.

Import resets undo history. Studio keeps the previous theme in `imports`. Give your copy a new folder ID, keep the original credits and check permission before sharing.

</details>

[Advanced options and offline setup](https://github.com/nextcode4u/gloam-shell-theme-directory/blob/main/docs/THEME_STUDIO.md)

<nav class="walk-next" markdown="1" aria-label="Theme Studio chapters">

[← Community themes](../THEMES.md)

[Colors & layout →](layout.md)

</nav>
</div>
