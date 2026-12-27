---
title: Search
hide:
  - toc
---

<div class="walk" markdown="1">

<p class="walk-kicker">ON YOUR DSi &nbsp; / &nbsp; 03 OF 08</p>

# Find a game by name

Search uses a list of files called an **index**. Try part of a filename. We’ll use **lunar** to find two ROMs and a song.

<section class="walk-step" markdown="1">
<div markdown="1">

## Open the keyboard

From **Games**, press <kbd>X</kbd>. If you see **No search index**, open the instructions below.

Tap letters on the lower screen, or move with the D-pad and press <kbd>A</kbd> for each letter.

The bottom row has a period, a slash, **Space**, **Backspace** and **Search**. Tap the magnifying glass or press <kbd>X</kbd> to search. Press <kbd>Y</kbd> to erase the last character. Lowercase letters match uppercase letters too.

</div>

[![Search words with lunar entered and Tab in the upper right](../images/walkthrough/search-b.png)](../images/walkthrough/search-b.png)

</section>

<details markdown="1">
<summary>How to build or refresh the search index</summary>

[![The top screen shows No search index and points to Library in desktop Setup](../images/walkthrough/no-index-t.png)](../images/walkthrough/no-index-t.png)

You can still browse your folders. Prepare the index once, then refresh it when your files change.

1. Power off the DSi and put the SD card in your computer.
2. In [Windows SD Setup](../INSTALL.md), select the card and open **Library → Build / refresh search index**.
3. Wait for it to finish, eject the card and put it back in the DSi. Start Gloam and try <kbd>X</kbd> again.

Without an index, browse a folder and hold <kbd>Y</kbd> while pressing **Up** or **Down** to jump by letter.

</details>

<section class="walk-step" markdown="1">
<div markdown="1">

## Open a result or find its folder

Move with **Up** or **Down**. If two files have the same name, check the folder shown on the top screen. Press <kbd>A</kbd> to launch, or <kbd>Y</kbd> to jump to the item in its folder. From there you can press <kbd>SELECT</kbd> to [add a favorite](favorites.md).

Each page holds up to 16 matches. Use <kbd>L</kbd> or <kbd>R</kbd> for more pages. Press <kbd>X</kbd> or tap your search words to edit them. Press <kbd>B</kbd> to leave Search.

</div>

[![Two ROMs matching lunar in the Games tab](../images/walkthrough/matches-b.png)](../images/walkthrough/matches-b.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Look beyond this tab

**Tab** searches the whole library assigned to that tab, including subfolders. Press <kbd>SELECT</kbd> or tap **[Tab]** to switch to **All**, then press <kbd>X</kbd> to run the search again.

Now the song appears too. **All** covers Games, Apps, Media and configured folder tabs. Searching from Home, Files or System starts with this wider scope.

</div>

[![All adds Lunar Waltz.mp3 to the two game results](../images/walkthrough/all-b.png)](../images/walkthrough/all-b.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Search just the open directory

Open **Games → Nintendo DS → E**, then press <kbd>X</kbd>. Press
<kbd>SELECT</kbd> twice, or tap **[Tab]** and then **[All]**, until you see
**[Dir]**. Check the folder path on the top screen.

Enter your words and press <kbd>X</kbd>. Leave the search blank to list
every indexed file directly inside **E**. Files in **E/Extras** and **E2**
stay out of the results.

Press <kbd>SELECT</kbd> again to return to **Tab**. Your words stay in place.
Press <kbd>X</kbd> to search again. In Files, **[Dir]** is available inside
configured libraries.

</div>

[![Directory results for the E folder](../images/walkthrough/directory-b.png)](../images/walkthrough/directory-b.png)

</section>

## When a search comes up empty

1. **Check the scope.** Searching Games for a song won’t find it. Try **All**, then press <kbd>X</kbd> to run the search again.
2. **Use part of the filename.** A game’s displayed title may differ. Try `atlas` or `lunar nintendo`. Folder names count and the words can be in any order.
3. **Check what’s on the card.** If you can open a new file by browsing but can’t find it here, refresh the index. Do the same if an old result says the file moved.
4. **Check [browser filters](system.md#find-a-hidden-file)** if a file is missing in both places.

<details markdown="1">
<summary>I get “No matching files” even though the file exists</summary>

In this example, `waltz` returned zero results because the top screen says **This tab’s library** and shows `sd:/roms`. The song is in Media. Switch to **All** and run the search again.

[![No matching files while searching only sd:/roms](../images/walkthrough/empty-t.png)](../images/walkthrough/empty-t.png)

</details>

<details markdown="1">
<summary>What does Search skip?</summary>

**All** only includes the indexed folders. It won’t find files elsewhere on the card. Try **Files** for those. Use [System](system.md) for installed DSiWare and cartridges. The index also skips save files, BIOS folders and most cover images.

An empty search lists every indexed file in the current scope. Three or more letters usually narrow a search faster. The keyboard has Latin letters, digits and basic punctuation. For Japanese titles, try a Latin folder name. Queries can use up to 63 bytes, enough for 63 basic English letters or digits.

</details>

<nav class="walk-next" aria-label="Walkthrough pages" markdown="1">

[← Favorites & Home](favorites.md)

[Next · Views & controls →](views.md)

</nav>

</div>
