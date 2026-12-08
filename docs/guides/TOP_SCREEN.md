# Top-screen content

Open **START → Appearance → Top screen**. The same choices are available in
desktop SD Setup → Settings. This setting is global. Bottom-screen view, icon
size and labels stay independent per tab.

| Choice | Content |
| --- | --- |
| Theme | Follow the selected theme's composition. |
| Neighbors | Show the previous, selected and next cover. |
| Smart | Adapt automatically: Home shortcuts on Home, a folder summary while browsing folders, and title context for files. |
| Named layouts | Use Sidebar, Sidebar left, Poster, Scene, Spotlight, Gallery, Journal, Panorama, Dossier or Portrait with the active theme's artwork and styling. |

Choose **Theme** to put the theme back in charge of the layout and content, including
any theme-defined presets. A named layout doesn't modify the theme, and switching
themes keeps your choice. Scene uses the theme's dedicated backdrop when available.

Y switches to a themed item details panel and back without moving the tabs.
L/R cycle tabs. In the SELECT menu, **Browse & shortcuts → Choose tab** opens the
tab picker. Neighbors
and Smart put tabs along the bottom of the top screen. Named layouts can put them
at the side, above or below the artwork. The bottom browser and touch targets
stay the same. Cover preview Off avoids image loading, and Reduced motion keeps
scrolling labels static.

Context describes configured options and file presence, not a successful game
boot. The actual launch still validates headers, handlers and backend support.
Recent requests do not prove gameplay and are not playtime records. NAND saves
and application-managed emulator saves are not inspected or modified here.

## Optional title details

In desktop SD Setup, open **Artwork**, scan a collection, select a file/folder,
then choose **Edit title details**. Enter fields or import a JSON object with
`title`, `developer`, `genre`, `year` and `description`. Import fills the editor
for review; **Save details** writes the sidecar, and **Cancel** closes without
saving. Existing files receive a setup backup; external edits require reopening
before saving.

For a file `Example.nds`, the sidecar is `Example.nds.gloam.ini`. A folder uses
`folder.gloam.ini` inside that folder. Both are optional UTF-8 text files:

```ini
version=1
title=Example title
developer=Example studio
genre=Adventure
year=2026
description=A short description of this title.
```

Limits are 95 UTF-8 bytes for title, 63 for developer, 47 for genre, four digits
for a nonempty year, and 255 bytes for description. The whole file must fit in
2 KiB. Values occupy one line; comments start with `#` or `;`. Unknown or
duplicate fields, unsupported versions, invalid UTF-8, control characters and
oversized files discard the optional metadata without blocking launch. Incomplete
reads and SD errors also discard it; missing fields stay empty. Metadata never
renames content, replaces covers or changes associations. Normal browsing and PC search omit these sidecars; the ROM organizer
moves them with their content.

No metadata service is contacted automatically. Authors can supply their own
text or import details they have permission to use. Native banner names remain
independent of an optional descriptive title.

Save summaries distinguish absent files from failed SD checks. “Check failed”
means Gloam could not determine the save state; it does not mean the save is missing.

## Preparation and cost

No whole-library scan, artwork prefetch or metadata import runs at boot. After a
selection settles for seven frames, the controller prepares bounded state in
separate steps. Metadata is read once per selection; missing or malformed files
are not retried each frame. Rendering reads prepared state only. Launch-handler and save details are read
only when a details view needs them; cover views leave that work pending until Y.

Nearby covers reuse the existing three-image Shelf cache, not another image
bank. If the bottom browser is Shelf, its visible neighbors take cache priority;
top-screen summary cards outside that window retain their icons. Current-folder summaries inspect at most the 512 published entries, never
descendants. Changing selection cancels pending image work and clears its text
snapshot. Recovery ignores these presets and optional metadata. Physical-device
latency and memory measurements are still needed alongside host checks.

## Older development settings

Saved user choices for Context, Folder overview and Home activity load as Smart;
Layout only loads as Theme. Existing theme layouts and explicit theme-defined
content presets keep their behavior. Saved numeric IDs are unchanged.
