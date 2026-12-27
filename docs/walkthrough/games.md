---
title: Game options
hide:
  - toc
---

<div class="walk" markdown="1">

<p class="walk-kicker">ON YOUR DSi &nbsp; / &nbsp; 06 OF 08</p>

# Change one game’s settings

These steps apply to DS ROMs on your SD card. Emulators and installed DSiWare manage their own saves.

<section class="walk-step" markdown="1">
<div markdown="1">

## Open Launch options

Highlight a DS ROM on the card without launching it. Press <kbd>SELECT</kbd>, then use <kbd>R</kbd> to find **Launch options** (page 2). Choose **Title options** with <kbd>A</kbd>.

Use **Up** or **Down** to pick a row. **Left** and **Right** change it. <kbd>B</kbd> or <kbd>START</kbd> saves and returns to the menu.

**Careful with <kbd>Y</kbd>.** It resets **all** options for this title. To reset just one row, cycle it until **Default** appears.

</div>

[![Launch options on page 2 of SELECT, with Title options highlighted](../images/walkthrough/launch-b.png)](../images/walkthrough/launch-b.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Share one ROM without sharing progress

Highlight the ROM and press <kbd>SELECT</kbd> → <kbd>R</kbd> → **Save slots**.
The star marks the current save. Choose **Empty** and press <kbd>A</kbd> to
start a separate playthrough. Close the menu and launch the ROM.

Press <kbd>R</kbd> in the slot list to have Gloam ask
who’s playing each time you launch this ROM.

</div>

[![Dad has progress in slot 0 and Son has an empty slot 1](../images/walkthrough/slots-b.png)](../images/walkthrough/slots-b.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Name a save slot

Highlight a slot and press <kbd>X</kbd>. Tap the letters or use the D-pad
and <kbd>A</kbd>. The first letter and the letter after a space start
uppercase. Use **Shift** or <kbd>X</kbd> to change case.

To fix a typo, tap the name where you want to edit it or move the cursor
with <kbd>L</kbd> and <kbd>R</kbd>. Press <kbd>Y</kbd> for backspace.
Tap **Save** or press <kbd>START</kbd> to finish. <kbd>B</kbd> cancels.

</div>

[![Save slot keyboard with the cursor after Dad](../images/walkthrough/slot-name-b.png)](../images/walkthrough/slot-name-b.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Copy progress to another slot

Highlight the save you want to keep and press <kbd>Y</kbd>. Choose the
destination with <kbd>A</kbd>. Check both numbers before pressing <kbd>A</kbd>
again. Gloam [backs up an occupied destination](../guides/GAME_LOADING.md#copying-and-backups)
before replacing it. Select the new slot to play the copy.

</div>

[![Slot 1 contains a copy while slot 0 remains active](../images/walkthrough/slots-copy-b.png)](../images/walkthrough/slots-copy-b.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Switch slots through Title options

Save in the game first. In **Title options**, highlight **Save slot** and note the current number. If you’re on slot 0, press **Right** until you see **1**. Leave **Save size** alone.

Press <kbd>B</kbd> to save, then <kbd>B</kbd> again to close the actions menu. Press <kbd>A</kbd> to start the game.

Each slot has its own save file. A fresh slot starts a new game. Switching slots keeps your existing progress in the original slot.

</div>

[![Save slot set to 1 with Save size still at its default](../images/walkthrough/slot-one-b.png)](../images/walkthrough/slot-one-b.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Return to Gloam from a game

Check **In-game menu** in Title options for your button combination. The default is <kbd>L</kbd> + **Down** + <kbd>SELECT</kbd>.

Save in the game first. During a supported nds-bootstrap game, hold those buttons together, then choose **Quit Game**. Return support varies by title. Emulators and homebrew have their own exit controls.

</div>

[![In-game menu selected in Title options](../images/walkthrough/hotkey-b.png)](../images/walkthrough/hotkey-b.png)

</section>

<section class="walk-step" markdown="1">
<div markdown="1">

## Choose cheats for one title

Open <kbd>SELECT</kbd> → **Launch options → Title cheats**. Press <kbd>A</kbd> to open a group or toggle a code. Read the description on top. Press <kbd>B</kbd> to save. Press <kbd>B</kbd> again to close the menu, then launch the game.

In **Title cheats**, <kbd>Y</kbd> turns off all codes for this game. If nothing is listed, check that the [cheat database](../guides/CHEATS.md) contains your exact game revision.

</div>

[![Title cheats selected on the Launch options page](../images/walkthrough/cheats-b.png)](../images/walkthrough/cheats-b.png)

</section>

<details markdown="1">
<summary>My progress looks like it disappeared</summary>

Before saving again, check **Save slot**. Choose your previous number, usually **0**, then press <kbd>B</kbd> twice and relaunch. A slot is a separate save file, so switching slots doesn’t copy your progress.

If you see a warning about several saves, back them up before moving anything. [How Gloam finds saves](../guides/GAME_LOADING.md) explains which files it looks for.

[![Default save slot 0 selected in Title options](../images/walkthrough/title-b.png)](../images/walkthrough/title-b.png)

</details>

<details markdown="1">
<summary>What does “Default” mean?</summary>

The game follows your shared settings until you override a row. Check **Launch options → Launch settings** to see what Gloam will request. If you need to change defaults for many games, use Advanced settings → **Games & Apps → Game defaults**.

</details>

<details markdown="1">
<summary>What if a game won’t start?</summary>

If you see a **missing DSi binaries** warning, press <kbd>Y</kbd> to try DS mode once, <kbd>B</kbd> to go back or <kbd>X</kbd> to remember DS mode for this game. Older versions may switch automatically.

To undo the saved choice, open **Title options → Run mode**, choose **Auto** and press <kbd>B</kbd>. DSi features need a complete copy of the game.

For a repeatable error, try **Launch options → Launch once with logging** and see [where to find the log](../guides/GAME_LOADING.md).

</details>

<nav class="walk-next" aria-label="Walkthrough pages" markdown="1">

[← Themes & sound](themes.md)

[Next · Covers & apps →](artwork.md)

</nav>

</div>
