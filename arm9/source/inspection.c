/* Read-only resolver/preflight; never commits a launch or creates saves. */
#include "inspection.h"
#include "app.h"
#include "associations.h"
#include "browser.h"
#include "cheats.h"
#include "game_options.h"
#include "icons.h"
#include "item_preferences.h"
#include "launch.h"
#include "paths.h"
#include "script_fonts.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

void inspection_close(App *app)
{
    free(app->inspection);
    app->inspection = NULL;
}
bool inspection_available(const App *app)
{
    const Entry *entry = app_selected(app);
    return app->storage_ready && !app->storage_lost && entry && entry->kind == ITEM_FILE &&
           path_is_within_root(entry->path, app->root);
}

void inspection_prepare(App *app, const char *path)
{
    inspection_close(app);
    if (!app->storage_ready || app->storage_lost || !path_is_within_root(path, app->root))
        return;
    LaunchExplanation *details = calloc(1, sizeof *details);
    LaunchPlan *plan = calloc(1, sizeof *plan);
    if (!details || !plan) {
        free(details);
        free(plan);
        return;
    }
    ItemPreferences item;
    if (!item_preferences_resolve(app->root, path, &item)) {
        path_copy(details->reason, "Per-file settings unavailable", sizeof details->reason);
        path_copy(details->backend, "Unavailable", sizeof details->backend);
        path_copy(details->save, "Not resolved until saved settings can be read",
                  sizeof details->save);
        path_copy(details->private_save, "Not resolved", sizeof details->private_save);
        path_copy(details->status,
                  "Could not read this file's saved settings or backup. Check SD access or "
                  "restore the record before launching.",
                  sizeof details->status);
        goto finished;
    }
    bool personal = *item.application;
    /* The launcher handles native titles and shortcuts before extension rules. */
    bool built_in = icon_is_ds_title(path) || !strcasecmp(path_extension(path), "argv");
    const Association *profile = personal || built_in ? NULL : association_find(app, path);
    const Association *custom =
        personal || built_in ? NULL : association_user(app, path_extension(path));
    const Association *choices[ASSOCIATION_CAP];
    int count = personal || built_in ? 0 : association_choices(app, path, choices);
    const char *reason = personal ? "Application assigned to this file"
                         : !strcasecmp(path_extension(path), "argv") ? "ARGV shortcut"
                         : icon_is_ds_title(path)     ? "DS/DSi header determines the route"
                         : custom && custom->disabled ? "This extension is disabled"
                         : custom                     ? "Personal default for this extension"
                         : count > 1 ? "Several handlers match; choose one on launch"
                         : !profile  ? "No matching file handler"
                         : association_matches_folder(app, profile, path)
                             ? "Preferred folder matches this extension"
                             : "Only one handler matches this extension";
    path_copy(details->reason, reason, sizeof details->reason);
    path_copy(details->rule,
              profile && !custom && association_matches_folder(app, profile, path)
                  ? profile->content_root
              : profile ? profile->extensions
                        : path_extension(path),
              sizeof details->rule);
    if (personal)
        path_copy(details->application, item.application, PATH_CAP);
    else if (profile)
        path_copy(details->application, profile->application, PATH_CAP);
    else if (icon_is_ds_title(path))
        path_copy(details->application, path, PATH_CAP);
    bool ready = launch_prepare(app, path, plan, details->status);
    if (*plan->target)
        path_copy(details->application, plan->target, PATH_CAP);
    else if (*plan->application)
        path_copy(details->application, plan->application, PATH_CAP);
    const char *backend = plan->route == LAUNCH_DSIWARE        ? "nds-bootstrap / DSiWare"
                          : plan->route == LAUNCH_BOOTSTRAP    ? "nds-bootstrap / retail"
                          : plan->route == LAUNCH_BOOTSTRAP_HB ? "nds-bootstrap / homebrew"
                          : count > 1 && !personal             ? "Choose a handler first"
                          : profile && (profile->bootstrap || profile->hbargv)
                              ? "nds-bootstrap / homebrew"
                          : !*details->application ? "Unavailable"
                                                   : "Direct homebrew loader";
    snprintf(details->backend, sizeof details->backend, "%s%s", backend,
             plan->arguments.count > 1 || *plan->homebrew_argument ? " + argv" : "");
    path_copy(details->save,
              !ready        ? "Not resolved until preflight succeeds"
              : *plan->save ? plan->save
              : plan->route == LAUNCH_DIRECT || plan->route == LAUNCH_BOOTSTRAP_HB
                  ? "Managed by the application; location is not declared to Gloam"
                  : "No save path selected",
              sizeof details->save);
    path_copy(details->private_save,
              !ready                ? "Not resolved"
              : *plan->private_save ? plan->private_save
                                    : "Not used",
              sizeof details->private_save);
    if (ready && plan->ds_fallback)
        path_copy(details->status,
                  "DSi data is missing or invalid. Auto will ask before launching in DS mode.",
                  sizeof details->status);
    else if (ready)
        path_copy(details->status, "Preflight passed. No saves or launch files were created.",
                  sizeof details->status);
    else if (!*details->status)
        path_copy(details->status, "Launch could not be prepared.", sizeof details->status);
finished:
    free(plan);
    script_fonts_prepare_text(details->application);
    script_fonts_prepare_text(details->rule);
    script_fonts_prepare_text(details->save);
    script_fonts_prepare_text(details->private_save);
    app->inspection = details;
}

bool inspection_bootstrap_plan(const App *app, const char *path, LaunchPlan *plan, char error[160])
{
    if (!launch_prepare(app, path, plan, error)) {
        if (!*error)
            snprintf(error, 160, "Could not prepare this title.");
        return false;
    }
    if (plan->route == LAUNCH_BOOTSTRAP || plan->route == LAUNCH_DSIWARE)
        return true;
    snprintf(error, 160, "This action needs a retail DS or SD DSiWare title using nds-bootstrap.");
    return false;
}

void inspection_backend_version(const char *root, char version[48])
{
    char path[PATH_CAP];
    path_copy(version, "Version file unavailable", 48);
    if (!path_join(path, root, "_nds/release-bootstrap.ver"))
        return;
    FILE *file = fopen(path, "rb");
    if (!file)
        return;
    char line[50];
    size_t length = fread(line, 1, sizeof line, file);
    bool complete = feof(file) && !ferror(file);
    if (fclose(file) || !complete || memchr(line, 0, length))
        return;
    if (length && line[length - 1] == '\n') {
        length--;
        if (length && line[length - 1] == '\r')
            length--;
    }
    if (!length || length >= 48)
        return;
    line[length] = 0;
    if (strspn(line, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-_ ") ==
        length)
        path_copy(version, line, 48);
}

bool inspection_launch_summary(App *app, const char *path)
{
    LaunchPlan *plan = calloc(1, sizeof *plan);
    LaunchExplanation *details = calloc(1, sizeof *details);
    if (!plan || !details) {
        path_copy(app->message, "Not enough memory for launch settings.", sizeof app->message);
        free(plan);
        free(details);
        return false;
    }
    if (!inspection_bootstrap_plan(app, path, plan, app->message)) {
        free(plan);
        free(details);
        return false;
    }
    details->options = plan->options;
    details->dsiware = plan->route == LAUNCH_DSIWARE;
    details->ds_fallback = plan->ds_fallback;
    details->ntr = plan->ntr;
    details->wifi_crc = plan->wifi_crc;
    details->title_overrides = plan->title_overrides;
    details->logging = plan->bootstrap_logging;
    if (details->options.values[GAME_MODE] < 0)
        details->options.values[GAME_MODE] = 1; /* Matches retail commit's DSi request. */
    inspection_backend_version(app->root, details->version);
    path_copy(details->save, plan->save, PATH_CAP);
    path_copy(details->private_save, plan->private_save, PATH_CAP);
    path_copy(details->cheat_summary, "Not verified", sizeof details->cheat_summary);
    CheatState *cheats = calloc(1, sizeof *cheats);
    if (cheats) {
        if (cheats_load(cheats, app->root, plan->target)) {
            unsigned selected = 0;
            for (int i = 0; i < cheats->count; i++)
                selected += !cheats->entries[i].folder && cheats->entries[i].selected;
            snprintf(details->cheat_summary, sizeof details->cheat_summary, "%u selected",
                     selected);
        }
        cheats_free(cheats);
        free(cheats);
    }
    script_fonts_prepare_text(details->save);
    script_fonts_prepare_text(details->private_save);
    free(plan);
    inspection_close(app);
    app->inspection = details;
    return true;
}

// Probe only on an explicit manual request. No file access from drawing or browsing.
bool inspection_find_manual(const App *app, const char *title, char out[PATH_CAP])
{
    static const char *const extensions[] = {".epub", ".pdf", ".txt"};
    out[0] = 0;
    if (!app->storage_ready || app->storage_lost || !title ||
        !path_is_within_root(title, app->root) || !icon_is_ds_title(title))
        return false;
    const char *dot = strrchr(title, '.');
    const char *slash = strrchr(title, '/');
    if (!dot || !slash || dot <= slash + 1)
        return false;
    for (int group = 0; group < 2; group++) {
        for (unsigned i = 0; i < sizeof extensions / sizeof *extensions; i++) {
            char candidate[PATH_CAP];
            int n = snprintf(candidate, sizeof candidate, "%.*s%s%.*s%s", (int)(slash - title + 1),
                             title, group ? "" : "manuals/", (int)(dot - slash - 1), slash + 1,
                             extensions[i]);
            if (n < 0 || n >= PATH_CAP)
                continue;
            struct stat st;
            if (stat(candidate, &st)) {
                if (errno != ENOENT && errno != ENOTDIR)
                    return false;
                continue;
            }
            if (!S_ISREG(st.st_mode) || st.st_size <= 0 ||
                browser_shortcut_hidden(app, candidate, false))
                continue;
            path_copy(out, candidate, PATH_CAP);
            return true;
        }
    }
    return false;
}

void inspection_open_manual(App *app)
{
    if (app->panel != PANEL_LAUNCH_SUMMARY || !app->inspection || app->launch_requested)
        return;
    const Entry *entry = app_selected(app);
    char path[PATH_CAP];
    if (!entry || !inspection_find_manual(app, entry->path, path)) {
        snprintf(app->message, sizeof app->message,
                 "No readable manual. Put a matching .epub, .pdf or .txt beside the "
                 "ROM or in its manuals folder.");
        app_panel(app, PANEL_MESSAGE);
        return;
    }
    app_panel(app, PANEL_NONE);
    app_launch_file(app, path);
}
