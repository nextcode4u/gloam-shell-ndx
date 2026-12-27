#ifndef GLOAM_FOLDER_CACHE_H
#define GLOAM_FOLDER_CACHE_H
#include "types.h"

/* Only names and metadata are retained. Banner, title and cover work is always
 * rebound to the current list. The application owns the cache for this boot. */
typedef struct {
    char path[PATH_CAP];
    unsigned batch, filters, stamp, used, count, visited;
    bool valid, truncated;
    unsigned char data[32 * 1024];
} FolderSnapshot;

typedef struct FolderCache {
    FolderSnapshot slots[2];
    unsigned hits, misses, oversized, completed, promoted;
    FolderSnapshot *pending;
    void *directory;
    struct {
        char path[128];
        unsigned stamp;
    } missing[16];
    unsigned next_missing;
    unsigned attempt_filters, failed_at;
    bool retry, retried, recent_second;
    char attempted[PATH_CAP];
} FolderCache;

void folder_cache_attach(App *app, FolderCache *cache);
void folder_cache_idle(App *app);
void folder_cache_stop(App *app);
void folder_cache_clear(App *app);
void folder_cache_forget(App *app, const char *path);
bool folder_cache_restore(App *app);
void folder_cache_store(App *app);
#endif
