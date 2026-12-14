#ifndef FRONTEND_LAYOUT_H
#define FRONTEND_LAYOUT_H
#include "font_pack.h"
#include "themes.h"
#include "types.h"

/* Shared by rendering, scrolling and touch input so their row bounds agree. */
#define UI_PANEL_VISIBLE_ROWS 7
#define UI_PANEL_ROW_HEIGHT 15
#define UI_PANEL_LIST_LEFT 10
#define UI_PANEL_LIST_WIDTH 236
#define UI_BROWSER_LIST_LEFT 6
#define UI_BROWSER_LIST_RIGHT 250
#define UI_LIST_BOTTOM 169
#define UI_GRID_ZOOM_LEFT 127
#define UI_GRID_ZOOM_BUTTON 26
#define UI_GRID_ZOOM_TOP 2
#define UI_GRID_ZOOM_BOTTOM 20
#define UI_BROWSE_IDLE_FRAMES 12
#define UI_ARTWORK_IDLE_FRAMES 2
#define UI_ICON_IDLE_FRAMES 1
#define UI_CACHE_WRITE_IDLE_FRAMES 45

static inline bool layout_has_path(int category)
{
    return category != CATEGORY_HOME && category != CATEGORY_SYSTEM;
}

static inline int layout_list_top(int category)
{
    return layout_has_path(category) ? 41 : 25;
}

#define UI_SHELF_CARD_HEIGHT 84
#define UI_SHELF_CARD_WIDTH 62
#define UI_SHELF_CARD_PITCH 80
static inline int layout_shelf_card_x(const App *app, int cell)
{
    return 17 + cell * UI_SHELF_CARD_PITCH + app->shelf_offset_fixed / 256;
}
/* Keep the outgoing jacket on screen until it has actually left the viewport. */
static inline int layout_shelf_first_cell(const App *app)
{
    return app->shelf_offset_fixed > 0 ? -1 : 0;
}
static inline int layout_shelf_end_cell(const App *app)
{
    return app->shelf_offset_fixed < 0 ? 4 : 3;
}
static inline int layout_shelf_icon_size(const App *app)
{
    return app->icon_size == ICON_LARGE ? 48 : app->icon_size == ICON_MEDIUM ? 40 : 32;
}

static inline int layout_shelf_top(const App *app)
{
    (void)app;
    return 56; /* Reserve the same heading/path space on every tab. */
}

static inline bool layout_is_grid(const App *app)
{
    return app->browser_style == BROWSER_GRID || app->browser_style == BROWSER_SHELF;
}

typedef struct {
    int columns, rows, icon_size;
    bool labels;
    const char *name;
} GridPreset;

static inline const GridPreset *layout_grid_preset(GridZoom zoom)
{
    static const GridPreset presets[] = {
        [GRID_ZOOM_THEME] = {0, 0, 0, false, "Theme"},
        [GRID_ZOOM_3X2] = {3, 2, 32, true, "3 x 2"},
        [GRID_ZOOM_4X3] = {4, 3, 28, true, "4 x 3"},
        [GRID_ZOOM_6X4] = {6, 4, 22, true, "6 x 4"},
        [GRID_ZOOM_8X5] = {8, 5, 20, false, "8 x 5"},
        [GRID_ZOOM_10X6] = {10, 6, 16, false, "10 x 6"},
    };
    return &presets[(unsigned)zoom < GRID_ZOOM_COUNT ? zoom : GRID_ZOOM_THEME];
}

static inline const GridPreset *layout_active_grid_preset(const App *app)
{
    return layout_grid_preset(app->browser_style == BROWSER_GRID ? app->grid_zoom
                                                                 : GRID_ZOOM_THEME);
}

/* Small theme icons sit beside longer names; large icons retain square tiles. */
static inline int layout_grid_columns(const App *app)
{
    if (app->browser_style == BROWSER_SHELF)
        return 3;
    const GridPreset *preset = layout_active_grid_preset(app);
    if (preset->columns)
        return preset->columns;
    unsigned columns = app->themes.active.large_grid_columns;
    return app->icon_size == ICON_LARGE && columns >= 2 && columns <= 4 ? (int)columns
           : app->icon_size == ICON_LARGE                               ? 4
           : app->icon_size == ICON_MEDIUM                              ? 3
                                                                        : 2;
}
static inline int layout_grid_cell_width(const App *app)
{
    return (UI_BROWSER_LIST_RIGHT - UI_BROWSER_LIST_LEFT) / layout_grid_columns(app);
}

static inline int layout_grid_left(const App *app)
{
    int width = layout_grid_cell_width(app) * layout_grid_columns(app);
    return (UI_BROWSER_LIST_LEFT + UI_BROWSER_LIST_RIGHT - width) / 2;
}

static inline bool layout_has_icons(const App *app)
{
    return app->browser_style != BROWSER_LIST;
}
static inline int layout_icon_size(const App *app)
{
    return app->icon_size == ICON_LARGE ? 32 : app->icon_size == ICON_MEDIUM ? 24 : 16;
}
static inline int layout_text_line_height(void)
{
    unsigned height = font_height(font_current());
    return height < 12 ? 13 : (int)height + 1;
}

static inline int layout_text_height(const App *app)
{
    int height = (int)font_height(font_current());
    if (app->browser_style == BROWSER_EXTENDED) {
        height += layout_text_line_height();
        return height < 26 ? 26 : height;
    }
    return height < 12 ? 12 : height;
}

static inline int layout_grid_bezel(const App *app)
{
    return themes_component(&app->themes.active, THEME_ICON_FRAME) ? 2 : 0;
}

static inline int layout_grid_font_height(const App *app)
{
    return (int)font_height(&app->themes.active.font);
}

static inline int layout_grid_row_height(const App *app, int available, int padding)
{
    int size = layout_icon_size(app), bezel = layout_grid_bezel(app);
    int font = layout_grid_font_height(app);
    bool stacked = app->icon_size != ICON_SMALL;
    int preferred = (stacked ? size + 20 : 20) + padding;
    int minimum = size + 2 * bezel + 2;
    if (app->show_icon_labels) {
        if (stacked) {
            /* Large tiles may trim an icon to 26px to fit a complete third
             * row, still larger than the 24px Medium icon. Keep the caption
             * and its bezel clearance at the theme's actual font height. */
            minimum = (app->icon_size == ICON_LARGE ? 26 : size) + 2 * bezel + font + 2;
            int floor = app->icon_size == ICON_LARGE ? 46 : 40;
            if (minimum < floor)
                minimum = floor;
        } else if (minimum < font + 2) {
            minimum = font + 2;
        }
    }
    if (preferred < minimum)
        preferred = minimum;
    int rows = available / preferred;
    if (stacked) {
        int compact_rows = available / minimum;
        int limit = app->show_icon_labels ? 3 : 4;
        if (compact_rows > limit)
            compact_rows = limit;
        if (rows < compact_rows)
            rows = compact_rows;
    }
    return rows > 0 ? available / rows : minimum;
}

static inline int layout_row_height(const App *app)
{
    if (app->browser_style == BROWSER_SHELF)
        return UI_LIST_BOTTOM - layout_list_top(app->category);
    unsigned padding = app->themes.active.row_padding;
    if (padding > 12)
        padding = 0;
    int available = UI_LIST_BOTTOM - layout_list_top(app->category);
    if (layout_is_grid(app)) {
        const GridPreset *preset = layout_active_grid_preset(app);
        return preset->rows ? available / preset->rows
                            : layout_grid_row_height(app, available, (int)padding);
    }

    int text = layout_text_height(app);
    int content = text;
    int minimum = text + 2; /* Keep glyphs clear of the row's top/bottom stroke. */
    if (layout_has_icons(app)) {
        int icon = layout_icon_size(app);
        if (content < icon)
            content = icon;
        /* The icon bezel extends two pixels beyond the image on each side. */
        int framed = themes_component(&app->themes.active, THEME_ICON_FRAME) ? 4 : 2;
        if (minimum < icon + framed)
            minimum = icon + framed;
    } else if (minimum < 16)
        minimum = 16;
    if (minimum < content + (int)padding)
        minimum = content + (int)padding;

    /* Home/System have no path line. Fit complete rows to each tab's actual
     * viewport, then share spare pixels between them instead of leaving a
     * large empty strip above the footer. */
    int rows = available / minimum;
    return rows > 0 ? available / rows : minimum;
}
static inline bool layout_grid_labels(const App *app)
{
    const GridPreset *preset = layout_active_grid_preset(app);
    if (!preset->rows)
        return app->show_icon_labels;
    int icon_space =
        layout_row_height(app) - layout_grid_font_height(app) - 2 * layout_grid_bezel(app) - 2;
    return app->show_icon_labels && preset->labels && icon_space >= 16;
}

static inline int layout_visible_rows(const App *app)
{
    int rows = layout_active_grid_preset(app)->rows;
    if (!rows)
        rows = (UI_LIST_BOTTOM - layout_list_top(app->category)) / layout_row_height(app);
    return layout_is_grid(app) ? rows * layout_grid_columns(app) : rows;
}
static inline int layout_list_bottom(const App *app)
{
    int rows = layout_visible_rows(app) / (layout_is_grid(app) ? layout_grid_columns(app) : 1);
    return layout_list_top(app->category) + rows * layout_row_height(app);
}
enum { UI_PANEL_ENTRY_FRAMES = 5 };

static inline bool layout_panel_entering(const App *app)
{
    return app->panel != PANEL_NONE && !app->reduced_motion &&
           (unsigned)app->panel_age < UI_PANEL_ENTRY_FRAMES;
}

static inline bool layout_panel_quiet_frame(const App *app)
{
    /* Reduced motion also gets one paint before any optional work. */
    return app->panel != PANEL_NONE && (app->panel_age == 0 || layout_panel_entering(app));
}

static inline int layout_panel_top(const App *app)
{
    /* The first presented frame (age 1) shows the full, shallow offset. */
    static const int slide[UI_PANEL_ENTRY_FRAMES] = {10, 10, 6, 3, 1};
    int base = app->panel == PANEL_QUICK || app->panel == PANEL_ACTIONS ? 30 : 45;
    return base + (layout_panel_entering(app) ? slide[app->panel_age] : 0);
}
static inline int layout_panel_list_top(const App *app)
{
    return layout_panel_top(app) + 27;
}
#endif
