#include "app.h"
#include "browser.h"
#include "directory_scan.h"
#include "folder_cache.h"
#include "icons.h"
#include "item_preferences.h"
#include "paths.h"
#include "preferences.h"
#include "storage_state.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static App app, restored;
static unsigned fixture_count = 1000;
static int fail_after = -1;
static unsigned read_calls, total_reads, scan_opens;
static unsigned simulated_clock, simulated_read_cost;
static unsigned fake_clock(void)
{
    return simulated_clock;
}
void *__real_directory_scan_open(const char *);
void *__wrap_directory_scan_open(const char *path)
{
    scan_opens++;
    return __real_directory_scan_open(path);
}
static bool stale_errno;
static char metadata_failure[PATH_CAP];
static int metadata_error;
static unsigned item_probes, storage_layout_reads;
FILE *__real_fopen(const char *, const char *);
FILE *__wrap_fopen(const char *path, const char *mode)
{
    if (strstr(path, "/items/"))
        item_probes++;
    if (strstr(path, "/item-storage.ini"))
        storage_layout_reads++;
    return __real_fopen(path, mode);
}

int __real_stat(const char *, struct stat *);
int __wrap_stat(const char *path, struct stat *status)
{
    if (metadata_error && !strcmp(path, metadata_failure)) {
        errno = metadata_error;
        return -1;
    }
    return __real_stat(path, status);
}
bool __real_directory_scan_read(void *, DirectoryRecord *);
bool __wrap_directory_scan_read(void *directory, DirectoryRecord *record)
{
    total_reads++;
    simulated_clock += simulated_read_cost;
    if (fail_after >= 0 && read_calls++ >= (unsigned)fail_after) {
        errno = EIO;
        return false;
    }
    bool read = __real_directory_scan_read(directory, record);
    if (read && stale_errno)
        errno = EIO; /* A skipped entry's metadata can leave an unrelated error. */
    return read;
}
static void drain(void)
{
    unsigned frames = 0;
    while (app.scan_directory) {
        unsigned before = app.scan_visited;
        assert(app.entry_count == 0); /* Never publish partially sorted snapshots. */
        browser_scan_step(&app);
        assert(app.scan_visited < before || app.scan_visited - before <= 16);
        assert(++frames < fixture_count / 16 + 200);
    }
}
static void read_failures(void)
{
    Location *location = &app.locations[CATEGORY_GAMES];
    const int failures[] = {0, 24};
    for (unsigned batch = 0; batch < 2; batch++)
        for (unsigned i = 0; i < sizeof failures / sizeof *failures; i++) {
            location->batch = batch;
            location->selected = 7;
            location->scroll = 3;
            app.preferences_dirty = app.navigation_dirty = false;
            app.panel = PANEL_NONE;
            browser_scan_begin(&app);
            app.scan_seek_all = true;
            strcpy(app.scan_restore_path, "missing-search-target");
            read_calls = 0;
            fail_after = failures[i];
            drain();
            fail_after = -1;
            assert(app.directory_error && !app.entry_count && !app.scan_count);
            assert(!app.scan_directory && !app.scan_seek_all && !*app.scan_restore_path);
            assert(!app.truncated && app.panel == PANEL_NONE && !app.preferences_dirty &&
                   !app.navigation_dirty);
            assert(location->batch == batch && location->selected == 7 && location->scroll == 3);
            browser_scan_begin(&app);
            drain();
            assert(!app.directory_error && app.entry_count && location->batch == batch);
        }
    location->batch = 1;
    location->selected = 7;
    location->scroll = 3;
    read_calls = 0;
    fail_after = 24;
    browser_refresh(&app);
    drain();
    fail_after = -1;
    assert(app.directory_error && !app.entry_count);
    assert(location->batch == 1 && location->selected == 7 && location->scroll == 3);
    browser_refresh(&app);
    drain();
    assert(!app.directory_error && app.entry_count && location->selected == 7);
    location->batch = 0;
    browser_scan_begin(&app);
    drain();
}
static void metadata_failures(void)
{
    Location *location = &app.locations[CATEGORY_GAMES];
    assert(app.entry_count > 7);
    path_copy(metadata_failure, app.entries[7].path, PATH_CAP);
    const int errors[] = {EIO, EACCES, ENOTDIR};
    for (unsigned i = 0; i < sizeof errors / sizeof *errors; i++) {
        location->selected = 7;
        location->scroll = 3;
        app.preferences_dirty = app.navigation_dirty = false;
        browser_scan_begin(&app);
        metadata_error = errors[i];
        drain();
        metadata_error = 0;
        assert(app.directory_error && !app.entry_count && !app.scan_count && !app.scan_directory &&
               !app.truncated && !app.preferences_dirty && !app.navigation_dirty);
        assert(location->selected == 7 && location->scroll == 3 && !location->batch);
        browser_scan_begin(&app);
        drain();
        assert(!app.directory_error && app.entry_count == ENTRY_CAP);
    }
    /* Removing a single entry during enumeration does not invalidate the rest. */
    browser_scan_begin(&app);
    metadata_error = ENOENT;
    drain();
    metadata_error = 0;
    assert(!app.directory_error && app.entry_count == ENTRY_CAP);
    for (int i = 0; i < app.entry_count; i++)
        assert(strcmp(app.entries[i].path, metadata_failure));
    browser_scan_begin(&app);
    drain();
    assert(!app.directory_error && app.entry_count == ENTRY_CAP);
}
static void locate_one_pass(const char *roms)
{
    char folder[PATH_CAP], path[PATH_CAP], first[PATH_CAP] = "", last[PATH_CAP] = "";
    assert(path_join(folder, roms, "locate-control") && !mkdir(folder, 0777));
    const unsigned count = ENTRY_CAP * 3 + 7;
    for (unsigned i = 0; i < count; i++) {
        char name[32];
        snprintf(name, sizeof name, "Locate%04u.txt", i);
        assert(path_join(path, folder, name));
        FILE *file = fopen(path, "w");
        assert(file && !fclose(file));
    }
    /* Choose targets by actual directory order, independently of the host FS. */
    void *directory = directory_scan_open(folder);
    assert(directory);
    DirectoryRecord record;
    while (directory_scan_read(directory, &record))
        if (record.valid && record.regular) {
            assert(path_join(last, folder, record.name));
            if (!*first)
                path_copy(first, last, PATH_CAP);
        }
    directory_scan_close(directory);
    assert(*first && *last);
    Location *location = &app.locations[CATEGORY_GAMES];
    for (unsigned sort = 0; sort < 4; sort++) {
        app.sort_mode = sort;
        location->batch = location->selected = location->scroll = 0;
        path_copy(location->path, folder, PATH_CAP);
        unsigned opened = scan_opens, reads = total_reads;
        browser_scan_begin(&app);
        app.scan_seek_all = true;
        path_copy(app.scan_restore_path, last, PATH_CAP);
        drain();
        assert(!app.directory_error && location->batch == 3 && app.entry_count == 7 &&
               app_selected(&app) && !strcmp(app_selected(&app)->path, last));
        assert(scan_opens == opened + 1 && total_reads - reads <= count + 3);
    }
    /* An early match stops after its batch, rather than traversing the folder. */
    location->batch = 0;
    unsigned opened = scan_opens, reads = total_reads;
    browser_scan_begin(&app);
    app.scan_seek_all = true;
    path_copy(app.scan_restore_path, first, PATH_CAP);
    drain();
    assert(location->batch == 0 && app.entry_count == ENTRY_CAP && app.truncated &&
           !strcmp(app_selected(&app)->path, first));
    assert(scan_opens == opened + 1 && total_reads - reads <= ENTRY_CAP + 3);
    /* Missing/filtered results finish once and retain the ordinary message. */
    location->batch = 0;
    app.panel = PANEL_NONE;
    opened = scan_opens;
    reads = total_reads;
    browser_scan_begin(&app);
    app.scan_seek_all = true;
    assert(path_join(app.scan_restore_path, folder, "Missing.txt"));
    drain();
    assert(!app.directory_error && app.panel == PANEL_MESSAGE && !app.scan_seek_all &&
           strstr(app.message, "not visible"));
    assert(scan_opens == opened + 1 && total_reads - reads <= count + 3);
    app.panel = PANEL_NONE;
    /* A failure after crossing a batch boundary still discards partial work. */
    location->batch = 0;
    browser_scan_begin(&app);
    app.scan_seek_all = true;
    path_copy(app.scan_restore_path, last, PATH_CAP);
    fail_after = ENTRY_CAP + 30;
    read_calls = 0;
    drain();
    fail_after = -1;
    assert(app.directory_error && !app.entry_count && !app.scan_count && !app.scan_seek_all);
    app.sort_mode = 0;
    location->batch = 0;
    path_copy(location->path, roms, PATH_CAP);
    browser_scan_begin(&app);
    drain();
}
int main(int argc, char **argv)
{
    assert(argc == 2 || argc == 3);
    if (argc == 3) {
        char *end;
        unsigned long count = strtoul(argv[2], &end, 10);
        assert(!*end && count >= 1000 && count <= 100000);
        fixture_count = (unsigned)count;
    }
    char folder[PATH_CAP], path[PATH_CAP];
    assert(path_join(path, argv[1], "cover.png") && !mkdir(path, 0777));
    assert(path_join(folder, argv[1], "roms") && !mkdir(folder, 0777));
    for (unsigned i = 0; i < fixture_count; i++) {
        char name[32];
        snprintf(name, sizeof name, "%04d.txt", i);
        assert(path_join(path, folder, name));
        FILE *file = fopen(path, "w");
        assert(file && !fclose(file));
    }
    app_init(&app, argv[1], true, true);
    app_category(&app, CATEGORY_FILES);
    bool found_cover_folder = false;
    for (int i = 0; i < app.entry_count; i++)
        if (!strcmp(app.entries[i].name, "cover.png"))
            found_cover_folder = app.entries[i].kind == ITEM_DIRECTORY;
    assert(found_cover_folder);
    app_category(&app, CATEGORY_GAMES);
    assert(app.entry_count == 512 && app.truncated);
    static FolderCache cache;
    // This 512-row list overflowed a 32 KiB snapshot with fixed-width metadata.
    static App compact;
    compact.storage_ready = compact.dsi_mode = true;
    compact.scan_count = ENTRY_CAP;
    folder_cache_attach(&compact, &cache);
    strcpy(compact.locations[0].path, "sd:/roms");
    const int64_t dates[] = {0, 1234567890, UINT32_MAX, -1, INT64_MAX};
    for (int i = 0; i < ENTRY_CAP; i++) {
        Entry *e = &compact.entries[i];
        snprintf(e->name, sizeof e->name, "%048d.nds", i);
        e->kind = i % 2 ? ITEM_DIRECTORY : ITEM_FILE;
        e->size = i % 2 ? 0 : UINT32_MAX;
        e->modified = dates[i % 5];
    }
    folder_cache_store(&compact);
    memset(compact.entries, 0, sizeof compact.entries);
    assert(folder_cache_restore(&compact) && compact.scan_count == ENTRY_CAP);
    for (int i = 0; i < ENTRY_CAP; i++) {
        const Entry *e = &compact.entries[i];
        assert(e->modified == dates[i % 5] && e->size == (i % 2 ? 0 : UINT32_MAX));
        assert(e->kind == (i % 2 ? ITEM_DIRECTORY : ITEM_FILE));
    }
    folder_cache_clear(&compact);
    memset(&cache, 0, sizeof cache);
    folder_cache_attach(&app, &cache);
    // A third tab should displace the least recently visited listing.
    assert(path_join(path, argv[1], "apps") && !mkdir(path, 0777));
    char example[PATH_CAP];
    assert(path_join(example, path, "Example.txt"));
    FILE *sample = fopen(example, "w");
    assert(sample && !fclose(sample));
    browser_refresh(&app);
    app.locations[CATEGORY_GAMES].selected = 17;
    Entry original = app.entries[17];
    strcpy(app.entries[17].internal_title, "stale");
    app.entries[17].artwork_hint = 3;
    app.frame_count++;
    app_category(&app, CATEGORY_FILES);
    unsigned cold_reads = total_reads, cold_opens = scan_opens;
    app_category(&app, CATEGORY_GAMES);
    assert(cache.hits == 1 && scan_opens == cold_opens && total_reads == cold_reads);
    assert(app.truncated && app.entry_count == ENTRY_CAP &&
           !strcmp(app_selected(&app)->path, original.path));
    assert(!app.entries[17].internal_title[0] && !app.entries[17].artwork_hint);
    app.frame_count++;
    app_category(&app, CATEGORY_APPS);
    assert(app.entry_count == 1 && !app.directory_error);
    cold_opens = scan_opens;
    cold_reads = total_reads;
    app_category(&app, CATEGORY_GAMES);
    assert(scan_opens == cold_opens && total_reads == cold_reads);
    // A cache hit must not extend the original 30-second freshness window.
    app.frame_count += 1798;
    app_category(&app, CATEGORY_GAMES);
    assert(scan_opens == cold_opens + 1);
    cold_opens = scan_opens;
    assert(!remove(example) && !rmdir(path));
    app.show_hidden = true;
    app_category(&app, CATEGORY_GAMES);
    assert(scan_opens == cold_opens + 1);
    app.frame_count += 1800;
    app_category(&app, CATEGORY_GAMES);
    assert(scan_opens == cold_opens + 2);
    browser_refresh(&app);
    assert(scan_opens == cold_opens + 3);
    app.show_hidden = false;
    app.locations[CATEGORY_GAMES].selected = 0;
    app_category(&app, CATEGORY_HOME);
    folder_cache_clear(&app);
    app.frame_count += 10;
    app.selection_idle_frames = 60;
    app.tab_focus_fixed = 0;
    unsigned before_open = scan_opens;
    app.updates.busy = true;
    folder_cache_idle(&app);
    assert(scan_opens == before_open);
    app.updates.busy = false;
    folder_cache_idle(&app);
    assert(cache.pending && scan_opens == before_open + 1);
    unsigned before_read = total_reads;
    app.navigation_held = true;
    folder_cache_idle(&app);
    assert(before_read == total_reads);
    app.navigation_held = false;
    app.storage_clock = fake_clock;
    simulated_read_cost = 25;
    folder_cache_idle(&app);
    assert(total_reads == before_read + 1);
    simulated_read_cost = 0;
    app.storage_clock = NULL;
    folder_cache_idle(&app);
    assert(total_reads == before_read + 5);
    app_category(&app, CATEGORY_GAMES);
    assert(cache.promoted == 1 && !cache.directory && scan_opens == before_open + 1);
    assert(app.entry_count == 512 && app.truncated && !strcmp(app.entries[17].path, original.path));
    app_category(&app, CATEGORY_HOME);
    app.frame_count += 10;
    app.selection_idle_frames = 60;
    app.tab_focus_fixed = 0;
    folder_cache_clear(&app);
    int home_count = app.entry_count;
    folder_cache_idle(&app);
    read_calls = 0;
    fail_after = 2;
    folder_cache_idle(&app);
    fail_after = -1;
    assert(!cache.pending && !cache.directory && !cache.completed && home_count == app.entry_count);
    before_open = scan_opens;
    app.frame_count += 179;
    folder_cache_idle(&app);
    assert(!cache.pending && scan_opens == before_open);
    app.frame_count++;
    for (int i = 0; i < 300 && !cache.completed; i++) {
        unsigned last = total_reads;
        folder_cache_idle(&app);
        assert(total_reads - last <= 4 && app.entry_count == home_count);
    }
    assert(cache.completed == 1 && !cache.directory && scan_opens == before_open + 1);
    before_open = scan_opens;
    before_read = total_reads;
    app_category(&app, CATEGORY_GAMES);
    assert(scan_opens == before_open && total_reads == before_read && app.truncated);
    assert(app.entry_count == ENTRY_CAP && !strcmp(app.entries[17].path, original.path));
    folder_cache_attach(&app, NULL);
    app_scan(&app);
    ItemPreferences item;
    item_preferences_display_clear();
    unsigned baseline_probes = item_probes, baseline_layout = storage_layout_reads;
    for (int i = 0; i < 24; i++)
        assert(!item_preferences_display(app.root, app.entries[i].path, &item));
    assert(item_probes == baseline_probes && storage_layout_reads == baseline_layout);
    /* Session snapshot is invalidated by in-app edits. Fresh launch reads
     * don't use the snapshot even if another app changed the directory. */
    assert(path_prepare_preferences_directory(app.root));
    assert(path_preferences_file(path, app.root, "items") && !mkdir(path, 0777));
    assert(item_preferences_resolve(app.root, app.entries[0].path, &item));
    memset(&item, 0, sizeof item);
    path_copy(item.cover, app.entries[1].path, PATH_CAP);
    assert(item_preferences_save(app.root, app.entries[0].path, &item));
    assert(item_preferences_display(app.root, app.entries[0].path, &item) && *item.cover);
    baseline_layout = storage_layout_reads;
    for (int i = 1; i < 24; i++)
        assert(!item_preferences_display(app.root, app.entries[i].path, &item));
    assert(storage_layout_reads == baseline_layout);
    app_category(&app, CATEGORY_APPS);
    app_category(&app, CATEGORY_GAMES);
    assert(item_preferences_display(app.root, app.entries[0].path, &item) && *item.cover);
    assert(storage_layout_reads == baseline_layout);
    icons_reset(&app);
    assert(item_preferences_display(app.root, app.entries[0].path, &item) && *item.cover);
    assert(storage_layout_reads > baseline_layout);
    app.navigation_held = true;
    baseline_probes = item_probes;
    unsigned icon_reads = app.icon_reads;
    for (int i = 0; i < 60; i++) {
        app_move(&app, 1);
        app_tick(&app);
    }
    assert(item_probes == baseline_probes && app.icon_reads == icon_reads);
    app.navigation_held = false;

    /* Inject a slow card, including timer wrap. One stalled record must
     * return to the caller, not trigger 15 more slow reads before input. */
    browser_scan_begin(&app);
    app.storage_clock = fake_clock;
    simulated_clock = (unsigned)-25;
    simulated_read_cost = 120;
    unsigned reads_before_slice = total_reads;
    browser_scan_step(&app);
    assert(total_reads == reads_before_slice + 1 && app.scan_directory);
    simulated_read_cost = 12;
    reads_before_slice = total_reads;
    browser_scan_step(&app);
    assert(total_reads == reads_before_slice + 4 && app.scan_directory);
    simulated_read_cost = 0;
    reads_before_slice = total_reads;
    browser_scan_step(&app);
    assert(total_reads == reads_before_slice + 128 && app.scan_directory);
    app.navigation_held = true;
    reads_before_slice = total_reads;
    browser_scan_step(&app);
    assert(total_reads == reads_before_slice + 16 && app.scan_directory);
    app.navigation_held = false;
    app.updates.busy = true;
    reads_before_slice = total_reads;
    browser_scan_step(&app);
    assert(total_reads == reads_before_slice + 16 && app.scan_directory);
    app.updates.busy = false;
    simulated_read_cost = 6;
    simulated_clock = (unsigned)-30;
    reads_before_slice = total_reads;
    browser_scan_step(&app);
    assert(total_reads == reads_before_slice + 24 && app.scan_directory);
    simulated_read_cost = 0;
    app.storage_clock = NULL;
    browser_scan_cancel(&app);
    read_failures();
    metadata_failures();
    browser_scan_begin(&app);
    browser_scan_step(&app);
    assert(app.scan_directory && app.scan_visited <= 16 && app.entry_count == 0);
    browser_scan_cancel(&app);
    assert(!app.scan_directory && !app.scan_count);
    browser_scan_begin(&app);
    drain();
    assert(app.entry_count == 512 && app.truncated);
    bool *seen = calloc(fixture_count, sizeof *seen);
    assert(seen);
    for (int i = 0; i < app.entry_count; i++) {
        unsigned number = (unsigned)atoi(app.entries[i].name);
        assert(number < fixture_count && !seen[number]);
        seen[number] = true;
    }
    while (app.truncated) {
        unsigned previous = app.locations[CATEGORY_GAMES].batch;
        browser_batch(&app, 1);
        assert(app.locations[CATEGORY_GAMES].batch == previous + 1);
        unsigned remaining = fixture_count - app.locations[CATEGORY_GAMES].batch * ENTRY_CAP;
        assert(app.entry_count == (int)(remaining > ENTRY_CAP ? ENTRY_CAP : remaining));
        assert(app.truncated == (remaining > ENTRY_CAP));
        for (int i = 0; i < app.entry_count; i++) {
            unsigned number = (unsigned)atoi(app.entries[i].name);
            assert(number < fixture_count && !seen[number]);
            seen[number] = true;
        }
    }
    for (unsigned i = 0; i < fixture_count; i++)
        assert(seen[i]);
    free(seen);
    unsigned last_batch = app.locations[CATEGORY_GAMES].batch;
    int last_count = app.entry_count;
    assert(app_save(&app));
    app_init(&restored, argv[1], true, true);
    assert(restored.locations[CATEGORY_GAMES].batch == last_batch &&
           restored.entry_count == last_count);
    /* A saved later batch can disappear after the card's library is pruned.
     * Boot and refresh must recover to a real batch, not show an empty folder. */
    for (int i = 0; i < restored.entry_count; i++)
        assert(!remove(restored.entries[i].path));
    app_init(&restored, argv[1], true, true);
    assert(!restored.locations[CATEGORY_GAMES].batch && restored.entry_count == ENTRY_CAP);
    assert(restored.truncated == (fixture_count - (unsigned)last_count > ENTRY_CAP));
    assert(app_save(&restored));
    browser_refresh(&app);
    assert(!app.locations[CATEGORY_GAMES].batch && app.entry_count == ENTRY_CAP);
    while (app.locations[CATEGORY_GAMES].batch)
        browser_batch(&app, -1);
    assert(app.locations[CATEGORY_GAMES].batch == 0 && app.entry_count == ENTRY_CAP);
    browser_scan_begin(&app);
    app_category(&app, CATEGORY_HOME);
    assert(!app.scan_directory && app.category == CATEGORY_HOME);
    app_category(&app, CATEGORY_GAMES);
    char filtered[PATH_CAP];
    assert(path_join(filtered, folder, "filtered-control") && !mkdir(filtered, 0777));
    for (int i = 0; i < ENTRY_CAP + 1; i++) {
        char name[32];
        snprintf(name, sizeof name, "%04d.weird", i);
        assert(path_join(path, filtered, name));
        FILE *file = fopen(path, "w");
        assert(file && !fclose(file));
    }
    assert(path_join(path, filtered, "Visible.txt"));
    FILE *visible = fopen(path, "w");
    assert(visible && !fclose(visible));
    path_copy(app.locations[CATEGORY_GAMES].path, filtered, PATH_CAP);
    app_scan(&app);
    assert(app.entry_count == ENTRY_CAP && app.truncated);
    browser_batch(&app, 1);
    assert(app.locations[CATEGORY_GAMES].batch == 1 && app.entry_count == 2);
    app.filter_recognized = true;
    browser_scan_begin(&app);
    browser_restore_selection(&app, path);
    drain();
    assert(!app.locations[CATEGORY_GAMES].batch && app.entry_count == 1);
    assert(!strcmp(app_selected(&app)->path, path));
    /* An actually empty filtered folder must finish rather than restarting. */
    assert(!remove(path));
    app.locations[CATEGORY_GAMES].batch = 4095;
    browser_scan_begin(&app);
    drain();
    assert(!app.locations[CATEGORY_GAMES].batch && !app.entry_count && !app.scan_directory);
    app.filter_recognized = false;
    char restore_folder[PATH_CAP];
    assert(path_join(restore_folder, folder, "restore-control") && !mkdir(restore_folder, 0777));
    for (int i = 0; i < 3; i++) {
        char name[32];
        snprintf(name, sizeof name, "%d.txt", i);
        assert(path_join(path, restore_folder, name));
        FILE *file = fopen(path, "w");
        assert(file && !fclose(file));
    }
    path_copy(app.locations[CATEGORY_GAMES].path, restore_folder, PATH_CAP);
    app_scan(&app);
    app.locations[CATEGORY_GAMES].selected = 1;
    char selected_path[PATH_CAP];
    path_copy(selected_path, app_selected(&app)->path, sizeof selected_path);
    assert(app_save(&app));
    assert(path_join(path, restore_folder, "saves") && !mkdir(path, 0777));
    app_init(&restored, argv[1], true, true);
    assert(!strcmp(app_selected(&restored)->path, selected_path));
    assert(restored.entry_count == 3 && restored.locations[CATEGORY_GAMES].selected == 1);
    app.hide_save_folders = false;
    assert(app_save(&app));
    app_init(&restored, argv[1], true, true);
    assert(restored.entry_count == 4 && restored.locations[CATEGORY_GAMES].selected == 2);
    locate_one_pass(folder);
    path_copy(app.locations[CATEGORY_GAMES].path, restore_folder, PATH_CAP);
    browser_scan_begin(&app);
    stale_errno = true;
    drain();
    stale_errno = false;
    assert(!app.directory_error && app.entry_count == 4);
    browser_scan_begin(&app);
    storage_observe(&app, false);
    assert(!app.scan_directory && app.storage_lost);
    printf("PASS: bounded directory work, cancellation, unpublished partial snapshots, %u-file "
           "batch coverage, read-error discard/retry, stale/filtered batch recovery and persistent "
           "batch selection\n",
           fixture_count);
}
