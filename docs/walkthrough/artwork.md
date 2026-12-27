---
title: Covers & apps
hide:
  - toc
---

<div class="walk" markdown="1">

<p class="walk-kicker">ON YOUR DSi &nbsp; / &nbsp; 07 OF 08</p>

# Change covers, icons and apps

The cover is the picture on the top screen. The browser icon is the smaller picture next to a name. You can change them independently.

<section class="walk-step" markdown="1">
<div markdown="1">

## Pick the item first

Highlight the file or folder you want to customize. Press <kbd>SELECT</kbd> and find **Item & artwork** with <kbd>L</kbd> or <kbd>R</kbd>. Select **Choose cover image** with <kbd>A</kbd>.

Use **Choose browser icon** instead for a small icon. It takes a 32×32 PNG up to 64 KiB. List view hides these icons.

</div>

[![Item & artwork page with Choose cover image highlighted](../images/walkthrough/cover-b.png)](../images/walkthrough/cover-b.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Find the picture on your card

Press <kbd>A</kbd> to open folders and <kbd>B</kbd> to go up one level. Highlight a PNG or JPEG and check its preview above. Press <kbd>A</kbd> to use it or <kbd>START</kbd> to cancel. After applying, dismiss the message and press <kbd>B</kbd> to leave the actions menu.

Keep the picture in its folder. Gloam remembers its location. Use an image no larger than 512×512 and 1 MiB.

</div>

[![Choose cover with Moon.png selected inside the media folder](../images/walkthrough/picker-b.png)](../images/walkthrough/picker-b.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Check the top screen

Return to the file. If you still see details, tap <kbd>Y</kbd>. Check that **Appearance → Cover preview** is on. Leave the file selected for a moment while its picture loads.

To undo the choice, press <kbd>SELECT</kbd> → **Item & artwork → Clear cover assignment**. Gloam will look for artwork automatically again. It leaves the original image on the card.

</div>

[![Lunar Atlas cover above the game browser](../images/walkthrough/games-t.png)](../images/walkthrough/games-t.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Choose an app for just one file

If the wrong player opens a file, highlight it and press <kbd>SELECT</kbd> → **Launch options → Choose app for this file**. Browse to the player’s or emulator’s <code>.nds</code> file and press <kbd>A</kbd> to save the choice. The app must support opening a file directly.

Use **Clear application choice** to go back to automatic selection. **Browse & shortcuts → Edit file associations** changes rules for other files too.

</div>

[![Choose app for this file highlighted on Launch options](../images/walkthrough/handler-b.png)](../images/walkthrough/handler-b.png)

</section>

<details markdown="1">
<summary>Can I add covers without picking them one at a time?</summary>

Place `Lunar Atlas.nds.png` beside `Lunar Atlas.nds`. Keep the original file extension in the picture’s name. For a folder, place `cover.png` inside it. An image you picked manually takes priority. See [artwork and app choices](../guides/ITEM_PREFERENCES.md).

</details>

<details markdown="1">
<summary>How do I give a folder its own icon?</summary>

Put a **32×32 PNG up to 64 KiB** named `icon.png` inside it. For example, place `icon.png` and `cover.png` together in `sd:/roms/SNES/`. Go back to the parent folder and refresh to see the new icon.

The PNG can be hidden. **Show hidden** still controls which folders appear. If you already picked an icon manually, use **Clear browser icon** to switch back to automatic discovery.

</details>

<details markdown="1">
<summary>Where are my installed players?</summary>

For add-ons installed through Gloam, look in `/_nds/dsi-frontend/plugins/apps/`. An entry in **Apps** may just be a shortcut. If the folder is hidden, check [Show hidden](system.md#find-a-hidden-file).

</details>

<details markdown="1">
<summary>I cleared the cover, but the picture is still there</summary>

Gloam can still show a nearby image, a folder’s `cover.png` or artwork inside an MP3. **Clear cover assignment** only removes the choice you made in the picker. To hide previews, turn **Appearance → Cover preview** off.

</details>

<nav class="walk-next" aria-label="Walkthrough pages" markdown="1">

[← Game options](games.md)

[Next · Media & System →](system.md)

</nav>

</div>
