#include "ui_strings.h"
/* Preview uses the candidate snapshot; no asset reads or preference writes. */
#include "drawing.h"
#include "themes.h"

void themes_render(const App *app, uint16_t *top, uint16_t *bottom)
{
    const ThemeState *state = &app->themes;
    const ThemePackage *package = state->ready ? &state->candidate : &state->active;
    ThemePalette palette = package->palette;
    unsigned elapsed = app->frame_count - state->text_started_frame;
    themes_background_draw(package, 0, top);
    draw_theme_chrome(package, top, 22);
    themes_background_draw(package, 1, bottom);
    draw_theme_chrome(package, bottom, 22);
    draw_heading(package, top, 10, 8,
                 ui_translate(&app->language, "dialog.theme_preview", "THEME PREVIEW"),
                 themes_header_color(package, palette.accent), 210);
    if (package->top_layout == 3) {
        themes_background_scene_draw(package, top);
        draw_theme_component(package, top, THEME_CARD, 14, 44, 48, 48);
        draw_theme_icon(package, top, 18, 48, 40, PLACEHOLDER_FOLDER, palette.accent);
        draw_rectangle(top, 6, 119, 244, 32, palette.bg);
        draw_text_scrolling(top, 10, 121, package->name, palette.text, 231, elapsed,
                            !app->reduced_motion);
        draw_text(top, 10, 137, "Aa Bb Cc 0123 !? / .", palette.muted, 32);
    } else {
        draw_rectangle(top, 6, 28, 244, 20, palette.bg);
        draw_rectangle(top, 6, 89, 244, 54, palette.bg);
        draw_text_scrolling(top, 10, 32, package->name, palette.text, 231, elapsed,
                            !app->reduced_motion);
        draw_theme_selection(package, top, 10, 56, 236, 22);
        draw_theme_icon(package, top, 15, 59, 16, PLACEHOLDER_FOLDER, palette.accent);
        draw_text(top, 37, 61, "Nintendo DS / Sample", themes_selection_text(package), 27);
        draw_text(top, 10, 93, "ABCDEFGHIJKLMNOPQRSTUVWXYZ", palette.text, 32);
        draw_text(top, 10, 111, "abcdefghijklmnopqrstuvwxyz", palette.muted, 32);
        draw_text(top, 10, 129, "0123456789 !? / . ( )", palette.text, 32);
    }
    if (!draw_theme_component(package, top, THEME_TAB_SELECTED, 10, 153, 82, 22))
        draw_rectangle(top, 10, 153, 82, 22, palette.accent);
    draw_text(top, 21, 158, ui_translate(&app->language, "dialog.selected", "Selected"),
              themes_tab_text(package), 11);
    draw_rectangle(top, 101, 153, 149, 22, palette.bg);
    draw_text(top, 105, 158,
              package->external_font
                  ? ui_translate(&app->language, "dialog.theme_font", "Theme font")
                  : ui_translate(&app->language, "dialog.builtin_font", "Built-in font"),
              palette.muted, 20);
    draw_heading(package, bottom, 10, 7,
                 ui_translate(&app->language, "dialog.choose_theme", "Choose theme"),
                 themes_header_color(package, palette.text), 210);
    /* Supporting copy must not depend on the artwork or reading-surface opacity. */
    draw_rectangle(bottom, 6, 23, 244, 16, palette.bg);
    draw_text(
        bottom, 10, 26,
        ui_translate(&app->language, "dialog.theme_select_hint", "Up/down select; X previews"),
        palette.muted, 33);
    DrawList list = draw_list_begin(app, state->selected, state->scroll, THEME_LIST_TOP,
                                    THEME_ROW_HEIGHT, THEME_VISIBLE_ROWS, true);
    draw_list_paint(&list, package, bottom, state->selected, state->count, 6, 244, true);
    for (int row = 0; row < list.rows; row++) {
        int index = list.first + row;
        if (index >= state->count)
            break;
        bool selected = index == state->selected;
        draw_text_scrolling(bottom, 14, draw_list_text_y(&list, index),
                            index ? state->ids[index]
                                  : ui_translate(&app->language, "dialog.builtin", "Built-in"),
                            selected ? themes_selection_text(package) : palette.text, 227, elapsed,
                            selected && !app->reduced_motion);
    }
    draw_clip_reset();
    draw_rectangle(bottom, 6, 160, 244, 16, palette.bg);
    draw_text_scrolling(bottom, 10, 162, state->status, palette.text, 231, elapsed,
                        !app->reduced_motion);
    bool plain_footer = package->minimal_chrome || !themes_component(package, THEME_FOOTER);
    if (plain_footer)
        draw_rectangle(bottom, 4, 176, 248, 16, palette.bg);
    draw_text_clipped(
        bottom, 10, 180,
        ui_translate(&app->language, "dialog.theme_controls", "X Preview  A Apply  B Back"),
        plain_footer ? palette.text : themes_footer_color(package, palette.text), 33);
}
