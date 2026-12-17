---
title: Motion & splash
---

<div class="walk sd-guide" markdown="1">

<p class="walk-kicker">THEME STUDIO &nbsp; / &nbsp; 06 OF 08</p>

# Add motion while browsing or at startup

**Motion** changes small details in the browser. **Startup splash** plays an intro when Gloam starts. You can use either or both.

<section class="walk-step" markdown="1">
<div markdown="1">

## Add a header accent

In **Motion**, use **Import header GIF / PNG…**. Try the `theme/icons/folder.png` you made earlier. A PNG stays still. For animation, choose a GIF and click **Play header accent**. Use **Stop header accent** to finish.

Look immediately left of the battery. Gloam displays the image at 16 × 16. Studio keeps up to eight frames. An interval of 12 ticks gives each frame about 0.2 seconds.

Scroll down, set **Selection feedback** to **pulse** and click **Play selection feedback**. Watch the left edge of the selected item. Reduced motion holds the first header frame and disables the pulse.

</div>

[![Header accent preview showing a single folder image beside the battery](../images/theme-studio/accent.png)](../images/theme-studio/accent.png)

</section>

## Build a two-screen intro

1. Open **Startup splash → Open splash designer**. A separate desktop window opens. Leave Studio running.
2. In **Top**, click **File…** and choose `theme/backgrounds/top.png` from the project. In **Bottom**, use `theme/backgrounds/bottom.png`.
3. In **Top overlay**, choose `theme/icons/folder.png` for practice. Try **fade** for **Motion preset**. You can replace the folder with your own logo later.
4. Click **Build & preview**. Try **Reduced motion / still frame** and **Simulate startup ready after 0.5 s**. The preview is silent. **Stop preview / return to editing** takes you back.

[![Splash Builder with four layer tabs, fade controls and the two-screen preview of Night Tide](../images/theme-studio/designer.png)](../images/theme-studio/designer.png)

<section class="walk-step" markdown="1">
<div markdown="1">

## Include the splash in your theme

Click **Save & close designer** before switching projects. Back in Studio, click **Build saved splash into theme**. Look for **Included splash** and a byte count.

Repeat that last build after each change. The editable splash and the `splash.gsp` that goes into your ZIP are separate files.

Already have a `.gsp`? Use **Import prepared .gsp…** instead.

</div>

[![Startup splash panel showing Included splash after the saved project was built](../images/theme-studio/splash.png)](../images/theme-studio/splash.png)

</section>

[More about layers, timing and splash audio](https://github.com/nextcode4u/gloam-shell-theme-directory/blob/main/docs/STARTUP_SPLASHES.md)

<nav class="walk-next" markdown="1" aria-label="Theme Studio chapters">

[← Fonts & sound](sound.md)

[Checks & export →](export.md)

</nav>
</div>
