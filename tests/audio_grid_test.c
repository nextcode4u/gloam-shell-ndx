#include "app.h"
#include "audio.h"
#include "browser.h"
#include "grid.h"
#include "layout.h"
#include "paths.h"
#include "preferences.h"
#include "renderer.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Observe actual audio I/O, including read/close/metadata failures. */
static bool watch_audio, short_read, close_failure, metadata_failure;
static unsigned end_seeks, read_calls, seek_calls;
int __real_fseek(FILE *, long, int);
size_t __real_fread(void *, size_t, size_t, FILE *);
#ifdef __GLIBC__
size_t __real___fread_chk(void *, size_t, size_t, size_t, FILE *);
#endif
int __real_fclose(FILE *);
int __real_fstat(int, struct stat *);
int __wrap_fseek(FILE *file, long offset, int whence)
{
    if (watch_audio) {
        seek_calls++;
        if (whence == SEEK_END)
            end_seeks++;
    }
    return __real_fseek(file, offset, whence);
}
size_t __wrap_fread(void *data, size_t size, size_t count, FILE *file)
{
    if (watch_audio) {
        read_calls++;
        if (short_read && count > 16)
            count--;
    }
    return __real_fread(data, size, count, file);
}
#ifdef __GLIBC__
size_t __wrap___fread_chk(void *data, size_t capacity, size_t size, size_t count, FILE *file)
{
    if (watch_audio) {
        read_calls++;
        if (short_read && count > 16)
            count--;
    }
    return __real___fread_chk(data, capacity, size, count, file);
}
#endif
int __wrap_fclose(FILE *file)
{
    int result = __real_fclose(file);
    if (watch_audio && close_failure) {
        errno = EIO;
        return EOF;
    }
    return result;
}
int __wrap_fstat(int descriptor, struct stat *status)
{
    if (watch_audio && metadata_failure) {
        errno = EIO;
        return -1;
    }
    return __real_fstat(descriptor, status);
}
static void put32(unsigned char *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++)
        p[i] = (unsigned char)(value >> (8 * i));
}
static void audio_boundaries(const char *root, const char *valid_path)
{
    AudioClip clip = {0};
    for (unsigned failure = 0; failure < 3; failure++) {
        short_read = failure == 0;
        close_failure = failure == 1;
        metadata_failure = failure == 2;
        watch_audio = true;
        bool loaded = audio_read_wav(&clip, valid_path, AUDIO_MUSIC_CAP);
        watch_audio = short_read = close_failure = metadata_failure = false;
        assert(!loaded && !clip.samples && !clip.bytes && !clip.rate);
    }
    char path[PATH_CAP];
    assert(path_join(path, root, "audio-boundary.wav"));
    unsigned char wave[56] = {0};
    memcpy(wave, "RIFF", 4);
    memcpy(wave + 8, "WAVEfmt ", 8);
    put32(wave + 16, 16);
    wave[20] = wave[22] = 1;
    put32(wave + 24, 16000);
    put32(wave + 28, 32000);
    wave[32] = 2;
    wave[34] = 16;
    memcpy(wave + 36, "data", 4);
    put32(wave + 40, 4);
    for (unsigned extra = 0; extra < 8; extra++) {
        put32(wave + 4, 40 + extra);
        FILE *file = fopen(path, "wb");
        assert(file && fwrite(wave, 1, 48 + extra, file) == 48 + extra && !fclose(file));
        bool loaded = audio_read_wav(&clip, path, AUDIO_MUSIC_CAP);
        assert(loaded == (extra == 0));
        audio_free_clip(&clip);
    }
    /* Odd ancillary chunks include a pad byte and must preserve PCM data. */
    unsigned char with_junk[58] = {0};
    memcpy(with_junk, wave, 36);
    memcpy(with_junk + 36, "JUNK", 4);
    put32(with_junk + 40, 1);
    with_junk[44] = 0xAA;
    memcpy(with_junk + 46, wave + 36, 12);
    memcpy(with_junk + 54, "\x34\x12\x78\x56", 4);
    put32(with_junk + 4, sizeof with_junk - 8);
    FILE *padded = fopen(path, "wb");
    assert(padded && fwrite(with_junk, 1, sizeof with_junk, padded) == sizeof with_junk &&
           !fclose(padded));
    assert(audio_read_wav(&clip, path, AUDIO_MUSIC_CAP));
    assert(clip.bytes == 4 && !memcmp(clip.samples, with_junk + 54, 4));
    audio_free_clip(&clip);
    /* A wrapped RIFF size must not conceal trailing bytes. */
    put32(wave + 4, UINT32_MAX - 7);
    FILE *file = fopen(path, "wb");
    assert(file && fwrite(wave, 1, sizeof wave, file) == sizeof wave && !fclose(file));
    assert(!audio_read_wav(&clip, path, AUDIO_MUSIC_CAP));
    /* A second data chunk must not silently replace the first one. */
    unsigned char duplicate[60] = {0};
    memcpy(duplicate, wave, 48);
    memcpy(duplicate + 48, wave + 36, 12);
    put32(duplicate + 4, sizeof duplicate - 8);
    file = fopen(path, "wb");
    assert(file && fwrite(duplicate, 1, sizeof duplicate, file) == sizeof duplicate &&
           !fclose(file));
    assert(!audio_read_wav(&clip, path, AUDIO_MUSIC_CAP));
    /* Reject huge tracks without reading or walking their cluster chain. */
    file = fopen(path, "wb");
    assert(file && !ftruncate(fileno(file), 8 * 1024 * 1024) && !fclose(file));
    read_calls = end_seeks = 0;
    watch_audio = true;
    bool loaded = audio_read_wav(&clip, path, AUDIO_MUSIC_CAP);
    watch_audio = false;
    assert(!loaded && !clip.samples && !read_calls && !end_seeks);
    assert(!remove(path));
}
static App app, restored;
static struct {
    unsigned before;
    uint16_t pixels[256 * 192];
    unsigned after;
} top, bottom;
int main(int argc, char **argv)
{
    assert(argc == 3);
    audio_boundaries(argv[1], argv[2]);
    AudioClip clip = {0};
    watch_audio = true;
    assert(audio_read_wav(&clip, argv[2], AUDIO_MUSIC_CAP));
    watch_audio = false;
    assert(!end_seeks && !seek_calls);
    assert(clip.samples && clip.rate == 16000 && clip.bytes == 128000);
    assert(((uintptr_t)clip.samples & 31) == 0);
    assert(!audio_read_wav(&clip, argv[2], AUDIO_MUSIC_CAP)); /* Never overwrite a live buffer. */
    audio_free_clip(&clip);
    assert(!audio_read_wav(&clip, argv[2], 100));
    unsigned char wav[128044];
    FILE *source = fopen(argv[2], "rb");
    assert(source && fread(wav, 1, sizeof wav, source) == sizeof wav && !fclose(source));
    const int offsets[] = {22, 34, 24, 40, 16, 4};
    const unsigned char values[] = {2, 8, 0, 255, 255, 255};
    char invalid[PATH_CAP];
    assert(path_join(invalid, argv[1], "bad.wav"));
    for (unsigned i = 0; i < sizeof offsets / sizeof offsets[0]; i++) {
        unsigned char previous = wav[offsets[i]];
        wav[offsets[i]] = values[i];
        FILE *file = fopen(invalid, "wb");
        assert(file && fwrite(wav, 1, sizeof wav, file) == sizeof wav && !fclose(file));
        assert(!audio_read_wav(&clip, invalid, AUDIO_MUSIC_CAP));
        assert(!clip.samples);
        wav[offsets[i]] = previous;
    }
    app_init(&app, argv[1], true, true);
    app_category(&app, CATEGORY_GAMES);
    assert(app.entry_count == 17);
    app.browser_style = BROWSER_GRID;
    assert(app.grid_zoom == GRID_ZOOM_4X3);
    app.grid_zoom = GRID_ZOOM_THEME;
    app.icon_size = ICON_SMALL;
    browser_reflow(&app);
    assert(layout_visible_rows(&app) == 12 && layout_list_bottom(&app) == 167);
    browser_direction(&app, 0, 1);
    assert(app.locations[1].selected == 2);
    browser_direction(&app, 0, -1);
    assert(app.locations[1].selected == 0);
    browser_direction(&app, -1, 0);
    assert(app.locations[1].selected == 16 && app.locations[1].scroll == 6);
    assert(grid_touch_index(&app, 10, 43) == 6);
    assert(grid_touch_index(&app, 135, 43) == 7);
    assert(grid_touch_index(&app, 249, 160) == -1);
    assert(grid_touch_index(&app, 253, 43) == -1);
    app.icon_size = ICON_MEDIUM;
    browser_reflow(&app);
    assert(layout_icon_size(&app) == 24 && layout_grid_columns(&app) == 3);
    assert(layout_row_height(&app) == 42 && layout_visible_rows(&app) == 9);
    assert(layout_shelf_icon_size(&app) == 40);
    app_adjust_control(&app, QUICK_ICON_SIZE, -1);
    assert(app.icon_size == ICON_SMALL);
    app_adjust_control(&app, QUICK_ICON_SIZE, 1);
    assert(app.icon_size == ICON_MEDIUM);
    app_adjust_control(&app, QUICK_ICON_SIZE, 1);
    assert(app.icon_size == ICON_LARGE);
    app_adjust_control(&app, QUICK_ICON_SIZE, -1);
    assert(app.icon_size == ICON_MEDIUM);
    app.icon_size = ICON_LARGE;
    browser_reflow(&app);
    assert(layout_visible_rows(&app) == 8 && app.locations[1].scroll % 4 == 0);
    for (int i = 0; i < 120; i++) {
        if (i == 60) {
            app.icon_size = ICON_SMALL;
            browser_reflow(&app);
        }
        browser_direction(&app, i & 1 ? 1 : 0, i & 1 ? 0 : -1);
        assert(app.locations[1].selected >= 0 && app.locations[1].selected < 17);
        assert(app.locations[1].scroll % layout_grid_columns(&app) == 0);
        int visible_index = app.locations[1].selected - app.locations[1].scroll;
        assert(visible_index >= 0 && visible_index < layout_visible_rows(&app));
        int x = 6 + visible_index % layout_grid_columns(&app) * layout_grid_cell_width(&app) + 8;
        int y = layout_list_top(app.category) +
                visible_index / layout_grid_columns(&app) * layout_row_height(&app) + 8;
        assert(grid_touch_index(&app, x, y) == app.locations[1].selected);
        top.before = top.after = bottom.before = bottom.after = 0xCAFE1234;
        render_app(&app, top.pixels, bottom.pixels, "12:00");
        assert(top.before == 0xCAFE1234 && top.after == 0xCAFE1234);
        assert(bottom.before == 0xCAFE1234 && bottom.after == 0xCAFE1234);
    }
    app.browser_style = BROWSER_SHELF;
    app.locations[1].selected = 0;
    browser_reflow(&app);
    assert(layout_visible_rows(&app) == 3);
    assert(grid_touch_index(&app, 249, 50) == -1);
    assert(grid_touch_index(&app, 48, 90) == -1); /* No item before the first. */
    assert(grid_touch_index(&app, 128, 90) == 0);
    assert(grid_touch_index(&app, 208, 90) == 1);
    assert(grid_touch_index(&app, 165, 90) == -1);  /* Gutter between the jackets. */
    assert(grid_touch_index(&app, 128, 140) == -1); /* Selection underline. */
    assert(grid_touch_index(&app, 128, 154) == -1); /* Caption is not a cover. */
    /* A resolved DS banner must not enlarge the browser icon. */
    static uint16_t before_cover[62 * UI_SHELF_CARD_HEIGHT];
    render_app(&app, top.pixels, bottom.pixels, "12:00");
    for (int y = 0; y < UI_SHELF_CARD_HEIGHT; y++)
        memcpy(before_cover + y * 62, bottom.pixels + (layout_shelf_top(&app) + y) * 256 + 97,
               62 * 2);
    strcpy(app.shelf_paths[0], app.entries[0].path);
    app.shelf_artwork[0].ready = true;
    app.shelf_artwork[0].width = app.shelf_artwork[0].height = 32;
    strcpy(app.shelf_artwork[0].source, "NDS banner");
    render_app(&app, top.pixels, bottom.pixels, "12:00");
    for (int y = 0; y < UI_SHELF_CARD_HEIGHT; y++)
        assert(!memcmp(before_cover + y * 62,
                       bottom.pixels + (layout_shelf_top(&app) + y) * 256 + 97, 62 * 2));
    assert(layout_list_bottom(&app) == UI_LIST_BOTTOM);
    browser_direction(&app, 0, 1);
    assert(app.locations[1].selected == 3 && app.locations[1].scroll == 2);
    browser_direction(&app, -1, 0);
    assert(app.locations[1].selected == 2 && app.locations[1].scroll == 1);
    browser_direction(&app, 0, -1);
    assert(app.locations[1].selected == 16 && app.locations[1].scroll == 15);
    assert(grid_touch_index(&app, 208, 90) == -1); /* No item after the last. */
    assert(grid_touch_index(&app, 128, 90) == 16);
    app.reduced_motion = false;
    app.locations[1].selected = 5;
    app.shelf_offset_fixed = 40 * 256; /* Halfway through a rightward step. */
    browser_direction(&app, -1, 0);
    assert(app.locations[1].selected == 4 && app.shelf_offset_fixed == -40 * 256);
    /* Item 5 stays at x=137, so its center remains touchable after reversal. */
    assert(grid_touch_index(&app, 168, 90) == 5);
    assert(grid_touch_index(&app, 240, 90) == 6); /* Outgoing right jacket. */
    browser_direction(&app, 1, 0);
    assert(app.locations[1].selected == 5 && app.shelf_offset_fixed == 40 * 256);
    assert(grid_touch_index(&app, 168, 90) == 5);
    assert(grid_touch_index(&app, 12, 90) == 3); /* Outgoing left jacket. */
    assert(grid_touch_index(&app, 5, 90) == -1);
    browser_direction(&app, 1, 0);
    assert(app.shelf_offset_fixed == 80 * 256); /* Repeats never build a queue. */
    app_tick_elapsed(&app, 2);
    assert(app.shelf_offset_fixed == 40 * 256); /* New input moves on its first paint. */
    app_tick_elapsed(&app, 2);
    assert(app.shelf_offset_fixed == 10 * 256);
    app_tick_elapsed(&app, 4);
    assert(app.shelf_offset_fixed == 0);
    browser_direction(&app, 0, 1);
    assert(app.shelf_offset_fixed == 0); /* Page jumps remain immediate. */
    for (int i = 0; i < 36; i++) {
        if (i % 9 == 0)
            browser_direction(&app, i % 18 ? -1 : 1, 0);
        app_tick(&app);
        render_app(&app, top.pixels, bottom.pixels, "12:00");
        assert(top.before == 0xCAFE1234 && top.after == 0xCAFE1234);
        assert(bottom.before == 0xCAFE1234 && bottom.after == 0xCAFE1234);
    }
    app.reduced_motion = true;
    browser_direction(&app, 1, 0);
    assert(app.shelf_offset_fixed == 0);
    assert(grid_touch_index(&app, 128, 90) == app.locations[1].selected);
    assert(app_save(&app));
    app_init(&restored, argv[1], true, true);
    assert(restored.browser_style == BROWSER_SHELF);
    app.browser_style = BROWSER_INDEX;
    assert(app_save(&app));
    app_init(&restored, argv[1], true, true);
    assert(restored.browser_style == BROWSER_INDEX);
    app.browser_style = BROWSER_GRID;
    app.audio.mode = MUSIC_CUSTOM;
    app.audio.music_volume = 45;
    char path[PATH_CAP];
    assert(path_join(path, argv[1], "media/music/loop.wav"));
    path_copy(app.audio.custom_path, path, PATH_CAP);
    audio_reload(&app);
    assert(app.audio.music.samples && !*app.audio.status);
    audio_event(&app, AUDIO_CONFIRM);
    assert(app.audio.event == AUDIO_CONFIRM);
    assert(app_save(&app));
    audio_free_clip(&app.audio.music);
    app_init(&restored, argv[1], true, true);
    assert(restored.browser_style == BROWSER_GRID && restored.audio.mode == MUSIC_CUSTOM);
    assert(restored.audio.music_volume == 45 && !strcmp(restored.audio.custom_path, path));
    restored.recovery_mode = true;
    audio_reload(&restored);
    assert(!restored.audio.music.samples && *restored.audio.status);
    audio_event(&restored, AUDIO_CURSOR);
    assert(restored.audio.event == AUDIO_NONE);
    app.entry_count = 6;
    const char *names[] = {"1 first", "2 second", "Alpha", "apple", "Beta", "Zulu"};
    for (int i = 0; i < 6; i++) {
        memset(&app.entries[i], 0, sizeof app.entries[i]);
        strcpy(app.entries[i].name, names[i]);
        app.entries[i].kind = ITEM_DIRECTORY;
    }
    app.locations[app.category].selected = 0;
    browser_reflow(&app);
    browser_jump_initial(&app, 1);
    assert(app.locations[app.category].selected == 2);
    browser_jump_initial(&app, 1);
    assert(app.locations[app.category].selected == 4);
    browser_jump_initial(&app, -1);
    assert(app.locations[app.category].selected == 2);
    browser_jump_initial(&app, -1);
    assert(app.locations[app.category].selected == 0);
    browser_jump_initial(&app, -1);
    assert(app.locations[app.category].selected == 5);
    browser_jump_initial(&app, 1);
    assert(app.locations[app.category].selected == 0);
    /* Index groups are independent of sort order and never filter the list. */
    const char *indexed[] = {"Zoo.nds",    "alpha.nds",   "SNES", "3 games.nds",
                             "Éclair.nds", ".hidden.nds", "NES",  "Another.nds"};
    app.browser_style = BROWSER_INDEX;
    app.entry_count = 8;
    for (int i = 0; i < 8; i++) {
        memset(&app.entries[i], 0, sizeof(app.entries[i]));
        strcpy(app.entries[i].name, indexed[i]);
        app.entries[i].kind = i == 2 || i == 6 ? ITEM_DIRECTORY : ITEM_FILE;
    }
    app.locations[app.category].selected = 2;
    browser_reflow(&app);
    assert(app.library_index_counts[0] == 2);
    assert(app.library_index_counts[1] == 1);
    assert(app.library_index_counts[2] == 2);
    assert(app.library_index_counts[6] == 1);
    const int jumps[] = {3, 1, 4, 0, 5, 2};
    for (unsigned i = 0; i < sizeof(jumps) / sizeof(jumps[0]); i++) {
        browser_direction(&app, 1, 0);
        assert(app.locations[app.category].selected == jumps[i]);
        assert(app.entry_count == 8);
    }
    browser_direction(&app, -1, 0);
    assert(app.locations[app.category].selected == 5);
    browser_direction(&app, 0, 1);
    assert(app.locations[app.category].selected == 6);
    app.entry_count = 1;
    app.locations[app.category].selected = 0;
    browser_reflow(&app);
    browser_index_jump(&app, 1);
    assert(app.locations[app.category].selected == 0);
    app.entry_count = 0;
    browser_reflow(&app);
    browser_index_jump(&app, -1);
    for (int i = 0; i < LIBRARY_INDEX_GROUPS; i++)
        assert(app.library_index_counts[i] == 0);
    /* System has 144 pixels without a folder path. A padded 3-column Large
     * grid still fits three rows at the tallest supported body font. */
    app_category(&app, CATEGORY_SYSTEM);
    app.browser_style = BROWSER_GRID;
    app.icon_size = ICON_LARGE;
    app.themes.active.large_grid_columns = 3;
    app.grid_zoom = GRID_ZOOM_THEME;
    app.themes.active.row_padding = 12;
    app.themes.active.font.height = 16;
    app.reduced_motion = true;
    app.show_icon_labels = true;
    app.locations[CATEGORY_SYSTEM].selected = 0;
    app.entry_count = 6;
    browser_reflow(&app);
    assert(layout_row_height(&app) == 48 && layout_visible_rows(&app) == 9);
    assert(layout_list_bottom(&app) == UI_LIST_BOTTOM);
    int last_row = layout_list_top(CATEGORY_SYSTEM) + 2 * layout_row_height(&app);
    static uint16_t empty_row[256 * 48];
    render_app(&app, top.pixels, bottom.pixels, "12:00");
    memcpy(empty_row, bottom.pixels + last_row * 256, sizeof empty_row);
    assert(grid_touch_index(&app, 15, last_row + 8) == -1);
    for (int i = 6; i < 10; i++) {
        memset(&app.entries[i], 0, sizeof app.entries[i]);
        app.entries[i].kind = ITEM_DIRECTORY;
        snprintf(app.entries[i].name, sizeof app.entries[i].name, "Long installed title %d", i);
    }
    app.entry_count = 10;
    browser_reflow(&app);
    render_app(&app, top.pixels, bottom.pixels, "12:00");
    assert(memcmp(empty_row, bottom.pixels + last_row * 256, sizeof empty_row));
    assert(grid_touch_index(&app, 15, last_row + 8) == 6);
    int right_card = 15 + 2 * layout_grid_cell_width(&app);
    assert(grid_touch_index(&app, right_card, UI_LIST_BOTTOM - 2) == 8);
    assert(grid_touch_index(&app, right_card, UI_LIST_BOTTOM - 1) == -1);
    assert(grid_touch_index(&app, 6 + layout_grid_cell_width(&app) - 1, last_row + 8) == -1);
    assert(grid_touch_index(&app, 15, UI_LIST_BOTTOM) == -1);
    browser_direction(&app, 0, 1);
    browser_direction(&app, 0, 1);
    assert(app.locations[CATEGORY_SYSTEM].selected == 6 && !app.locations[CATEGORY_SYSTEM].scroll);
    browser_direction(&app, 0, 1);
    assert(app.locations[CATEGORY_SYSTEM].selected == 9 &&
           app.locations[CATEGORY_SYSTEM].scroll == 3);
    assert(grid_touch_index(&app, 15, last_row + 8) == 9);
    puts("PASS: bounded PCM validation/alignment, audio persistence/recovery, grid "
         "navigation/touch/render bounds");
}
