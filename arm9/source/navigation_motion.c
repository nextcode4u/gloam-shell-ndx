/* Shared, bounded visual tracking; never delays navigation or performs I/O. */
#include "navigation_motion.h"
#include "app.h"
#include "cheats.h"
#include "layout.h"
#include "library_search.h"
#include "navigation.h"
#include "tabs.h"
#include "ui_motion.h"
#include <stdlib.h>

static unsigned scope_path(unsigned scope, const char *path)
{
    while (*path)
        scope = (scope ^ (unsigned char)*path++) * 16777619u;
    return scope;
}
static unsigned panel_target(const App *app, int *selected, int *scroll)
{
    if (app->panel == PANEL_ACTIONS) {
        *selected = app_action_row(app);
        return 110 + app_action_page(app);
    }
    *selected = app->panel_selection;
    *scroll = app->panel_scroll;
    return 100 + app->panel;
}

static unsigned target(const App *app, int *selected, int *scroll)
{
    *selected = *scroll = 0;
    if (app->storage_lost)
        return 0;
    if (app->search && !app->picker.open) {
        if (app->panel == PANEL_ACTIONS || app->panel == PANEL_QUICK)
            return panel_target(app, selected, scroll);
        *selected = app->search->selected;
        *scroll = app->search->scroll;
        return app->search->editing ? 0 : 200 + app->search->page;
    }
    if (app->cheats) {
        *selected = app->cheats->selected;
        *scroll = app->cheats->scroll;
        return 300;
    }
    if (app->game_editor.open) {
        *selected = app->game_editor.selected;
        *scroll = app->game_editor.scroll;
        return 301;
    }
    if (app->themes.open) {
        *selected = app->themes.selected;
        *scroll = app->themes.scroll;
        return 302;
    }
    if (app->picker.open) {
        *selected = app->picker.selected;
        *scroll = app->picker.scroll;
        return scope_path(400 + app->picker.kind, app->picker.path);
    }
    if (app->dashboard.open) {
        *selected = app->dashboard.selected;
        return 303;
    }
    if (app->association_editor.open) {
        *selected = app->association_editor.option >= 0 ? app->association_editor.option
                                                        : app->association_editor.selected;
        *scroll = app->association_editor.option >= 0 ? 0 : app->association_editor.scroll;
        return 500 + (app->association_editor.option >= 0);
    }
    if (app->settings.open) {
        *selected = app->settings.selected;
        *scroll = app->settings.scroll;
        return 600 + app->settings.section + 32 * app->advanced_settings;
    }
    if (app->panel != PANEL_NONE)
        return panel_target(app, selected, scroll);
    if (app->browser_style == BROWSER_SHELF || app->rail_focus)
        return 0; /* Shelf and the horizontal dock have their own tracking. */
    const Location *location = &app->locations[app->category];
    int columns = layout_is_grid(app) ? layout_grid_columns(app) : 1;
    *selected = location->selected / columns;
    *scroll = location->scroll / columns;
    unsigned scope = 1000 + app->category + 64 * app->browser_style + 512 * app->icon_size;
    scope = scope_path(scope, location->path);
    scope = scope_path(scope, app->theme_id);
    scope ^= location->batch * 65537u;
    scope ^= (unsigned)layout_row_height(app) << 20;
    scope ^= (unsigned)tabs_sort(app) << 28;
    return scope ^ ((unsigned)(app->collection_open + 1) << 16) ^
           ((unsigned)app->installed_open << 24);
}
void navigation_motion_tick_elapsed(App *app, unsigned vblanks)
{
    int selected, scroll;
    unsigned scope = target(app, &selected, &scroll);
    /* Elapsed time before this input belongs to the previous target. */
    if (selected != app->navigation_motion.selected || scroll != app->navigation_motion.scroll)
        vblanks = 1;
    bool snap = !scope || !app->navigation_motion.ready || app->reduced_motion ||
                app->navigation_motion.scope != scope ||
                abs(selected - app->navigation_motion.selected) > 1 ||
                abs(scroll - app->navigation_motion.scroll) > 1;
    int gain = app->navigation_held && navigation_scroll_speed(app, false) == SCROLL_FAST
                   ? UI_MOTION_HELD
                   : UI_MOTION_QUICK;
    app->navigation_motion.focus_fixed = snap
                                             ? selected * 256
                                             : ui_motion_advance(app->navigation_motion.focus_fixed,
                                                                 selected * 256, vblanks, gain, 8);
    app->navigation_motion.scroll_fixed =
        snap ? scroll * 256
             : ui_motion_advance(app->navigation_motion.scroll_fixed, scroll * 256, vblanks, gain,
                                 8);
    app->navigation_motion.scope = scope;
    app->navigation_motion.selected = selected;
    app->navigation_motion.scroll = scroll;
    app->navigation_motion.ready = scope != 0;
}
void navigation_motion_tick(App *app)
{
    navigation_motion_tick_elapsed(app, 1);
}
static bool current(const App *app)
{
    int selected, scroll;
    unsigned scope = target(app, &selected, &scroll);
    return !app->reduced_motion && app->navigation_motion.ready &&
           scope == app->navigation_motion.scope && selected == app->navigation_motion.selected &&
           scroll == app->navigation_motion.scroll;
}
bool navigation_motion_active(const App *app)
{
    return current(app) &&
           (app->navigation_motion.focus_fixed != app->navigation_motion.selected * 256 ||
            app->navigation_motion.scroll_fixed != app->navigation_motion.scroll * 256);
}
int navigation_motion_scroll(const App *app, int scroll)
{
    return current(app) && scroll == app->navigation_motion.scroll
               ? app->navigation_motion.scroll_fixed
               : scroll * 256;
}
int navigation_motion_focus(const App *app, int selected)
{
    return current(app) && selected == app->navigation_motion.selected
               ? app->navigation_motion.focus_fixed
               : selected * 256;
}

int navigation_motion_index(const App *app, int scroll, int top, int height, int y)
{
    return (navigation_motion_scroll(app, scroll) * height / 256 + y - top) / height;
}

bool navigation_browser_scrollbar(const App *app, int *offset, int *height)
{
    if (app->browser_style == BROWSER_SHELF)
        return false;
    int columns = layout_is_grid(app) ? layout_grid_columns(app) : 1;
    int visible = layout_visible_rows(app) / columns;
    int total = (app->entry_count + columns - 1) / columns;
    if (total <= visible)
        return false;
    int track = layout_list_bottom(app) - layout_list_top(app->category);
    int thumb = track * visible / total;
    if (thumb < 5)
        thumb = 5;
    int row = app->locations[app->category].scroll / columns;
    int position = app->panel == PANEL_NONE ? navigation_motion_scroll(app, row) : row * 256;
    int limit = (total - visible) * 256;
    if (position < 0)
        position = 0;
    if (position > limit)
        position = limit;
    *height = thumb;
    *offset = (track - thumb) * position / limit;
    return true;
}
