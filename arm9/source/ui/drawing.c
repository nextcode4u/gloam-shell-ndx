/* Small, clipped RGB555 drawing primitives; no filesystem or hardware access. */
#include "drawing.h"
#include "font_pack.h"
#include "navigation_motion.h"
#include "text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int draw_clip_top = 0, draw_clip_bottom = 192;
void draw_clip_rows(int top, int bottom)
{
    draw_clip_top = top < 0 ? 0 : top > 192 ? 192 : top;
    draw_clip_bottom = bottom < draw_clip_top ? draw_clip_top : bottom > 192 ? 192 : bottom;
}
void draw_clip_reset(void)
{
    draw_clip_rows(0, 192);
}
DrawList draw_list_begin(const App *app, int selected, int scroll, int top, int height, int rows,
                         bool tracking)
{
    int position = tracking ? navigation_motion_scroll(app, scroll) : scroll * 256;
    DrawList list = {.first = position / 256,
                     .rows = rows + (position % 256 != 0),
                     .top = top,
                     .height = height,
                     .offset = position * height / 256,
                     .focus = tracking ? navigation_motion_focus(app, selected) : selected * 256};
    draw_clip_rows(top, top + height * rows);
    return list;
}
void draw_list_paint(const DrawList *list, const ThemePackage *theme, uint16_t *pixels,
                     int selected, int count, int x, int width, bool opaque)
{
    for (int row = 0; row < list->rows && list->first + row < count; row++) {
        int index = list->first + row, y = draw_list_y(list, index);
        if (opaque)
            draw_rectangle(pixels, x, y, width, list->height, theme->palette.bg);
        if (index != selected)
            draw_theme_component(theme, pixels, THEME_ROW, x, y, width, list->height);
    }
    if (count > 0) {
        int y = draw_list_focus_y(list, theme, selected);
        draw_theme_selection(theme, pixels, x, y, width, list->height);
    }
}
int draw_list_y(const DrawList *list, int index)
{
    return list->top + index * list->height - list->offset;
}
int draw_list_text_y(const DrawList *list, int index)
{
    int inset = (list->height - (int)font_height(font_current()) + 1) / 2;
    return draw_list_y(list, index) + (inset > 0 ? inset : 0);
}
int draw_list_focus_y(const DrawList *list, const ThemePackage *theme, int selected)
{
    /* Ornamental frames stay with their label instead of crossing adjacent text. */
    int focus = themes_component(theme, THEME_ROW_SELECTED) ? selected * 256 : list->focus;
    return list->top + focus * list->height / 256 - list->offset;
}

uint16_t draw_rgb555(int r, int g, int b)
{
    return (uint16_t)(0x8000 | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
}

void draw_artwork_scaled(uint16_t *pixels, const Artwork *art, int x, int y, int width, int height,
                         bool transparent)
{
    if (!art || !art->ready || art->width < 1 || art->width > 96 || art->height < 1 ||
        art->height > 104 || width < 1 || width > 256 || height < 1 || height > 192 || x < -256 ||
        x > 256 || y < -192 || y > 192)
        return;
    int left = x < 0 ? -x : 0, top = y < draw_clip_top ? draw_clip_top - y : 0;
    int right = width < 256 - x ? width : 256 - x;
    int bottom = height < draw_clip_bottom - y ? height : draw_clip_bottom - y;
    if (left >= right || top >= bottom)
        return;
    /* Most selected covers already match the prepared 96x104 footprint. */
    if (!transparent && width == art->width && height == art->height) {
        for (int row = top; row < bottom; row++)
            memcpy(pixels + (y + row) * 256 + x + left, art->pixels + row * art->width + left,
                   (size_t)(right - left) * sizeof *pixels);
        return;
    }
    uint8_t columns[256];
    for (int column = left; column < right; column++)
        columns[column] = column * art->width / width;
    for (int row = top; row < bottom; row++) {
        const uint16_t *source = art->pixels + (row * art->height / height) * art->width;
        uint16_t *destination = pixels + (y + row) * 256 + x + left;
        for (int column = left; column < right; column++) {
            uint16_t color = source[columns[column]];
            if (!transparent || (color & 0x8000))
                destination[column - left] = color;
        }
    }
}

void draw_rectangle(uint16_t *pixels, int x, int y, int width, int height, uint16_t color)
{
    if (x < 0) {
        width += x;
        x = 0;
    }
    if (y < draw_clip_top) {
        height += y - draw_clip_top;
        y = draw_clip_top;
    }
    if (x + width > 256)
        width = 256 - x;
    if (y + height > draw_clip_bottom)
        height = draw_clip_bottom - y;
    if (width <= 0 || height <= 0)
        return;
    uint16_t *first = pixels + y * 256 + x;
    for (int column = 0; column < width; column++)
        first[column] = color;
    /* Reuse the completed row through the CPU library's optimized copy.
     * Clipping guarantees distinct, non-overlapping rows, including odd x. */
    for (int row = 1; row < height; row++)
        memcpy(first + row * 256, first, (size_t)width * sizeof *first);
}

unsigned draw_text_width(const char *value)
{
    return font_measure(font_current(), value);
}

static void glyph(uint16_t *pixels, const FontPack *font, int x, int y, unsigned character,
                  int advance, uint16_t color, int left, int right)
{
    int first = x < left ? left - x : 0;
    int end = x + advance > right ? right - x : advance;
    if (first >= end)
        return;
    int start = y < draw_clip_top ? draw_clip_top - y : 0;
    int stop = (int)font_height(font);
    if (y + stop > draw_clip_bottom)
        stop = draw_clip_bottom - y;
    // The active face already contains these rows. Script/fallback faces
    // keep their own baseline and coverage rules in font_glyph_row.
    const uint32_t *rows =
        font && character >= 32 && character <= 126 ? font->rows[character - 32] : NULL;
    for (int row = start; row < stop; row++) {
        uint32_t bits = rows ? rows[row] : font_glyph_row(font, character, row);
        bits >>= first * 2;
        int screen_y = y + row;
        for (int column = first; bits && column < end; column++, bits >>= 2) {
            int screen_x = x + column;
            unsigned coverage = bits & 3;
            if (!coverage)
                continue;
            uint16_t *destination = &pixels[screen_y * 256 + screen_x];
            *destination =
                coverage == 3 ? color : draw_blend_coverage(color, *destination, coverage);
        }
    }
}

static void text_fit(uint16_t *pixels, const FontPack *font, int x, int y, const char *value,
                     uint16_t color, int width, bool ellipsis)
{
    if (!value || width <= 0 || x >= 256 || x + width <= 0)
        return;
    if (width > 256 - x)
        width = 256 - x;
    int left = x < 0 ? 0 : x, right = x + width;
    unsigned dots = font_advance(font, '.') * 2;
    bool shortened = ellipsis && font_measure(font, value) > (unsigned)width && width > (int)dots;
    int limit = width - (shortened ? (int)dots : 0), used = 0;
    while (*value) {
        unsigned character = text_next(&value), advance = font_advance(font, character);
        if (used + (int)advance > limit)
            break;
        glyph(pixels, font, x + used, y, character, advance, color, left, right);
        used += advance;
    }
    if (shortened) {
        glyph(pixels, font, x + used, y, '.', dots / 2, color, left, right);
        glyph(pixels, font, x + used + dots / 2, y, '.', dots / 2, color, left, right);
    }
}

static void text_scrolling(uint16_t *pixels, const FontPack *font, int x, int y, const char *value,
                           uint16_t color, int width, unsigned elapsed_frames, bool animate)
{
    if (!value || width <= 0 || x >= 256 || x + width <= 0)
        return;
    unsigned text_width = font_measure(font, value);
    if (!animate || text_width <= (unsigned)width) {
        text_fit(pixels, font, x, y, value, color, width, true);
        return;
    }
    unsigned gap = 3 * font_advance(font, ' ');
    unsigned offset = (elapsed_frames / 3) % (text_width + gap);
    int left = x < 0 ? 0 : x, right = x + width > 256 ? 256 : x + width;
    int origin = x - (int)offset;
    const char *cursor = value;
    /* Pixel distances, including the loop gap, use the very same advances as drawing. */
    while (origin < right) {
        if (!*cursor) {
            origin += gap;
            cursor = value;
            continue;
        }
        unsigned character = text_next(&cursor), advance = font_advance(font, character);
        if (origin + (int)advance > left)
            glyph(pixels, font, origin, y, character, advance, color, left, right);
        origin += advance;
    }
}

void draw_text(uint16_t *pixels, int x, int y, const char *value, uint16_t color,
               int max_characters)
{
    if (max_characters > 120)
        max_characters = 120;
    text_fit(pixels, font_current(), x, y, value, color, max_characters * FONT_WIDTH, false);
}
void draw_text_clipped(uint16_t *pixels, int x, int y, const char *value, uint16_t color,
                       int max_characters)
{
    if (max_characters > 120)
        max_characters = 120;
    text_fit(pixels, font_current(), x, y, value, color, max_characters * FONT_WIDTH, true);
}
void draw_text_scrolling(uint16_t *pixels, int x, int y, const char *value, uint16_t color,
                         int width, unsigned elapsed_frames, bool animate)
{
    text_scrolling(pixels, font_current(), x, y, value, color, width, elapsed_frames, animate);
}

void draw_heading_scrolling(const ThemePackage *package, uint16_t *pixels, int x, int y,
                            const char *value, uint16_t color, int width, unsigned elapsed_frames,
                            bool animate)
{
    const FontPack *font = package->custom_heading ? &package->heading_font : &package->font;
    /* Headings occupy at most two extra pixels above/below the existing 12px line. */
    y -= ((int)font_height(font) - FONT_HEIGHT) / 2;
    text_scrolling(pixels, font, x, y, value, color, width, elapsed_frames, animate);
}
void draw_heading(const ThemePackage *package, uint16_t *pixels, int x, int y, const char *value,
                  uint16_t color, int width)
{
    draw_heading_scrolling(package, pixels, x, y, value, color, width, 0, false);
}

static int paragraph_step(void)
{
    int height = (int)font_height(font_current());
    return height > FONT_HEIGHT ? height : FONT_HEIGHT;
}

void draw_text_block(uint16_t *pixels, int x, int y, const char *value, uint16_t color, int width,
                     int bottom)
{
    if (width > 256 - x)
        width = 256 - x;
    if (bottom > draw_clip_bottom)
        bottom = draw_clip_bottom;
    if (width <= 0 || !value)
        return;
    const FontPack *font = font_current();
    int height = (int)font_height(font), step = paragraph_step();
    const char *cursor = value;
    int left = x < 0 ? 0 : x, right = x + width;
    for (; *cursor && y + height <= bottom; y += step) {
        const char *end = cursor, *word_break = NULL;
        unsigned used = 0;
        while (*end && *end != '\n') {
            const char *next = end;
            unsigned advance = font_advance(font, text_next(&next));
            if (used + advance > (unsigned)width)
                break;
            if (*end == ' ')
                word_break = end;
            used += advance;
            end = next;
        }
        if (*end && *end != '\n' && word_break && word_break > cursor)
            end = word_break;
        if (end == cursor && *end != '\n')
            text_next(&end); /* Even a narrower-than-one-glyph column must advance. */
        const char *next_line = end;
        if (*next_line == '\n')
            next_line++;
        while (*next_line == ' ')
            next_line++;
        bool truncated = y + step + height > bottom && *next_line;
        int dots = (int)font_advance(font, '.') * 2;
        int limit = truncated && dots <= width ? right - dots : right;
        int pen = x;
        while (cursor < end) {
            unsigned character = text_next(&cursor);
            int advance = (int)font_advance(font, character);
            if (pen + advance > limit)
                break;
            glyph(pixels, font, pen, y, character, advance, color, left, right);
            pen += advance;
        }
        if (truncated && dots <= width) {
            glyph(pixels, font, pen, y, '.', dots / 2, color, left, right);
            glyph(pixels, font, pen + dots / 2, y, '.', dots / 2, color, left, right);
        }
        cursor = next_line;
    }
}

void draw_text_wrapped(uint16_t *pixels, int x, int y, const char *value, uint16_t color,
                       int line_width, int max_lines)
{
    int width = line_width > 120 ? 120 * FONT_WIDTH : line_width * FONT_WIDTH;
    if (width > 246 - x)
        width = 246 - x;
    draw_text_block(pixels, x, y, value, color, width, y + max_lines * paragraph_step());
}

static void key_symbol(uint16_t *pixels, int x, int y, bool shift, uint16_t color)
{
    if (shift) {
        for (int i = 0; i < 7; i++)
            draw_rectangle(pixels, x - i, y - 6 + i, 1 + 2 * i, 1, color);
        draw_rectangle(pixels, x - 3, y + 1, 7, 5, color);
    } else {
        for (int i = -5; i <= 5; i++) {
            int left = x - 8 + abs(i);
            draw_rectangle(pixels, left, y + i, abs(i) == 5 ? x + 8 - left : 1, 1, color);
        }
        draw_rectangle(pixels, x + 7, y - 5, 1, 11, color);
        for (int i = -2; i <= 2; i++) {
            draw_rectangle(pixels, x + 2 + i, y + i, 1, 1, color);
            draw_rectangle(pixels, x + 2 - i, y + i, 1, 1, color);
        }
    }
}

void draw_keyboard_key(uint16_t *pixels, ThemePalette p, int x, int y, int width, int height,
                       const char *label, KeyboardSymbol symbol, bool selected, bool lit)
{
    uint16_t ink = selected ? p.ink : lit ? p.accent : p.text;
    draw_rectangle(pixels, x, y, width, height, selected ? p.accent : p.line);
    if (!selected)
        draw_rectangle(pixels, x + 1, y + 1, width - 2, height - 3, p.surface);
    x += width / 2;
    y += height / 2;
    if (symbol == KB_SHIFT || symbol == KB_ERASE) {
        key_symbol(pixels, x, y, symbol == KB_SHIFT, ink);
        if (symbol == KB_SHIFT && lit)
            draw_rectangle(pixels, x - 7, y + 7, 15, 2, ink);
    } else if (symbol == KB_SEARCH) {
        static const uint16_t lens[] = {0x0f80, 0x3060, 0x4020, 0x8010, 0x8010, 0x8010,
                                        0x8010, 0x8010, 0x4020, 0x3060, 0x0fc0, 0x0060,
                                        0x0030, 0x0018, 0x000c, 0};
        for (int row = 0; row < 16; row++)
            for (int col = 0; col < 16; col++)
                if (lens[row] & (0x8000u >> col))
                    draw_rectangle(pixels, x + col - 7, y + row - 7, 1, 1, ink);
    } else if (symbol == KB_SPACE) {
        draw_rectangle(pixels, x - 9, y, 2, 5, ink);
        draw_rectangle(pixels, x + 7, y, 2, 5, ink);
        draw_rectangle(pixels, x - 9, y + 4, 18, 2, ink);
    } else {
        int w = draw_text_width(label);
        if (w > width - 4)
            w = width - 4;
        draw_text_scrolling(pixels, x - w / 2, y - (int)font_height(font_current()) / 2, label, ink,
                            w, 0, false);
    }
}
