---
title: Checks & export
---

<div class="walk sd-guide" markdown="1">

<p class="walk-kicker">THEME STUDIO &nbsp; / &nbsp; 07 OF 08</p>

# Check your theme and export a ZIP

## Try a crowded screen

Click **Two screens**. Pick **File browser**, then **grid** from the preview controls. Set **Grid zoom** to **10 × 6** and **Focus** to **59**. Focus starts at zero, so this selects the last of 60 tiles. The two densest grids hide labels.

[![Preview toolbar set to a 10 by 6 grid with Focus 59 on the final tile](../images/theme-studio/dense.png)](../images/theme-studio/dense.png)

Click **Reset preview** to return to your theme’s view and clear temporary grid, focus, guide and zoom choices. Check the folder names, tab highlight and button hints. Switch to **Settings** and look for text blending into the background.

<section class="walk-step" markdown="1">
<div markdown="1">

## Run the checks

Click **Check theme**. Studio saves pending artwork and manifest edits, then opens **Publish**. Read any errors and return to the named section to fix them. Run the check again.

If Studio reports missing icons or components, check those slots. You can use **Fill missing slots** or keep the built-in fallback where available.

Before sharing, add source links under **Project** and include required license texts with **Add a full license / credits file…**. Keep notices from imported themes.

</div>

[![Publish showing no blocking format errors, the manifest size and the export controls](../images/theme-studio/checks.png)](../images/theme-studio/checks.png)

</section>

## Export the installable theme

Click **Export ZIP** at the top or **Export runtime ZIP** under **Publish**. Open **Publish → Open exports folder** to find `night-tide.zip`. Your browser may save another copy in Downloads.

Open the ZIP and look for `_nds/dsi-frontend/themes/night-tide/theme.ini`. Studio rebuilds `assets.gfx` during export. You can skip **Prepare assets.gfx** for a normal export.

Keep the working folder. The ZIP leaves out your editable layers, original imports and project history.

<details markdown="1">
<summary>Check theme passed but Export ZIP failed</summary>

If Publish shows **Complete project details**, click it to jump to the missing field. Fill in **Author** and **Asset terms**, click **Save project details** and retry. If you edited during a save, wait for it to finish and save again. Read **Activity / checks** at the bottom for the exact message.

</details>

<details markdown="1">
<summary>Do I need the Native renderer check?</summary>

No. **Two screens** gives you an approximate preview. If you already have a trusted Gloam host preview tool for your PC, choose it under **Publish → Native renderer check** and click **Render with local Gloam host tool**. Use **Back to editor** when done. This check uses the theme’s saved browser view and icon size. Temporary choices above the preview don’t carry over. Check the actual layout on your DSi.

</details>

<details markdown="1">
<summary>What does Manifest do?</summary>

**Manifest** shows `theme.ini` as text. You can finish this guide without editing it. If you edit the text directly, choose **Apply INI** and check the theme again. Keep credits under **Project** because visual edits can rewrite the file.

</details>

<nav class="walk-next" markdown="1" aria-label="Theme Studio chapters">

[← Motion & splash](motion.md)

[Install & recover →](install.md)

</nav>
</div>
