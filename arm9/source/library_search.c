/* On-demand index reader: bounded work and memory, no directory walking. */
#include "library_search.h"
#include "app.h"
#include "browser.h"
#include "directory_scan.h"
#include "inspection.h"
#include "navigation_motion.h"
#include "paths.h"
#include "script_fonts.h"
#include "startup.h"
#include "tabs.h"
#include "text.h"
#include "ui_strings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#define INDEX_LIMIT (64u * 1024 * 1024)
static const char keyboard[] = "1234567890qwertyuiopasdfghjkl-zxcvbnm_./";
static const unsigned row_start[] = {0, 10, 20, 29, 38, SEARCH_KEYS};
_Static_assert(sizeof keyboard - 1 == SEARCH_SPACE, "Search key count");

static unsigned key_row(unsigned index)
{
    unsigned row = 0;
    while (row < 4 && index >= row_start[row + 1])
        row++;
    return row;
}

SearchKeyBox library_search_key_box(unsigned index)
{
    if (index >= SEARCH_KEYS)
        return (SearchKeyBox){0};
    unsigned row = key_row(index), column = index - row_start[row];
    int x = 4 + 25 * (int)column, width = 23;
    if (row == 2 || row == 3)
        x += 12;
    if (row == 4) {
        static const int edges[] = {4, 29, 54, 154, 204, 254};
        x = edges[column];
        width = edges[column + 1] - x - 2;
    }
    return (SearchKeyBox){x, 46 + 25 * (int)row, width};
}

char library_search_key_letter(unsigned index)
{
    return index < sizeof keyboard - 1 ? keyboard[index] : 0;
}

static uint32_t le32(const unsigned char *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint32_t checksum(const unsigned char *data, size_t size, uint32_t hash)
{
    while (size--)
        hash = (hash ^ *data++) * 16777619u;
    return hash;
}
static bool stop(LibrarySearch *s)
{
    FILE *file = s->file;
    bool valid = !file || !ferror(file);
    if (file && fclose(file))
        valid = false;
    s->file = NULL;
    s->pending = false;
    return valid;
}
void library_search_close(App *app)
{
    if (app->search)
        stop(app->search);
    free(app->search);
    app->search = NULL;
}
void library_search_back(App *app)
{
    if (!app->search)
        return;
    Panel parent = app->search->parent;
    int selected = app->search->parent_selection, scroll = app->search->parent_scroll;
    library_search_close(app);
    if (parent == PANEL_QUICK || parent == PANEL_ACTIONS) {
        app_panel(app, parent);
        app->panel_selection = selected;
        app->panel_scroll = scroll;
    }
}
static void failed(LibrarySearch *s, const char *message)
{
    stop(s);
    s->count = s->page = s->selected = s->scroll = s->idle = 0;
    s->built[0] = 0;
    s->more = s->available = false;
    path_copy(s->status, message, sizeof s->status);
}
/* Block filters can skip payload reads. Recheck size before publishing a page
 * so a truncated index cannot masquerade as a successful empty search. */
static bool complete(LibrarySearch *s)
{
    FILE *file = s->file;
    struct stat metadata;
    bool valid = file && !fstat(fileno(file), &metadata) && S_ISREG(metadata.st_mode) &&
                 metadata.st_size == (off_t)s->bytes;
    if (!stop(s))
        valid = false;
    if (!valid)
        failed(s, "Search index changed or could not be read. Reopen search or rebuild it.");
    return valid;
}
static bool open_index(App *app)
{
    LibrarySearch *s = app->search;
    stop(s);
    char path[PATH_CAP];
    if (!app->storage_ready || app->storage_lost ||
        !path_preferences_file(path, app->root, "cache/library.gli")) {
        failed(s, "SD unavailable. Normal browsing remains available.");
        return false;
    }
    FILE *file = fopen(path, "rb");
    if (!file) {
        failed(s, "No search index. Build one in desktop Setup > Library, then reopen search.");
        return false;
    }
    /* Inspect the opened file, not a pathname that may change before fopen. */
    struct stat metadata;
    if (fstat(fileno(file), &metadata) || !S_ISREG(metadata.st_mode) || metadata.st_size < 32 ||
        (uint64_t)metadata.st_size > INDEX_LIMIT) {
        fclose(file);
        failed(s, "Search index missing or invalid. Build it in desktop Setup > Library.");
        return false;
    }
    unsigned char header[32];
    bool valid = fread(header, 1, sizeof header, file) == sizeof header && !ferror(file) &&
                 (!memcmp(header, "GLIDX001", 8) || !memcmp(header, "GLIDX002", 8)) &&
                 checksum(header, 28, 2166136261u) == le32(header + 28);
    long bytes = (long)metadata.st_size;
    bool blocked = valid && !memcmp(header, "GLIDX002", 8);
    uint32_t blocks = valid ? le32(header + 24) : 0;
    uint64_t total = valid ? 32ULL + le32(header + 12) + (uint64_t)blocks * SEARCH_BLOCK_SIZE : 0;
    valid = valid && bytes >= 32 && (unsigned long)bytes <= INDEX_LIMIT &&
            total == (uint64_t)bytes && le32(header + 8) <= 1000000 &&
            le32(header + 8) <= le32(header + 12) / 9 &&
            (blocked ? blocks == (le32(header + 8) + 63) / 64 : blocks == 0);
    if (!valid) {
        fclose(file);
        failed(s, "Invalid search index. Rebuild it in desktop Setup > Library.");
        return false;
    }
    if (s->signature != le32(header + 28)) {
        s->page = 0;
        memset(s->bookmarks, 0, sizeof s->bookmarks);
    }
    s->signature = le32(header + 28);
    s->records = le32(header + 8);
    s->blocked = blocked;
    s->blocks = blocks;
    s->record_start = 32 + blocks * SEARCH_BLOCK_SIZE;
    s->record_end = s->record_start + le32(header + 12);
    s->remaining = s->decoded = 0;
    s->position = s->record_start;
    s->bytes = (uint32_t)bytes;
    uint64_t stamp = le32(header + 16) | (uint64_t)le32(header + 20) << 32;
    time_t date = (time_t)stamp;
    struct tm tm;
    if (stamp <= INT64_MAX && (uint64_t)date == stamp && gmtime_r(&date, &tm))
        strftime(s->built, sizeof s->built, "%Y-%m-%d %H:%M UTC", &tm);
    else
        strcpy(s->built, "Date unavailable");
    s->file = file;
    s->available = true;
    return true;
}
bool library_search_open(App *app)
{
    library_search_close(app);
    if (!app->storage_ready || app->storage_lost)
        return false;
    LibrarySearch *s = calloc(1, sizeof *s);
    if (!s)
        return false;
    app->search = s;
    s->cursor = row_start[1]; /* Start on Q. */
    s->parent = app->panel;
    s->parent_selection = app->panel_selection;
    s->parent_scroll = app->panel_scroll;
    inspection_close(app);
    startup_cancel(app);
    s->editing = true;
    s->mode = app->category == CATEGORY_HOME || app->category == CATEGORY_SYSTEM ||
                      app->category == CATEGORY_FILES
                  ? SEARCH_ALL
                  : SEARCH_TAB;
    path_copy(s->scope, tabs_browse_root(app, app->category), PATH_CAP);
    app->rail_focus = false;
    app->panel = PANEL_NONE;
    if (open_index(app)) {
        if (stop(s))
            strcpy(s->status, "Enter words, then Search. Empty query lists indexed files.");
        else
            failed(s, "Could not finish reading the search index. Reopen search.");
    }
    return true;
}
static void prepare_filter(const App *app);

static void begin(App *app)
{
    LibrarySearch *s = app->search;
    if (!s || !open_index(app))
        return;
    s->visited = s->count = s->selected = s->scroll = s->idle = 0;
    s->more = false;
    s->skip = s->page * SEARCH_PAGE_CAP;
    unsigned bookmark = s->page % SEARCH_PAGE_BOOKMARKS;
    if (s->page && s->bookmarks[bookmark].page == s->page) {
        uint32_t offset = s->bookmarks[bookmark].offset;
        uint32_t record = s->bookmarks[bookmark].record;
        if (offset < s->record_start || offset >= s->record_end || record >= s->records) {
            failed(s, "Search position unavailable. Reopen search.");
            return;
        }
        s->visited = record;
        s->position = offset;
        if (!s->blocked && fseek(s->file, s->position, SEEK_SET)) {
            failed(s, "Search position unavailable. Reopen search.");
            return;
        }
        s->skip = 0;
    }
    prepare_filter(app);
    s->editing = false;
    s->pending = true;
    strcpy(s->status, "Searching index... B cancels and returns.");
}
void library_search_start(App *app)
{
    if (!app->search)
        return;
    app->search->page = 0;
    memset(app->search->bookmarks, 0, sizeof app->search->bookmarks);
    begin(app);
}
static uint32_t fold(uint32_t c)
{
    if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ||
        (c >= 0x391 && c <= 0x3AB && c != 0x3A2) || (c >= 0x410 && c <= 0x42F))
        return c + 32;
    return c == 0x401 ? 0x451 : c;
}
static void add_gram(unsigned char *filter, uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t hash = ((2166136261u ^ a) * 16777619u ^ b) * 16777619u;
    hash = (hash ^ c) * 16777619u;
    unsigned first = hash & 2047, second = (hash >> 11) & 2047;
    filter[first / 8] |= 1u << (first % 8);
    filter[second / 8] |= 1u << (second % 8);
}
static void filter_text(unsigned char *filter, const char *text, bool words)
{
    uint32_t a = 0, b = 0;
    unsigned seen = 0;
    while (*text) {
        uint32_t c = fold(text_next(&text));
        if (words && c == ' ') {
            seen = 0;
            continue;
        }
        if (seen >= 2)
            add_gram(filter, a, b, c);
        a = b;
        b = c;
        seen++;
    }
}
static void prepare_filter(const App *app)
{
    LibrarySearch *s = app->search;
    memset(s->required, 0, sizeof s->required);
    filter_text(s->required, s->query, true);
    if (s->mode != SEARCH_ALL && path_is_within_root(s->scope, app->root)) {
        const char *relative = s->scope + strlen(app->root);
        while (*relative == '/')
            relative++;
        filter_text(s->required, relative, false);
    }
}
/* Returns -1 for invalid metadata, 0 for a skipped block, 1 for readable records. */
static int prepare_block(LibrarySearch *s)
{
    unsigned char data[SEARCH_BLOCK_SIZE];
    uint32_t index = s->visited / 64;
    if (index >= s->blocks ||
        (ftell(s->file) != (long)(32 + index * SEARCH_BLOCK_SIZE) &&
         fseek(s->file, 32 + index * SEARCH_BLOCK_SIZE, SEEK_SET)) ||
        fread(data, 1, sizeof data, s->file) != sizeof data ||
        checksum(data, SEARCH_BLOCK_SIZE - 4, 2166136261u) != le32(data + SEARCH_BLOCK_SIZE - 4))
        return -1;
    uint32_t offset = le32(data), first = le32(data + 4), count = le32(data + 8),
             bytes = le32(data + 12);
    uint32_t expected = s->records - index * 64;
    if (expected > 64)
        expected = 64;
    if (first != index * 64 || count != expected || offset < s->record_start ||
        offset > s->record_end || bytes > s->record_end - offset || bytes < count * 9 ||
        s->position < offset || s->position >= offset + bytes ||
        (s->visited == first && s->position != offset))
        return -1;
    s->block_end = offset + bytes;
    bool possible = true;
    for (unsigned i = 0; i < sizeof s->required; i++)
        if ((data[16 + i] & s->required[i]) != s->required[i]) {
            possible = false;
            break;
        }
    if (!possible) {
        s->visited = first + count;
        s->position = s->block_end;
        return 0;
    }
    s->remaining = first + count - s->visited;
    if (s->position == 32 + (index + 1) * SEARCH_BLOCK_SIZE)
        return 1;
    return fseek(s->file, s->position, SEEK_SET) ? -1 : 1;
}
static bool contains(const char *text, const char *word, size_t size)
{
    const char *tail = word;
    uint32_t first = fold(text_next(&tail));
    while (*text) {
        if (fold(text_next(&text)) != first)
            continue;
        const char *a = text, *b = tail;
        while ((size_t)(b - word) < size && *a) {
            const char *next = b;
            if (fold(text_next(&a)) != fold(text_next(&next)))
                break;
            b = next;
        }
        if ((size_t)(b - word) == size)
            return true;
    }
    return false;
}
static bool query_matches(const char *path, const char *query)
{
    while (*query) {
        while (*query == ' ')
            query++;
        const char *end = strchr(query, ' ');
        size_t size = end ? (size_t)(end - query) : strlen(query);
        if (size && !contains(path, query, size))
            return false;
        query += size;
    }
    return true;
}
/* Index records are canonical relative filenames. Check components and UTF-8
 * together before joining them, including records filtered out of the results. */
static bool valid_index_path(const char *path)
{
    const char *part = path;
    for (;;) {
        if (!*path || *path == '/') {
            size_t length = path - part;
            if (!length || (length == 1 && *part == '.') ||
                (length == 2 && part[0] == '.' && part[1] == '.'))
                return false;
            if (!*path)
                return true;
            part = ++path;
            continue;
        }
        const char *before = path;
        uint32_t c = text_next(&path);
        if (c < 32 || c == ':' || c == '\\' || (c == '?' && *before != '?'))
            return false;
    }
}
static bool hidden_folder(const App *app, const char *path, const char *root)
{
    if (!app->hide_save_folders && !app->hide_bios_folders)
        return false;
    const char *part = path + strlen(root);
    while (*part == '/')
        part++;
    DirectoryRecord folder = {.directory = true};
    const char *end;
    while ((end = strchr(part, '/'))) {
        size_t length = (size_t)(end - part);
        if (length < sizeof folder.name) {
            memcpy(folder.name, part, length);
            folder.name[length] = 0;
            if ((app->hide_save_folders && directory_scan_is_save_folder(&folder)) ||
                (app->hide_bios_folders && directory_scan_is_bios_folder(&folder)))
                return true;
        }
        part = end + 1;
    }
    return false;
}
static bool allowed(const App *app, const char *path, unsigned flags)
{
    const LibrarySearch *s = app->search;
    // Older SD Setup indexes can still contain folder artwork.
    const char *leaf = strrchr(path, '/');
    // Match the entire parent, never a sibling prefix or a nested folder.
    if (s->mode == SEARCH_DIRECTORY && (!leaf || (size_t)(leaf - path) != strlen(s->scope) ||
                                        strncasecmp(path, s->scope, (size_t)(leaf - path))))
        return false;
    if (!strcasecmp(leaf ? leaf + 1 : path, "icon.png"))
        return false;
    if ((!app->show_hidden && (flags & 1)) || (!app->show_system && (flags & 2)))
        return false;
    for (int i = CATEGORY_GAMES; i < app->tab_count; i++) {
        if (i == CATEGORY_SYSTEM || i == CATEGORY_FILES)
            continue;
        const char *root = app->tabs[i].home;
        if (s->mode != SEARCH_ALL && app->category != CATEGORY_FILES && i != app->category)
            continue;
        if (path_is_within_root(path, root) && !hidden_folder(app, path, root))
            return !app->filter_recognized || browser_recognizes_file(app, path);
    }
    return false;
}
void library_search_step(App *app)
{
    LibrarySearch *s = app->search;
    if (!s)
        return;
    s->idle++;
    if (!s->pending)
        return;
    unsigned began = app_storage_now(app);
    size_t consumed = 0, metadata = 0;
    for (int slice = 0; slice < 64 && consumed < 4096 && metadata < 16384; slice++) {
        if (s->visited == s->records) {
            if (s->position != s->record_end) {
                failed(s, "Search index record count is invalid. Rebuild it.");
                return;
            }
            if (!complete(s))
                return;
            strcpy(s->status, s->count
                                  ? "A: launch  Y: locate in folder"
                                  : "No matching files. Refresh the index after adding files.");
            return;
        }
        if (slice && app_storage_budget_used(app, began))
            break;
        if (s->blocked && !s->remaining) {
            int block = prepare_block(s);
            metadata += SEARCH_BLOCK_SIZE;
            if (block < 0) {
                failed(s, "Damaged search block table. Rebuild the index.");
                return;
            }
            if (!block)
                continue;
        }
        uint32_t offset = s->position;
        unsigned char record[8];
        char relative[PATH_CAP], path[PATH_CAP];
        if (offset < 32 || fread(record, 1, 8, s->file) != 8) {
            failed(s, "Truncated search index. Rebuild it.");
            return;
        }
        unsigned size = record[0] | (unsigned)record[1] << 8;
        if (!size || size >= PATH_CAP || record[2] > 3 || record[3] ||
            (uint32_t)offset + 8 + size > (s->blocked ? s->block_end : s->record_end) ||
            fread(relative, 1, size, s->file) != size || memchr(relative, 0, size) ||
            checksum((unsigned char *)relative, size, checksum(record + 2, 2, 2166136261u)) !=
                le32(record + 4)) {
            failed(s, "Damaged search index record. Rebuild it.");
            return;
        }
        relative[size] = 0;
        if (!valid_index_path(relative) || !path_join(path, app->root, relative)) {
            failed(s, "Unsafe or invalid UTF-8 search path. Rebuild the index.");
            return;
        }
        consumed += 8 + size;
        s->visited++;
        s->decoded++;
        s->position = (uint32_t)offset + 8 + size;
        if (s->blocked && --s->remaining == 0 && s->position != s->block_end) {
            failed(s, "Search block length is invalid. Rebuild the index.");
            return;
        }
        if (query_matches(relative, s->query) && allowed(app, path, record[2])) {
            if (s->skip)
                s->skip--;
            else if (s->count == SEARCH_PAGE_CAP) {
                s->more = true;
                if (!complete(s))
                    return;
                unsigned page = s->page + 1, bookmark = page % SEARCH_PAGE_BOOKMARKS;
                s->bookmarks[bookmark].page = page;
                s->bookmarks[bookmark].offset = (uint32_t)offset;
                s->bookmarks[bookmark].record = s->visited - 1;
                strcpy(s->status, "A launch  Y locate  R next page");
                return;
            } else {
                path_copy(s->results[s->count++], path, PATH_CAP);
                script_fonts_prepare_text(relative);
            }
        }
    }
}
void library_search_page(App *app, int direction)
{
    LibrarySearch *s = app->search;
    if (!s || s->pending || s->editing)
        return;
    if (direction > 0 && s->more)
        s->page++;
    else if (direction < 0 && s->page)
        s->page--;
    else
        return;
    begin(app);
}
void library_search_edit(App *app)
{
    if (!app->search)
        return;
    if (app->search->editing) {
        library_search_start(app);
        return;
    }
    stop(app->search);
    app->search->idle = 0;
    app->search->editing = true;
    strcpy(app->search->status, "Edit words, then select Search or press X.");
}
static void changed(App *app)
{
    LibrarySearch *s = app->search;
    stop(s);
    s->editing = true;
    s->page = s->count = s->selected = s->scroll = s->idle = 0;
    s->more = false;
    strcpy(s->status, "Select Search to update the results.");
}
void library_search_erase(App *app)
{
    LibrarySearch *s = app->search;
    if (!s)
        return;
    size_t length = strlen(s->query);
    if (!length)
        return;
    do {
        length--;
    } while (length && ((unsigned char)s->query[length] & 0xC0) == 0x80);
    s->query[length] = 0;
    changed(app);
}
static bool directory_available(const App *app)
{
    if (app->category == CATEGORY_HOME || app->category == CATEGORY_SYSTEM)
        return false;
    const char *path = app->locations[app->category].path;
    if (app->category != CATEGORY_FILES)
        return path_is_within_root(path, tabs_browse_root(app, app->category));
    // Files has no assigned library. Restrict it to indexed roots.
    for (int i = CATEGORY_GAMES; i < app->tab_count; i++)
        if (i != CATEGORY_FILES && i != CATEGORY_SYSTEM &&
            path_is_within_root(path, app->tabs[i].home))
            return true;
    return false;
}

void library_search_scope(App *app)
{
    LibrarySearch *s = app->search;
    if (!s || !s->available)
        return;
    if (s->mode == SEARCH_TAB || (s->mode == SEARCH_DIRECTORY && app->category == CATEGORY_FILES)) {
        s->mode = SEARCH_ALL;
    } else if (s->mode == SEARCH_ALL && directory_available(app)) {
        s->mode = SEARCH_DIRECTORY;
        path_copy(s->scope, app->locations[app->category].path, PATH_CAP);
        size_t length = strlen(s->scope);
        while (length && s->scope[length - 1] == '/')
            s->scope[--length] = 0;
    } else if (app->category != CATEGORY_HOME && app->category != CATEGORY_SYSTEM &&
               app->category != CATEGORY_FILES) {
        s->mode = SEARCH_TAB;
        path_copy(s->scope, tabs_browse_root(app, app->category), PATH_CAP);
    } else {
        strcpy(s->status, "Open a folder in an indexed library for Directory search.");
        return;
    }
    changed(app);
}

void library_search_move(App *app, int dx, int dy)
{
    LibrarySearch *s = app->search;
    if (!s)
        return;
    s->idle = 0;
    if (s->editing) {
        int row = key_row(s->cursor);
        int column = s->cursor - row_start[row];
        int width = row_start[row + 1] - row_start[row];
        column = (column + dx % width + width) % width;
        s->cursor = row_start[row] + column;
        if (dy) {
            SearchKeyBox key = library_search_key_box(s->cursor);
            int center = key.x + key.width / 2;
            row = (row + dy % 5 + 5) % 5;
            int distance = 256;
            for (unsigned i = row_start[row]; i < row_start[row + 1]; i++) {
                SearchKeyBox target = library_search_key_box(i);
                int delta = abs(center - (target.x + target.width / 2));
                if (delta < distance) {
                    s->cursor = i;
                    distance = delta;
                }
            }
        }
    } else if (dx)
        library_search_page(app, dx);
    else if (s->count) {
        s->selected = (unsigned)(((int)s->selected + dy + (int)s->count) % (int)s->count);
        if (s->selected < s->scroll)
            s->scroll = s->selected;
        if (s->selected >= s->scroll + 6)
            s->scroll = s->selected - 5;
    }
}
static bool result_available(App *app, const char *path)
{
    struct stat st;
    if (!allowed(app, path, 0) || browser_search_hidden(app, path)) {
        path_copy(app->search->status,
                  ui_translate(&app->language, "dialog.search_hidden",
                               "Hidden result. Refresh the index in SD Setup."),
                  sizeof app->search->status);
        return false;
    }
    if (stat(path, &st) || !S_ISREG(st.st_mode)) {
        path_copy(app->search->status,
                  ui_translate(&app->language, "dialog.search_missing",
                               "File moved or missing. Refresh the index in SD Setup."),
                  sizeof app->search->status);
        return false;
    }
    return true;
}

void library_search_activate(App *app)
{
    LibrarySearch *s = app->search;
    if (!s)
        return;
    if (s->editing) {
        if (s->cursor == SEARCH_ERASE) {
            library_search_erase(app);
            return;
        }
        if (s->cursor == SEARCH_SUBMIT) {
            library_search_start(app);
            return;
        }
        size_t length = strlen(s->query);
        char c = s->cursor == SEARCH_SPACE ? ' ' : library_search_key_letter(s->cursor);
        if (c == ' ' && (!length || s->query[length - 1] == ' '))
            return;
        if (length + 1 >= sizeof s->query) {
            strcpy(s->status, "Search is full. Press Y to erase a character.");
            return;
        }
        if (c) {
            s->query[length] = c;
            s->query[length + 1] = 0;
            changed(app);
        }
        return;
    }
    if (s->selected >= s->count || s->pending)
        return;
    if (!result_available(app, s->results[s->selected]))
        return;
    app_launch_file(app, s->results[s->selected]);
}
void library_search_locate(App *app)
{
    LibrarySearch *s = app->search;
    if (!s || s->editing || s->pending || s->selected >= s->count)
        return;
    char path[PATH_CAP];
    path_copy(path, s->results[s->selected], PATH_CAP);
    if (!result_available(app, path))
        return;
    if (!browser_reveal_file(app, path))
        path_copy(s->status,
                  ui_translate(&app->language, "dialog.search_folder",
                               "Could not open folder. Check SD access."),
                  sizeof s->status);
}

void library_search_touch(App *app, int x, int y)
{
    LibrarySearch *s = app->search;
    if (!s || x < 0 || x >= 256 || y < 0 || y >= 192)
        return;
    if ((!s->editing || y < 45 || y >= 170) && (x < 8 || x >= 248))
        return;
    if (y < 24) {
        if (x >= 176 && y < 22)
            library_search_scope(app);
        return;
    }
    if (y < 45) {
        if (!s->editing)
            library_search_edit(app);
        return;
    }
    if (y >= 170) {
        library_search_back(app);
        return;
    }
    if (s->editing) {
        for (unsigned i = 0; i < SEARCH_KEYS; i++) {
            SearchKeyBox key = library_search_key_box(i);
            if (x >= key.x && x < key.x + key.width && y >= key.y &&
                y < key.y + SEARCH_KEY_HEIGHT) {
                s->cursor = i;
                library_search_activate(app);
                break;
            }
        }
    } else if (y >= 48 && y < 156) {
        unsigned index = navigation_motion_index(app, s->scroll, 48, 18, y);
        if (index < s->count) {
            if (index == s->selected)
                library_search_activate(app);
            else
                library_search_move(app, 0, (int)index - (int)s->selected);
        }
    } else if (y >= 156 && y < 170)
        library_search_page(app, x < 128 ? -1 : 1);
}
