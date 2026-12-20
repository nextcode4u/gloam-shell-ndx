/* Recognize SDK markers, devkitARM startup, or structurally valid ARM9-linked DLDI.
 * This is launch preflight only, never a browser-wide file scan. */
#include "game_options.h"
#include "launch.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static uint32_t word(const unsigned char *bytes)
{
    return bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}
static bool linked_dldi(const unsigned char *header, uint32_t address, uint32_t available)
{
    static const unsigned char signature[12] = {0xED, 0xA5, 0x8D, 0xBF, ' ', 'C',
                                                'h',  'i',  's',  'h',  'm', 0};
    if (memcmp(header, signature, sizeof signature) || header[12] != 1 || header[13] < 7 ||
        header[13] > 15 || header[15] < header[13] || header[15] > 15 || (header[14] & ~15))
        return false;
    uint32_t size = 1u << header[13], start = word(header + 0x40), end = word(header + 0x44);
    if (size > available || (1u << header[15]) > available || start != address ||
        end <= start + 128 || end - start > size)
        return false;
    for (unsigned offset = 0x68; offset < 0x80; offset += 4) {
        uint32_t function = word(header + offset) & ~1u;
        if (function < start + 128 || function >= end)
            return false;
    }
    return true;
}
bool launch_probe_homebrew(const char *path, bool *homebrew)
{
    *homebrew = false;
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    unsigned char header[0x200];
    struct stat info;
    bool valid = !fstat(fileno(file), &info) && S_ISREG(info.st_mode) &&
                 info.st_size >= (off_t)sizeof header && (uint64_t)info.st_size <= UINT32_MAX &&
                 fread(header, 1, sizeof header, file) == sizeof header;
    bool found = valid && launch_is_homebrew_header(header);
    if (!valid || found)
        goto finished;
    bool retail = false;
    game_save_size(word(header + 12), &retail);
    if (retail)
        goto finished;
    /* Small applications may not need a filesystem driver. Accept the exact
     * SDK default title with an unset maker, after excluding known retail IDs.
     * Normal binary-range validation still runs before any direct handoff. */
    static const char default_title[12] = "HOMEBREW";
    if (!memcmp(header, default_title, sizeof default_title) && !header[0x10] && !header[0x11]) {
        found = true;
        goto finished;
    }
    uint32_t bytes = (uint32_t)info.st_size;
    uint32_t offset = word(header + 0x20), destination = word(header + 0x28),
             length = word(header + 0x2C);
    bool scan = offset >= 0x200 && !(offset & 3) && length >= 128 && length <= 0x380000 &&
                offset <= bytes && length <= bytes - offset && destination >= 0x02000000 &&
                destination < 0x02FF4000 && length <= 0x02FF4000 - destination;
    if (!scan)
        goto finished;
    /* devkitARM ds_arm9_crt0.o _start disables interrupts and sets up the
     * supervisor and system stacks. DSi-only utilities without DLDI can use
     * custom IDs. Match only at their ARM entry, never arbitrary payload data. */
    static const uint32_t crt0[] = {
        0xe3a00301, 0xe5800208, 0xe3a00013, 0xe129f000, 0xe3a01403, 0xe2411a01,
        0xe1a0d001, 0xe3a0001f, 0xe129f000, 0xe2411c01, 0xe1a0d001,
    };
    uint32_t entry = word(header + 0x24) - destination;
    bool check_crt = header[0x12] == 3 && !(entry & 3) && entry <= length - sizeof crt0;
    valid = !fseek(file, offset, SEEK_SET);
    unsigned char block[1024 + 128];
    size_t retained = 0;
    /* Keep the look-ahead bytes instead of seeking backwards each KiB. On FAT,
     * those backwards seeks can repeatedly traverse the file's cluster chain. */
    for (uint32_t position = 0; valid && !found && position + 128 <= length; position += 1024) {
        size_t count = length - position;
        if (count > sizeof block)
            count = sizeof block;
        size_t next = count - retained;
        if (next && fread(block + retained, 1, next, file) != next) {
            valid = false;
            break;
        }
        if (check_crt && entry >= position && entry - position <= count - sizeof crt0 &&
            !memcmp(block + (entry - position), crt0, sizeof crt0)) {
            found = true;
            break;
        }
        for (unsigned i = 0; i < 1024 && i + 128 <= count; i += 4) {
            if (linked_dldi(block + i, destination + position + i, length - position - i)) {
                found = true;
                break;
            }
        }
        retained = count > 1024 ? count - 1024 : 0;
        if (retained)
            memmove(block, block + 1024, retained);
    }
finished:
    valid = valid && !ferror(file);
    if (fclose(file))
        valid = false;
    *homebrew = valid && found;
    return valid;
}
bool launch_is_homebrew_file(const char *path)
{
    bool homebrew;
    return launch_probe_homebrew(path, &homebrew) && homebrew;
}
