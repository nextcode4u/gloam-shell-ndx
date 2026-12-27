#ifndef FRONTEND_TABS_H
#define FRONTEND_TABS_H
#include "types.h"

/* Built-in indices remain stable; custom folder tabs follow configuration order. */
static inline SortMode tabs_sort(const App *app)
{
    if (app->category >= CATEGORY_COUNT && app->category < app->tab_count && !app->recovery_mode) {
        unsigned choice = app->tab_display[app->category].sort_override;
        if (choice && choice <= SORT_COUNT)
            return (SortMode)(choice - 1);
    }
    return app->sort_mode;
}

void tabs_load(App *app);
int tabs_find(const App *app, const char *id);
const char *tabs_label(const App *app, int index);
/* Navigation boundary: libraries/custom tabs use their assigned folder; Files uses SD. */
const char *tabs_browse_root(const App *app, int index);
void tabs_ensure_visible(App *app);
enum { TAB_POSITION_SCALE = 256 };
/* Controller-owned motion; the renderer only reads the bounded window start. */
void tabs_motion_tick(App *app);
void tabs_motion_tick_elapsed(App *app, unsigned vblanks);
bool tabs_motion_active(const App *app);
bool tabs_idle_for_discovery(const App *app);
int tabs_visual_focus(const App *app);
int tabs_visual_start(const App *app, int visible);
/* Unsaved tabs inherit the legacy global display settings on first startup. */
void tabs_display_init(App *app);
void tabs_display_remember(App *app);
void tabs_display_restore(App *app);
#endif
