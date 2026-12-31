#include "browser.h"
#include "drawing.h"
#include "game_options.h"
#include "inspection.h"
#include "paths.h"
#include "themes.h"
#include <stdio.h>

static void field(const App *app, uint16_t *screen, int y, const char *label, const char *value)
{
    ThemePalette p = themes_palette(app);
    draw_text(screen, 10, y, label, p.muted, 33);
    draw_text_scrolling(screen, 10, y + 15, *value ? value : "-", p.text, 236,
                        app->frame_count - app->panel_text_started_frame, !app->reduced_motion);
}
void inspection_render(const App *app, uint16_t *top, uint16_t *bottom)
{
    const LaunchExplanation *details = app->inspection;
    ThemePalette p = themes_palette(app);
    const ThemePackage *theme = &app->themes.active;
    themes_background_draw(theme, 0, top);
    themes_background_draw(theme, 1, bottom);
    draw_theme_chrome(theme, top, 22);
    draw_theme_chrome(theme, bottom, 22);
    draw_theme_component(theme, top, THEME_PANEL, 5, 27, 246, 140);
    draw_theme_component(theme, bottom, THEME_PANEL, 5, 27, 246, 140);
    draw_heading(theme, top, 10, 7,
                 ui_translate(&app->language, "dialog.why_handler", "Why this handler?"),
                 themes_header_color(theme, p.text), 234);
    const Entry *entry = app_selected(app);
    draw_text_scrolling(top, 10, 31, entry ? entry->name : "", p.accent, 236,
                        app->frame_count - app->panel_text_started_frame, !app->reduced_motion);
    draw_text_wrapped(top, 10, 53, details->reason, p.text, 33, 3);
    field(app, top, 98, "Matching rule", details->rule);
    field(app, top, 135, "Application", details->application);
    draw_heading(theme, bottom, 10, 7, "Launch and saves", themes_header_color(theme, p.text), 234);
    field(app, bottom, 31, "Backend", details->backend);
    field(app, bottom, 66, "Save / public save", details->save);
    field(app, bottom, 101, "Private save", details->private_save);
    field(app, bottom, 137, "Preflight", details->status);
    draw_text(bottom, 10, 176, "Left/right: path  B: back", themes_footer_color(theme, p.muted),
              33);
}

static void launch_value(const App *app, uint16_t *pixels, int y, const char *label,
                         const char *value)
{
    ThemePalette p = themes_palette(app);
    draw_text_scrolling(pixels, 10, y, label, p.muted, 102, 0, false);
    draw_text_scrolling(pixels, 115, y, value, p.text, 132,
                        app->frame_count - app->panel_text_started_frame, !app->reduced_motion);
}

void inspection_summary_render(const App *app, uint16_t *top, uint16_t *bottom)
{
    const LaunchExplanation *details = app->inspection;
    ThemePalette p = themes_palette(app);
    const ThemePackage *theme = &app->themes.active;
    for (int screen = 0; screen < 2; screen++) {
        uint16_t *pixels = screen ? bottom : top;
        themes_background_draw(theme, screen, pixels);
        draw_theme_chrome(theme, pixels, 22);
        if (!draw_theme_component(theme, pixels, THEME_PANEL, 5, 25, 246, 147))
            draw_rectangle(pixels, 5, 25, 246, 147, p.surface);
    }
    draw_heading(theme, top, 10, 7,
                 ui_translate(&app->language, "dialog.launch_summary", "Launch settings"),
                 themes_header_color(theme, p.text), 234);
    const Entry *entry = app_selected(app);
    draw_text_scrolling(top, 10, 30, entry ? entry->name : "", p.accent, 234,
                        app->frame_count - app->panel_text_started_frame, !app->reduced_motion);
    field(app, top, 52, details->dsiware ? "nds-bootstrap / DSiWare" : "nds-bootstrap / retail",
          details->version);
    field(app, top, 87, "Save / public save", details->save);
    if (details->ds_fallback)
        field(app, top, 123, "DS mode fallback", "DSi data missing or invalid");
    else if (details->ntr) {
        char state[48];
        if (details->options.values[GAME_WPA] != 1)
            path_copy(state, "Off", sizeof state);
        else if (details->options.values[GAME_MODE] != 2)
            path_copy(state, "Off - requires Forced DSi", sizeof state);
        else
            snprintf(state, sizeof state, "Requested / ARM7 %04X", details->wifi_crc);
        field(app, top, 123, "WPA Wi-Fi (NTR)", state);
    } else if (details->dsiware)
        field(app, top, 123, "Private save", details->private_save);
    else
        field(app, top, 123, "WPA Wi-Fi (NTR)", "Not a standard DS title");
    draw_heading(theme, bottom, 10, 7, "Requested settings", themes_header_color(theme, p.text),
                 234);
    const int rows[] = {GAME_MODE, GAME_CPU,    GAME_DMA,       GAME_ASYNC,
                        GAME_SLOT, GAME_REGION, GAME_SOUND_FREQ};
    for (unsigned i = 0; i < sizeof rows / sizeof *rows; i++) {
        char value[48], tagged[64];
        int option = rows[i];
        game_option_value(&details->options, option, value);
        const char *origin = details->ds_fallback && option == GAME_MODE ? "Auto"
                             : details->dsiware && (option == GAME_MODE || option == GAME_CPU)
                                 ? "required"
                             : details->title_overrides & (1u << option) ? "title"
                                                                         : "default";
        snprintf(tagged, sizeof tagged, "%s (%s)", value, origin);
        const char *label = option == GAME_SOUND_FREQ ? "Sound rate" : game_option_label(option);
        launch_value(app, bottom, 31 + 17 * i, label, tagged);
    }
    launch_value(app, bottom, 150, "Cheats", details->cheat_summary);
    launch_value(app, top, 155, "Logging",
                 details->logging == BOOTSTRAP_LOG_ON    ? "On"
                 : details->logging == BOOTSTRAP_LOG_OFF ? "Off"
                                                         : "Keep INI");
    draw_text(bottom, 10, 179, "Y: manual       B: back", themes_footer_color(theme, p.muted), 33);
}
