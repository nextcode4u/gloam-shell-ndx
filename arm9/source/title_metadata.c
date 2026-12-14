/* Internal banner names are optional, lazy and bounded to the visible page. */
#include "title_metadata.h"
#include "browser.h"
#include "icons.h"
#include "layout.h"
#include "paths.h"
#include "text.h"
#include "top_content.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

bool title_metadata_read_banner(FILE *file, uint32_t bytes, uint32_t offset, int language,
                                char title[128])
{
    unsigned char version[2], text[256];
    title[0] = 0;
    bool valid = offset >= 0x160 && offset <= bytes && bytes - offset >= 0x840 &&
                 offset <= LONG_MAX && !fseek(file, (long)offset, SEEK_SET) &&
                 fread(version, 1, sizeof version, file) == sizeof version;
    unsigned banner_version = valid ? version[0] | version[1] << 8 : 0;
    int languages = banner_version == 1                              ? 6
                    : banner_version == 2                            ? 7
                    : banner_version == 3 || banner_version == 0x103 ? 8
                                                                     : 0;
    int choices[] = {language, 1, 0};
    for (unsigned i = 0; valid && i < sizeof choices / sizeof choices[0]; i++) {
        int choice = choices[i];
        if (choice < 0 || choice >= languages || (i && choice == choices[0]))
            continue;
        uint64_t position = (uint64_t)offset + 0x240 + (unsigned)choice * 256;
        if (position > LONG_MAX || position > bytes || bytes - position < sizeof text)
            continue;
        if (fseek(file, (long)position, SEEK_SET) ||
            fread(text, 1, sizeof text, file) != sizeof text)
            break;
        text_from_utf16le(title, 128, text, 128);
        size_t length = strlen(title);
        while (length && title[length - 1] == ' ')
            title[--length] = 0;
        if (length)
            break;
    }
    return *title != 0 && !ferror(file);
}

static bool read_title(const char *path, int language, char title[128], unsigned char *details)
{
    if (title)
        title[0] = 0;
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    struct stat status;
    unsigned char basic[0x6C];
    unsigned char *header = details ? details : basic;
    size_t length = details ? 0x160 : sizeof basic;
    bool header_valid = !fstat(fileno(file), &status) && S_ISREG(status.st_mode) &&
                        status.st_size >= (off_t)length && (uint64_t)status.st_size <= UINT32_MAX &&
                        status.st_size <= LONG_MAX && fread(header, 1, length, file) == length;
    bool banner_valid = false;
    if (header_valid && title) {
        uint32_t offset = header[0x68] | (uint32_t)header[0x69] << 8 |
                          (uint32_t)header[0x6A] << 16 | (uint32_t)header[0x6B] << 24;
        banner_valid =
            title_metadata_read_banner(file, (uint32_t)status.st_size, offset, language, title);
    }
    if (fclose(file)) {
        header_valid = false;
        banner_valid = false;
    }
    if (title && !banner_valid)
        title[0] = 0;
    return details ? header_valid : banner_valid;
}

bool title_metadata_read(const char *path, int language, char title[128])
{
    return read_title(path, language, title, NULL);
}
bool title_metadata_tick(App *app)
{
    if (!app->storage_ready || app->storage_lost || app->navigation_held ||
        app->selection_idle_frames < 2)
        return false;
    /* Selected details are independent of cover decoding and list-name settings. */
    const Location *location = &app->locations[app->category];
    Entry *selected = app_selected(app) ? &app->entries[location->selected] : NULL;
    if (!app->info_loaded &&
        (app->detail_tab || !app->show_covers || top_content_mode(app) == TOP_CONTENT_CONTEXT) &&
        selected && selected->kind == ITEM_FILE && icon_is_ds_title(selected->path)) {
        app->info_loaded = true;
        unsigned char header[0x160];
        bool known_title = selected->title_loaded;
        if (read_title(selected->path, app->title_language, known_title ? NULL : app->info_title,
                       header)) {
            if (known_title)
                path_copy(app->info_title, selected->internal_title, sizeof app->info_title);
            else if (app->internal_titles) {
                path_copy(selected->internal_title, app->info_title,
                          sizeof selected->internal_title);
                selected->title_loaded = true;
                if (*app->info_title)
                    app->library_index_dirty = true;
            }
            app->info_header_valid = true;
            app->info_unit = header[0x12];
            app->info_revision = header[0x1e];
            bool printable = true;
            for (int i = 0; i < 4; i++)
                if (header[12 + i] < 33 || header[12 + i] > 126)
                    printable = false;
            if (printable) {
                memcpy(app->info_code, header + 12, 4);
                app->info_code[4] = 0;
            }
        }
        return true;
    }
    if (!app->internal_titles)
        return false;
    int first = location->scroll, last = first + layout_visible_rows(app);
    if (app->browser_style == BROWSER_GRID && !layout_grid_labels(app)) {
        first = location->selected;
        last = first + 1;
    }
    if (last > app->entry_count)
        last = app->entry_count;
    for (int pass = -1; pass < last - first; pass++) {
        int i = pass < 0 ? location->selected : first + pass;
        if (i < first || i >= last)
            continue;
        Entry *entry = &app->entries[i];
        if (entry->title_loaded || entry->kind != ITEM_FILE || !icon_is_ds_title(entry->path))
            continue;
        if (title_metadata_read(entry->path, app->title_language, entry->internal_title))
            app->library_index_dirty = true;
        entry->title_loaded = true;
        return true; /* At most one title read per frame. */
    }
    return false;
}
