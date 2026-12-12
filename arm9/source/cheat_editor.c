#include "app.h"
#include "browser.h"
#include "cheats.h"
#include "icons.h"
#include "navigation_motion.h"
#include "paths.h"
#include <stdlib.h>

int cheats_visible(const CheatState *state, int indices[CHEAT_ENTRY_CAP])
{
    int count = 0;
    for (int i = 0; i < state->count; i++) {
        int group = state->entries[i].group;
        if (group >= 0 && !state->entries[group].expanded)
            continue;
        if (indices)
            indices[count] = i;
        count++;
    }
    return count;
}
void cheats_open(App *app)
{
    const Entry *entry = app_selected(app);
    if (!app->storage_ready || !entry || entry->kind != ITEM_FILE ||
        !icon_is_ds_title(entry->path)) {
        path_copy(app->message, "Select a DS title with SD access to edit cheats.",
                  sizeof app->message);
        app_panel(app, PANEL_MESSAGE);
        return;
    }
    CheatState *state = calloc(1, sizeof *state);
    if (!state) {
        path_copy(app->message, "Not enough memory for cheat selection", sizeof app->message);
        app_panel(app, PANEL_MESSAGE);
        return;
    }
    cheats_load(state, app->root, entry->path);
    for (int i = 0; i < state->count; i++)
        state->initial_selection[i] = state->entries[i].selected;
    app->cheats = state;
    state->open = true;
    state->text_started_frame = app->frame_count;
    if (app->panel != PANEL_ACTIONS)
        app->panel = PANEL_NONE;
}
void cheats_move(App *app, int direction)
{
    CheatState *state = app->cheats;
    int count = cheats_visible(state, NULL);
    if (!count)
        return;
    int selected = (state->selected + direction % count + count) % count;
    if (selected == state->selected)
        return;
    state->selected = selected;
    state->text_started_frame = app->frame_count;
    if (state->selected < state->scroll)
        state->scroll = state->selected;
    if (state->selected >= state->scroll + 7)
        state->scroll = state->selected - 6;
}
void cheats_activate(App *app)
{
    int indices[CHEAT_ENTRY_CAP];
    int count = cheats_visible(app->cheats, indices);
    CheatState *state = app->cheats;
    if (state->selected < count) {
        int index = indices[state->selected];
        cheats_toggle(state, index);
        if (state->entries[index].folder) {
            /* Collapsing children can leave the viewport beyond the last
             * full page. Keep the folder selected and fill the empty rows. */
            int visible = cheats_visible(state, NULL);
            int maximum = visible > 7 ? visible - 7 : 0;
            if (state->scroll > maximum)
                state->scroll = maximum;
        }
    }
}
bool cheats_close(App *app)
{
    CheatState *state = app->cheats;
    if (!state)
        return true;
    bool changed = false;
    for (int i = 0; i < state->count; i++)
        if (!state->entries[i].folder &&
            state->entries[i].selected != state->initial_selection[i]) {
            changed = true;
            break;
        }
    if (changed && (!app->storage_ready || !cheats_save(state, app->root))) {
        path_copy(state->status, "Save failed: check SD access", sizeof state->status);
        return false;
    }
    cheats_free(state);
    free(state);
    app->cheats = NULL;
    return true;
}
void cheats_touch(App *app, int x, int y)
{
    if (x < 6 || x >= 250 || y < 41 || y >= 167)
        return;
    int count = cheats_visible(app->cheats, NULL);
    int row = navigation_motion_index(app, app->cheats->scroll, 41, 18, y);
    if (row >= count)
        return;
    if (row == app->cheats->selected)
        cheats_activate(app);
    else
        cheats_move(app, row - app->cheats->selected);
}
