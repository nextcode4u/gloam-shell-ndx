#include "cheats.h"
#include "drawing.h"
#include "themes.h"
#include "ui_strings.h"
#include <stdio.h>
void cheats_render(const App *app, uint16_t *top, uint16_t *bottom)
{
    const CheatState *state = app->cheats;
    ThemePalette p = themes_palette(app);
    themes_background_draw(&app->themes.active, 0, top);
    draw_theme_chrome(&app->themes.active, top, 22);
    themes_background_draw(&app->themes.active, 1, bottom);
    draw_theme_chrome(&app->themes.active, bottom, 22);
    draw_heading(&app->themes.active, top, 10, 8,
                 ui_translate(&app->language, "dialog.cheats_title", "TITLE CHEATS"),
                 themes_header_color(&app->themes.active, p.accent), 224);
    int indices[CHEAT_ENTRY_CAP], count = cheats_visible(state, indices);
    if (count && state->selected < count) {
        const CheatEntry *entry = &state->entries[indices[state->selected]];
        draw_text_block(top, 10, 32, entry->name, p.text, 231, 70);
        draw_text_block(top, 10, 72, entry->note, p.text, 231, 148);
        draw_text(
            top, 10, 151,
            entry->exclusive
                ? ui_translate(&app->language, "dialog.choose_one", "Choose one in this group")
                : ui_translate(&app->language, "dialog.toggle_group", "A: toggle / open group"),
            p.accent, 33);
    } else
        draw_text_wrapped(top, 10, 38, state->status, p.text, 33, 7);
    draw_text(
        top, 10, 175,
        ui_translate(&app->language, "dialog.cheats_next_launch", "Codes apply on next launch"),
        p.muted, 33);
    int enabled = 0;
    for (int i = 0; i < state->count; i++)
        if (state->entries[i].selected && !state->entries[i].folder)
            enabled++;
    char title[48];
    snprintf(title, sizeof title, "Cheats: %d enabled", enabled);
    draw_heading(&app->themes.active, bottom, 10, 7, title,
                 themes_header_color(&app->themes.active, p.text), 231);
    draw_text(bottom, 10, 24,
              ui_translate(&app->language, "dialog.cheats_hint", "A toggle  Y disable all"),
              p.muted, 33);
    DrawList list = draw_list_begin(app, state->selected, state->scroll, 41, 18, 7, true);
    draw_list_paint(&list, &app->themes.active, bottom, state->selected, count, 6, 244, false);
    for (int row = 0; row < list.rows && row + list.first < count; row++) {
        int visible = row + list.first, y = draw_list_y(&list, visible);
        const CheatEntry *entry = &state->entries[indices[visible]];
        if (entry->folder || !draw_theme_sprite(&app->themes.active, bottom,
                                                entry->selected ? THEME_CHECK_ON : THEME_CHECK_OFF,
                                                14, y + 3, 14, 12))
            draw_text(
                bottom, 14, draw_list_text_y(&list, visible),
                entry->folder ? (entry->expanded ? "-" : "+") : (entry->selected ? "[x]" : "[ ]"),
                visible == state->selected ? themes_selection_text(&app->themes.active) : p.accent,
                3);
        bool selected = visible == state->selected;
        draw_text_scrolling(bottom, 40, draw_list_text_y(&list, visible), entry->name,
                            selected ? themes_selection_text(&app->themes.active) : p.text, 203,
                            app->frame_count - state->text_started_frame,
                            selected && !app->reduced_motion);
    }
    draw_clip_reset();
    draw_text_clipped(bottom, 10, 167,
                      state->record ? state->status
                                    : ui_translate(&app->language, "dialog.no_cheats",
                                                   "No matching cheats available"),
                      p.muted, 33);
    draw_text(bottom, 10, 180,
              ui_translate(&app->language, "dialog.save_back", "B / START save and back"),
              themes_footer_color(&app->themes.active, p.muted), 33);
}
