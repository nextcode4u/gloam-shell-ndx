#include "folder_cache.h"
#include "paths.h"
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
        cache->hits = cache->misses = cache->oversized = 0;
        folder_cache_clear(app);
    }
}

void folder_cache_clear(App *app)
{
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
        s = !fresh(app, a)   ? a
            : !fresh(app, b) ? b
                             : (app->frame_count - a->stamp >= app->frame_count - b->stamp ? a : b);
    }
    s->valid = false;
    s->count = s->used = s->visited = 0;
    s->batch = loc->batch;
    s->filters = filters(app);
    s->truncated = false;
    path_copy(s->path, loc->path, sizeof s->path);
    return s;
}

static bool append(FolderSnapshot *s, const char *name, bool folder, uint32_t size,
                   int64_t modified)
{
    size_t n = strlen(name) + 1;
    if (s->count >= ENTRY_CAP ||
        n + 1 + sizeof(size) + sizeof(modified) > sizeof(s->data) - s->used)
        return false;
    unsigned char *ptr = s->data + s->used;
    *ptr++ = folder;
    memcpy(ptr, &size, sizeof size);
    ptr += sizeof size;
    memcpy(ptr, &modified, sizeof modified);
    ptr += sizeof modified;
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
        bytes += 14 + strlen(app->entries[i].name);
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
    s->visited = app->scan_visited;
    s->truncated = app->truncated;
    s->stamp = app->frame_count;
    s->valid = true;
}

bool folder_cache_restore(App *app)
{
    if (!enabled(app))
        return false;
    FolderSnapshot *s = find(app, &app->locations[app->category]);
    if (!s) {
        app->folders->misses++;
        return false;
    }
    const unsigned char *ptr = s->data;
    for (unsigned i = 0; i < s->count; i++) {
        Entry *e = &app->entries[i];
        memset(e, 0, sizeof *e);
        e->kind = *ptr++ ? ITEM_DIRECTORY : ITEM_FILE;
        memcpy(&e->size, ptr, sizeof e->size);
        ptr += sizeof e->size;
        memcpy(&e->modified, ptr, sizeof e->modified);
        ptr += sizeof e->modified;
        path_copy(e->name, (const char *)ptr, sizeof e->name);
        ptr += strlen(e->name) + 1;
        if (!path_join(e->path, s->path, e->name))
            return false;
    }
    app->scan_count = s->count;
    app->scan_visited = 0;
    app->scan_eligible = s->count;
    app->truncated = s->truncated;
    app->directory_error = false;
    app->folders->hits++;
    return true;
}
