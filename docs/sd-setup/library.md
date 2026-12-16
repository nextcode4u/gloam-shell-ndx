---
title: Library
---

<div class="walk sd-guide" markdown="1">

<p class="walk-kicker">WINDOWS SD SETUP &nbsp; / &nbsp; 03 OF 08</p>

# Add ROMs and make them searchable

A ROM is a game file. By default, Gloam shows files from the `roms` folder under the **Games** tab.

## Copy a ROM

1. On **Setup**, click **Open SD folder**. Open **roms** and create **Nintendo DS** inside it if needed.
2. Copy one of your own Nintendo DS ROMs (`.nds`) there. Our example is `roms/Nintendo DS/Lunar Atlas.nds`.
3. On your DSi, open **Games → Nintendo DS** to find it. If you changed the starting folders, check **Library → Games, Apps and Media folders** first.

Keep homebrew apps in `apps` with their support files. Put books, music and videos in `media/books`, `media/music` and `media/videos`. [Check which player you need](addons.md).

## Prepare search

On **Library**, click **Build / refresh search index** after copying, renaming or [sorting](organizer.md) files. Wait for the file count and date to update. You can browse folders without this step.

[![Library showing the last index count, refresh button and expandable Games, Apps and Media folders](../images/sd-setup/library.png)](../images/sd-setup/library.png)

[![Activity confirming three example files indexed and reporting skipped support files](../images/sd-setup/index.png)](../images/sd-setup/index.png)

On the DSi, press **X** in **Games** and enter part of the filename, such as **lunar**. If you get no results, [check the search area and limits](../walkthrough/search.md). Only configured library and folder tabs are indexed.

## Add a shortcut to a folder

Scroll down to **Add or change a folder tab**. Choose **+ New folder tab**, type **Nintendo DS** as the label and keep the suggested ID or use a unique short ID like `nds`. Click **Choose folder…**, pick the Nintendo DS folder on your card, then **Save folder and tab**. Restart Gloam and use **L/R** to reach the new tab.

[![New Nintendo DS tab with ID nds pointing to roms/Nintendo DS](../images/sd-setup/tabs.png)](../images/sd-setup/tabs.png)

## Group favorites on Home

Under **Named Home collections**, choose **+ New collection**. Leave the ID blank for a new group, enter a label like **Weekend**, then click **Choose files…**. Select files already on the card and click **Save collection**. Restart Gloam and look under [Pinned items on Home](../walkthrough/favorites.md#make-room-for-your-pins).

[![Weekend collection with a single game path and controls to choose files, save or remove the collection](../images/sd-setup/collections.png)](../images/sd-setup/collections.png)

Up to eight collections share 32 distinct targets. To change one, select it and edit the list, one path per line. **Remove selected collection** keeps the ROMs and saves.

<details markdown="1">
<summary>How do I change the folders or choose which app opens a file?</summary>

Expand **Games, Apps and Media folders**, choose your starting folders and click **Save library folders**. Move existing files separately in Explorer.

For a custom emulator, scroll to **Emulator / player association**. Choose an existing profile or **New emulator / player**. Enter its name, ID and extensions without dots, for example `gb,gbc`. Use **Browse / import…** to choose the app and set its **Preferred content folder**. Click **Save file handler**.

[![GameYob profile showing its extensions, application path and preferred folder field](../images/sd-setup/handler.png)](../images/sd-setup/handler.png)

**Copy ROMs / media into folder…** copies selected files to the content folder you entered. For formats several apps share, keep each system in its own folder. [More on file handlers](../guides/EMULATORS.md).

</details>

<nav class="walk-next" markdown="1" aria-label="SD Setup chapters">

[← Add-ons](addons.md)

[Artwork →](artwork.md)

</nav>
</div>
