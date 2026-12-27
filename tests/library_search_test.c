#include "app.h"
#include "browser.h"
#include "library_search.h"
#include "paths.h"
#include "picker.h"
#include "renderer.h"
#include "storage_state.h"
#include "tabs.h"
#include "themes.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static App app;
static unsigned index_reads;
static unsigned directory_opens;
void *__real_directory_scan_open(const char *path);
void *__wrap_directory_scan_open(const char *path)
{
    directory_opens++;
    return __real_directory_scan_open(path);
}
static unsigned clock_line;
static unsigned slow_storage_clock(void)
{
    return clock_line += 120;
}
static bool truncate_on_open, fail_close, fail_metadata;
static FILE *index_file;
FILE *__real_fopen(const char *, const char *);
int __real_fclose(FILE *);
int __real_fstat(int, struct stat *);
FILE *__wrap_fopen(const char *path, const char *mode)
{
    bool index = strstr(path, "/cache/library.gli") && mode[0] == 'r';
    if (index) {
        index_reads++;
        if (truncate_on_open) {
            struct stat status;
            assert(!stat(path, &status) && status.st_size > 32);
            assert(!truncate(path, status.st_size - 1));
        }
    }
    FILE *file = __real_fopen(path, mode);
    if (index)
        index_file = file;
    return file;
}
int __wrap_fclose(FILE *file)
{
    bool deny = file == index_file && fail_close;
    if (file == index_file)
        index_file = NULL;
    int result = __real_fclose(file);
    if (deny) {
        errno = EIO;
        return EOF;
    }
    return result;
}
int __wrap_fstat(int descriptor, struct stat *status)
{
    if (index_file && fileno(index_file) == descriptor && fail_metadata) {
        errno = EIO;
        return -1;
    }
    return __real_fstat(descriptor, status);
}
static struct {
    unsigned before;
    uint16_t pixels[256 * 192];
    unsigned after;
} top, bottom;
static void draw(void)
{
    top.before = top.after = bottom.before = bottom.after = 0x1234ABCD;
    render_app(&app, top.pixels, bottom.pixels, "12:00");
    assert(top.before == 0x1234ABCD && top.after == 0x1234ABCD);
    assert(bottom.before == 0x1234ABCD && bottom.after == 0x1234ABCD);
}
static void install(const char *root, const char *name)
{
    char path[PATH_CAP];
    assert(path_join(path, root, name));
    FILE *in = fopen(path, "rb");
    assert(path_preferences_file(path, root, "cache/library.gli"));
    FILE *out = fopen(path, "wb");
    assert(in && out);
    unsigned char buffer[4096];
    size_t size;
    while ((size = fread(buffer, 1, sizeof buffer, in)))
        assert(fwrite(buffer, 1, size, out) == size);
    assert(!ferror(in) && !fclose(in) && !fclose(out));
}
static void finish(void)
{
    unsigned steps = 0;
    while (app.search->pending && steps++ < 10000)
        library_search_step(&app);
    assert(!app.search->pending);
    draw();
}
static void query(const char *text)
{
    path_copy(app.search->query, text, SEARCH_QUERY_CAP);
    library_search_start(&app);
    finish();
}
static void index_failures(const char *root)
{
    for (unsigned failure = 0; failure < 6; failure++) {
        install(root, "valid.gli");
        assert(library_search_open(&app));
        strcpy(app.search->query, failure == 2 ? "Game" : "no matching term");
        truncate_on_open = failure == 0;
        fail_close = failure == 1 || failure == 2;
        fail_metadata = failure == 3;
        library_search_start(&app);
        truncate_on_open = false;
        if (failure == 4) {
            char path[PATH_CAP];
            struct stat status;
            assert(path_preferences_file(path, root, "cache/library.gli"));
            assert(!stat(path, &status) && status.st_size > 32);
            assert(!truncate(path, status.st_size - 1));
        }
        if (failure == 5)
            fail_metadata = true;
        finish();
        fail_close = fail_metadata = false;
        assert(!app.search->available && !app.search->count && !app.search->more &&
               !app.search->file);
        /* A clean retry must recover without rebuilding or restarting Gloam. */
        install(root, "valid.gli");
        query("Game0012");
        assert(app.search->available && app.search->count == 1);
        library_search_close(&app);
    }
    /* Header-only availability checks must honor close errors too. */
    install(root, "valid.gli");
    fail_close = true;
    assert(library_search_open(&app) && !app.search->available && !app.search->file);
    fail_close = false;
    query("Game0012");
    assert(app.search->available && app.search->count == 1);
    library_search_close(&app);
}
static void directory_search(const char *root)
{
    char folder[PATH_CAP];
    assert(path_join(folder, root, "roms/Nintendo DS/E"));
    app.show_hidden = app.show_system = false;
    app.filter_recognized = false;
    app_category(&app, CATEGORY_GAMES);
    Location previous = app.locations[CATEGORY_GAMES];
    path_copy(app.locations[CATEGORY_GAMES].path, folder, PATH_CAP);
    for (int legacy = 0; legacy < 2; legacy++) {
        install(root, legacy ? "directory-old.gli" : "directory.gli");
        unsigned opens = directory_opens;
        assert(library_search_open(&app) && app.search->mode == SEARCH_TAB);
        query("echo");
        library_search_page(&app, 1);
        finish();
        assert(app.search->count == 3);
        library_search_scope(&app);
        assert(app.search->mode == SEARCH_ALL && app.search->page == 0 && !app.search->count);
        library_search_start(&app);
        assert(app.search->pending);
        library_search_touch(&app, 202, 10);
        assert(app.search->mode == SEARCH_DIRECTORY && !app.search->pending && !app.search->file);
        assert(!strcmp(app.search->scope, folder) && !strcmp(app.search->query, "echo"));
        library_search_start(&app);
        finish();
        assert(app.search->count == 16 && app.search->more);
        library_search_page(&app, 1);
        finish();
        assert(app.search->count == 1 && strstr(app.search->results[0], "/E/Echo 16.nds"));
        query("");
        library_search_page(&app, 1);
        finish();
        assert(app.search->count == 1 && !app.search->more);
        query("demo");
        assert(!app.search->count);
        library_search_scope(&app);
        assert(app.search->mode == SEARCH_TAB);
        library_search_start(&app);
        finish();
        assert(app.search->count == 1 && directory_opens == opens);
        library_search_close(&app);
    }
    app.locations[CATEGORY_GAMES] = previous;
    app_category(&app, CATEGORY_FILES);
    previous = app.locations[CATEGORY_FILES];
    path_copy(app.locations[CATEGORY_FILES].path, root, PATH_CAP);
    assert(library_search_open(&app));
    library_search_scope(&app);
    assert(app.search->mode == SEARCH_ALL);
    library_search_close(&app);
    path_copy(app.locations[CATEGORY_FILES].path, folder, PATH_CAP);
    assert(library_search_open(&app));
    library_search_scope(&app);
    assert(app.search->mode == SEARCH_DIRECTORY);
    query("two");
    assert(!app.search->count);
    library_search_scope(&app);
    assert(app.search->mode == SEARCH_ALL);
    query("two");
    assert(app.search->count == 1);
    library_search_close(&app);
    app.locations[CATEGORY_FILES] = previous;
    app_category(&app, CATEGORY_HOME);
    assert(library_search_open(&app));
    library_search_scope(&app);
    assert(app.search->mode == SEARCH_ALL);
    library_search_close(&app);
    install(root, "valid.gli");
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *root = argv[1];
    assert(sizeof(LibrarySearch) < 14 * 1024);
    app_init(&app, root, true, true);
    assert(!app.search && !index_reads); /* No index I/O or allocation during boot. */
    app_category(&app, CATEGORY_GAMES);
    assert(library_search_open(&app));
    assert(app.search->available && !app.search->file);
    draw();
    strcpy(app.search->query, "no match anywhere");
    install(root, "large.gli");
    library_search_start(&app);
    app.storage_clock = slow_storage_clock;
    library_search_step(&app);
    assert(app.search->visited == 64 && !app.search->decoded && app.search->pending);
    app.storage_clock = NULL;
    app_back(&app);
    assert(!app.search && !app.launch_requested); /* In-flight cancellation closes the stream. */
    install(root, "valid.gli");
    assert(library_search_open(&app));
    query("  gAmE  0012  ");
    assert(app.search->count == 1);
    query("gAmE");
    assert(app.search->count == 16 && app.search->more && app.search->page == 0);
    char first[PATH_CAP];
    path_copy(first, app.search->results[0], PATH_CAP);
    library_search_page(&app, 1);
    finish();
    assert(app.search->page == 1 && !strstr(app.search->results[0], "Game0000"));
    char second[PATH_CAP];
    path_copy(second, app.search->results[0], PATH_CAP);
    library_search_page(&app, 1);
    finish();
    assert(app.search->page == 2);
    library_search_page(&app, -1);
    finish();
    assert(app.search->page == 1 && !strcmp(second, app.search->results[0]));
    assert(app.search->decoded == SEARCH_PAGE_CAP + 1);
    library_search_page(&app, -1);
    finish();
    assert(app.search->page == 0 && !strcmp(first, app.search->results[0]));
    library_search_page(&app, 1);
    finish();
    library_search_edit(&app);
    library_search_start(&app);
    finish();
    assert(app.search->page == 0 && !strcmp(first, app.search->results[0]));
    query("Game0012");
    assert(app.search->count == 1);
    query("Game0012z");
    assert(!app.search->count); /* Last mismatching character must not be accepted. */
    query("books über");
    assert(!app.search->count); /* Current Games scope excludes Media. */
    library_search_scope(&app);
    query("books ÜBER");
    assert(app.search->count == 1 && strstr(app.search->results[0], "Überblick"));
    query("日本");
    assert(app.search->count == 1);
    library_search_edit(&app);
    library_search_erase(&app);
    assert(!strcmp(app.search->query, "日"));
    query("Hidden");
    assert(!app.search->count);
    app.show_hidden = true;
    query("Hidden");
    assert(app.search->count == 1);
    query("System game");
    assert(!app.search->count);
    app.show_system = true;
    query("System game");
    assert(app.search->count == 1);
    /* Search must not expose descendants of folders hidden in the browser.
     * Folder matching is case-insensitive, whole-component and excludes filenames. */
    query("SaveNeedle");
    assert(!app.search->count);
    query("StateNeedle");
    assert(!app.search->count);
    query("FirmwareNeedle");
    assert(!app.search->count);
    app.hide_save_folders = false;
    query("SaveNeedle");
    assert(app.search->count == 1);
    query("StateNeedle");
    assert(app.search->count == 1);
    query("FirmwareNeedle");
    assert(!app.search->count);
    app.hide_bios_folders = false;
    query("FirmwareNeedle");
    assert(app.search->count == 1);
    app.hide_save_folders = app.hide_bios_folders = true;
    /* An explicitly assigned tab root remains browsable even when its own
     * name is "saves"; only hidden descendants of that root are filtered. */
    int direct = tabs_find(&app, "extra");
    assert(direct >= CATEGORY_COUNT);
    char previous_root[PATH_CAP];
    path_copy(previous_root, app.tabs[direct].home, PATH_CAP);
    assert(path_join(app.tabs[direct].home, app.root, "roms/SAVES"));
    query("SaveNeedle");
    assert(app.search->count == 1);
    app.search->mode = SEARCH_TAB;
    query("SaveNeedle");
    assert(!app.search->count); /* Games still hides that descendant. */
    app.search->mode = SEARCH_ALL;
    path_copy(app.tabs[direct].home, previous_root, PATH_CAP);
    query("VisibleNeedle");
    assert(app.search->count == 1);
    query("saves.nds");
    assert(app.search->count == 1);
    query("bios.nds");
    assert(app.search->count == 1);
    query("Ignore");
    assert(!app.search->count); /* Outside configured library roots. */
    app.filter_recognized = true;
    query("Game0012");
    assert(app.search->count == 1); /* Recognized TXT files also appear in browsing. */
    char visible[PATH_CAP];
    path_copy(visible, app.search->results[0], PATH_CAP);
    app.show_hidden = false;
    strcpy(strrchr(app.search->results[0], '/') + 1, ".setup.nds");
    library_search_activate(&app);
    assert(app.search && strstr(app.search->status, "Hidden") && !app.launch_requested);
    app.search->status[0] = 0;
    library_search_locate(&app);
    assert(app.search && strstr(app.search->status, "Hidden"));
    path_copy(app.search->results[0], visible, PATH_CAP);
    app.show_hidden = true;
    unsigned scans = directory_opens;
    library_search_locate(&app);
    assert(!app.search && app_selected(&app) && app.filter_recognized);
    assert(directory_opens == scans + 1);
    const char *folder_path = app.locations[app.category].path;
    assert(folder_path[strlen(folder_path) - 1] != '/');
    assert(strstr(app_selected(&app)->path, "/Game0012.txt"));
    assert(library_search_open(&app));
    library_search_scope(&app); /* Continue checking all libraries. */
    query("Standalone");
    assert(app.search->count == 1); /* A known image type does not require a player. */
    query("Unbound audio");
    assert(app.search->count == 1); /* Common media stays visible without a player installed. */
    query("Unsupported");
    assert(!app.search->count);
    query("Player");
    assert(app.search->count == 1);
    library_search_activate(&app);
    assert(app.search && app.panel == PANEL_MESSAGE && !app.launch_requested);
    draw();
    app_back(&app);
    assert(app.search && app.panel == PANEL_NONE);
    query("Notes.md");
    assert(app.search->count == 1);
    library_search_activate(&app);
    assert(app.search && app.picker.open && app.picker.kind == PICKER_HANDLER);
    draw();
    app_back(&app);
    assert(app.search && !app.picker.open);
    app.filter_recognized = false;
    query("MovedAway");
    assert(app.search->count == 1);
    library_search_activate(&app);
    assert(app.search && strstr(app.search->status, "moved"));
    /* Locate a title in a later folder batch, retaining the normal browser/launch path. */
    library_search_close(&app);
    app_category(&app, CATEGORY_GAMES);
    /* Game0012 may have landed in either batch on the host filesystem.
     * Start from batch zero before asking the browser to advance. */
    if (app.locations[app.category].batch)
        browser_batch(&app, -1);
    assert(!app.locations[app.category].batch && app.truncated);
    browser_batch(&app, 1);
    assert(app.locations[app.category].batch == 1 && app.entry_count);
    char later[PATH_CAP];
    later[0] = 0;
    for (int i = 0; i < app.entry_count; i++)
        if (app.entries[i].kind == ITEM_FILE) {
            path_copy(later, app.entries[i].path, PATH_CAP);
            break;
        }
    assert(*later);
    assert(library_search_open(&app));
    query(strrchr(later, '/') + 1);
    assert(app.search->count == 1);
    library_search_locate(&app);
    assert(!app.search && app_selected(&app) && !strcmp(app_selected(&app)->path, later));
    assert(app.locations[app.category].batch == 1 && !app.launch_requested);
    assert(library_search_open(&app));
    assert(library_search_key_letter(app.search->cursor) == 'q');
    static const char layout[] = "1234567890qwertyuiopasdfghjkl-zxcvbnm_./";
    for (unsigned i = 0; i < SEARCH_KEYS; i++) {
        SearchKeyBox k = library_search_key_box(i);
        assert(k.x >= 0 && k.x + k.width <= 256 && k.y >= 45 && k.y + SEARCH_KEY_HEIGHT <= 170);
        if (i < SEARCH_SPACE) {
            library_search_touch(&app, k.x + k.width / 2, k.y + SEARCH_KEY_HEIGHT / 2);
            assert(app.search->cursor == i && app.search->query[i] == layout[i]);
        }
        int y = k.y + 1;
        app.search->cursor = i;
        draw();
        assert(bottom.pixels[y * 256 + k.x] == themes_palette(&app).accent);
        if (i >= SEARCH_SPACE) {
            unsigned ink_pixels = 0;
            for (int row = k.y; row < k.y + SEARCH_KEY_HEIGHT; row++)
                for (int col = k.x; col < k.x + k.width; col++)
                    ink_pixels += bottom.pixels[row * 256 + col] == themes_palette(&app).ink;
            assert(ink_pixels >= 20);
        }
    }
    assert(!strcmp(app.search->query, layout));
    app.search->query[0] = 0;
    app.search->cursor = SEARCH_SUBMIT;
    library_search_move(&app, 0, -1);
    assert(library_search_key_letter(app.search->cursor) == '_');
    library_search_move(&app, 0, 1);
    assert(app.search->cursor == SEARCH_SUBMIT);
    app.search->cursor = SEARCH_ERASE;
    library_search_move(&app, 0, 1);
    assert(library_search_key_letter(app.search->cursor) == '8');
    app.search->cursor = 10;
    library_search_move(&app, -1, 0);
    assert(library_search_key_letter(app.search->cursor) == 'p');
    library_search_move(&app, 1, 0);
    assert(library_search_key_letter(app.search->cursor) == 'q');
    library_search_touch(&app, 27, 80);   /* Between Q and W. */
    library_search_touch(&app, 9, 69);    /* Between keyboard rows. */
    library_search_touch(&app, 202, 150); /* Between Backspace and Search. */
    library_search_touch(&app, 222, 169); /* Below Search. */
    assert(app.search->editing && !*app.search->query);
    library_search_touch(&app, 9, 192);
    assert(app.search);
    library_search_touch(&app, 90, 150);
    assert(!*app.search->query);
    memset(app.search->query, 'q', SEARCH_QUERY_CAP - 1);
    library_search_touch(&app, 9, 75);
    assert(strstr(app.search->status, "full"));
    draw();
    app.search->query[0] = 0;
    app.search->idle = 300;
    library_search_touch(&app, 4, 75);
    assert(!app.search->idle && !strcmp(app.search->query, "q"));
    library_search_touch(&app, 90, 150);
    library_search_touch(&app, 90, 150);
    assert(!strcmp(app.search->query, "q "));
    library_search_touch(&app, 170, 150);
    assert(!strcmp(app.search->query, "q"));
    library_search_touch(&app, 170, 150);
    assert(!*app.search->query);
    library_search_touch(&app, 225, 150);
    assert(!app.search->editing);
    finish();
    library_search_edit(&app);
    for (int i = 0; i < 100; i++)
        library_search_move(&app, -1, -1);
    assert(app.search->cursor < SEARCH_KEYS);
    draw();
    library_search_touch(&app, 10, 180);
    assert(!app.search);
    int previous_tab = app.category;
    Location previous_location = app.locations[previous_tab];
    app_search_open(&app); /* X in the browser opens search without changing tabs. */
    assert(app.search && app.search->editing && app.panel == PANEL_NONE);
    app_back(&app);
    assert(!app.search && app.panel == PANEL_NONE && app.category == previous_tab);
    assert(!memcmp(&previous_location, &app.locations[previous_tab], sizeof previous_location));
    app_panel(&app, PANEL_ACTIONS);
    app.panel_selection = 2;
    app_search_open(&app); /* Same entry point as X in the item menu. */
    assert(app.search && app.panel == PANEL_NONE);
    app_back(&app);
    assert(!app.search && app.panel == PANEL_ACTIONS && app.panel_selection == 2);
    app_panel_close(&app);
    directory_search(root);
    /* Custom roots bound search and locate chooses the most specific tab. */
    int collection = tabs_find(&app, "collection");
    assert(collection >= CATEGORY_COUNT);
    app_category(&app, collection);
    assert(library_search_open(&app) && app.search->mode == SEARCH_TAB);
    library_search_scope(&app);
    library_search_scope(&app);
    assert(app.search->mode == SEARCH_DIRECTORY);
    query("Scoped");
    assert(!app.search->count);
    library_search_scope(&app);
    query("Escape");
    assert(!app.search->count); /* A similarly named sibling is outside this tab. */
    query("Scoped");
    assert(app.search->count == 1);
    library_search_locate(&app);
    assert(!app.search && app.category == collection && app_selected(&app));
    assert(strstr(app_selected(&app)->path, "/Collection/Deep/Scoped.nds"));
    assert(!app.launch_requested);
    app_back(&app);
    assert(!strcmp(app.locations[collection].path, app.tabs[collection].home));
    app_back(&app);
    assert(!strcmp(app.locations[collection].path, app.tabs[collection].home));
    app_category(&app, CATEGORY_GAMES);
    assert(library_search_open(&app));
    for (int n = 0; n < 32; n++) {
        char name[64];
        snprintf(name, sizeof name, "truncated-%d.gli", n);
        install(root, name);
        assert(library_search_open(&app) && !app.search->available);
        draw();
        app_back(&app);
        assert(!app.search);
    }
    for (int n = 0; n < 13; n++) {
        char name[64];
        snprintf(name, sizeof name, "bad-path-%d.gli", n);
        install(root, name);
        assert(library_search_open(&app));
        query("");
        assert(!app.search->available && !app.search->count && !app.search->file);
        library_search_close(&app);
    }
    for (int n = 0; n < 6; n++) {
        char name[64];
        snprintf(name, sizeof name, "bad-block-%d.gli", n);
        install(root, name);
        assert(library_search_open(&app));
        query("");
        assert(!app.search->available && !app.search->count && !app.search->file);
        library_search_close(&app);
    }
    const char *broken[] = {"bad-checksum.gli", "bad-count.gli", "bad-zero-count.gli",
                            "bad-table.gli"};
    for (unsigned n = 0; n < sizeof broken / sizeof *broken; n++) {
        install(root, broken[n]);
        assert(library_search_open(&app));
        query("no matching term");
        assert(!app.search->available && !app.search->file && !app.search->count);
        library_search_close(&app);
    }
    index_failures(root);
    install(root, "empty.gli");
    assert(library_search_open(&app));
    query("");
    assert(app.search->available && !app.search->count);
    library_search_close(&app);
    install(root, "large.gli");
    assert(library_search_open(&app));
    query("FinalNeedle");
    assert(app.search->records == 50000 && app.search->visited == 50000);
    assert(app.search->blocked && app.search->count == 1 && app.search->decoded < 128);
    library_search_close(&app);
    install(root, "legacy.gli");
    assert(library_search_open(&app));
    query("Game0012");
    assert(!app.search->blocked && app.search->count == 1);
    query("");
    library_search_page(&app, 1);
    finish();
    assert(strstr(app.search->results[0], "Game0016"));
    library_search_close(&app);
    install(root, "valid.gli");
    assert(library_search_open(&app));
    library_search_start(&app);
    storage_observe(&app, false);
    assert(!app.search && app.storage_lost && !app.launch_requested);
    draw();
    puts("PASS: no boot index I/O, bounded/paged Unicode search, scope/filters, stale/malformed "
         "indexes, late-batch locate, touch/back and SD-loss cleanup");
}
