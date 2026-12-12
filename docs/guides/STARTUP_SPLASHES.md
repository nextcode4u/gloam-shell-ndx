# Startup splashes

Gloam plays prepared `.gsp` packages on one or both 256×192 screens. Packages
contain static artwork, simple layer effects or converted frame animations, with
optional sound. They are loaded once; playback does not decode PNG/GIF images or
read frames from SD. All package memory is released before normal browsing.

Splash playback is available in Gloam 1.1.0 and later. The 1.0.0
release does not include these settings.

## On the console

START → Appearance includes these controls in Simple and Advanced settings:

- **Startup splash:** Off, Theme or Custom. Theme looks for `splash.gsp` inside
  the selected theme's folder. Custom tries the chosen SD file first.
- **Choose splash:** browse SD for a `.gsp`, see a two-screen still preview, and
  select it. This enables Custom without changing the theme.
- **Splash playback:** While loading ends as soon as initialization and the first
  browser scan finish. Play once allows the package's duration to finish. If loading
  takes longer, the last animation frame remains visible until browsing is ready.
- **Splash sound:** optional, off by default; uses UI sound volume. Theme music
  starts after the splash stops. Reduced motion uses the designated still frame
  and suppresses splash sound.
- **Preview splash** plays the selection without restarting. When startup playback
  is Off, it previews the active theme’s splash or the shared default. Press any
  button to return to settings.

Any button or touch skips startup playback and cancels a pending auto-launch.
Hold SELECT for recovery; it bypasses splash assets. SELECT held during startup
also requests recovery. Splash loading begins after SD mounting and preferences;
it cannot cover time spent in the bootloader or SD mounting itself. Initialization
has presentation checkpoints between stages and theme assets, so a slow SD read
can still interrupt animation briefly. No network initialization is required.

Missing or invalid Custom packages fall back to the theme, then
`/_nds/dsi-frontend/themes/default/splash.gsp`. The shared default folder has no
`theme.ini`, so it does not appear in the theme picker. The original
`/_nds/dsi-frontend/splashes/default.gsp` path remains a final fallback for older
installations. Theme also uses the default when it has no splash. If none is
valid, startup continues normally. A corrupt compressed frame encountered during
playback ends the splash and allows startup to continue.
Off and recovery do not load packages. Defaults are Theme, While loading and
sound off, including existing installations without splash preferences.

The supplied default uses both screens at 256×192, with all 64 frames at 20 fps
(3.2 seconds). It is an SD asset, not embedded in `BOOT.NDS`. Updating only the
binary does not install it; copy the default folder from the matching SD package.
The [source artwork and conversion command](../../assets/README.md) are included
for rebuilding. While loading can finish before the animation ends.

The settings records are `splash_mode=0|1|2`, `splash_once=0|1`,
`splash_sound=0|1` and `splash_path=sd:/...`. Configuration export/import includes
these records through the existing state file. User artwork stays in place.

## Included theme intros

The eleven bundled themes each include a 1.2-second, silent intro built from
that theme’s artwork and fonts. They use three single-frame layers with bounded
motion, each below 128 KiB; no full-screen frame sequence is needed. Select
**Startup splash → Theme**, then use **Preview splash** to try the active pack.
While loading can finish early; Play once shows the complete intro.

The shared default remains the fallback for Built-in or packs without a splash.
Copy the complete theme folders from the matching SD package to install the
intros; a `BOOT.NDS`-only update does not replace SD assets. The reproducible
[collection authoring tool](https://github.com/nextcode4u/gloam-shell-theme-directory/blob/main/tools/build_theme_splashes.py)
lives with the separate theme tools and supports `--gloam` for these packs.

## Creating a splash

The graphical Splash Builder, converter, contributor instructions and Python
tests live in the [theme-directory repository](https://github.com/nextcode4u/gloam-shell-theme-directory).
Follow its [splash authoring guide](https://github.com/nextcode4u/gloam-shell-theme-directory/blob/main/docs/STARTUP_SPLASHES.md)
to import artwork/animation, preview it and export a package. No theme INI edits
are needed: place `splash.gsp` in the theme folder, or select a custom file in Gloam.

Gloam owns playback, settings and the format contract below. Its native checks
use independent synthetic fixtures in `tests/splash_fixture.py`; building or
testing the launcher does not require a theme-directory checkout.

## Limits and format

Version 1 permits at most 2 MiB for the complete package, four layers, 120 frames
per layer and ten seconds of playback. A static 256×192 indexed screen costs about
48 KiB plus its 512-byte palette; a small animated overlay is cheaper than a
full-screen sequence. Two full-screen animations reach the size limit sooner.
The builder reports package size and rejects excesses; it does not silently reduce
frame rate, discard screens or change colour mode. Supported rates divide 60:
5, 6, 10, 12, 15 and 20 fps. GIF inputs are resampled by the builder. Prefer 15–20 fps for animation. Static
frames are drawn once; the player redraws only when a frame or effect changes.

All integers below are little-endian. Header (32 bytes): magic `GLOMSP01` (8),
total bytes (u32), IEEE CRC32 of bytes 16 onward (u32), duration and poster time
(u16 each, 60 Hz ticks), layer count (u8), three zero bytes, audio offset and size
(u32 each; both zero for silence).

Each layer has a 32-byte record: screen, pixel format, effect and reserved zero
(u8 each); width, height, frame count and ticks per frame (u16 each); x/y (i16);
delay and effect duration (u16); payload offset, payload size and reserved zero
(u32). Screen is 0/1; pixel format is RGB555 with bit-15 opacity (0), or indexed
8-bit (1). Indexed payloads begin with 256 RGB555 palette words. Effects are
none/fade/slide-up/slide-left/reveal (0–4). Palette opacity is binary; fades blend
prepared colours over the layer below. Layers compose in record order.

Payloads follow the records in order, each padded to four-byte alignment. Frames
are row-major and share their layer's dimensions and palette. Optional audio is
last, four-byte aligned mono PCM16 at 16 kHz, at most 320,000 bytes. Offsets,
dimensions, reserved fields, sizes, duration and CRC are validated before rendering.
Unknown or malformed formats are rejected without changing preferences.

## Independent layer motion (version 2)

New contributor exports can use `GLOMSP02`. Gloam still accepts version-1
packages unchanged. Version 2 adds independent layer sizing, X/Y travel, scale,
opacity, delay, duration, easing, reveal direction and repeat choices. These
are splash-package versions, separate from `theme.ini` versions. Builds with
only `GLOMSP01` support cannot play the new packages.

The source bitmap remains prepared in memory. Scaling uses nearest-neighbour
sampling around its centre, with fixed-point motion and clipping to its own
screen. Drawing allocates no memory and performs no file reads. A small moving
logo does not require a full-screen frame sequence. Four layers and the 2 MiB
package limit remain; GIF frames themselves are still stored uncompressed.

Presets are an authoring convenience: fade, four slides, four directional reveals,
zoom in/out, fade with zoom, pulse and drift fill in editable layer controls.
The native player receives bounded values, not scripts or preset names. Reduced
motion uses the designated source frame and each layer's end position, scale,
opacity and fully revealed state. Skip and While loading retain their existing
behavior. Layer motion does not force a splash to finish before browsing.

Version 2 keeps the 32-byte header. The magic is `GLOMSP02`; byte 21 remains zero;
bytes 22–23 store an opaque RGB555 background colour. Layer records are 64 bytes:

| Offset | Fields |
| --- | --- |
| 0–31 | Same structure as version 1, except effect means reveal: 0 none, 1 right, 2 left, 3 up, 4 down. |
| 32–39 | Start X/Y and end X/Y offsets, four signed 16-bit values, −512..512 pixels. |
| 40–43 | Start and end scale, unsigned 16-bit percentages, 0..400. |
| 44–45 | Start and end opacity, bytes in 0..32. |
| 46 | Easing: 0 linear, 1 quadratic ease-in, 2 quadratic ease-out, 3 smoothstep. |
| 47 | Motion repetition: 0 once/hold, 1 loop, 2 ping-pong. |
| 48 | Source frame sequence: 0 once/hold, 1 loop, 2 ping-pong. |
| 49–63 | Zero reserved bytes. |

The base X/Y position may also be −512..512. Scale 100 preserves the prepared
bitmap size; scale zero draws nothing. Source dimensions remain at most 256×192;
large scales are clipped, without allocating a larger intermediate image.
Repeating motion and reveals require a positive transition duration. Delays must
start within the package duration. Motion and frame-sequence repetition are
independent and bounded by ordinary startup/preview termination.

Progress is 0..1024, with integer easing and signed interpolation truncated toward
zero. Fade blends RGB555 channels using 0..32 coverage. Motion completion holds
the end state; frame playback holds the last frame unless repeat is requested.
The loader validates enums, ranges, reserved bytes, offsets, exact payload sizes
and checksum before exposing any layer. The builder's optional native comparison
suite checks actual rendered pixels against this implementation.

## Compressed frames (version 3)

`GLOMSP03` keeps version 2's header, motion fields, palette and limits. Layer
record byte 49 selects raw frames (0) or independently zlib-compressed frames
(1); bytes 50–63 remain zero. Both kinds can coexist in one package. Older
packages remain supported, and older players reject version 3 cleanly.

A compressed payload contains its optional 512-byte indexed palette, then a
`frame_count + 1` table of little-endian u32 offsets. Offsets are relative to the
start of that table. The first equals the table's byte size; each subsequent
offset ends one stream, and the last ends the payload. Streams are contiguous,
independent zlib-wrapped DEFLATE data with no dictionary. Each must produce
exactly `width * height * bytes_per_pixel` bytes. Input streams are limited to
that decoded size plus 1,024 bytes. Package CRC, table bounds, stream output
length and Adler checksums are checked; malformed data never enlarges buffers.
Outer payload padding remains four-byte aligned and is not part of a stream.

The whole package is read once, still capped at 2 MiB. Loading allocates one
frame buffer per compressed layer: at most 96 KiB per layer, 384 KiB total, plus
fixed decoder stack space. The supplied indexed two-screen default uses 96 KiB
of frame buffers. `splash_prepare` decodes only changed source frames into those
buffers; rendering consumes them without decoding, allocating or reading SD.
The decoder reuses the already bundled stb library's fixed-output zlib path.

Frames are independently seekable, so a missed deadline skips to the current
frame instead of decoding a backlog. Reduced motion decodes only the designated
still. Play once, While loading, skipping and audio lifetime are unchanged.
Compression is lossless after the builder's palette/RGB555 conversion. It does
not reduce frame count, resolution or frame rate. Host checks cover decoding
and bounds; timing on a physical DSi still needs confirmation.
