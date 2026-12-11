# Artwork preparation and caching

PNG/JPEG and embedded MP3 artwork still use the existing source-priority rules.
Icons remain separate. Drawing consumes prepared pixels and does no file I/O.

## RAM and disk responsibilities

Four prepared results, including decode failures, remain in RAM. A successful
image can also populate `/_nds/dsi-frontend/cache/artwork/`. Sixty-four fixed
`art-00.bin` through `art-3f.bin` slots hold ordinary thumbnails. Embedded music
has 512 separate slots in 16 small folders so music browsing cannot evict game
covers. Both pools store at most 96×104 RGB555 pixels per thumbnail.
Source-path hashing chooses a slot; collisions replace disposable
thumbnails, never artwork originals. The full source path and embedded/external
mode are checked when reading, so a hash collision cannot select another image.

Source inode/cluster, size and modification time must match. Every record has
a version, validated dimensions/lengths and an FNV-1a integrity checksum over
its header, path and pixels. Truncated, corrupt, stale or unknown-format records
fall back to the original decoder. A checksum detects accidental damage; it is
not a cryptographic signature.

The logical maximum per slot is 56 + 767 + 19,968 bytes. The full music pool uses
at most 16 MiB for its `.bin` files on a card with 32 KiB clusters. Temporary
writes use one fixed name per slot. Interrupted temporary files are ignored
and reused, so failures cannot accumulate unbounded files. Replacement is disposable
cache maintenance, not a power-loss-safe transaction for user data. No startup
scan/index or full-library artwork pass is required.

The existing private `cache/` parent is supplied by normal staging. If it is
missing, read-only or full, artwork still decodes and uses RAM normally. Cache
writes are disabled in recovery and after detected SD loss.

The browser displays completed thumbnails from RAM before writing them to the
card. It writes at most one thumbnail on a settled frame with no other browser
storage work. Keeping navigation held defers those writes. Eviction may drop
an unwritten thumbnail without affecting the original image.

## Refresh and clearing

Maintenance → Clear caches discards prepared RAM results and the known disk
slots/temporary names. Refresh metadata also clears disk thumbnails, so an edit
with unchanged size inside FAT's timestamp interval can be forced to reload.
Ordinary browsing, sorting and RAM eviction retain valid disk thumbnails.

Clearing preserves unknown files, source covers, embedded music files, explicit
assignments, application configurations and game saves. Failed optional cache
writes do not prevent displaying a successfully decoded cover.

## Record format

All integers and pixel words are little-endian. There is no serialized native
C structure or implicit padding.

| Offset | Meaning |
| --- | --- |
| 0–7 | `DFART001` |
| 8 / 16 / 24 | 64-bit source size / mtime / inode |
| 32 / 34 | 16-bit width / height |
| 36 / 40 / 44 | 32-bit embedded flag / path bytes / pixel bytes |
| 48 | 32-bit FNV-1a checksum, calculated with this field zero |
| 52–55 | Reserved zero bytes written by version 1 |
| 56 onward | Exact path bytes without a terminator, then RGB555 pixels |

Readers validate the full record and reject trailing bytes before exposing it.
The source label is supplied by normal artwork resolution, not taken from an
untrusted cache record. Maintenance exports decode and disk-hit counters.

## First-time decoding

Embedded ID3 artwork checks the tag's declared size against open-file metadata
before allocating. Short reads or close errors discard the tag before decoding.
Audio payloads stay unread, including for music files larger than the tag limit.
Gloam prepares embedded baseline JPEG covers up to 768 pixels per side on the
DSi. It samples the decoded image into the thumbnail without allocating a
full-color output image. Progressive JPEG, PNG and other artwork keep the
512-pixel source limit. No PC preparation or MP3 edits are required.

The native frame loop now resumes a single cooperative decoder context.
Source reads are in 4 KiB chunks; switching occurs after a filesystem call
returns, never inside libc/FatFs. PNG/JPEG decoder loops and final thumbnail
scaling yield through optional checkpoints. Rendering consumes only complete
prepared images. The worker owns a fixed 32 KiB stack, one source path and one
output buffer, and never reads application/navigation state.

Selection changes invalidate the job and stop further source reads. Existing
read-only handles close during cleanup. Decoder cancellation follows existing
error cleanup paths. Cache clears, navigation and SD loss advance a generation
so old results cannot replace a new selection or write a stale disk thumbnail.
Recovery still bypasses artwork. No background library scan or extra CPU
thread is started.

Synchronous decoding remains available for tooling and explicit theme/bitmap
operations. The host context suite tests ownership, pixel equivalence and
invalidation separately from ASan, which does not fully support swapcontext.
The native artwork probe measures first slices/updates and cleanup on real
production objects. The native main loop supplies a periodic budget clock
(32 of 263 scanlines, about 2 ms), keeping hardware access outside the worker. These work-unit checkpoints are not a timer deadline:
individual allocations, file calls and metadata/cache operations can still
exceed a frame budget on a slow card. Physical timings remain unmeasured.

## Performance limits

Persistent reuse avoids repeated full-image decode. Folder and file-picker
scans check elapsed time between records (about 3 ms per slice on hardware).
Neither scan nor decode budgeting can interrupt an in-flight filesystem call.
Physical SD timing and transient memory peaks remain unmeasured.
