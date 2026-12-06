#include "drawing.h"
#include "library_search.h"
#include "themes.h"
#include <stdio.h>
#include <string.h>

enum KeySymbol { KEY_LETTER, KEY_SPACE, KEY_BACKSPACE, KEY_SEARCH };
static void key_symbol(uint16_t *screen, int x, int y, enum KeySymbol symbol, uint16_t color)
{
    static const uint16_t glyphs[3][16] = {
        /* Space bar, backspace with an X, and a magnifying glass. */
        {0, 0, 0, 0, 0, 0, 0, 0x4002, 0x4002, 0x7ffe, 0x7ffe, 0, 0, 0, 0, 0},
        {0, 0, 0x1ffe, 0x3002, 0x6002, 0xc222, 0x8142, 0x8082, 0x8142, 0xc222, 0x6002, 0x3002,
         0x1ffe, 0, 0, 0},
        {0, 0x0f80, 0x3060, 0x4020, 0x8010, 0x8010, 0x8010, 0x4020, 0x3060, 0x0fc0, 0x0060, 0x0030,
         0x0018, 0x000c, 0, 0},
    };
    for (int row = 0; row < 16; row++)
        for (int column = 0; column < 16; column++)
            if (glyphs[symbol - KEY_SPACE][row] & (0x8000u >> column))
                draw_rectangle(screen, x + column, y + row, 1, 1, color);
}
static void button(const App *app, uint16_t *screen, int x, int y, int width, const char *label,
                   enum KeySymbol symbol, bool selected)
{
    const ThemePackage *theme = &app->themes.active;
    ThemePalette p = themes_palette(app);
    if (selected)
        draw_theme_selection(theme, screen, x, y, width, SEARCH_KEY_HEIGHT);
    else if (!draw_theme_component(theme, screen, THEME_ROW, x, y, width, SEARCH_KEY_HEIGHT))
        draw_rectangle(screen, x, y, width, SEARCH_KEY_HEIGHT, p.surface);
    uint16_t ink = selected ? themes_selection_text(theme) : p.text;
    if (symbol != KEY_LETTER)
        key_symbol(screen, x + (width - 16) / 2, y + 2, symbol, ink);
    else
        draw_text_scrolling(screen, x + 4, y + 4, label, ink, width - 8, app->search->idle,
                            selected && !app->reduced_motion);
}
void library_search_render(const App *app, uint16_t *top, uint16_t *bottom)
{
    const LibrarySearch *s = app->search;
    const ThemePackage *theme = &app->themes.active;
    ThemePalette p = themes_palette(app);
    themes_background_draw(theme, 0, top);
    themes_background_draw(theme, 1, bottom);
    draw_theme_chrome(theme, top, 22);
    draw_theme_chrome(theme, bottom, 22);
    draw_theme_component(theme, top, THEME_PANEL, 5, 26, 246, 142);
    draw_theme_component(theme, bottom, THEME_PANEL, 5, 25, 246, 143);
    draw_heading(theme, top, 10, 7,
                 ui_translate(&app->language, "dialog.search_library", "Search library"),
                 themes_header_color(theme, p.text), 232);
    draw_text(top, 10, 31, s->built, p.muted, 33);
    draw_text_block(top, 10, 51, s->status, p.text, 231, 93);
    draw_text(top, 10, 96, s->all ? "All configured libraries" : "This tab's library", p.accent,
              33);
    draw_text_scrolling(top, 10, 113, s->all ? "Games, Apps, Media and custom folders" : s->scope,
                        p.muted, 236, s->idle, !app->reduced_motion);
    if (s->selected < s->count) {
        const char *path = s->results[s->selected], *name = strrchr(path, '/');
        draw_text_scrolling(top, 10, 137, name ? name + 1 : path, p.text, 236, s->idle,
                            !app->reduced_motion);
        draw_text_scrolling(top, 10, 154, path, p.muted, 236, s->idle, !app->reduced_motion);
    }
    char info[64];
    snprintf(info, sizeof info, "Page %u  %u shown%s", s->page + 1, s->count,
             s->pending ? " / searching"
             : s->more  ? " / more"
                        : "");
    draw_text(top, 10, 176, info, themes_footer_color(theme, p.muted), 33);
    draw_heading(theme, bottom, 10, 7, s->editing ? "Search words" : "Results",
                 themes_header_color(theme, p.text), 164);
    draw_text(bottom, 181, 8, s->all ? "[All]" : "[Tab]", themes_header_color(theme, p.accent), 9);
    draw_text_scrolling(bottom, 10, 29, *s->query ? s->query : "(all indexed files)", p.accent, 236,
                        s->idle, !app->reduced_motion);
    if (s->editing) {
        for (unsigned i = 0; i < 43; i++) {
            SearchKeyBox key = library_search_key_box(i);
            char letter[2] = {library_search_key_letter(i), 0};
            enum KeySymbol symbol = i < 40 ? KEY_LETTER : (enum KeySymbol)(KEY_SPACE + i - 40);
            button(app, bottom, key.x, key.y, key.width, letter, symbol, s->cursor == i);
        }
    } else {
        DrawList list =
            draw_list_begin(app, s->selected, s->scroll, 48, 18, 6, app->panel == PANEL_NONE);
        draw_list_paint(&list, theme, bottom, s->selected, s->count, 8, 240, false);
        for (int row = 0; row < list.rows && row + list.first < (int)s->count; row++) {
            unsigned index = row + list.first;
            bool selected = index == s->selected;
            const char *path = s->results[index], *name = strrchr(path, '/');
            draw_text_scrolling(bottom, 12, draw_list_text_y(&list, index), name ? name + 1 : path,
                                selected ? themes_selection_text(theme) : p.text, 232, s->idle,
                                selected && !app->reduced_motion);
        }
        draw_clip_reset();
        if (!s->pending && s->page)
            draw_text_scrolling(
                bottom, 12, 157,
                ui_translate(&app->language, "dialog.previous_page", "< L previous"), p.muted, 112,
                s->idle, !app->reduced_motion);
        if (!s->pending && s->more) {
            const char *next = ui_translate(&app->language, "dialog.next_page", "R next >");
            int width = (int)draw_text_width(next);
            if (width > 112)
                width = 112;
            draw_text_scrolling(bottom, 244 - width, 157, next, p.muted, width, s->idle,
                                !app->reduced_motion);
        }
    }
    const char *hint =
        s->editing
            ? ui_translate(&app->language, "dialog.search_edit_hint", "B back  X search  Y erase")
            : ui_translate(&app->language, "dialog.search_hint", "B back  X edit  SELECT scope");
    draw_text_scrolling(bottom, 10, 176, hint, themes_footer_color(theme, p.muted), 236, s->idle,
                        !app->reduced_motion);
}
