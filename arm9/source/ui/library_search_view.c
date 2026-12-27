#include "drawing.h"
#include "library_search.h"
#include "text.h"
#include "themes.h"
#include <stdio.h>
#include <string.h>

static const char *empty_query(const LibrarySearch *s)
{
    return s->mode == SEARCH_DIRECTORY ? "(files in this directory)"
           : s->mode == SEARCH_TAB     ? "(files in this tab)"
                                       : "(all indexed files)";
}

static void search_keyboard(const LibrarySearch *s, ThemePalette p, uint16_t *bottom)
{
    draw_rectangle(bottom, 0, 22, 256, 148, p.bg);
    draw_rectangle(bottom, 4, 23, 248, 21, p.surface);
    draw_rectangle(bottom, 4, 43, 248, 1, p.accent);
    // Scroll by complete characters so the insertion point stays visible.
    const char *start = s->query;
    int width = draw_text_width(start);
    while (*start && width > 238)
        width -= font_advance(font_current(), text_next(&start));
    if (*start)
        draw_text_scrolling(bottom, 8, 26, start, p.text, 238, 0, false);
    else
        draw_text_scrolling(bottom, 14, 26, empty_query(s), p.muted, 230, 0, false);
    draw_rectangle(bottom, 8 + width, 25, 2, 16, p.accent);
    for (unsigned i = 0; i < SEARCH_KEYS; i++) {
        SearchKeyBox box = library_search_key_box(i);
        char letter[] = {library_search_key_letter(i), 0};
        KeyboardSymbol symbol = i == SEARCH_SPACE    ? KB_SPACE
                                : i == SEARCH_ERASE  ? KB_ERASE
                                : i == SEARCH_SUBMIT ? KB_SEARCH
                                                     : KB_TEXT;
        draw_keyboard_key(bottom, p, box.x, box.y, box.width, SEARCH_KEY_HEIGHT, letter, symbol,
                          s->cursor == i, i == SEARCH_SUBMIT);
    }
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
    draw_text(top, 10, 96,
              s->mode == SEARCH_ALL         ? "All configured libraries"
              : s->mode == SEARCH_DIRECTORY ? "Directory (this folder only)"
                                            : "This tab's library",
              p.accent, 33);
    draw_text_scrolling(top, 10, 113,
                        s->mode == SEARCH_ALL ? "Games, Apps, Media and custom folders" : s->scope,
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
    draw_text(bottom, 181, 8,
              s->mode == SEARCH_ALL         ? "[All]"
              : s->mode == SEARCH_DIRECTORY ? "[Dir]"
                                            : "[Tab]",
              themes_header_color(theme, p.accent), 9);
    if (s->editing) {
        search_keyboard(s, p, bottom);
    } else {
        draw_text_scrolling(bottom, 10, 29, *s->query ? s->query : empty_query(s), p.accent, 236,
                            s->idle, !app->reduced_motion);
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
