#include "folder_cache.h"
#include "app.h"
#include "browser.h"
#include "paths.h"
#include "tabs.h"
#include <errno.h>
#include <string.h>

static bool enabled(const App *app)
{
    return app->folders && app->dsi_mode && !app->recovery_mode && app->storage_ready &&
           !app->storage_lost;
}

static unsigned filters(const App *app)
{
    return app->show_hidden | app->show_system << 1 | app->hide_save_folders << 2 |
           app->hide_bios_folders << 3 | app->filter_recognized << 4;
}

void folder_cache_attach(App *app, FolderCache *cache)
{
    app->folders = app->dsi_mode && !app->recovery_mode ? cache : NULL;
    if (app->folders) {
        cache->pending = NULL;
        cache->directory = NULL;
        cache->completed = cache->promoted = 0;
        cache->hits = cache->misses = cache->oversized = 0;
        folder_cache_clear(app);
    }
}

void folder_cache_stop(App *app)
{
    FolderCache *c = app->folders;
    if (!c)
        return;
    if (c->directory)
        directory_scan_close(c->directory);
    c->pending = NULL;
    c->directory = NULL;
}
void folder_cache_clear(App *app)
{
    folder_cache_stop(app);
    if (app->folders) {
        app->folders->attempted[0] = 0;
        app->folders->next_missing = 0;
        app->folders->recent_second = false;
        memset(app->folders->missing, 0, sizeof app->folders->missing);
    }
    if (app->folders)
        for (unsigned i = 0; i < 2; i++)
            app->folders->slots[i].valid = false;
}

void folder_cache_forget(App *app, const char *path)
{
    if (!app->folders)
        return;
    for (unsigned i = 0; i < 2; i++) {
        FolderSnapshot *s = &app->folders->slots[i];
        if (s->valid && !strcmp(s->path, path))
            s->valid = false;
    }
}

static bool fresh(const App *app, const FolderSnapshot *s)
{
    return s->valid && s->filters == filters(app) && app->frame_count - s->stamp < 60 * 30u;
}

static FolderSnapshot *find(const App *app, const Location *loc)
{
    for (unsigned i = 0; i < 2; i++) {
        FolderSnapshot *s = &app->folders->slots[i];
        if (fresh(app, s) && s->batch == loc->batch && !strcmp(loc->path, s->path))
            return s;
    }
    return NULL;
}

static FolderSnapshot *reserve(App *app, const Location *loc)
{
    FolderSnapshot *s = find(app, loc);
    if (!s) {
        FolderSnapshot *a = &app->folders->slots[0], *b = &app->folders->slots[1];
        // Only demand reads update recency. An idle preload is expendable
        // until visited. Keep the original stamp for expiration.
        s = !fresh(app, a) ? a : !fresh(app, b) ? b : app->folders->recent_second ? a : b;
    }
    s->valid = false;
    s->count = s->used = s->visited = 0;
    s->batch = loc->batch;
    s->filters = filters(app);
    s->truncated = false;
    path_copy(s->path, loc->path, sizeof s->path);
    return s;
}

// RAM only. A zero size or timestamp takes no payload. Preserve signed
// host times and larger timestamps without taxing ordinary FAT entries.
enum { FOLDER = 1, HAS_SIZE = 2, HAS_TIME = 4, LONG_TIME = 8 };

static unsigned metadata_bytes(uint32_t size, int64_t modified)
{
    return 1 + (size ? 4 : 0) + (!modified ? 0 : (uint64_t)modified > UINT32_MAX ? 8 : 4);
}

static bool append(FolderSnapshot *s, const char *name, bool folder, uint32_t size,
                   int64_t modified)
{
    size_t n = strlen(name) + 1;
    if (s->count >= ENTRY_CAP || n + metadata_bytes(size, modified) > sizeof(s->data) - s->used)
        return false;
    unsigned char *ptr = s->data + s->used;
    bool wide = (uint64_t)modified > UINT32_MAX;
    *ptr++ = (folder ? FOLDER : 0) | (size ? HAS_SIZE : 0) | (modified ? HAS_TIME : 0) |
             (wide ? LONG_TIME : 0);
    if (size) {
        memcpy(ptr, &size, sizeof size);
        ptr += sizeof size;
    }
    if (wide) {
        memcpy(ptr, &modified, sizeof modified);
        ptr += sizeof modified;
    } else if (modified) {
        uint32_t t = (uint32_t)modified;
        memcpy(ptr, &t, sizeof t);
        ptr += sizeof t;
    }
    memcpy(ptr, name, n);
    s->used = (unsigned)(ptr - s->data + n);
    s->count++;
    return true;
}

void folder_cache_store(App *app)
{
    if (!enabled(app) || !app->scan_count || app->scan_seek_all)
        return;
    const Location *loc = &app->locations[app->category];
    size_t bytes = 0;
    for (int i = 0; i < app->scan_count; i++)
        bytes += metadata_bytes(app->entries[i].size, app->entries[i].modified) + 1 +
                 strlen(app->entries[i].name);
    if (bytes > sizeof(app->folders->slots[0].data)) {
        app->folders->oversized++;
        return;
    }
    FolderSnapshot *s = reserve(app, loc);
    for (int i = 0; i < app->scan_count; i++) {
        const Entry *e = &app->entries[i];
        if (!append(s, e->name, e->kind == ITEM_DIRECTORY, e->size, e->modified))
            return;
    }
    app->folders->recent_second = s == &app->folders->slots[1];
    s->visited = app->scan_visited;
    s->truncated = app->truncated;
    s->stamp = app->frame_count;
    s->valid = true;
}

bool folder_cache_restore(App *app)
{
    if (!enabled(app))
        return false;
    FolderCache *c = app->folders;
    const Location *loc = &app->locations[app->category];
    bool resume = c->pending && !loc->batch && c->pending->filters == filters(app) &&
                  !strcmp(loc->path, c->pending->path);
    if (!resume)
        folder_cache_stop(app);
    FolderSnapshot *s = resume ? c->pending : find(app, loc);
    if (!s) {
        app->folders->misses++;
        return false;
    }
    const unsigned char *ptr = s->data;
    for (unsigned i = 0; i < s->count; i++) {
        Entry *e = &app->entries[i];
        memset(e, 0, sizeof *e);
        unsigned flags = *ptr++;
        e->kind = flags & FOLDER ? ITEM_DIRECTORY : ITEM_FILE;
        if (flags & HAS_SIZE) {
            memcpy(&e->size, ptr, sizeof e->size);
            ptr += sizeof e->size;
        }
        if (flags & LONG_TIME) {
            memcpy(&e->modified, ptr, sizeof e->modified);
            ptr += sizeof e->modified;
        } else if (flags & HAS_TIME) {
            uint32_t t;
            memcpy(&t, ptr, sizeof t);
            e->modified = t;
            ptr += sizeof t;
        }
        path_copy(e->name, (const char *)ptr, sizeof e->name);
        ptr += strlen(e->name) + 1;
        if (!path_join(e->path, s->path, e->name))
            return false;
    }
    app->scan_count = s->count;
    app->scan_seek_all = false;
    app->scan_restore_path[0] = 0;
    app->scan_visited = resume ? s->visited : 0;
    app->scan_eligible = s->count;
    app->truncated = s->truncated;
    app->directory_error = false;
    if (resume) {
        app->scan_directory = c->directory;
        c->directory = NULL;
        c->pending = NULL;
        c->promoted++;
    } else {
        c->recent_second = s == &c->slots[1];
        c->hits++;
    }
    return true;
}

// Predict one destination at a time. Never evict a fresh, user-visited list
// to do speculative work. A completed list needs no open directory handle.
static const char *destination(const App *app)
{
    const Entry *e = app_selected(app);
    if (app->category == CATEGORY_HOME) {
        int tab = e && e->kind == ITEM_CATEGORY ? e->target : CATEGORY_GAMES;
        if (tab <= CATEGORY_HOME || tab >= app->tab_count || tab == CATEGORY_SYSTEM ||
            tab == CATEGORY_FILES)
            return NULL;
        const Location *loc = &app->locations[tab];
        if (app->check_location[tab] || loc->batch ||
            !path_is_within_root(loc->path, tabs_browse_root(app, tab)))
            return NULL;
        return loc->path;
    }
    if (e && e->kind == ITEM_DIRECTORY &&
        path_is_within_root(e->path, tabs_browse_root(app, app->category)))
        return e->path;
    return NULL;
}

void folder_cache_idle(App *app)
{
    if (app->folders && !app->folders->pending && app->selection_idle_frames < 45)
        app->folders->attempted[0] = 0;
    if (!enabled(app) || app->scan_directory || app->settings.open || app->panel != PANEL_NONE ||
        app->updates.busy || app->updates.requested || app->launch_requested || app->startup_due ||
        app->rail_focus || app->navigation_held || app->selection_idle_frames < 45 ||
        !tabs_idle_for_discovery(app))
        return;
    FolderCache *c = app->folders;
    const char *path = destination(app);
    if (c->pending &&
        (!path || strcmp(path, c->pending->path) || filters(app) != c->pending->filters))
        folder_cache_stop(app);
    if (!path) {
        c->attempted[0] = 0;
        return;
    }
    if (!c->pending) {
        bool same = !strcmp(c->attempted, path) && c->attempt_filters == filters(app);
        // One retry after a quiet interval. Never poll an empty or oversized folder.
        if (same && (!c->retry || c->retried || app->frame_count - c->failed_at < 180u))
            return;
        Location loc = {0};
        path_copy(loc.path, path, sizeof loc.path);
        if (find(app, &loc) || (fresh(app, &c->slots[0]) && fresh(app, &c->slots[1])))
            return;
        c->retried = same;
        c->retry = false;
        c->attempt_filters = filters(app);
        path_copy(c->attempted, path, sizeof c->attempted);
        c->directory = directory_scan_open(path);
        if (c->directory)
            c->pending = reserve(app, &loc);
        else {
            c->retry = true;
            c->failed_at = app->frame_count;
        }
        return;
    }
    FolderSnapshot *s = c->pending;
    unsigned started = app_storage_now(app);
    for (int i = 0;; i++) {
        if (i == 4 || (i && app->storage_clock && app_storage_now(app) - started >= 16))
            return;
        DirectoryRecord record;
        errno = 0;
        if (!directory_scan_read(c->directory, &record)) {
            if (errno || !s->count) {
                c->retry = errno != 0;
                c->failed_at = app->frame_count;
                folder_cache_stop(app);
                return;
            }
            break;
        }
        s->visited++;
        if (s->visited > ENTRY_CAP * 2) {
            folder_cache_stop(app);
            return;
        }
        char joined[PATH_CAP];
        if (!browser_record_visible(app, path, record, joined)) {
            continue;
        }
        if (s->count == ENTRY_CAP) {
            s->truncated = true;
            break;
        }
        if (!append(s, record.name, record.directory, record.size, record.modified)) {
            c->oversized++;
            folder_cache_stop(app);
            return;
        }
    }
    s->valid = true;
    s->stamp = app->frame_count;
    c->completed++;
    folder_cache_stop(app);
}
