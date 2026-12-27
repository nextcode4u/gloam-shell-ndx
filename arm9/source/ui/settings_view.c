/* One paged settings view shared by START, touch and the dashboard shortcut. */
#include "drawing.h"
#include "settings.h"
#include "themes.h"
#include "ui_strings.h"
#include <stdio.h>
#include <string.h>

void settings_render(const App *app, uint16_t *top, uint16_t *bottom)
{
    ThemePalette palette = themes_palette(app);
    const SettingsState *state = &app->settings;
    unsigned elapsed = app->frame_count - state->text_started_frame;
    const SettingsOption *option = settings_option(app, state->section, state->selected);
    if (!option)
        option = settings_option(app, 0, 0);
    themes_background_draw(&app->themes.active, 0, top);
    draw_theme_chrome(&app->themes.active, top, 22);
    themes_background_draw(&app->themes.active, 1, bottom);
    draw_theme_chrome(&app->themes.active, bottom, 22);
    if (!draw_theme_component(&app->themes.active, top, THEME_PANEL, 6, 27, 244, 148))
        draw_rectangle(top, 6, 27, 244, 148, palette.bg);
    draw_theme_component(&app->themes.active, bottom, THEME_ARTWORK_FRAME, 4, SETTINGS_LIST_TOP - 2,
                         248, SETTINGS_VISIBLE_ROWS * SETTINGS_ROW_HEIGHT + 4);
    draw_heading(
        &app->themes.active, top, 10, 8,
        app->simple_settings_lock
            ? ui_translate(&app->language, "dialog.settings_locked", "SIMPLE SETTINGS - LOCKED")
        : settings_is_simple(app)
            ? ui_translate(&app->language, "dialog.settings_simple", "SIMPLE SETTINGS")
            : ui_translate(&app->language, "dialog.settings_advanced", "ADVANCED SETTINGS"),
        themes_header_color(&app->themes.active, palette.accent), 231);
    draw_rectangle(top, 10, 23, 236, 1, palette.line);
    draw_text_scrolling(top, 14, 32, settings_option_text(app, option, false), palette.text, 228,
                        elapsed, !app->reduced_motion);
    char value[96];
    settings_detail_value(app, option, value, sizeof value);
    draw_text_block(top, 14, 51, value, palette.accent, 228, 77);
    draw_text_block(top, 14, 80, settings_option_text(app, option, true), palette.text, 228, 157);
    draw_text_scrolling(
        top, 14, 160,
        app->recovery_mode          ? ui_translate(&app->language, "dialog.recovery_appearance",
                                                   "Recovery: appearance is session-only")
        : state->status[0]          ? state->status
        : app->preferences_error[0] ? app->preferences_error
        : app->preferences_dirty
            ? ui_translate(&app->language, "dialog.pending_save", "Changes waiting to save")
            : ui_translate(&app->language, "dialog.saved", "Preferences saved"),
        palette.muted, 228, elapsed, !app->reduced_motion);
    draw_text(top, 10, 179,
              ui_translate(&app->language, "dialog.settings_close", "L/R pages  B / START close"),
              themes_footer_color(&app->themes.active, palette.muted), 33);
    draw_heading(&app->themes.active, bottom, 10, 7, settings_section_name(app, state->section),
                 themes_header_color(&app->themes.active, palette.text), 182);
    char page[24];
    snprintf(page, sizeof page, "%d/%d", state->section + 1, settings_section_count(app));
    draw_text(bottom, 222, 7, page, themes_header_color(&app->themes.active, palette.accent), 4);
    draw_text(bottom, 10, 24, ui_translate(&app->language, "dialog.previous_page", "< L previous"),
              palette.muted, 14);
    draw_text(bottom, 178, 24, ui_translate(&app->language, "dialog.next_page", "R next >"),
              palette.muted, 10);
    draw_rectangle(bottom, 10, 36, 236, 1, palette.line);
    int count = settings_option_count(app, state->section);
    DrawList list = draw_list_begin(app, state->selected, state->scroll, SETTINGS_LIST_TOP,
                                    SETTINGS_ROW_HEIGHT, SETTINGS_VISIBLE_ROWS, true);
    draw_list_paint(&list, &app->themes.active, bottom, state->selected, count, 8, 240, false);
    draw_theme_focus(app, bottom, 8, draw_list_focus_y(&list, &app->themes.active, state->selected),
                     240, SETTINGS_ROW_HEIGHT, elapsed);
    for (int row = 0; row < list.rows; row++) {
        int index = list.first + row;
        if (index >= count)
            break;
        int y = draw_list_y(&list, index);
        bool selected = index == state->selected;
        const SettingsOption *item = settings_option(app, state->section, index);
        draw_text_scrolling(bottom, 14, draw_list_text_y(&list, index),
                            settings_option_text(app, item, false),
                            selected ? themes_selection_text(&app->themes.active) : palette.muted,
                            126, elapsed, selected && !app->reduced_motion);
        settings_value(app, item, value, sizeof value);
        const char *on = ui_translate(&app->language, "value.on", "On");
        const char *off = ui_translate(&app->language, "value.off", "Off");
        bool toggle = !strcmp(value, on) || !strcmp(value, off);
        if (toggle)
            draw_theme_sprite(&app->themes.active, bottom,
                              !strcmp(value, on) ? THEME_TOGGLE_ON : THEME_TOGGLE_OFF, 220, y + 3,
                              18, 12);
        draw_text_scrolling(bottom, 148, draw_list_text_y(&list, index), value,
                            selected           ? themes_selection_text(&app->themes.active)
                            : item->adjustable ? palette.accent
                                               : palette.muted,
                            toggle ? 68 : 91, elapsed, selected && !app->reduced_motion);
    }
    draw_clip_reset();
    draw_rectangle(bottom, 10, 176, 236, 1, palette.line);
    draw_text(bottom, 10, 179,
              option->adjustable ? ui_translate(&app->language, "dialog.settings_adjust",
                                                "< > change  A next  B close")
                                 : ui_translate(&app->language, "dialog.settings_select",
                                                "A select  B close  L/R pages"),
              themes_footer_color(&app->themes.active, palette.muted), 34);
}
