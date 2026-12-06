#include "target.h"
#include <string.h>
#include <sys/stat.h>

static uint32_t le32(const unsigned char *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
bool forwarder_target_valid(const unsigned char *header, size_t bytes, uint64_t file_size)
{
    if (bytes < 0x240 || (header[0x12] != 2 && header[0x12] != 3) ||
        !memcmp(header + 12, "GLDX", 4))
        return false;
    for (int cpu = 0; cpu < 2; cpu++) {
        unsigned offset = 0x20 + cpu * 16;
        uint32_t start = le32(header + offset), length = le32(header + offset + 12);
        if (start < 0x200 || (start & 3) || length < 4 || start > file_size ||
            length > file_size - start)
            return false;
    }
    return true;
}

bool forwarder_target_file(FILE *file)
{
    struct stat metadata;
    unsigned char header[0x240];
    /* On FAT, seeking to EOF can walk the whole cluster chain. The opened
     * file already exposes its size without touching the executable body. */
    if (!file || fstat(fileno(file), &metadata) || !S_ISREG(metadata.st_mode) ||
        metadata.st_size < (off_t)sizeof header)
        return false;
    size_t bytes = fread(header, 1, sizeof header, file);
    return !ferror(file) && forwarder_target_valid(header, bytes, (uint64_t)metadata.st_size);
}
