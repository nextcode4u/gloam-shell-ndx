/* Preserve corners; theme surfaces can stretch or repeat their material center. */
#include "drawing.h"
#include "theme_motion.h"
#include "themes.h"

static unsigned source_position(int position, int length, unsigned border, bool tiled)
{
    unsigned edge = border;
    if (edge > (unsigned)length / 2)
        edge = (unsigned)length / 2;
    if (edge && position < (int)edge)
        return edge == 1 ? 0 : (unsigned)position * (border - 1) / (edge - 1);
    if (edge && position >= length - (int)edge)
        return edge == 1
                   ? 31
                   : 32 - border + (unsigned)(position - length + edge) * (border - 1) / (edge - 1);
    unsigned middle = 32 - 2 * border;
    if (tiled)
        return border + (unsigned)(position - edge) % middle;
    return border + (unsigned)(position - edge) * middle / (length - 2 * edge);
}
// Material texels are two screen-aligned palette indexes per byte.
static inline void material_span(uint16_t *pixels, unsigned pos, unsigned end,
                                 const uint8_t *material, const uint16_t *material_colors,
                                 unsigned alpha)
{
    if (alpha == 3) {
        if (pos & 1) {
            pixels[pos] = material_colors[material[pos / 2] >> 4];
            pos++;
        }
        while (pos + 1 < end) {
            unsigned pair = material[pos / 2];
            pixels[pos] = material_colors[pair & 15];
            pixels[pos + 1] = material_colors[pair >> 4];
            pos += 2;
        }
        if (pos < end)
            pixels[pos] = material_colors[material[pos / 2] & 15];
    } else {
        for (; pos < end; pos++) {
            unsigned shade = (material[pos / 2] >> ((pos % 2) * 4)) & 15;
            pixels[pos] = draw_blend_coverage(material_colors[shade], pixels[pos], alpha);
        }
    }
}

bool draw_theme_component(const ThemePackage *package, uint16_t *pixels, ThemeComponent component,
                          int x, int y, int width, int height)
{
    const uint16_t *image = themes_component(package, component);
    const uint8_t *coverage = themes_component_alpha(package, component);
    if (!image || width <= 0 || height <= 0 || width > 512 || height > 384 ||
        package->component_border > 12 || x < -512 || x > 512 || y < -384 || y > 384)
        return false;
    const uint16_t *material_colors;
    const uint8_t *material = themes_component_material(package, component, &material_colors);
    int left = x < 0 ? -x : 0, top = y < draw_clip_top ? draw_clip_top - y : 0;
    int right = x + width > 256 ? 256 - x : width;
    int bottom = y + height > draw_clip_bottom ? draw_clip_bottom - y : height;
    if (left >= right || top >= bottom)
        return true;
    /* Small control glyphs and narrow scroll tracks retain their usual scaling. */
    bool tiled = package->component_tiled && component <= THEME_ARTWORK_FRAME;
    if (!tiled && right - left >= 80) {
        /* Stretched panels repeat the same source pixel across long runs.
         * Decode its color and coverage once. A material still uses absolute
         * screen coordinates, even for clipped runs starting on odd pixels. */
        unsigned border = package->component_border;
        unsigned middle = 32 - 2 * border;
        unsigned span = width - 2 * border;
        unsigned ends[32];
        // Invert floor(x * middle / span) to find the first output column
        // belonging to the next texel. Clip endpoints in component coordinates.
        unsigned first = source_position(left, width, border, false);
        unsigned last = source_position(right - 1, width, border, false);
        for (unsigned i = first; i < last; i++)
            ends[i] = i < border         ? i + 1
                      : i >= 32 - border ? width - 31 + i
                                         : border + ((i + 1 - border) * span + middle - 1) / middle;
        ends[last] = right;
        for (int row = top; row < bottom; row++) {
            unsigned source = source_position(row, height, package->component_border, false) * 32;
            int base = (y + row) * 256 + x;
            unsigned pos = base + left;
            for (unsigned col = first; col <= last; col++) {
                unsigned index = source + col;
                uint16_t color = image[index];
                unsigned end = base + ends[col];
                if (color & 0x8000) {
                    unsigned alpha = coverage ? (coverage[index / 4] >> ((index % 4) * 2)) & 3 : 3;
                    if (material && color == material_colors[8]) {
                        material_span(pixels, pos, end, material, material_colors, alpha);
                    } else if (alpha == 3) {
                        for (; pos < end; pos++)
                            pixels[pos] = color;
                    } else {
                        for (; pos < end; pos++)
                            pixels[pos] = draw_blend_coverage(color, pixels[pos], alpha);
                    }
                }
                pos = end;
            }
        }
        return true;
    }
    /* Source columns are 0..31, including when the destination is wider than
     * the screen. Store only visible columns and keep this hot stack small. */
    uint8_t columns[256];
    for (int column = left; column < right; column++)
        columns[x + column] = source_position(column, width, package->component_border, tiled);
    for (int row = top; row < bottom; row++) {
        unsigned source = source_position(row, height, package->component_border, tiled) * 32;
        for (int column = left; column < right; column++) {
            unsigned index = source + columns[x + column];
            uint16_t color = image[index];
            if (color & 0x8000) {
                unsigned screen_index = (y + row) * 256 + x + column;
                uint16_t *destination = &pixels[screen_index];
                /* Only the plain fill changes. Trim, symbols, alpha and holes
                 * retain their authored pixels. The field never wraps/repeats. */
                if (material && color == material_colors[8]) {
                    unsigned shade = (material[screen_index / 2] >> ((screen_index % 2) * 4)) & 15;
                    color = material_colors[shade];
                }
                unsigned alpha = coverage ? (coverage[index / 4] >> ((index % 4) * 2)) & 3 : 3;
                *destination = alpha == 3 ? color : draw_blend_coverage(color, *destination, alpha);
            }
        }
    }
    return true;
}
void draw_theme_selection(const ThemePackage *package, uint16_t *pixels, int x, int y, int width,
                          int height)
{
    if (draw_theme_component(package, pixels, THEME_ROW_SELECTED, x, y, width, height))
        return;
    draw_rectangle(pixels, x, y, width, height, package->palette.surface);
    draw_rectangle(pixels, x, y, 2, height, package->palette.accent);
}
void draw_theme_chrome(const ThemePackage *package, uint16_t *pixels, int header_height)
{
    if (package->minimal_chrome)
        return;
    draw_theme_component(package, pixels, THEME_HEADER, 4, 2, 248, header_height);
    draw_theme_component(package, pixels, THEME_FOOTER, 4, 176, 248, 16);
}

/* Controls scale as whole sprites; narrow tracks use slices instead. */
bool draw_theme_sprite(const ThemePackage *package, uint16_t *pixels, ThemeComponent component,
                       int x, int y, int width, int height)
{
    const uint16_t *image = themes_component(package, component);
    const uint8_t *coverage = themes_component_alpha(package, component);
    if (!image || width < 1 || height < 1 || width > 256 || height > 192 || x < -256 || x > 256 ||
        y < -192 || y > 192)
        return false;
    int left = x < 0 ? -x : 0, top = y < draw_clip_top ? draw_clip_top - y : 0;
    int right = width < 256 - x ? width : 256 - x;
    int bottom = height < draw_clip_bottom - y ? height : draw_clip_bottom - y;
    if (left >= right || top >= bottom)
        return true;
    /* Status, tab and toggle sprites redraw throughout motion. Reuse their
     * horizontal samples instead of dividing once for every output pixel. */
    uint8_t columns[256];
    for (int xx = left; xx < right; xx++)
        columns[xx] = xx * 32 / width;
    for (int yy = top; yy < bottom; yy++) {
        unsigned row = (yy * 32 / height) * 32;
        for (int xx = left; xx < right; xx++) {
            unsigned index = row + columns[xx];
            uint16_t color = image[index];
            if (color & 0x8000) {
                uint16_t *destination = &pixels[(y + yy) * 256 + x + xx];
                unsigned alpha = coverage ? (coverage[index / 4] >> ((index % 4) * 2)) & 3 : 3;
                *destination = alpha == 3 ? color : draw_blend_coverage(color, *destination, alpha);
            }
        }
    }
    return true;
}
void draw_theme_arrow(const ThemePackage *package, uint16_t *pixels, int x, int y,
                      ThemeComponent direction, uint16_t color)
{
    if (direction < THEME_ARROW_LEFT || direction > THEME_ARROW_DOWN)
        return;
    if (draw_theme_sprite(package, pixels, direction, x, y, 8, 10))
        return;
    static const char *glyphs[] = {"<", ">", "^", "v"};
    draw_text(pixels, x, y, glyphs[direction - THEME_ARROW_LEFT], color, 1);
}
void draw_theme_scrollbar(const ThemePackage *package, uint16_t *pixels, int x, int y, int height,
                          int thumb_y, int thumb_height)
{
    if (!draw_theme_component(package, pixels, THEME_SCROLL_TRACK, x, y, 2, height))
        draw_rectangle(pixels, x, y, 2, height, package->palette.line);
    if (!draw_theme_component(package, pixels, THEME_SCROLL_THUMB, x, thumb_y, 2, thumb_height))
        draw_rectangle(pixels, x, thumb_y, 2, thumb_height, package->palette.accent);
}
void draw_theme_focus(const App *app, uint16_t *pixels, int x, int y, int width, int height,
                      unsigned elapsed)
{
    if (!app->themes.active.focus_feedback || app->reduced_motion || elapsed >= 12 || width < 8 ||
        height < 8)
        return;
    unsigned alpha = elapsed < 4 ? 2 : 1;
    /* One short gleam on the margin, without moving a border across adjacent text. */
    for (int yy = y + 3; yy < y + height - 3; yy++)
        if (yy >= draw_clip_top && yy < draw_clip_bottom && x + 2 >= 0 && x + 2 < 256)
            pixels[yy * 256 + x + 2] = draw_blend_coverage(app->themes.active.palette.accent,
                                                           pixels[yy * 256 + x + 2], alpha);
}
void draw_theme_status(const App *app, uint16_t *pixels)
{
    const ThemePackage *package = &app->themes.active;
    ThemeComponent battery = themes_battery_component(app->battery_level, app->battery_charging);
    if (!draw_theme_sprite(package, pixels, battery, 154, 4, 16, 16)) {
        uint16_t color = battery == THEME_BATTERY_EMPTY || battery == THEME_BATTERY_LOW
                             ? package->palette.accent
                             : package->palette.muted;
        draw_rectangle(pixels, 154, 7, 14, 9, color);
        draw_rectangle(pixels, 156, 9, 10, 5, package->palette.bg);
        draw_rectangle(pixels, 168, 10, 2, 3, color);
        if (battery == THEME_BATTERY_UNKNOWN)
            draw_text(pixels, 158, 6, "?", themes_header_color(package, color), 1);
        else if (app->battery_charging)
            draw_text(pixels, 158, 6, "+", themes_header_color(package, color), 1);
        else if (app->battery_level > 0)
            draw_rectangle(pixels, 156, 9, (app->battery_level * 10 + 14) / 15, 5, color);
    }
    /* Replace the idle wireless slot with the update notice, preserving header bounds. */
    if (app->updates.available) {
        if (!draw_theme_sprite(package, pixels, THEME_UPDATE_AVAILABLE, 176, 4, 16, 16)) {
            uint16_t ink = package->palette.accent;
            draw_rectangle(pixels, 182, 8, 3, 9, ink);
            for (int row = 0; row < 5; row++)
                draw_rectangle(pixels, 183 - row, 6 + row, 1 + row * 2, 1, ink);
            draw_rectangle(pixels, 178, 18, 11, 1, ink);
        }
        return;
    }
    if (app->updates.connected) {
        draw_text(pixels, 176, 6, "W", themes_header_color(package, package->palette.accent), 1);
        return;
    }
    if (!draw_theme_sprite(package, pixels, THEME_WIRELESS_IDLE, 176, 4, 16, 16)) {
        draw_text(pixels, 176, 6, "W", themes_header_color(package, package->palette.muted), 1);
        draw_rectangle(pixels, 184, 14, 6, 1, package->palette.muted);
    }
}

void draw_theme_ambient(const App *app, uint16_t *pixels)
{
    const uint8_t *coverage;
    const uint16_t *frame = themes_motion_frame(app, &coverage);
    if (!frame)
        return;
    /* This reserved header mark never crosses titles, covers, tabs or status icons. */
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            unsigned index = y * 64 + x * 2;
            unsigned alpha = (coverage[index / 4] >> ((index % 4) * 2)) & 3;
            if (!alpha)
                continue;
            uint16_t *pixel = &pixels[(y + 4) * 256 + x + 136];
            *pixel = alpha == 3 ? frame[index] : draw_blend_coverage(frame[index], *pixel, alpha);
        }
}
