#include "app.h"
#include "browser.h"
#include "game_options.h"
#include "icons.h"
#include "navigation_motion.h"
#include "paths.h"
#include <string.h>

void game_editor_open(App *app, bool defaults)
{
    const Entry *entry = app_selected(app);
    if (!app->storage_ready ||
        (!defaults && (!entry || entry->kind != ITEM_FILE || !icon_is_ds_title(entry->path)))) {
        path_copy(app->message, "Select a DS title with SD access to edit game options.",
                  sizeof app->message);
        app_panel(app, PANEL_MESSAGE);
        return;
    }
    GameOptions inherited, options;
    if (!game_options_load(app->root, defaults ? "" : entry->path, &options) ||
        (!defaults && !game_options_resolve(app->root, "", &inherited))) {
        path_copy(app->message,
                  "Could not read saved title options. Check SD access or restore the record "
                  "before editing.",
                  sizeof app->message);
        app_panel(app, PANEL_MESSAGE);
        return;
    }
    if (defaults) {
        game_options_defaults(&inherited, false);
        for (int i = 0; i < GAME_OPTION_COUNT; i++)
            if (options.values[i] != GAME_INHERIT)
                inherited.values[i] = options.values[i];
        options = inherited;
    }
    GameEditor *editor = &app->game_editor;
    memset(editor, 0, sizeof *editor);
    editor->defaults = defaults;
    editor->text_started_frame = app->frame_count;
    editor->inherited = inherited;
    if (!defaults)
        path_copy(editor->path, entry->path, PATH_CAP);
    editor->options = editor->original = options;
    editor->open = true;
    if (app->panel != PANEL_ACTIONS)
        app->panel = PANEL_NONE;
}
void game_editor_move(App *app, int direction)
{
    GameEditor *editor = &app->game_editor;
    editor->selected = (editor->selected + direction + GAME_OPTION_COUNT) % GAME_OPTION_COUNT;
    editor->text_started_frame = app->frame_count;
    if (editor->selected < editor->scroll)
        editor->scroll = editor->selected;
    if (editor->selected >= editor->scroll + 7)
        editor->scroll = editor->selected - 6;
}
bool game_editor_close(App *app)
{
    GameEditor *editor = &app->game_editor;
    bool changed =
        memcmp(editor->options.values, editor->original.values, sizeof editor->options.values) != 0;
    if (changed && !game_options_write(app->root, editor->path, &editor->options)) {
        path_copy(editor->status, "Save failed: check SD access", sizeof editor->status);
        return false;
    }
    editor->open = false;
    return true;
}
void game_editor_touch(App *app, int x, int y)
{
    if (x < 6 || x >= 250 || y < 41 || y >= 167)
        return;
    int row = navigation_motion_index(app, app->game_editor.scroll, 41, 18, y);
    if (row >= GAME_OPTION_COUNT)
        return;
    if (row == app->game_editor.selected)
        game_editor_adjust(app, x < 128 ? -1 : 1);
    else
        game_editor_move(app, row - app->game_editor.selected);
}
