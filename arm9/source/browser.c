/* Directory enumeration and built-in dashboard/system entries. */
#include "browser.h"
#include "app.h"
#include "artwork.h"
#include "associations.h"
#include "collections.h"
#include "directory_scan.h"
#include "entry_sort.h"
#include "file_types.h"
#include "folder_cache.h"
#include "grid.h"
#include "icons.h"
#include "installed_titles.h"
#include "layout.h"
#include "paths.h"
#include "system_routes.h"
#include "tabs.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#ifndef HOST_PREVIEW
#include <fat.h>
#endif

const char *entry_type(const Entry *entry)
{
    return entry_file_type(entry).label;
}

const Entry *app_selected(const App *app)
{
    int i = app->locations[app->category].selected;
    return i >= 0 && i < app->entry_count ? &app->entries[i] : NULL;
}

static int directory_order(const Entry *a, const Entry *b)
{
    return (a->kind == ITEM_DIRECTORY) == (b->kind == ITEM_DIRECTORY) ? 0
           : a->kind == ITEM_DIRECTORY                                ? -1
                                                                      : 1;
}
static int compare_names(const void *left, const void *right)
{
    const Entry *a = left, *b = right;
    int folders = directory_order(a, b);
    return folders ? folders : strcasecmp(a->name, b->name);
}
static int compare_names_desc(const void *left, const void *right)
{
    const Entry *a = left, *b = right;
    int folders = directory_order(a, b);
    return folders ? folders : strcasecmp(b->name, a->name);
}
static int compare_types(const void *left, const void *right)
{
    const Entry *a = left, *b = right;
    int folders = directory_order(a, b);
    if (folders)
        return folders;
    int type = a->kind == ITEM_DIRECTORY
                   ? 0
                   : strcasecmp(path_extension(a->name), path_extension(b->name));
    return type ? type : strcasecmp(a->name, b->name);
}
static int compare_modified(const void *left, const void *right)
{
    const Entry *a = left, *b = right;
    int folders = directory_order(a, b);
    if (folders)
        return folders;
    if (a->modified != b->modified)
        return a->modified > b->modified ? -1 : 1;
    return strcasecmp(a->name, b->name);
}
bool browser_recognizes_file(const App *app, const char *name)
{
    if (icon_is_ds_title(name))
        return true;
    const char *extension = path_extension(name);
    if (!strcasecmp(extension, "argv"))
        return true;
    PlaceholderIcon type = file_type_for_path(name).icon;
    if (type == PLACEHOLDER_GAME || type == PLACEHOLDER_AUDIO || type == PLACEHOLDER_VIDEO ||
        type == PLACEHOLDER_BOOK || type == PLACEHOLDER_TEXT || type == PLACEHOLDER_IMAGE)
        return true;
    return association_registered(app, name);
}
void browser_display_name(const App *app, const Entry *entry, char output[256])
{
    if (app->internal_titles && *entry->internal_title) {
        path_copy(output, entry->internal_title, 256);
        return;
    }
    path_copy(output, entry->name, 256);
    if (!app->show_extensions && entry->kind == ITEM_FILE) {
        char *dot = strrchr(output, '.');
        if (dot && dot != output)
            *dot = 0;
    }
}

void browser_add_entry(App *app, const char *name, const char *path, ItemKind kind, int target)
{
    if (app->entry_count >= ENTRY_CAP) {
        app->truncated = true;
        return;
    }
    Entry *entry = &app->entries[app->entry_count++];
    memset(entry, 0, sizeof *entry);
    path_copy(entry->name, name, sizeof entry->name);
    path_copy(entry->path, path, sizeof entry->path);
    entry->kind = kind;
    entry->target = target;
}

void browser_scan_cancel(App *app)
{
    folder_cache_stop(app);
    if (app->scan_directory)
        directory_scan_close(app->scan_directory);
    app->scan_directory = NULL;
    app->scan_count = 0;
    app->scan_restore_path[0] = 0;
    app->scan_seek_all = false;
}
void browser_scan_begin(App *app)
{
    browser_scan_cancel(app);
    app->entry_count = 0;
    app->scan_visited = app->scan_eligible = 0;
    app->truncated = app->directory_error = false;
    Location *location = &app->locations[app->category];
    const char *root = tabs_browse_root(app, app->category);
    if (!path_is_within_root(location->path, root)) {
        path_copy(location->path, root, PATH_CAP);
        location->selected = location->scroll = 0;
        location->batch = 0;
        app_mark_navigation_dirty(app);
    }
    folder_cache_forget(app, location->path);
    app->scan_directory = app->storage_ready ? directory_scan_open(location->path) : NULL;
    app->directory_error = !app->scan_directory;
    icons_rebind(app);
    app_reset_preview(app);
}
static int restore_index(const App *app, int count)
{
    if (!*app->scan_restore_path)
        return -1;
    for (int i = 0; i < count; i++)
        if (!strcmp(app->entries[i].path, app->scan_restore_path))
            return i;
    return -1;
}
static void publish_scan(App *app);
static void finish_scan(App *app)
{
    directory_scan_close(app->scan_directory);
    app->scan_directory = NULL;
    Location *location = &app->locations[app->category];
    if (!app->scan_count && location->batch && !app->scan_seek_all) {
        /* Pruning a library or changing filters can invalidate its saved batch.
         * Restart once at zero, retaining any pending path restoration. */
        char target[PATH_CAP];
        path_copy(target, app->scan_restore_path, sizeof target);
        location->batch = 0;
        location->selected = location->scroll = 0;
        browser_scan_begin(app);
        path_copy(app->scan_restore_path, target, sizeof app->scan_restore_path);
        app_mark_navigation_dirty(app);
        return;
    }
    folder_cache_store(app);
    publish_scan(app);
}
static void publish_scan(App *app)
{
    Location *location = &app->locations[app->category];
    app->entry_count = app->scan_count;
    int (*comparators[])(const void *, const void *) = {compare_names, compare_names_desc,
                                                        compare_types, compare_modified};
    entry_sort(app->entries, app->entry_count, comparators[tabs_sort(app)]);
    int restored = restore_index(app, app->entry_count);
    bool found = restored >= 0;
    if (found)
        location->selected = restored;
    if (app->scan_seek_all && !found) {
        path_copy(app->message, "Indexed file is not visible. Check filters or refresh the index.",
                  sizeof app->message);
        app_panel(app, PANEL_MESSAGE);
    }
    app->scan_seek_all = false;
    app->scan_restore_path[0] = 0;
    icons_rebind(app);
    browser_reflow(app);
}
bool browser_record_visible(const App *app, const char *directory, DirectoryRecord record,
                            char path[PATH_CAP])
{
    if (!strcmp(record.name, ".") || !strcmp(record.name, ".."))
        return false;
    if (!app->show_hidden && record.name[0] == '.')
        return false;
    if (!record.valid || (!app->show_hidden && record.hidden) ||
        (!app->show_system && record.system))
        return false;
    if (app->hide_save_folders && directory_scan_is_save_folder(&record))
        return false;
    if (app->hide_bios_folders && directory_scan_is_bios_folder(&record))
        return false;
    if (app->filter_recognized && record.regular && !browser_recognizes_file(app, record.name))
        return false;
    size_t name_bytes = strlen(record.name);
    if (!record.directory && name_bytes >= 10 &&
        !strcasecmp(record.name + name_bytes - 10, ".gloam.ini"))
        return false;
    if (record.regular &&
        (!strcasecmp(record.name, "icon.png") || !strcasecmp(record.name, "cover.png") ||
         !strcasecmp(record.name, "cover.jpg") || !strcasecmp(record.name, "cover.jpeg")))
        return false;
    const char *dot = strrchr(record.name, '.');
    if (record.regular && dot &&
        (!strcasecmp(dot + 1, "png") || !strcasecmp(dot + 1, "jpg") ||
         !strcasecmp(dot + 1, "jpeg"))) {
        char original[PATH_CAP], base[256];
        snprintf(base, sizeof base, "%.*s", (int)(dot - record.name), record.name);
        struct stat cover_target;
        if (path_join(original, directory, base) && !stat(original, &cover_target) &&
            (S_ISREG(cover_target.st_mode) || S_ISDIR(cover_target.st_mode)))
            return false;
    }
    return path_join(path, directory, record.name);
}

void browser_scan_step(App *app)
{
    if (!app->scan_directory)
        return;
    /* Count every directory record, including hidden/unsupported entries.
     * A folder full of rejected records must also yield to input each frame. */
    unsigned started = app_storage_now(app);
    // Probe four actual reads before borrowing more of an otherwise quiet
    // frame. Keep the old limit without a clock, during input or on slow SD.
    unsigned previous = started, limit = 16, budget = 48;
    for (unsigned work = 0; work < limit; work++) {
        if (work && app->storage_clock) {
            unsigned now = app_storage_now(app);
            unsigned elapsed = now - started;
            if (work == 4 && elapsed <= 24 && !app->navigation_held && !app->updates.busy &&
                app->dsi_mode && !app->recovery_mode) {
                limit = 128;
                budget = 144;
            }
            if (elapsed >= budget || (budget > 48 && now - previous >= 12))
                break;
            previous = now;
        }
        DirectoryRecord record;
        errno = 0;
        if (!directory_scan_read(app->scan_directory, &record)) {
            if (errno) {
                /* A failed read is not EOF: never publish a partial folder or
                 * reset its remembered batch as though the library was pruned. */
                browser_scan_cancel(app);
                app->entry_count = 0;
                app->truncated = false;
                app->directory_error = true;
            } else
                finish_scan(app);
            return;
        }
        app->scan_visited++;
        char path[PATH_CAP];
        if (!browser_record_visible(app, app->locations[app->category].path, record, path))
            continue;
        if (app->scan_eligible++ < app->locations[app->category].batch * ENTRY_CAP)
            continue;
        if (app->scan_count >= ENTRY_CAP) {
            if (app->scan_seek_all && restore_index(app, app->scan_count) < 0 &&
                app->locations[app->category].batch < 4095) {
                /* Locate a later indexed result in one pass. Reuse the buffer
                 * without publishing or sorting batches that lack the target. */
                app->locations[app->category].batch++;
                app->scan_count = 0;
            } else {
                app->truncated = true;
                finish_scan(app);
                return;
            }
        }
        Entry *entry = &app->entries[app->scan_count++];
        memset(entry, 0, sizeof *entry);
        path_copy(entry->name, record.name, sizeof entry->name);
        path_copy(entry->path, path, sizeof entry->path);
        entry->kind = record.directory ? ITEM_DIRECTORY : ITEM_FILE;
        entry->size = record.size;
        entry->modified = record.modified;
    }
}

static bool path_hidden(const App *app, const char *root, const char *path, bool folder,
                        bool special)
{
    if (!path_is_within_root(path, root))
        return false;
    const char *part = path + strlen(root);
    while (*part == '/')
        part++;
    char prefix[PATH_CAP];
    path_copy(prefix, path, sizeof prefix);
    char *component = prefix + (part - path);
    while (*component) {
        char *end = strchr(component, '/');
        if (end)
            *end = 0;
        DirectoryRecord record = {.directory = end || folder};
        path_copy(record.name, component, sizeof record.name);
        if ((!app->show_hidden && record.name[0] == '.') ||
            (special && app->hide_save_folders && directory_scan_is_save_folder(&record)) ||
            (special && app->hide_bios_folders && directory_scan_is_bios_folder(&record)))
            return true;
#ifndef HOST_PREVIEW
        if (!app->show_hidden || !app->show_system) {
            int attributes = FAT_getAttr(prefix);
            if (attributes >= 0 && ((!app->show_hidden && (attributes & ATTR_HIDDEN)) ||
                                    (!app->show_system && (attributes & ATTR_SYSTEM))))
                return true;
        }
#endif
        if (!end)
            break;
        *end = '/';
        component = end + 1;
    }
    return false;
}

bool browser_shortcut_hidden(const App *app, const char *path, bool folder)
{
    return path_hidden(app, app->root, path, folder, true);
}

bool browser_search_hidden(const App *app, const char *path)
{
    // Search already checks save and BIOS folders relative to each configured root.
    return path_hidden(app, app->root, path, false, false);
}

void browser_filters_changed(App *app)
{
    // Defer FAT lookups for inactive tabs. Explicit library roots remain accessible.
    for (int tab = CATEGORY_GAMES; tab < app->tab_count; tab++)
        app->check_location[tab] =
            tab != CATEGORY_SYSTEM && strcmp(app->locations[tab].path, tabs_browse_root(app, tab));
}

static void check_restored_location(App *app)
{
    int tab = app->category;
    if (!app->storage_ready || !app->check_location[tab])
        return;
    app->check_location[tab] = false;
    Location *loc = &app->locations[tab];
    const char *root = tabs_browse_root(app, tab);
    if (path_hidden(app, root, loc->path, true, true)) {
        path_copy(loc->path, root, PATH_CAP);
        loc->selected = loc->scroll = loc->batch = 0;
        app_mark_navigation_dirty(app);
    }
}

void browser_navigate(App *app)
{
    check_restored_location(app);
    const Location *loc = &app->locations[app->category];
    if (app->category != CATEGORY_HOME && app->category != CATEGORY_SYSTEM && app->folders &&
        path_is_within_root(loc->path, tabs_browse_root(app, app->category))) {
        if (!app->scan_directory && folder_cache_restore(app)) {
            app_reset_preview(app);
            if (app->scan_directory) {
                app->entry_count = 0;
                icons_rebind(app);
#ifdef HOST_PREVIEW
                while (app->scan_directory)
                    browser_scan_step(app);
#endif
            } else
                publish_scan(app);
            return;
        }
    }
    app_scan(app);
}

void app_scan(App *app)
{
    check_restored_location(app);
    browser_scan_cancel(app);
    app->entry_count = 0;
    app->truncated = false;
    app->directory_error = false;
    if (app->category == CATEGORY_HOME && app->collection_open >= 0) {
        collections_scan(app);
    } else if (app->category == CATEGORY_HOME) {
        for (int order = 0; order < DASH_SECTION_COUNT; order++) {
            DashboardSection section = app->dashboard.config.order[order];
            bool visible = app->dashboard.config.enabled[section];
            int limit = app->dashboard.config.limit[section];
            if (section == DASH_LINKS) {
                static const char *names[] = {"Browse games", "Apps & tools", "Media",
                                              "System applications", "Browse SD card"};
                for (int i = 0; visible && i < (limit ? limit : 5); i++)
                    browser_add_entry(app, names[i], "", ITEM_CATEGORY, i + 1);
            } else if (visible && section == DASH_TABS) {
                for (int i = CATEGORY_COUNT;
                     i < app->tab_count && (!limit || i - CATEGORY_COUNT < limit); i++)
                    browser_add_entry(app, tabs_label(app, i), "", ITEM_CATEGORY, i);
            } else if (app->storage_ready && visible &&
                       (section == DASH_PINS || section == DASH_RECENT)) {
                if (section == DASH_PINS)
                    for (int group = 0; group < app->collections.count; group++) {
                        char label[128];
                        snprintf(label, sizeof label, "Collection: %s",
                                 app->collections.groups[group].label);
                        browser_add_entry(app, label, "", ITEM_CATEGORY, -group - 1);
                    }
                int count =
                    section == DASH_PINS ? app->favorite_count : app->dashboard.recent_count;
                int shown = 0;
                for (int i = 0; i < count && (!limit || shown < limit); i++) {
                    const char *path =
                        section == DASH_PINS ? app->favorites[i] : app->dashboard.recent[i].path;
                    int destination = system_destination(path);
                    if (destination >= 0) {
                        browser_add_entry(app, system_destination_name(destination), path,
                                          ITEM_SYSTEM, destination);
                        shown++;
                        continue;
                    }
                    struct stat status;
                    bool missing = stat(path, &status) != 0;
                    if (browser_shortcut_hidden(app, path, !missing && S_ISDIR(status.st_mode)))
                        continue;
                    const char *name = strrchr(path, '/');
                    char label[256];
                    snprintf(label, sizeof label, "%s%.*s",
                             missing                  ? "Missing: "
                             : section == DASH_RECENT ? "Recent: "
                                                      : "",
                             240, name ? name + 1 : path);
                    browser_add_entry(app, label, path,
                                      missing                   ? ITEM_MISSING
                                      : S_ISDIR(status.st_mode) ? ITEM_DIRECTORY
                                                                : ITEM_FILE,
                                      0);
                    shown++;
                }
            }
        }
    } else if (app->category == CATEGORY_SYSTEM) {
        if (app->installed_open) {
            if (app->installed_catalog.attempted &&
                app->installed_catalog.language != app->title_language) {
                installed_catalog_cancel(&app->installed_catalog);
                memset(&app->installed_catalog, 0, sizeof app->installed_catalog);
            }
            if (!app->installed_catalog.attempted)
                app->installed_discovery_requested = true;
            if (app->installed_catalog.ready) {
                for (unsigned i = 0; i < app->installed_catalog.count; i++) {
                    char path[PATH_CAP];
                    if (!installed_title_path(&app->installed_catalog, i, path))
                        continue;
                    InstalledTitle *title = &app->installed_catalog.titles[i];
                    browser_add_entry(app, title->name, path, ITEM_INSTALLED_TITLE, (int)i);
                    app->entries[app->entry_count - 1].size = title->bytes;
                    if (title->title.low == app->installed_selected_id)
                        app->locations[CATEGORY_SYSTEM].selected = (int)i;
                }
            }
        } else {
            if (!app->system_catalog.attempted)
                app->system_discovery_requested = true;
            for (int target = 0; target < 7; target++)
                browser_add_entry(app, system_destination_name(target),
                                  system_destination_uri(target), ITEM_SYSTEM, target);
            browser_add_entry(app, "Installed DSiWare", "system:installed", ITEM_INSTALLED_LIBRARY,
                              7);
        }
    } else if (app->storage_ready) {
        browser_scan_begin(app);
#ifdef HOST_PREVIEW
        /* Existing host consumers request a completed snapshot. Tests can use
         * begin/step explicitly to exercise the same bounded native job. */
        while (app->scan_directory)
            browser_scan_step(app);
#endif
    }
    if (app->scan_directory)
        return;
    icons_rebind(app);
    browser_reflow(app);
}

void browser_batch(App *app, int direction)
{
    if (!app->storage_ready || app->category == CATEGORY_HOME || app->category == CATEGORY_SYSTEM ||
        app->scan_directory)
        return;
    Location *location = &app->locations[app->category];
    if (direction < 0) {
        if (!location->batch)
            return;
        location->batch--;
    } else if (app->truncated && location->batch < 4095)
        location->batch++;
    else if (location->batch)
        location->batch = 0;
    else
        return;
    location->selected = location->scroll = 0;
    app_scan(app);
    app_mark_navigation_dirty(app);
}

void browser_ensure_visible(App *app)
{
    if (app->directory_error)
        return; /* An unavailable folder has no snapshot against which to clamp selection. */
    Location *location = &app->locations[app->category];
    if (location->selected >= app->entry_count)
        location->selected = app->entry_count ? app->entry_count - 1 : 0;
    if (location->selected < 0)
        location->selected = 0;
    if (app->browser_style == BROWSER_SHELF) {
        location->scroll = location->selected > 0 ? location->selected - 1 : 0;
        return;
    }
    if (layout_is_grid(app)) {
        int visible = layout_visible_rows(app) / layout_grid_columns(app);
        int selected_row = location->selected / layout_grid_columns(app);
        int first_row = location->scroll / layout_grid_columns(app);
        if (selected_row < first_row)
            first_row = selected_row;
        if (selected_row >= first_row + visible)
            first_row = selected_row - visible + 1;
        int maximum =
            (app->entry_count + layout_grid_columns(app) - 1) / layout_grid_columns(app) - visible;
        if (maximum < 0)
            maximum = 0;
        if (first_row > maximum)
            first_row = maximum;
        location->scroll = first_row * layout_grid_columns(app);
        return;
    }
    if (location->scroll > location->selected)
        location->scroll = location->selected;
    if (location->selected >= location->scroll + layout_visible_rows(app))
        location->scroll = location->selected - layout_visible_rows(app) + 1;
    int last_scroll = app->entry_count - layout_visible_rows(app);
    if (last_scroll < 0)
        last_scroll = 0;
    if (location->scroll > last_scroll)
        location->scroll = last_scroll;
}

void browser_reflow(App *app)
{
    if (app->directory_error)
        return;
    browser_ensure_visible(app);
    app_reset_preview(app);
    if (app->browser_style == BROWSER_INDEX)
        browser_index_rebuild(app);
}

void browser_restore_selection(App *app, const char *path)
{
    if (!*path)
        return;
    if (app->scan_directory) {
        path_copy(app->scan_restore_path, path, sizeof app->scan_restore_path);
        return;
    }
    for (int index = 0; index < app->entry_count; index++)
        if (!strcmp(app->entries[index].path, path)) {
            app->locations[app->category].selected = index;
            break;
        }
    browser_reflow(app);
}

void browser_refresh(App *app)
{
    folder_cache_clear(app);
    icons_reset(app);
    if (app->category == CATEGORY_SYSTEM && app->installed_open) {
        installed_catalog_cancel(&app->installed_catalog);
        app->installed_catalog.attempted = app->installed_catalog.ready = false;
        app->installed_discovery_requested = true;
    }
    artwork_cache_clear();
    char selected_path[PATH_CAP] = "";
    const Entry *entry = app_selected(app);
    if (entry)
        path_copy(selected_path, entry->path, sizeof selected_path);
    app_scan(app);
    browser_restore_selection(app, selected_path);
}

bool browser_reveal_file(App *app, const char *path)
{
    if (!app->storage_ready || app->storage_lost || !path_is_within_root(path, app->root))
        return false;
    char target[PATH_CAP], directory[PATH_CAP];
    path_copy(target, path, PATH_CAP);
    path_copy(directory, path, PATH_CAP);
    char *slash = strrchr(directory, '/');
    if (!slash)
        return false;
    if (slash == directory || slash[-1] == ':')
        slash[1] = 0;
    else
        *slash = 0;
    int tab = CATEGORY_FILES;
    size_t best = 0;
    for (int i = CATEGORY_GAMES; i < app->tab_count; i++)
        if (i != CATEGORY_SYSTEM && i != CATEGORY_FILES &&
            path_is_within_root(target, app->tabs[i].home) && strlen(app->tabs[i].home) > best) {
            best = strlen(app->tabs[i].home);
            tab = i;
        }
    app_select_category(app, tab);
    Location *location = &app->locations[tab];
    path_copy(location->path, directory, PATH_CAP);
    location->selected = location->scroll = location->batch = 0;
    browser_scan_begin(app);
    path_copy(app->scan_restore_path, target, PATH_CAP);
    app->scan_seek_all = true;
#ifdef HOST_PREVIEW
    while (app->scan_directory)
        browser_scan_step(app);
#endif
    app_mark_navigation_dirty(app);
    return true;
}
