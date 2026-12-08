/* Browser display reuse must not weaken fresh launch/edit checks. */
#include "app.h"
#include "artwork.h"
#include "browser.h"
#include "icons.h"
#include "item_preferences.h"
#include "layout.h"
#include "paths.h"
#include "settings.h"
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static unsigned record_opens, cover_stats, all_opens, all_stats, dir_opens, state_opens;
static bool fail_records;
DIR *__real_opendir(const char *);
DIR *__wrap_opendir(const char *path)
{
    dir_opens++;
    return __real_opendir(path);
}
FILE *__real_fopen(const char *, const char *);
FILE *__wrap_fopen(const char *path, const char *mode)
{
    all_opens++;
    if (strstr(path, "/state."))
        state_opens++;
    if (strstr(path, "/items/") && !strcmp(mode, "rb")) {
        record_opens++;
        if (fail_records) {
            errno = EIO;
            return NULL;
        }
    }
    return __real_fopen(path, mode);
}
int __real_stat(const char *, struct stat *);
int __wrap_stat(const char *path, struct stat *info)
{
    all_stats++;
    if (strstr(path, ".png") || strstr(path, ".jpg") || strstr(path, ".jpeg"))
        cover_stats++;
    return __real_stat(path, info);
}
static App app;
static App fast;
static App before_move;
static void unchanged_selection(void)
{
    int count = fast.entry_count;
    for (int style = BROWSER_CLASSIC; style < BROWSER_STYLE_COUNT; style++) {
        fast.browser_style = style;
        before_move = fast;
        unsigned opens = all_opens, stats = all_stats;
        app_move(&fast, 0);
        app_move(&fast, count);
        app_move(&fast, -count);
        assert(!memcmp(&fast, &before_move, sizeof fast));
        fast.entry_count = 1;
        before_move = fast;
        app_move(&fast, 1);
        app_move(&fast, -1);
        assert(!memcmp(&fast, &before_move, sizeof fast));
        assert(all_opens == opens && all_stats == stats);
        fast.entry_count = count;
    }
    fast.browser_style = BROWSER_CLASSIC;
}
static void copy_image(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb"), *out = fopen(to, "wb");
    assert(in && out);
    unsigned char data[4096];
    size_t bytes;
    while ((bytes = fread(data, 1, sizeof data, in)))
        assert(fwrite(data, 1, bytes, out) == bytes);
    assert(!ferror(in) && !fclose(in) && !fclose(out));
}
static void check_fast_covers(const char *root)
{
    char local[PATH_CAP], roms[PATH_CAP], first[PATH_CAP], second[PATH_CAP], sidecar[PATH_CAP];
    assert(path_join(local, root, "fast-art") && !mkdir(local, 0777));
    assert(path_join(roms, local, "roms") && !mkdir(roms, 0777));
    assert(path_join(first, roms, "One.demo") && path_join(second, roms, "Two.demo"));
    FILE *file = fopen(first, "w");
    assert(file && !fclose(file));
    file = fopen(second, "w");
    assert(file && !fclose(file));
    assert(snprintf(sidecar, sizeof sidecar, "%s.jpg", first) < (int)sizeof sidecar);
    copy_image("tests/fixtures/cover.jpg", sidecar);
    app_init(&fast, local, true, true);
    app_category(&fast, CATEGORY_GAMES);
    fast.entry_count = 2;
    memset(fast.entries, 0, 2 * sizeof fast.entries[0]);
    fast.entries[0].kind = fast.entries[1].kind = ITEM_FILE;
    path_copy(fast.entries[0].path, first, PATH_CAP);
    path_copy(fast.entries[1].path, second, PATH_CAP);
    fast.locations[fast.category].selected = fast.locations[fast.category].scroll = 0;
    fast.show_covers = true;
    fast.browser_style = BROWSER_CLASSIC;
    app_reset_preview(&fast);
    icons_reset(&fast);
    unsigned frames = 0;
    while (!fast.artwork.ready && frames++ < 10)
        app_tick(&fast);
    assert(fast.artwork.ready && frames < 12 && fast.entries[0].artwork_hint == 3);
    assert(!strcmp(fast.artwork.source, "Sidecar JPEG"));
    unsigned decodes = artwork_cache_decodes();
    unchanged_selection();
    fast.navigation_held = true;
    app_move(&fast, 1);
    app_move(&fast, -1);
    assert(fast.artwork_stage == 2);
    all_opens = all_stats = 0;
    for (unsigned i = 0; i < 30; i++)
        app_tick(&fast);
    assert(!all_opens && !all_stats && !fast.artwork.ready);
    fast.navigation_held = false;
    app_tick(&fast);
    assert(fast.artwork.ready && !all_opens && all_stats == 1);
    assert(artwork_cache_decodes() == decodes);
    const BrowserStyle views[] = {BROWSER_GRID, BROWSER_SHELF, BROWSER_LIST, BROWSER_EXTENDED};
    for (unsigned i = 0; i < sizeof views / sizeof *views; i++) {
        fast.browser_style = views[i];
        app_move(&fast, 1);
        app_move(&fast, -1);
        assert(fast.artwork_stage == 2);
        all_opens = all_stats = 0;
        app_tick(&fast);
        assert(fast.artwork.ready && !all_opens && all_stats == 1);
        assert(artwork_cache_decodes() == decodes);
    }
    fast.browser_style = BROWSER_CLASSIC;
    /* Changes through the normal assignment API invalidate remembered sources. */
    ItemPreferences assigned = {0};
    assert(path_join(assigned.cover, local, "assigned.png"));
    copy_image("tests/fixtures/cover-example.png", assigned.cover);
    assert(item_preferences_save(local, first, &assigned));
    fail_records = true;
    app_move(&fast, 1);
    app_move(&fast, -1);
    assert(!fast.artwork_stage && !fast.entries[0].artwork_hint);
    for (unsigned i = 0; i < 10 && !fast.artwork.ready; i++)
        app_tick(&fast);
    assert(fast.artwork.ready && !strcmp(fast.artwork.source, "Sidecar JPEG"));
    assert(!fast.entries[0].artwork_hint); /* Transient I/O cannot pin a fallback source. */
    fail_records = false;
    app_move(&fast, 1);
    app_move(&fast, -1);
    assert(!fast.artwork_stage && !fast.entries[0].artwork_hint);
    for (unsigned i = 0; i < 10 && !fast.artwork.ready; i++)
        app_tick(&fast);
    assert(fast.artwork.ready && !strcmp(fast.artwork.source, "Assigned image"));
    /* A vanished hinted source returns to the complete precedence chain. */
    assert(!unlink(assigned.cover));
    app_move(&fast, 1);
    app_move(&fast, -1);
    for (unsigned i = 0; i < 12 && !fast.artwork.ready; i++)
        app_tick(&fast);
    assert(fast.artwork.ready && !strcmp(fast.artwork.source, "Sidecar JPEG"));
    char higher_priority[PATH_CAP];
    assert(snprintf(higher_priority, sizeof higher_priority, "%s.png", first) <
           (int)sizeof higher_priority);
    copy_image("tests/fixtures/cover-example.png", higher_priority);
    browser_refresh(&fast);
    while (fast.scan_directory)
        browser_scan_step(&fast);
    for (int i = 0; i < fast.entry_count; i++)
        assert(!fast.entries[i].artwork_hint);
    for (unsigned i = 0; i < 12 && !fast.artwork.ready; i++)
        app_tick(&fast);
    assert(fast.artwork.ready && !strcmp(fast.artwork.source, "Sidecar PNG"));
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *root = argv[1];
    char content[PATH_CAP], missing[PATH_CAP], other[PATH_CAP], path[PATH_CAP];
    assert(path_join(content, root, "roms/One.demo"));
    assert(path_join(missing, root, "roms/Missing.demo"));
    assert(path_join(other, root, "roms/Two.demo"));
    ItemPreferences item = {0}, loaded;
    assert(path_join(item.cover, root, "assigned.png"));
    assert(item_preferences_save(root, content, &item));
    for (int i = 0; i < 3000; i++) {
        char relative[64];
        snprintf(relative, sizeof relative, "_nds/dsi-frontend/items/unrelated-%04d.ini", i);
        assert(path_join(path, root, relative));
        FILE *f = fopen(path, "w");
        assert(f && !fclose(f));
    }
    item_preferences_display_clear();
    record_opens = 0;
    assert(item_preferences_display(root, content, &loaded));
    unsigned first = record_opens;
    assert(first == 1);
    for (int i = 0; i < 20; i++)
        assert(item_preferences_display(root, content, &loaded) &&
               !strcmp(loaded.cover, item.cover));
    assert(record_opens == first);
    assert(!item_preferences_display(root, missing, &loaded));
    first = record_opens;
    assert(first == 3);
    for (int i = 0; i < 20; i++)
        assert(!item_preferences_display(root, missing, &loaded));
    assert(record_opens == first && !*loaded.cover);
    /* Cached display data is never an authorization to launch or overwrite. */
    fail_records = true;
    assert(!item_preferences_resolve(root, content, &loaded));
    assert(!item_preferences_read_for_edit(root, content, &loaded));
    item_preferences_display_clear();
    first = record_opens;
    assert(!item_preferences_display(root, other, &loaded));
    assert(!item_preferences_display(root, other, &loaded));
    assert(record_opens == first + 4); /* Transient failures are retried. */
    fail_records = false;
    assert(path_join(item.cover, root, "updated.png"));
    assert(item_preferences_save(root, content, &item));
    assert(item_preferences_display(root, content, &loaded) && !strcmp(loaded.cover, item.cover));
    assert(path_join(item.cover, root, "new.png"));
    assert(item_preferences_save(root, content, &item));
    assert(item_preferences_display(root, content, &loaded) && !strcmp(loaded.cover, item.cover));
    assert(item_preferences_display(root, content, &loaded));
    /* An explicit refresh drops the display cache, including negative entries. */
    icons_reset(&app);
    first = record_opens;
    assert(item_preferences_display(root, content, &loaded) && record_opens == first + 1);

    app_init(&app, root, true, true);
    app.category = CATEGORY_GAMES;
    app.entry_count = 1;
    app.entries[0].kind = ITEM_FILE;
    path_copy(app.entries[0].path, missing, PATH_CAP);
    app.locations[app.category].selected = 0;
    app_reset_preview(&app);
    unsigned steps = 0;
    while (!app.artwork_resolved && steps++ < 20) {
        cover_stats = 0;
        artwork_step(&app);
        assert(cover_stats <= 1); /* No chain of six missing image probes in one frame. */
    }
    assert(app.artwork_resolved && !app.artwork.ready && steps > 1 && steps < 20);
    assert(app.artwork_stage);
    app_reset_preview(&app);
    assert(!app.artwork_stage && !app.artwork_resolved);
    /* Completing the selected cover must not also start a neighbor read in
     * the same frame. Both have explicit assignments to make the extra I/O visible. */
    assert(path_join(path, root, "selected.png"));
    FILE *input = fopen("tests/fixtures/cover-example.png", "rb");
    FILE *output = fopen(path, "wb");
    assert(input && output);
    unsigned char buffer[512];
    size_t bytes;
    while ((bytes = fread(buffer, 1, sizeof buffer, input)))
        assert(fwrite(buffer, 1, bytes, output) == bytes);
    assert(!ferror(input) && !fclose(input) && !fclose(output));
    path_copy(item.cover, path, PATH_CAP);
    assert(item_preferences_save(root, content, &item));
    assert(path_join(item.cover, root, "neighbor.png"));
    assert(item_preferences_save(root, other, &item));
    app.entry_count = 2;
    app.entries[0].kind = app.entries[1].kind = ITEM_FILE;
    path_copy(app.entries[0].path, other, PATH_CAP);
    path_copy(app.entries[1].path, content, PATH_CAP);
    app.locations[app.category].selected = 1;
    app.top_content = TOP_CONTENT_NEIGHBORS;
    app.show_covers = true;
    for (unsigned frame = 0; frame < 8; frame++)
        icons_tick(&app);
    app_reset_preview(&app);
    app.selection_idle_frames = 11;
    cover_stats = 0;
    app_tick(&app);
    assert(app.artwork.ready && cover_stats == 1);
    for (unsigned i = 0; i < 3; i++)
        assert(!*app.shelf_paths[i]);
    /* A held direction cannot start optional reads or an overdue autosave. */
    app.navigation_held = true;
    app.preferences_dirty = true;
    app.preferences_idle_frames = 100;
    app.selection_idle_frames = 100;
    app_reset_preview(&app);
    all_opens = all_stats = 0;
    for (unsigned i = 0; i < 500; i++)
        app_tick(&app);
    assert(!all_opens && !all_stats && app.preferences_dirty);
    assert(!app.selection_idle_frames);
    app.navigation_held = false;
    for (unsigned i = 0; i < 10; i++)
        app_tick(&app);
    assert(!all_opens && all_stats == 1 && app.artwork.ready);
    for (unsigned i = 0; i < 30; i++)
        app_tick(&app);
    assert(all_opens && !app.preferences_dirty);
    /* Cold SELECT entry and held menu navigation can't start background reads. */
    app_reset_preview(&app);
    all_opens = all_stats = record_opens = 0;
    app_panel(&app, PANEL_ACTIONS);
    assert(app.action_assignments_pending && !all_opens && !all_stats);
    for (int i = 0; i < UI_PANEL_ENTRY_FRAMES; i++)
        app_tick(&app);
    assert(!all_opens && !all_stats && !app.artwork.ready);
    app.navigation_held = true;
    for (int i = 0; i < 15; i++) {
        app_panel_move(&app, 1);
        app_tick(&app);
    }
    assert(!all_opens && !all_stats && app.action_assignments_pending);
    app.navigation_held = false;
    for (int i = 0; i < 30 && app.action_assignments_pending; i++)
        app_tick(&app);
    assert(record_opens && !app.action_assignments_pending &&
           app.action_enabled[ACTION_CLEAR_COVER] && !app.artwork.ready);
    app_back(&app);
    for (int i = 0; i < 15 && !app.artwork.ready; i++)
        app_tick(&app);
    assert(app.artwork.ready);
    /* A bookmark-only change neither blocks Settings nor looks like an edit. */
    app_mark_navigation_dirty(&app);
    app.preferences_idle_frames = 100;
    all_opens = all_stats = dir_opens = state_opens = 0;
    settings_open(&app);
    assert(!app.preferences_dirty && app.navigation_dirty && !app.settings.locale_count);
    for (int i = 0; i < 150; i++)
        app_tick(&app);
    settings_close(&app);
    assert(!all_opens && !all_stats && !dir_opens && app.artwork.ready && app.navigation_dirty);
    app_tick(&app);
    assert(!state_opens && app.navigation_dirty);
    for (int i = 0; i < 100 && app.navigation_dirty; i++)
        app_tick(&app);
    assert(state_opens && !app.navigation_dirty && !app.preferences_dirty);
    /* Real edits still save on close, including the latest bookmark. */
    settings_open(&app);
    app.clock_12_hour = !app.clock_12_hour;
    app_mark_preferences_dirty(&app);
    app_mark_navigation_dirty(&app);
    settings_close(&app);
    assert(!app.navigation_dirty && !app.preferences_dirty && !*app.preferences_error);
    /* A missing launch target can still have deliberately assigned artwork. */
    app.entries[1].kind = ITEM_MISSING;
    app_reset_preview(&app);
    artwork_load(&app);
    assert(app.artwork.ready && !strcmp(app.artwork.source, "Assigned image"));
    /* Grouped records are opt-in; legacy data stays readable, but cannot
     * override a damaged authoritative grouped record. */
    char marker[PATH_CAP], bucket[PATH_CAP], grouped[PATH_CAP];
    assert(path_preferences_file(marker, root, "item-storage.ini"));
    output = fopen(marker, "wb");
    assert(output && fputs("version=1\nbuckets=1\n", output) >= 0 && !fclose(output));
    assert(item_preferences_load(root, content, &loaded)); /* Legacy fallback. */
    assert(item_preferences_save(root, content, &item));
    char key[PATH_CAP];
    assert(path_resolve_sd(key, "sd:/", "roms/One.demo"));
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const unsigned char *p = (const unsigned char *)key; *p; p++) {
        hash ^= *p;
        hash *= UINT64_C(1099511628211);
    }
    char relative[64];
    snprintf(relative, sizeof relative, "items/%02x", (unsigned)(hash >> 56));
    assert(path_preferences_file(bucket, root, relative));
    snprintf(relative, sizeof relative, "items/%02x/%016" PRIx64 ".ini", (unsigned)(hash >> 56),
             hash);
    assert(path_preferences_file(grouped, root, relative));
    assert(!access(grouped, F_OK));
    assert(item_preferences_load(root, content, &loaded));
    output = fopen(grouped, "wb");
    assert(output && fputs("version=99\n", output) >= 0 && !fclose(output));
    assert(!item_preferences_load(root, content, &loaded));
    assert(!item_preferences_save(root, content, &item));
    assert(!unlink(grouped));
    assert(item_preferences_load(root, content, &loaded));
    output = fopen(marker, "wb");
    assert(output && fputs("version=2\nbuckets=1\n", output) >= 0 && !fclose(output));
    assert(!item_preferences_read_for_edit(root, content, &loaded));
    assert(!item_preferences_save(root, content, &item));
    assert(!unlink(marker));
    assert(item_preferences_load(root, content, &loaded));
    check_fast_covers(root);
    puts("PASS: 3000-record display cache, held-navigation I/O isolation, grouped storage, fresh "
         "launch checks and staged artwork probes");
}
