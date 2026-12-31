/* Optional delayed launch. Recovery/input cancellation always wins; failures
 * return to a usable browser and cannot restart the countdown this session. */
#include "startup.h"
#include "app.h"
#include "browser.h"
#include "diagnostics.h"
#include "launch.h"
#include "paths.h"
#include "picker.h"
#include "save_slots.h"
#include <stdio.h>
#include <sys/stat.h>

void startup_prepare(App *app)
{
    app->startup_countdown = 0;
    app->startup_cancelled = app->startup_due = false;
    if (app->dsi_mode && app->storage_ready && !app->recovery_mode && app->panel == PANEL_NONE &&
        !app->tab_config_skipped && app->dashboard.config.enabled[DASH_RECENT] &&
        app->dashboard.recent_count &&
        (app->auto_launch_delay == 3 || app->auto_launch_delay == 5 ||
         app->auto_launch_delay == 10) &&
        !browser_shortcut_hidden(app, app->dashboard.recent[0].path, false))
        app->startup_countdown = (unsigned)app->auto_launch_delay * 60;
}
void startup_cancel(App *app)
{
    app->startup_countdown = 0;
    app->startup_cancelled = true;
    if (app->startup_due)
        app->launch_requested = false;
    app->startup_due = false;
}
static void startup_open(App *app, const char *target)
{
    struct stat status;
    if (!stat(target, &status) && S_ISDIR(status.st_mode))
        return; /* A repaired Recent shortcut can point to a folder. */
    if (picker_open_handlers(app, target))
        return;
    if (launch_prepare(app, target, &app->launch, app->message)) {
        app->startup_due = true;
        slots_request_launch(app);
    } else {
        diagnostics_record_launch(app, LAUNCH_REPORT_REJECTED, app->message);
        app_panel(app, PANEL_MESSAGE);
    }
}

void startup_tick(App *app)
{
    if (app->startup_cancelled || !app->startup_countdown)
        return;
    if (!app->dsi_mode || !app->storage_ready || app->storage_lost || app->recovery_mode) {
        startup_cancel(app);
        return;
    }
    if (--app->startup_countdown)
        return;
    app->startup_cancelled = true;
    startup_open(app, app->dashboard.recent[0].path);
}

bool startup_shortcut(App *app, BootShortcut button)
{
    if (!app->dsi_mode || !app->storage_ready || app->storage_lost || app->recovery_mode ||
        app->simple_settings_lock || app->panel != PANEL_NONE || app->tab_config_skipped ||
        app->launch_requested || (unsigned)button > BOOT_RIGHT)
        return false;
    const char *target;
    if (button == BOOT_LAST) {
        if (!app->boot_recent || !app->dashboard.config.enabled[DASH_RECENT] ||
            !app->dashboard.recent_count)
            return false;
        target = app->dashboard.recent[0].path;
    } else {
        target = app->boot_favorite[button - BOOT_LEFT];
        if (!*target || !app_is_favorite(app, target) || !app->dashboard.config.enabled[DASH_PINS])
            return false;
    }
    if (!path_is_within_root(target, app->root) || browser_shortcut_hidden(app, target, false))
        return false;
    startup_cancel(app);
    startup_open(app, target);
    return app->launch_requested || app->panel != PANEL_NONE || app->slots || app->picker.open;
}
