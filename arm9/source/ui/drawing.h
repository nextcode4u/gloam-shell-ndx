#ifndef FRONTEND_UI_DRAWING_H
#define FRONTEND_UI_DRAWING_H
#include "file_types.h"
#include "themes.h"
#include <stdbool.h>
#include <stdint.h>
/* Four-level coverage against the actual destination. Numerators stay below 95,
 * so multiplication replaces ARM9 software division without rounding changes. */
static inline uint16_t draw_blend_coverage(uint16_t foreground, uint16_t background, unsigned alpha)
{
    unsigned inverse = 3 - alpha;
    unsigned red = ((foreground & 31) * alpha + (background & 31) * inverse + 1) * 171 >> 9;
    unsigned green =
        (((foreground >> 5) & 31) * alpha + ((background >> 5) & 31) * inverse + 1) * 171 >> 9;
    unsigned blue =
        (((foreground >> 10) & 31) * alpha + ((background >> 10) & 31) * inverse + 1) * 171 >> 9;
    return (uint16_t)(0x8000 | red | (green << 5) | (blue << 10));
}
/* Scoped vertical viewport. Reset after a list before drawing other UI. */
extern int draw_clip_top, draw_clip_bottom;
void draw_clip_rows(int top, int bottom);
void draw_clip_reset(void);
typedef struct {
    int first, rows, top, height, offset, focus;
} DrawList;
DrawList draw_list_begin(const App *app, int selected, int scroll, int top, int height, int rows,
                         bool tracking);
void draw_list_paint(const DrawList *list, const ThemePackage *theme, uint16_t *pixels,
                     int selected, int count, int x, int width, bool opaque);
int draw_list_y(const DrawList *list, int index);
int draw_list_text_y(const DrawList *list, int index);
int draw_list_focus_y(const DrawList *list, const ThemePackage *theme, int selected);
uint16_t draw_rgb555(int r, int g, int b);
unsigned draw_text_width(const char *value);
void draw_heading(const ThemePackage *package, uint16_t *pixels, int x, int y, const char *value,
                  uint16_t color, int width);
void draw_heading_scrolling(const ThemePackage *package, uint16_t *pixels, int x, int y,
                            const char *value, uint16_t color, int width, unsigned elapsed_frames,
                            bool animate);
void draw_rectangle(uint16_t *pixels, int x, int y, int width, int height, uint16_t color);
void draw_text(uint16_t *pixels, int x, int y, const char *value, uint16_t color,
               int max_characters);
/* Legacy widths are 7-pixel layout units; glyph advances are measured in pixels. */
void draw_text_clipped(uint16_t *pixels, int x, int y, const char *value, uint16_t color,
                       int max_characters);
/* Pixel-clipped overflow: immediate, continuous tail-to-head looping. */
void draw_text_scrolling(uint16_t *pixels, int x, int y, const char *value, uint16_t color,
                         int width, unsigned elapsed_frames, bool animate);
/* Pixel-width paragraph clipped before the next UI region (exclusive bottom). */
void draw_text_block(uint16_t *pixels, int x, int y, const char *value, uint16_t color, int width,
                     int bottom);
void draw_text_wrapped(uint16_t *pixels, int x, int y, const char *value, uint16_t color,
                       int line_width, int max_lines);
void draw_placeholder_icon(uint16_t *pixels, int x, int y, int size, PlaceholderIcon icon,
                           uint16_t color);
/* Clip and scale a transparent 32x32 RGB555 icon with one coordinate map per draw. */
void draw_icon_bitmap(uint16_t *pixels, const uint16_t *image, int x, int y, int size);
/* Prepared cover pixels; optional transparent holes preserve the destination. */
void draw_artwork_scaled(uint16_t *pixels, const Artwork *art, int x, int y, int width, int height,
                         bool transparent);
bool draw_theme_icon_asset(const ThemePackage *package, uint16_t *pixels, int x, int y, int size,
                           int icon);
void draw_theme_icon(const ThemePackage *package, uint16_t *pixels, int x, int y, int size,
                     PlaceholderIcon icon, uint16_t color);
bool draw_theme_component(const ThemePackage *package, uint16_t *pixels, ThemeComponent component,
                          int x, int y, int width, int height);
typedef enum { KB_TEXT, KB_SHIFT, KB_ERASE, KB_SEARCH, KB_SPACE } KeyboardSymbol;
void draw_keyboard_key(uint16_t *pixels, ThemePalette p, int x, int y, int width, int height,
                       const char *label, KeyboardSymbol symbol, bool selected, bool lit);
void draw_theme_selection(const ThemePackage *package, uint16_t *pixels, int x, int y, int width,
                          int height);
void draw_theme_chrome(const ThemePackage *package, uint16_t *pixels, int header_height);
bool draw_theme_sprite(const ThemePackage *package, uint16_t *pixels, ThemeComponent component,
                       int x, int y, int width, int height);
void draw_theme_arrow(const ThemePackage *package, uint16_t *pixels, int x, int y,
                      ThemeComponent direction, uint16_t color);
void draw_theme_scrollbar(const ThemePackage *package, uint16_t *pixels, int x, int y, int height,
                          int thumb_y, int thumb_height);
void draw_theme_focus(const App *app, uint16_t *pixels, int x, int y, int width, int height,
                      unsigned elapsed);
void draw_theme_status(const App *app, uint16_t *pixels);
#endif
