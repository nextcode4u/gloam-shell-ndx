/* Application actions and frame-level state updates; no hardware calls. */
#include "app.h"
#include "artwork.h"
#include "artwork_disk_cache.h"
#include "association_editor.h"
#include "associations.h"
#include "audio.h"
#include "boot_profile.h"
#include "browser.h"
#include "cheats.h"
#include "collections.h"
#include "configuration.h"
#include "configuration_reset.h"
#include "dashboard.h"
#include "diagnostics.h"
#include "folder_cache.h"
#include "game_options.h"
#include "grid.h"
#include "icons.h"
#include "image_job.h"
#include "inspection.h"
#include "installed_titles.h"
#include "item_preferences.h"
#include "launch.h"
#include "layout.h"
#include "library_search.h"
#include "localization.h"
#include "navigation_motion.h"
#include "paths.h"
#include "picker.h"
#include "preferences.h"
#include "save_slots.h"
#include "script_fonts.h"
#include "sd_test.h"
#include "settings.h"
#include "splash.h"
#include "startup.h"
#include "system_routes.h"
#include "tabs.h"
#include "theme_motion.h"
#include "themes.h"
#include "title_metadata.h"
#include "top_content.h"
#include "ui_motion.h"
#include "ui_strings.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool app_is_favorite(const App *app, const char *path)
{
    for (int i = 0; i < app->favorite_count; i++)
        if (!strcmp(path, app->favorites[i]))
            return true;
    return false;
}

static void app_show_message(App *app, const char *s)
{
    path_copy(app->message, s, sizeof app->message);
    app_panel(app, PANEL_MESSAGE);
}

void app_mark_preferences_dirty(App *app)
{
    app->preferences_dirty = true;
    app->preferences_idle_frames = 0;
}

void app_mark_navigation_dirty(App *app)
{
    app->navigation_dirty = true;
    app->preferences_idle_frames = 0;
}

static void reset_selection_preview(App *app)
{
    artwork_cache_cancel_pending();
    app->selection_idle_frames = 0;
    app->artwork.ready = false;
    app->artwork_resolved = false;
    app->artwork_hint_safe = true;
    app->artwork_stage = artwork_source_hint(app);
    app->title[0] = app->code[0] = 0;
    app->info_title[0] = app->info_code[0] = 0;
    app->info_loaded = app->info_header_valid = false;
    memset(&app->top, 0, sizeof app->top);
}

void app_reset_preview(App *app)
{
    app->library_index_dirty = true;
    reset_selection_preview(app);
    app->shelf_offset_fixed = 0;
    for (int cell = 0; cell < 3; cell++) {
        app->shelf_paths[cell][0] = 0;
        app->shelf_artwork[cell].ready = false;
        app->shelf_resolved[cell] = false;
        app->shelf_stage[cell] = 0;
    }
}

static void (*loading_progress)(App *, void *);
static App *loading_app;
static void *loading_context;
void app_loading_checkpoint(void)
{
    image_decode_checkpoint();
    if (loading_progress)
        loading_progress(loading_app, loading_context);
}

void app_init_zeroed(App *app, const char *root, bool storage, bool dsi, bool recovery,
                     void (*progress)(App *, void *), void *context)
{
    // The one cold initializer receives main's untouched static BSS.
    // Reinitialization always comes through app_init_mode below.
    item_preferences_display_clear();
    path_copy(app->root, root, PATH_CAP);
    app->battery_level = app->brightness = app->requested_brightness = -1;
    app->scroll_speed = SCROLL_NORMAL;
    app->splash_mode = SPLASH_THEME;
    app->recovery_mode = recovery;
    app->audio.music_volume = 70;
    app->audio.effects_volume = 70;
    app->audio.effects_enabled = true;
    app->show_extensions = true;
    app->show_icon_labels = true;
    app->updates.enabled = true;
    app->hide_save_folders = app->hide_bios_folders = true;
    app->title_language = 1;
    strcpy(app->interface_language, "auto");
    app->wallpaper_strength = -1;
    app->show_covers = true;
    app->storage_ready = storage;
    app->storage_card_present = storage;
    app->system_title_requested = -1;
    app->dsi_mode = dsi;
    boot_profile_enter(BOOT_CONFIG);
    char recovery_error[160] = "";
    if (storage && (!configuration_reset_recover(root, recovery_error) ||
                    !configuration_recover(root, recovery_error)))
        app->storage_ready = false;
    script_fonts_configure(root, app->storage_ready && !recovery);
    tabs_load(app);
    for (int index = 0; index < app->tab_count; index++)
        app->tab_display[index].grid_zoom = GRID_ZOOM_4X3;
    if (app->storage_ready)
        preferences_load(app);
    tabs_display_init(app);
    localization_load(app);
    boot_profile_leave(BOOT_CONFIG);
    if (progress)
        progress(app, context);
    boot_profile_enter(BOOT_ASSOCIATIONS);
    if (app->storage_ready)
        associations_load(app);
    boot_profile_leave(BOOT_ASSOCIATIONS);
    if (progress)
        progress(app, context);
    boot_profile_enter(BOOT_DASHBOARD);
    dashboard_load(app);
    app->recovery_mode = recovery;
    collections_load(app);
    boot_profile_leave(BOOT_DASHBOARD);
    if (progress)
        progress(app, context);
    if (recovery) {
        app->recovery_preferences.accent_index = app->accent_index;
        app->recovery_preferences.icon_size = app->icon_size;
        app->recovery_preferences.browser_style = app->browser_style;
        app->recovery_preferences.reduced_motion = app->reduced_motion;
        app->recovery_preferences.accent_override = app->theme_accent_override;
        app->recovery_preferences.show_covers = app->show_covers;
        app->recovery_preferences.show_icon_labels = app->show_icon_labels;
        app->recovery_preferences.clock_12_hour = app->clock_12_hour;
        app->accent_index = 0;
        app->icon_size = ICON_SMALL;
        app->browser_style = BROWSER_CLASSIC;
        app->reduced_motion = true;
        app->show_covers = false;
        app->show_icon_labels = true;
    }
    artwork_disk_cache_configure(root, app->storage_ready && !recovery);
    loading_progress = progress;
    loading_app = app;
    loading_context = context;
    boot_profile_enter(BOOT_THEME);
    themes_init(app);
    boot_profile_leave(BOOT_THEME);
    loading_progress = NULL;
    loading_app = NULL;
    loading_context = NULL;
    if (progress)
        progress(app, context);
    audio_request_reload(app);
    /* preferences_load temporarily retains the last active content path here.
     * Scanning resets its pending-selection field, so preserve it across begin. */
    char selected_path[PATH_CAP];
    path_copy(selected_path, app->scan_restore_path, sizeof selected_path);
    int saved_category = app->category;
    int startup = recovery ? CATEGORY_HOME : tabs_find(app, app->startup_tab);
    if (startup >= 0)
        app->category = startup;
    app->detail_tab = app->tab_details[app->category];
    tabs_display_restore(app);
    tabs_ensure_visible(app);
    app->tab_focus_fixed = app->category * TAB_POSITION_SCALE;
    boot_profile_enter(BOOT_FOLDER);
    app_scan(app);
    boot_profile_leave(BOOT_FOLDER);
    if (!recovery && app->category == saved_category)
        browser_restore_selection(app, selected_path);
    if (*recovery_error)
        app_show_message(app, recovery_error);
    else if (*app->themes.status)
        app_show_message(app, app->themes.status);
    startup_prepare(app);
    if (app->tab_config_skipped) {
        snprintf(app->message, sizeof app->message,
                 "Tab configuration: %u invalid or excess entries skipped. Check tabs.ini. "
                 "Built-in tabs remain available.",
                 app->tab_config_skipped);
        app_panel(app, PANEL_MESSAGE);
    }
}

void app_init_mode(App *app, const char *root, bool storage, bool dsi, bool recovery)
{
    memset(app, 0, sizeof *app);
    app_init_zeroed(app, root, storage, dsi, recovery, NULL, NULL);
}

void app_init(App *app, const char *root, bool storage, bool dsi)
{
    app_init_mode(app, root, storage, dsi, false);
}

void app_select_category(App *app, int c)
{
    library_search_close(app);
    inspection_close(app);
    app->collection_open = -1;
    app->tab_text_started_frame = app->frame_count;
    app->rail_focus = false;
    app->settings.open = false;
    app->tab_details[app->category] = app->detail_tab;
    tabs_display_remember(app);
    app->category = (c % app->tab_count + app->tab_count) % app->tab_count;
    app->detail_tab = app->tab_details[app->category];
    tabs_display_restore(app);
    tabs_ensure_visible(app);
    app->panel = PANEL_NONE;
}
void app_category(App *app, int c)
{
    app_select_category(app, c);
    browser_navigate(app);
    app_mark_navigation_dirty(app);
}

void app_toggle_details(App *app)
{
    app->detail_tab ^= 1;
    app->tab_details[app->category] = app->detail_tab;
    app_mark_navigation_dirty(app);
}

void app_rail_toggle(App *app)
{
    app->tab_text_started_frame = app->frame_count;
    if (app->rail_focus) {
        app->rail_focus = false;
        app->tab_scroll = app->rail_saved_scroll;
        return;
    }
    app->rail_focus = true;
    app->rail_selected = app->category;
    app->rail_saved_scroll = app->tab_scroll;
}
void app_rail_move(App *app, int direction)
{
    if (!app->rail_focus || !app->tab_count)
        return;
    app->tab_text_started_frame = app->frame_count;
    app->rail_selected = (app->rail_selected + direction + app->tab_count) % app->tab_count;
    if (app->rail_selected < app->tab_scroll)
        app->tab_scroll = app->rail_selected;
    if (app->rail_selected >= app->tab_scroll + TAB_VISIBLE_COUNT)
        app->tab_scroll = app->rail_selected - TAB_VISIBLE_COUNT + 1;
}
void app_rail_commit(App *app)
{
    if (app->rail_focus) {
        int destination = app->rail_selected;
        app->rail_focus = false;
        app_category(app, destination);
    }
}

void app_move(App *app, int delta)
{
    if (!app->entry_count)
        return;
    Location *location = &app->locations[app->category];
    int previous = location->selected;
    location->selected =
        (previous + delta % app->entry_count + app->entry_count) % app->entry_count;
    /* A wrapped/no-op step must not cancel artwork or postpone autosaving. */
    if (location->selected == previous)
        return;
    if (app->category == CATEGORY_SYSTEM && app->installed_open &&
        app->entries[location->selected].kind == ITEM_INSTALLED_TITLE)
        app->installed_selected_id =
            app->installed_catalog.titles[app->entries[location->selected].target].title.low;
    if (app->browser_style == BROWSER_SHELF) {
        location->scroll = location->selected > 0 ? location->selected - 1 : 0;
        int step = location->selected - previous;
        if (!app->reduced_motion && abs(step) == 1) {
            /* Keep cards in place when reversing an unfinished slide. Bound
             * rapid repeats to one card so visual lag cannot accumulate. */
            int pitch = UI_SHELF_CARD_PITCH * 256;
            int offset = app->shelf_offset_fixed + step * pitch;
            app->shelf_offset_fixed = offset > pitch ? pitch : offset < -pitch ? -pitch : offset;
        } else
            app->shelf_offset_fixed = 0;
        app->shelf_motion_fresh = app->shelf_offset_fixed != 0;
        app->icons_idle_frames = 0;
        reset_selection_preview(app);
        app_mark_navigation_dirty(app);
        return;
    }
    if (layout_is_grid(app)) {
        browser_ensure_visible(app);
        app->icons_idle_frames = 0;
        reset_selection_preview(app);
        app_mark_navigation_dirty(app);
        return;
    }
    if (location->selected < location->scroll)
        location->scroll = location->selected;
    if (location->selected >= location->scroll + layout_visible_rows(app))
        location->scroll = location->selected - layout_visible_rows(app) + 1;
    app->icons_idle_frames = 0;
    reset_selection_preview(app);
    app_mark_navigation_dirty(app);
}

void app_page(App *app, int direction)
{
    if (!app->entry_count)
        return;
    int current = app->locations[app->category].selected;
    int target = current + (direction < 0 ? -1 : 1) * layout_visible_rows(app);
    if (target < 0)
        target = 0;
    if (target >= app->entry_count)
        target = app->entry_count - 1;
    if (target != current)
        app_move(app, target - current);
}

void app_panel(App *app, Panel p)
{
    Panel previous = app->panel;
    inspection_close(app);
    /* Editors/pickers retain their underlying menu. Info and message overlays
     * replace it, so remember the item-menu row until that overlay is dismissed. */
    if (p == PANEL_INFO || p == PANEL_MESSAGE || p == PANEL_LAUNCH_SUMMARY) {
        if (app->panel == PANEL_ACTIONS) {
            app->panel_parent = PANEL_ACTIONS;
            app->panel_parent_selection = app->panel_selection;
            app->panel_parent_scroll = app->panel_scroll;
        } else if (app->panel != PANEL_INFO && app->panel != PANEL_MESSAGE &&
                   app->panel != PANEL_LAUNCH_SUMMARY)
            app->panel_parent = PANEL_NONE;
    } else
        app->panel_parent = PANEL_NONE;
    app->action_assignments_pending = false;
    if (p == PANEL_ACTIONS) {
        const Entry *entry = app_selected(app);
        bool item = entry && *entry->path && app->storage_ready && !app->storage_lost &&
                    entry->kind != ITEM_INSTALLED_TITLE && entry->kind != ITEM_INSTALLED_LIBRARY;
        bool file = item && entry->kind == ITEM_FILE;
        /* Show the menu first. Only the three Clear actions need to read a record. */
        app->action_assignments_pending = item;
        app->action_enabled[ACTION_OPEN] = entry != NULL;
        app->action_enabled[ACTION_FAVORITE] =
            item || (entry && entry->kind == ITEM_SYSTEM && system_destination(entry->path) >= 0 &&
                     app->storage_ready);
        app->action_enabled[ACTION_INSPECT] = entry != NULL;
        app->action_enabled[ACTION_CHOOSE_COVER] = item;
        app->action_enabled[ACTION_CLEAR_COVER] = false;
        app->action_enabled[ACTION_CHOOSE_HANDLER] = file;
        app->action_enabled[ACTION_CLEAR_HANDLER] = false;
        app->action_enabled[ACTION_ASSOCIATIONS] = app->storage_ready;
        app->action_enabled[ACTION_TITLE_OPTIONS] = file && icon_is_ds_title(entry->path);
        app->action_enabled[ACTION_SAVE_SLOTS] =
            app->action_enabled[ACTION_TITLE_OPTIONS] && !app->recovery_mode;
        app->action_enabled[ACTION_CHEATS] = app->action_enabled[ACTION_TITLE_OPTIONS];
        app->action_enabled[ACTION_LAUNCH_SUMMARY] = app->action_enabled[ACTION_TITLE_OPTIONS];
        app->action_enabled[ACTION_LAUNCH_LOGGED] = app->action_enabled[ACTION_TITLE_OPTIONS];
        app->action_enabled[ACTION_CHOOSE_ICON] = item;
        app->action_enabled[ACTION_CLEAR_ICON] = false;
        app->action_enabled[ACTION_SEARCH] = app->storage_ready && !app->storage_lost;
        app->action_enabled[ACTION_CHOOSE_TAB] = app->tab_count > 1;
        app->action_enabled[ACTION_NEXT_BATCH] = app->truncated && !app->scan_directory;
        app->action_enabled[ACTION_PREVIOUS_BATCH] = app->category != CATEGORY_HOME &&
                                                     app->locations[app->category].batch &&
                                                     !app->scan_directory;
        app->action_enabled[ACTION_LOCATE] =
            entry && entry->kind == ITEM_MISSING && app->storage_ready && app->collection_open < 0;
        app->action_enabled[ACTION_REMOVE_SHORTCUT] = entry && app->category == CATEGORY_HOME &&
                                                      *entry->path && app->storage_ready &&
                                                      app->collection_open < 0;
    }
    app->panel = p;
    app->panel_selection = 0;
    app->panel_scroll = 0;
    app->panel_age = previous == PANEL_NONE ? 0 : UI_PANEL_ENTRY_FRAMES;
    app->panel_text_started_frame = app->frame_count;
    app->selection_idle_frames = 0;
}

void app_panel_close(App *app)
{
    inspection_close(app);
    bool return_to_actions = app->panel != PANEL_NONE && app->panel_parent == PANEL_ACTIONS;
    int selected = app->panel_parent_selection, scroll = app->panel_parent_scroll;
    app->panel = app->panel_parent = PANEL_NONE;
    app->action_assignments_pending = false;
    if (return_to_actions) {
        app_panel(app, PANEL_ACTIONS); /* Recheck assignments changed by a picker. */
        app->panel_selection = selected;
        app->panel_scroll = scroll;
        app->panel_age = UI_PANEL_ENTRY_FRAMES;
    }
}

/* A small session-only MRU keeps nested browsing positions and batch indexes.
 * Current per-tab locations still use the normal persistent preferences. */
static void remember_folder(App *app)
{
    const Location *current = &app->locations[app->category];
    if (!layout_has_path(app->category) || !current->path[0])
        return;
    int slot = 7;
    for (int i = 0; i < 8; i++)
        if (!strcmp(app->folder_history[i].path, current->path)) {
            slot = i;
            break;
        }
    memmove(app->folder_history + 1, app->folder_history, slot * sizeof(Location));
    app->folder_history[0] = *current;
}
static void recall_folder(App *app)
{
    Location *current = &app->locations[app->category];
    current->selected = current->scroll = 0;
    current->batch = 0;
    for (int i = 0; i < 8; i++)
        if (!strcmp(app->folder_history[i].path, current->path)) {
            *current = app->folder_history[i];
            break;
        }
}

void app_open(App *app)
{
    const Entry *entry = app_selected(app);
    if (!entry)
        return;
    if (entry->kind == ITEM_INSTALLED_LIBRARY) {
        if (!app->dsi_mode) {
            app_show_message(app, "Installed DSiWare requires DSi mode and readable NAND.");
            return;
        }
        app->installed_open = true;
        app->locations[CATEGORY_SYSTEM].selected = app->locations[CATEGORY_SYSTEM].scroll = 0;
        app_scan(app);
        app_mark_navigation_dirty(app);
        return;
    }
    if (entry->kind == ITEM_INSTALLED_TITLE) {
        unsigned index = (unsigned)entry->target;
        if (!installed_title_revalidate(&app->installed_catalog, index)) {
            app_show_message(app,
                             "Installed title changed or is unavailable. Refresh the library.");
            return;
        }
        app->installed_selected_id = app->installed_catalog.titles[index].title.low;
        /* Requests 0..4 are the built-in apps; installed titles follow. */
        app->system_title_requested = 5 + (int)index;
        return;
    }
    if (entry->kind == ITEM_MISSING && app->collection_open >= 0) {
        app_show_message(
            app, "Collection target missing. Update its path in the desktop Library editor.");
        return;
    }
    if (entry->kind == ITEM_MISSING) {
        app->panel = PANEL_NONE;
        if (!picker_open(app, PICKER_REPAIR))
            app_show_message(app, "Could not open Locate. Check SD access and available memory.");
        return;
    }
    if (entry->kind == ITEM_CATEGORY && entry->target < 0) {
        int group = -entry->target - 1;
        if (group >= app->collections.count)
            return;
        app->collection_home_selection = app->locations[CATEGORY_HOME].selected;
        app->collection_open = group;
        app->locations[CATEGORY_HOME].selected = app->locations[CATEGORY_HOME].scroll = 0;
        app_scan(app);
        return;
    }
    if (entry->kind == ITEM_CATEGORY) {
        app_category(app, entry->target);
        return;
    }
    if (entry->kind == ITEM_DIRECTORY) {
        char path[PATH_CAP];
        path_copy(path, entry->path, sizeof path);
        if (app->category == CATEGORY_HOME) {
            tabs_display_remember(app);
            app->category = CATEGORY_FILES;
            tabs_display_restore(app);
            app->collection_open = -1;
        }
        if (!path_is_within_root(path, tabs_browse_root(app, app->category))) {
            app_show_message(app, "Folder outside this tab's root. Browse it through Files.");
            return;
        }
        Location *location = &app->locations[app->category];
        remember_folder(app);
        path_copy(location->path, path, PATH_CAP);
        recall_folder(app);
        browser_navigate(app);
        app_mark_navigation_dirty(app);
        return;
    }
    if (entry->kind == ITEM_SYSTEM && entry->target == 6) {
        if (app->dsi_mode)
            app->slot1_requested = true;
        else
            app_show_message(app, "Slot-1 launch requires DSi mode.");
        return;
    }
    if (entry->kind == ITEM_SYSTEM && entry->target == 5) {
        app_request_system_menu(app);
        return;
    }
    if (entry->kind == ITEM_SYSTEM) {
        if (!app->system_catalog.attempted && entry->target >= 0 && entry->target < 5) {
            app->system_discovery_requested = true;
            app->system_title_requested = entry->target;
            return;
        }
        if (entry->target >= 0 && entry->target < 5 &&
            app->system_catalog.titles[entry->target].available) {
            app->system_title_requested = entry->target;
        } else {
            app_show_message(app,
                             *app->system_catalog.status
                                 ? app->system_catalog.status
                                 : "This system title was not discovered on the current NAND.");
        }
        return;
    }
    app_launch_file(app, entry->path);
}

void app_launch_file(App *app, const char *path)
{
    /* A new request replaces an older one, even if validation fails or opens a chooser. */
    app->launch_requested = app->startup_due = false;
    if (!path_is_within_root(path, app->root)) {
        app_show_message(app, "Launch target is outside the SD card.");
        return;
    }
    if (picker_open_handlers(app, path))
        return;
    if (launch_prepare(app, path, &app->launch, app->message))
        slots_request_launch(app);
    else {
        diagnostics_record_launch(app, LAUNCH_REPORT_REJECTED, app->message);
        app_panel(app, PANEL_MESSAGE);
    }
}

bool app_ds_warning_pending(const App *app)
{
    return app->launch_requested && app->launch.route == LAUNCH_BOOTSTRAP &&
           app->launch.ds_fallback && !app->launch.ds_confirmed;
}

void app_ds_warning_input(App *app, bool once, bool always, bool cancel)
{
    if (!app_ds_warning_pending(app))
        return;
    if (cancel || app->storage_lost || !app->storage_ready) {
        app->launch_requested = app->startup_due = false;
        return;
    }
    if (!once && !always)
        return;

    app->startup_due = false;
    if (always && !once) {
        /* Save just this override. The effective plan includes inherited defaults. */
        GameOptions title;
        const char *path = app->launch.target;
        bool loaded = game_options_load(app->root, path, &title);
        if (loaded)
            title.values[GAME_MODE] = 0;
        if (!loaded || !game_options_write(app->root, path, &title)) {
            app->launch_requested = false;
            app_show_message(app,
                             ui_translate(&app->language, "dialog.ds_save_failed",
                                          "Could not save DS mode. Check SD access and retry."));
            return;
        }
        app->launch.title_overrides |= 1u << GAME_MODE;
    }
    app->launch.ds_confirmed = true;
}

void app_back(App *app)
{
    if (app->slots) {
        slots_input(app, SLOT_B);
        return;
    }
    if (app->search) {
        app->launch_requested = false;
        if (app->picker.open)
            picker_back(app);
        else if (app->panel != PANEL_NONE)
            app_panel_close(app);
        else
            library_search_back(app);
        return;
    }
    if (app->rail_focus) {
        app_rail_toggle(app);
        return;
    }
    if (app->cheats) {
        cheats_close(app);
        return;
    }
    if (app->game_editor.open) {
        game_editor_close(app);
        return;
    }
    if (app->dashboard.open) {
        app->dashboard.open = false;
        return;
    }
    if (app->association_editor.open && !app->picker.open) {
        association_editor_back(app);
        return;
    }
    if (app->themes.open) {
        themes_cancel(app);
        return;
    }
    if (app->picker.open) {
        picker_back(app);
        return;
    }
    if (app->settings.open) {
        settings_back(app);
        return;
    }
    if (app->panel != PANEL_NONE) {
        app_panel_close(app);
        return;
    }
    if (app->category == CATEGORY_HOME) {
        if (app->collection_open >= 0) {
            app->collection_open = -1;
            app->locations[CATEGORY_HOME].selected = app->collection_home_selection;
            app_scan(app);
        }
        return;
    }
    Location *location = &app->locations[app->category];
    if (app->category == CATEGORY_SYSTEM && app->installed_open) {
        installed_catalog_cancel(&app->installed_catalog);
        if (!app->installed_catalog.ready)
            app->installed_catalog.attempted = false;
        app->installed_discovery_requested = false;
        app->installed_open = false;
        location->selected = 7;
        location->scroll = 0;
        app_scan(app);
        app_mark_navigation_dirty(app);
        return;
    }
    if (app->category == CATEGORY_SYSTEM) {
        app_category(app, CATEGORY_HOME);
        return;
    }
    char child[PATH_CAP];
    path_copy(child, location->path, sizeof child);
    remember_folder(app);
    const char *root = tabs_browse_root(app, app->category);
    size_t n = strlen(root), len = strlen(location->path);
    if (!path_is_within_root(location->path, root)) {
        path_copy(location->path, root, PATH_CAP);
    } else {
        while (len > n && location->path[len - 1] == '/')
            location->path[--len] = 0;
        if (len <= n) {
            if (app->category == CATEGORY_FILES)
                app_category(app, CATEGORY_HOME);
            return;
        }
        char *slash = strrchr(location->path, '/');
        if (slash && slash >= location->path + n)
            *slash = 0;
        else
            path_copy(location->path, root, PATH_CAP);
    }
    recall_folder(app);
    browser_navigate(app);
    browser_restore_selection(app, child);
    app_mark_navigation_dirty(app);
}

void app_toggle_favorite(App *app)
{
    const Entry *entry = app_selected(app);
    if (!app->storage_ready || !entry || !entry->path[0] || entry->kind == ITEM_INSTALLED_TITLE ||
        entry->kind == ITEM_INSTALLED_LIBRARY)
        return;
    for (int i = 0; i < app->favorite_count; i++)
        if (!strcmp(entry->path, app->favorites[i])) {
            for (int j = i; j < app->favorite_count - 1; j++)
                path_copy(app->favorites[j], app->favorites[j + 1], PATH_CAP);
            app->favorite_count--;
            app_mark_preferences_dirty(app);
            return;
        }
    if (app->favorite_count >= FAVORITE_CAP) {
        app_show_message(app, "Scratch favorite limit reached (64).");
        return;
    }
    path_copy(app->favorites[app->favorite_count++], entry->path, PATH_CAP);
    app_mark_preferences_dirty(app);
}

static const struct {
    int count;
    ItemAction actions[UI_PANEL_VISIBLE_ROWS];
} action_pages[ACTION_PAGE_COUNT] = {
    [ACTION_PAGE_ITEM] = {7,
                          {ACTION_OPEN, ACTION_INSPECT, ACTION_FAVORITE, ACTION_CHOOSE_COVER,
                           ACTION_CLEAR_COVER, ACTION_CHOOSE_ICON, ACTION_CLEAR_ICON}},
    [ACTION_PAGE_LAUNCH] = {7,
                            {ACTION_TITLE_OPTIONS, ACTION_CHEATS, ACTION_SAVE_SLOTS,
                             ACTION_CHOOSE_HANDLER, ACTION_CLEAR_HANDLER, ACTION_LAUNCH_SUMMARY,
                             ACTION_LAUNCH_LOGGED}},
    [ACTION_PAGE_BROWSE] = {7,
                            {ACTION_SEARCH, ACTION_CHOOSE_TAB, ACTION_NEXT_BATCH,
                             ACTION_PREVIOUS_BATCH, ACTION_LOCATE, ACTION_REMOVE_SHORTCUT,
                             ACTION_ASSOCIATIONS}},
};

int app_action_count(ItemActionPage page)
{
    return (unsigned)page < ACTION_PAGE_COUNT ? action_pages[page].count : 0;
}

ItemAction app_action_at(ItemActionPage page, int row)
{
    return row >= 0 && row < app_action_count(page) ? action_pages[page].actions[row]
                                                    : ACTION_COUNT;
}

/* The selected action identifies its page, including when a child dialog closes. */
static ItemActionPage action_position(int action, int *row)
{
    for (int page = 0; page < ACTION_PAGE_COUNT; page++) {
        for (int i = 0; i < action_pages[page].count; i++) {
            if ((int)action_pages[page].actions[i] == action) {
                *row = i;
                return page;
            }
        }
    }
    *row = 0;
    return ACTION_PAGE_ITEM;
}

ItemActionPage app_action_page(const App *app)
{
    int row;
    return action_position(app->panel_selection, &row);
}

int app_action_row(const App *app)
{
    int row;
    action_position(app->panel_selection, &row);
    return row;
}

void app_action_turn_page(App *app, int direction)
{
    if (app->panel != PANEL_ACTIONS || !direction)
        return;
    int page =
        (app_action_page(app) + ACTION_PAGE_COUNT + (direction > 0 ? 1 : -1)) % ACTION_PAGE_COUNT;
    app->panel_selection = app_action_at(page, 0);
    app->panel_scroll = 0;
    app->selection_idle_frames = 0;
}

void app_panel_move(App *app, int delta)
{
    if (app->panel == PANEL_ACTIONS) {
        int row;
        ItemActionPage page = action_position(app->panel_selection, &row);
        int count = app_action_count(page);
        int next = row + delta;
        if (next < 0)
            next = 0;
        if (next >= count)
            next = count - 1;
        if (next != row) {
            app->panel_selection = app_action_at(page, next);
            app->selection_idle_frames = 0;
        }
        return;
    }
    if (app->panel != PANEL_QUICK)
        return; /* Inspector pages belong to left/right, not list navigation. */
    int count = QUICK_CONTROL_COUNT;
    app->panel_selection = (app->panel_selection + delta % count + count) % count;
    app->selection_idle_frames = 0;
    if (app->panel_selection < app->panel_scroll)
        app->panel_scroll = app->panel_selection;
    if (app->panel_selection >= app->panel_scroll + UI_PANEL_VISIBLE_ROWS)
        app->panel_scroll = app->panel_selection - UI_PANEL_VISIBLE_ROWS + 1;
}

/* Horizontal input changes values only; action rows still require activation. */
bool app_adjust_control(App *app, QuickControl control, int direction)
{
    if (direction == 0)
        return false;
    switch (control) {
    case QUICK_ACCENT:
        app->accent_index =
            (app->accent_index + (direction < 0 ? THEME_ACCENT_COUNT - 1 : 1)) % THEME_ACCENT_COUNT;
        break;
    case QUICK_REDUCED_MOTION:
        app->reduced_motion = !app->reduced_motion;
        break;
    case QUICK_SCROLL_SPEED:
        app->scroll_speed =
            (app->scroll_speed + (direction < 0 ? SCROLL_SPEED_COUNT - 1 : 1)) % SCROLL_SPEED_COUNT;
        break;
    case QUICK_ICON_SIZE:
        if (app->browser_style == BROWSER_LIST)
            return false;
        if (direction < 0)
            app->icon_size = app->icon_size == ICON_SMALL   ? ICON_LARGE
                             : app->icon_size == ICON_LARGE ? ICON_MEDIUM
                                                            : ICON_SMALL;
        else
            app->icon_size = app->icon_size == ICON_SMALL    ? ICON_MEDIUM
                             : app->icon_size == ICON_MEDIUM ? ICON_LARGE
                                                             : ICON_SMALL;
        browser_reflow(app);
        break;
    case QUICK_BROWSER_STYLE:
        app->browser_style = (app->browser_style + (direction < 0 ? BROWSER_STYLE_COUNT - 1 : 1)) %
                             BROWSER_STYLE_COUNT;
        browser_reflow(app);
        break;
    default:
        return false;
    }
    if (control == QUICK_ACCENT)
        themes_accent_override(app);
    app_mark_preferences_dirty(app);
    return true;
}

void app_panel_adjust(App *app, int direction)
{
    if (app->panel == PANEL_INFO && direction && inspection_available(app)) {
        if (!app->inspection)
            inspection_prepare(app, app_selected(app)->path);
        if (app->inspection)
            app->panel_selection ^= 1;
        else
            app_show_message(app, "Launch inspection needs SD access and free memory.");
        app->panel_text_started_frame = app->frame_count;
        return;
    }
    if (app->panel == PANEL_QUICK)
        app_adjust_control(app, app->panel_selection, direction);
}

void app_request_system_menu(App *app)
{
    if (!app->dsi_mode) {
        app_show_message(app, "Nintendo DSi Menu return requires DSi mode.");
        return;
    }
    app->system_menu_requested = true;
}

int app_panel_touch_index(const App *app, int x, int y)
{
    int top = layout_panel_list_top(app);
    if ((app->panel != PANEL_QUICK && app->panel != PANEL_ACTIONS) || x < UI_PANEL_LIST_LEFT ||
        x >= UI_PANEL_LIST_LEFT + UI_PANEL_LIST_WIDTH || y < top ||
        y >= top + UI_PANEL_VISIBLE_ROWS * UI_PANEL_ROW_HEIGHT)
        return -1;
    if (app->panel == PANEL_ACTIONS) {
        ItemAction action = app_action_at(app_action_page(app), (y - top) / UI_PANEL_ROW_HEIGHT);
        return action == ACTION_COUNT ? -1 : (int)action;
    }
    int index = navigation_motion_index(app, app->panel_scroll, top, UI_PANEL_ROW_HEIGHT, y);
    return index >= 0 && index < QUICK_CONTROL_COUNT ? index : -1;
}

static void action_load_assignments(App *app)
{
    if (!app->action_assignments_pending)
        return;
    app->action_assignments_pending = false;
    const Entry *entry = app_selected(app);
    if (!entry || !*entry->path || !app->storage_ready || app->storage_lost ||
        entry->kind == ITEM_INSTALLED_TITLE || entry->kind == ITEM_INSTALLED_LIBRARY)
        return;
    ItemPreferences preferences;
    if (!item_preferences_load(app->root, entry->path, &preferences))
        return;
    app->action_enabled[ACTION_CLEAR_COVER] = *preferences.cover != 0;
    app->action_enabled[ACTION_CLEAR_ICON] = *preferences.icon != 0;
    app->action_enabled[ACTION_CLEAR_HANDLER] =
        entry->kind == ITEM_FILE && *preferences.application;
}

void app_panel_activate(App *app)
{
    if (app->panel == PANEL_QUICK) {
        switch (app->panel_selection) {
        case QUICK_ACCENT:
        case QUICK_REDUCED_MOTION:
        case QUICK_SCROLL_SPEED:
        case QUICK_ICON_SIZE:
        case QUICK_BROWSER_STYLE:
            app_panel_adjust(app, 1);
            break;
        case QUICK_HOME:
            app_category(app, CATEGORY_HOME);
            break;
        case QUICK_SYSTEM:
            app_category(app, CATEGORY_SYSTEM);
            break;
        case QUICK_SYSTEM_MENU:
            app_request_system_menu(app);
            break;
        case QUICK_SETTINGS:
            settings_open(app);
            break;
        case QUICK_SEARCH:
            app_search_open(app);
            break;
        case QUICK_SAVE:
            if (app_save(app)) {
                app_show_message(app, "Preferences saved.");
            } else {
                app_show_message(app, app->preferences_error);
            }
            break;
        }
    } else if (app->panel == PANEL_ACTIONS) {
        if (app->panel_selection == ACTION_CLEAR_COVER ||
            app->panel_selection == ACTION_CLEAR_ICON ||
            app->panel_selection == ACTION_CLEAR_HANDLER)
            action_load_assignments(app);
        if (!app->action_enabled[app->panel_selection]) {
            app_show_message(
                app,
                "This action is unavailable for the selected item or has no assignment to clear.");
            return;
        }
        switch (app->panel_selection) {
        case ACTION_SEARCH:
            app_search_open(app);
            break;
        case ACTION_CHOOSE_TAB:
            app_panel_close(app);
            app_rail_toggle(app);
            break;
        case ACTION_OPEN:
            app->panel = PANEL_NONE;
            app_open(app);
            break;
        case ACTION_FAVORITE:
            app_toggle_favorite(app);
            if (app->panel == PANEL_ACTIONS)
                app_panel_close(app);
            break;
        case ACTION_INSPECT:
            app_panel(app, PANEL_INFO);
            break;
        case ACTION_CHOOSE_ICON:
            if (!picker_open(app, PICKER_ICON))
                app_show_message(app, "Choose a file or folder with SD access first.");
            break;
        case ACTION_CLEAR_ICON:
            if (picker_clear_icon(app))
                app_show_message(app,
                                 "Custom browser icon cleared; original image stays in place.");
            else
                app_show_message(app, "Could not clear icon; check SD access.");
            break;
        case ACTION_NEXT_BATCH:
        case ACTION_PREVIOUS_BATCH:
            app->panel = PANEL_NONE;
            browser_batch(app, app->panel_selection == ACTION_NEXT_BATCH ? 1 : -1);
            break;
        case ACTION_LOCATE:
            if (!picker_open(app, PICKER_REPAIR))
                app_show_message(app, "Locate unavailable. Check SD access.");
            break;
        case ACTION_REMOVE_SHORTCUT: {
            const Entry *entry = app_selected(app);
            char path[PATH_CAP];
            path_copy(path, entry->path, sizeof path);
            if (dashboard_relink(app, path, NULL)) {
                app->panel = PANEL_NONE;
                browser_refresh(app);
            } else
                app_show_message(app,
                                 "Could not save shortcut removal; target files are unchanged.");
            break;
        }
        case ACTION_CHEATS:
            cheats_open(app);
            break;
        case ACTION_LAUNCH_SUMMARY: {
            const Entry *entry = app_selected(app);
            app_panel(app, PANEL_LAUNCH_SUMMARY);
            if (!inspection_launch_summary(app, entry->path))
                app_panel(app, PANEL_MESSAGE);
            break;
        }
        case ACTION_LAUNCH_LOGGED: {
            const Entry *entry = app_selected(app);
            app->launch_requested = app->startup_due = false;
            if (inspection_bootstrap_plan(app, entry->path, &app->launch, app->message)) {
                app->launch.log_once = true;
                slots_request_launch(app);
            } else {
                diagnostics_record_launch(app, LAUNCH_REPORT_REJECTED, app->message);
                app_panel(app, PANEL_MESSAGE);
            }
            break;
        }
        case ACTION_SAVE_SLOTS:
            if (!slots_open(app, app_selected(app)->path, false))
                app_panel(app, PANEL_MESSAGE);
            break;
        case ACTION_TITLE_OPTIONS:
            game_editor_open(app, false);
            break;
        case ACTION_ASSOCIATIONS:
            association_editor_open(app);
            break;
        case ACTION_CHOOSE_COVER:
        case ACTION_CHOOSE_HANDLER:
            if (!picker_open(app, app->panel_selection == ACTION_CHOOSE_COVER ? PICKER_COVER
                                                                              : PICKER_APPLICATION))
                app_show_message(
                    app,
                    "Choose a file or folder with SD access first. Applications require a file.");
            break;
        case ACTION_CLEAR_COVER:
        case ACTION_CLEAR_HANDLER:
            if (picker_clear_assignment(app, app->panel_selection == ACTION_CLEAR_HANDLER))
                app_show_message(app, "Assignment cleared. Automatic lookup is active; original "
                                      "files remain in place.");
            else
                app_show_message(app,
                                 "Could not clear this assignment. Check the item and SD access.");
            break;
        }
    } else
        app_panel_close(app);
}

/* Only visible labels are inspected; font I/O never belongs to the renderer. */
static void prepare_script_fonts(const App *app)
{
    if (!app->storage_ready || app->storage_lost || app->recovery_mode)
        return;
    script_fonts_prepare_text(app->title);
    script_fonts_prepare_text(app->message);
    script_fonts_prepare_text(app->info_title);
    script_fonts_prepare_text(app->themes.active.name);
    for (int i = 0; i < app->tab_count; i++)
        script_fonts_prepare_text(tabs_label(app, i));
    int first = app->locations[app->category].scroll;
    int count = layout_visible_rows(app);
    if (app->browser_style == BROWSER_GRID && !layout_grid_labels(app)) {
        first = app->locations[app->category].selected;
        count = 1;
    }
    for (int i = first; i < app->entry_count && i < first + count; i++) {
        script_fonts_prepare_text(app->entries[i].name);
        script_fonts_prepare_text(app->entries[i].internal_title);
    }
    if (app->picker.open)
        for (int i = app->picker.scroll; i < app->picker.count && i < app->picker.scroll + 7; i++)
            script_fonts_prepare_text(app->picker.entries[i].name);
}

bool app_update_io_idle(const App *app)
{
    return app->storage_ready && !app->storage_lost && !app->navigation_held &&
           !app->scan_directory && !app->picker.directory && !app->installed_catalog.scanning &&
           !(app->search && app->search->pending) && !app->slots && !app->sd_test.job &&
           !app->launch_requested && !app->startup_due && !app->configuration_reload_requested &&
           !app->slot1_requested && !app->system_menu_requested && app->system_title_requested < 0;
}

void app_tick_elapsed(App *app, unsigned vblanks)
{
    if (app->navigation_held)
        app->selection_idle_frames = 0;
    app->frame_count++;
    if (app->slots) {
        slots_tick(app);
        return;
    }
    tabs_motion_tick_elapsed(app, vblanks);
    navigation_motion_tick_elapsed(app, vblanks);
    unsigned shelf_elapsed = app->shelf_motion_fresh ? 1 : vblanks;
    app->shelf_motion_fresh = false;
    app->shelf_offset_fixed =
        app->reduced_motion
            ? 0
            : ui_motion_advance(app->shelf_offset_fixed, 0, shelf_elapsed, UI_MOTION_HALF, 255);
    bool quiet = layout_panel_quiet_frame(app);
    if (app->panel != PANEL_NONE && app->panel_age < UI_PANEL_ENTRY_FRAMES) {
        unsigned remaining = UI_PANEL_ENTRY_FRAMES - app->panel_age;
        unsigned elapsed = app->panel_age == 0 || !vblanks ? 1 : vblanks;
        app->panel_age += elapsed < remaining ? elapsed : remaining;
    }
    /* Entering panels are usable immediately. Don't compete with their first
     * paints for the SD card or let an unfinished folder scan stall the slide. */
    if (quiet && !app->search && !app->picker.open && !app->settings.open && !app->themes.open &&
        !app->cheats && !app->game_editor.open && !app->dashboard.open &&
        !app->association_editor.open && !app->storage_lost)
        return;
    bool browsing = !app->search && !app->storage_lost && !app->scan_directory && !app->cheats &&
                    !app->game_editor.open && !app->themes.open && !app->dashboard.open &&
                    !app->association_editor.open && !app->picker.open && !app->settings.open &&
                    (app->panel == PANEL_NONE || app->panel == PANEL_INFO);
    /* While navigation input is held, keep motion and resident banner animations
     * running but do not start optional SD/NAND work. Explicit jobs retain their
     * own controls and also cannot run in the same tick as browser background work. */
    bool icon_work = browsing && icons_tick(app);
    themes_tick(app);
    startup_tick(app);
    themes_motion_tick(app);
    if (app->search) {
        if (app->picker.open)
            picker_tick(app);
        else
            library_search_step(app);
        return;
    }
    if (!app->settings.open && !app->storage_lost && !app->navigation_held && !icon_work &&
        app->installed_catalog.scanning && app->category == CATEGORY_SYSTEM &&
        app->installed_open) {
        if (installed_catalog_step(&app->installed_catalog))
            app_scan(app);
        return;
    }
    if (app->storage_lost || app->cheats || app->game_editor.open || app->themes.open ||
        app->dashboard.open || (app->association_editor.open && !app->picker.open))
        return;
    if (app->picker.open) {
        picker_tick(app);
        prepare_script_fonts(app);
        return;
    }
    if (app->settings.open) {
        if (app->sd_test.job) {
            sd_test_step(app);
            return;
        }
        /* Keep explicit settings work available. The browser's scans and
         * idle saves can wait until its screen is visible again. */
        if (!app->navigation_held && app->selection_idle_frames < INT_MAX)
            app->selection_idle_frames++;
        return;
    }
    if (app->scan_directory) {
        browser_scan_step(app);
        return;
    }
    if (app->navigation_held)
        return;
    if (app->selection_idle_frames < INT_MAX)
        app->selection_idle_frames++;
    if ((app->preferences_dirty || app->navigation_dirty) && app->preferences_idle_frames <= 90)
        app->preferences_idle_frames++;

    if (app->browser_style == BROWSER_INDEX && app->library_index_dirty)
        browser_index_rebuild(app);
    const Entry *selected_entry = app_selected(app);
    if (app->internal_titles && selected_entry && *selected_entry->internal_title)
        path_copy(app->title, selected_entry->internal_title, sizeof app->title);

    /* Never stack independent slow requests in the same frame. A long read
     * can still take longer than a frame, so leave another turn for input. */
    if (icon_work)
        return;
    unsigned artwork_idle =
        selected_entry && selected_entry->artwork_hint ? 1 : UI_ARTWORK_IDLE_FRAMES;
    if (browsing && artwork_cache_pending() && app->selection_idle_frames >= (int)artwork_idle) {
        artwork_cache_update();
        return;
    }
    bool preparing_artwork =
        (app->browser_style != BROWSER_INDEX || top_content_mode(app) != TOP_CONTENT_THEME) &&
        browsing && app->show_covers && !app->artwork.ready && !app->artwork_resolved &&
        app->selection_idle_frames >= (int)artwork_idle;
    if (preparing_artwork) {
        artwork_step(app);
        return;
    }
    if (app->selection_idle_frames >= UI_BROWSE_IDLE_FRAMES) {
        if (app->panel == PANEL_ACTIONS && app->action_assignments_pending) {
            action_load_assignments(app);
            return;
        }
        if (title_metadata_tick(app))
            return;
        if (app->panel == PANEL_NONE) {
            unsigned stage = app->top.stage;
            top_content_tick(app);
            if (app->top.stage != stage)
                return;
        }
        unsigned font_attempts = script_fonts_attempted();
        prepare_script_fonts(app);
        if (font_attempts != script_fonts_attempted())
            return;
        if (app->preferences_idle_frames > 90 &&
            (app->preferences_dirty || app->navigation_dirty)) {
            app_save(app);
            app->preferences_idle_frames = 0;
            return;
        }
    }
    if (browsing && app->selection_idle_frames >= UI_CACHE_WRITE_IDLE_FRAMES &&
        artwork_cache_flush())
        return;
    if (app->panel == PANEL_NONE && !artwork_shelf_tick(app) && browsing)
        folder_cache_idle(app);
}

void app_tick(App *app)
{
    app_tick_elapsed(app, 1);
}

void app_search_open(App *app)
{
    if (!library_search_open(app))
        app_show_message(app, "Search needs SD access and free memory.");
}
