#ifndef FRONTEND_APP_H
#define FRONTEND_APP_H
#include "types.h"

/* Navigation and actions are shared by the DSi executable and host tests. */
void app_init(App *app, const char *root, bool storage_ready, bool dsi_mode);
void app_init_mode(App *app, const char *root, bool storage_ready, bool dsi_mode, bool recovery);
/* Cold boot only: caller supplies a zero-initialized App. Use app_init_mode for reload. */
void app_init_zeroed(App *app, const char *root, bool storage, bool dsi, bool recovery,
                     void (*progress)(App *, void *), void *context);
/* Asset loaders yield presentation work only during a progress-enabled boot. */
void app_loading_checkpoint(void);
void app_category(App *app, int category);
/* Switch tab state before an explicit path seek opens its destination. */
void app_select_category(App *app, int category);
void app_move(App *app, int delta);
void app_rail_toggle(App *app);
void app_rail_move(App *app, int direction);
void app_rail_commit(App *app);
void app_toggle_details(App *app);
void app_page(App *app, int direction);
void app_open(App *app);
void app_search_open(App *app);
void app_launch_file(App *app, const char *path);
bool app_ds_warning_pending(const App *app);
void app_ds_warning_input(App *app, bool once, bool always, bool cancel);
void app_back(App *app);
void app_request_system_menu(App *app);
void app_panel(App *app, Panel panel);
void app_panel_close(App *app);
void app_panel_move(App *app, int delta);
ItemActionPage app_action_page(const App *app);
int app_action_row(const App *app);
int app_action_count(ItemActionPage page);
ItemAction app_action_at(ItemActionPage page, int row);
void app_action_turn_page(App *app, int direction);
void app_panel_activate(App *app);
int app_panel_touch_index(const App *app, int x, int y);
void app_panel_adjust(App *app, int direction);
bool app_adjust_control(App *app, QuickControl control, int direction);
/* Native scans stop between records after roughly 3 ms. At least one record
 * gets a chance even if the card itself is slower than the entire budget. */
static inline unsigned app_storage_now(const App *app)
{
    return app->storage_clock ? app->storage_clock() : 0;
}
static inline bool app_storage_budget_used(const App *app, unsigned started)
{
    return app->storage_clock && app_storage_now(app) - started >= 48;
}
/* Main-thread gate for cooperative update work. Never call from ARM7 or the worker. */
bool app_update_io_idle(const App *app);
void app_tick(App *app);
void app_tick_elapsed(App *app, unsigned vblanks);
bool app_is_favorite(const App *app, const char *path);
void app_toggle_favorite(App *app);
void app_mark_preferences_dirty(App *app);
void app_mark_navigation_dirty(App *app);
void app_reset_preview(App *app);
#endif
