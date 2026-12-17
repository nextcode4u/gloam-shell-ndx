---
title: Fonts & sound
---

<div class="walk sd-guide" markdown="1">

<p class="walk-kicker">THEME STUDIO &nbsp; / &nbsp; 05 OF 08</p>

# Make text readable and add sound

These changes are optional. For Night Tide, leave **ui** and **heading** on **builtin** and try one short confirmation sound.

<section class="walk-step" markdown="1">
<div markdown="1">

## Try a different heading

Open **Typography**. Under **Convert TTF / OTF**, choose **heading** for **Role**. Click **Choose source font and convert…** and select a font you have permission to use.

Check small text in the **Settings** preview. If letters don’t fit, reduce **Font size** or adjust **Baseline**. Body text has 12 pixels of height and headings have 12 to 16.

Already have a prepared font? Choose the role, then **Import prepared DSFONT…**.

</div>

[![Typography showing the built-in fonts and controls for converting a font](../images/theme-studio/fonts.png)](../images/theme-studio/fonts.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Add a confirmation sound

Open **Audio** and set **Role** to **confirm**. Use **16000** for **Output rate**, **0** for **Start seconds** and **0.5** for **Length seconds**.

Click **Choose audio and convert…** and select a short WAV you own. Listen to the result. Use **cursor** for moving through items and **back** for cancelling.

On the DSi, turn on **Audio → Theme sounds** and check **Sound volume**.

</div>

[![Audio conversion set to confirm at 16000 Hz with a half-second clip](../images/theme-studio/confirm.png)](../images/theme-studio/confirm.png)

</section>

## Add music that loops

Choose **music** as the role. Start with 12 seconds at 16000 Hz. Pick a section where the end flows into the beginning. Try a short **Loop crossfade seconds** value, then listen across the join.

For music on the DSi, set **Background music → Theme** and check **Music volume**.

<details markdown="1">
<summary>Why won’t the file convert?</summary>

PCM WAV works directly. For MP3, OGG, FLAC or M4A on Windows, install [FFmpeg through WinGet](https://winstall.app/apps/Gyan.FFmpeg). WinGet handles PATH automatically so Studio can find FFmpeg.

1. Save your project, close the Studio tab and press **Ctrl+C** in its PowerShell window.
2. Run this command in PowerShell.

    ```powershell
    winget install --id Gyan.FFmpeg --exact --source winget
    ```

3. Close PowerShell and open a fresh window. Run `ffmpeg -version`. If you see a version number, [reopen Studio](index.md#launch-on-windows), select the same working folder and try the audio file again.

If Windows doesn’t recognize `winget`, install or update [App Installer from the Microsoft Store](https://apps.microsoft.com/detail/9nblggh4nns1), reopen PowerShell and retry step 2.

</details>

<details markdown="1">
<summary>Why is the audio clip too large?</summary>

The converted music can use up to 1 MiB and each sound effect up to 64 KiB. If your clip is too large, lower the output rate or shorten the length. These limits apply to the converted audio, even if the original MP3 is tiny.

</details>

<nav class="walk-next" markdown="1" aria-label="Theme Studio chapters">

[← Icons & controls](artwork.md)

[Motion & splash →](motion.md)

</nav>
</div>
