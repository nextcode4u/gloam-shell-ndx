#include "dashboard.h"
#include "drawing.h"
#include "themes.h"
#include "ui_strings.h"
#include <stdio.h>

void dashboard_render(const App *app, uint16_t *top, uint16_t *bottom)
{
    ThemePalette p = themes_palette(app);
    themes_background_draw(&app->themes.active, 0, top);
    draw_theme_chrome(&app->themes.active, top, 22);
    themes_background_draw(&app->themes.active, 1, bottom);
    draw_theme_chrome(&app->themes.active, bottom, 22);
    draw_heading(&app->themes.active, top, 10, 8,
                 ui_translate(&app->language, "dialog.dashboard", "PERSONAL DASHBOARD"),
                 themes_header_color(&app->themes.active, p.accent), 224);
    draw_text_wrapped(top, 10, 37,
                      "Choose which sections appear on Home and their order. Press START to "
                      "open frontend settings.",
                      p.text, 33, 5);
    draw_text_wrapped(top, 10, 108,
                      "Recent entries record launch requests, not confirmed gameplay or playtime. "
                      "Hiding Recent stops recording new requests.",
                      p.muted, 33, 6);
    draw_heading(&app->themes.active, bottom, 10, 7,
                 ui_translate(&app->language, "dialog.home_sections", "Home sections"),
                 themes_header_color(&app->themes.active, p.text), 224);
    draw_text(bottom, 10, 24,
              ui_translate(&app->language, "dialog.reorder_hint", "< > reorder  A show/hide"),
              p.muted, 33);
    const char *names[] = {
        ui_translate(&app->language, "dialog.browse_links", "Browse links"),
        ui_translate(&app->language, "dialog.folder_tabs", "Folder tabs"),
        ui_translate(&app->language, "dialog.pinned_items", "Pinned items"),
        ui_translate(&app->language, "dialog.recent_requests", "Recent requests")};
    DrawList list = draw_list_begin(app, app->dashboard.selected, 0, 41, 18, 4, true);
    draw_list_paint(&list, &app->themes.active, bottom, app->dashboard.selected, 4, 6, 244, false);
    for (int row = 0; row < 4; row++) {
        DashboardSection section = app->dashboard.config.order[row];
        uint16_t ink = themes_selection_text(&app->themes.active);
        bool selected = row == app->dashboard.selected;
        draw_text(bottom, 14, draw_list_text_y(&list, row), names[section], selected ? ink : p.text,
                  21);
        char count[8] = "All";
        if (app->dashboard.config.limit[section])
            snprintf(count, sizeof count, "%u", app->dashboard.config.limit[section]);
        draw_text(bottom, 180, draw_list_text_y(&list, row), count, selected ? ink : p.muted, 3);
        draw_text(bottom, 222, draw_list_text_y(&list, row),
                  app->dashboard.config.enabled[section] ? "On" : "Off", selected ? ink : p.accent,
                  3);
    }
    draw_clip_reset();
    draw_text(bottom, 10, 116,
              ui_translate(&app->language, "dialog.visible_count", "L/R: visible item count"),
              p.muted, 33);
    draw_text_wrapped(bottom, 10, 135, app->dashboard.status, p.muted, 33, 3);
    draw_text(bottom, 10, 177,
              ui_translate(&app->language, "dialog.clear_recent_hint", "B back  Y clear recent"),
              themes_footer_color(&app->themes.active, p.muted), 33);
}
