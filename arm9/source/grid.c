/* Shared directional navigation, index groups and grid touch geometry. */
#include "grid.h"
#include "app.h"
#include "browser.h"
#include "layout.h"
#include "navigation_motion.h"
#include "text.h"

void browser_direction(App *app, int horizontal, int vertical)
{
    if (!app->entry_count || (!horizontal && !vertical))
        return;
    if (app->browser_style == BROWSER_INDEX && horizontal) {
        browser_index_jump(app, horizontal);
        return;
    }
    if (app->browser_style == BROWSER_SHELF) {
        app_move(app, horizontal ? horizontal : vertical * 3);
        return;
    }
    if (!layout_is_grid(app)) {
        if (horizontal)
            app_page(app, horizontal);
        else if (vertical)
            app_move(app, vertical);
        return;
    }
    if (horizontal) {
        app_move(app, horizontal);
        return;
    }
    int selected = app->locations[app->category].selected;
    int columns = layout_grid_columns(app);
    int rows = (app->entry_count + columns - 1) / columns;
    int row = (selected / columns + vertical % rows + rows) % rows;
    int target = row * columns + selected % columns;
    if (target >= app->entry_count)
        target = app->entry_count - 1;
    if (target != selected)
        app_move(app, target - selected);
}
/* Denser presets have higher indices. Only Settings cycles through Theme. */
void grid_zoom_adjust(App *app, int direction, bool wrap)
{
    int zoom = app->grid_zoom;
    if (!direction)
        return;
    if (!wrap && zoom == GRID_ZOOM_THEME) {
        /* Compare the actual theme capacity so minus never shows fewer tiles. */
        int capacity = layout_visible_rows(app);
        zoom = direction > 0 ? GRID_ZOOM_3X2 : GRID_ZOOM_10X6;
        while (zoom >= GRID_ZOOM_3X2 && zoom < GRID_ZOOM_COUNT) {
            const GridPreset *preset = layout_grid_preset(zoom);
            int tiles = preset->rows * preset->columns;
            if (direction > 0 ? tiles > capacity : tiles < capacity)
                break;
            zoom += direction > 0 ? 1 : -1;
        }
        if (zoom < GRID_ZOOM_3X2)
            zoom = GRID_ZOOM_3X2;
    } else
        zoom += direction;
    if (wrap)
        zoom = (zoom + GRID_ZOOM_COUNT) % GRID_ZOOM_COUNT;
    if (zoom < (wrap ? GRID_ZOOM_THEME : GRID_ZOOM_3X2) || zoom >= GRID_ZOOM_COUNT ||
        zoom == (int)app->grid_zoom)
        return;
    app->grid_zoom = zoom;
    browser_ensure_visible(app);
    app->navigation_motion.ready = false;
    app_mark_preferences_dirty(app);
}

int grid_zoom_touch_direction(const App *app, int x, int y)
{
    int local = x - UI_GRID_ZOOM_LEFT;
    if (app->browser_style != BROWSER_GRID || app->rail_focus || app->panel != PANEL_NONE ||
        y < UI_GRID_ZOOM_TOP || y >= UI_GRID_ZOOM_BOTTOM || local < 0 ||
        local >= 2 * UI_GRID_ZOOM_BUTTON)
        return 0;
    bool denser = local < UI_GRID_ZOOM_BUTTON;
    if (app->grid_zoom == (denser ? GRID_ZOOM_10X6 : GRID_ZOOM_3X2))
        return 0;
    return denser ? 1 : -1;
}

int grid_touch_index(const App *app, int x, int y)
{
    if (app->browser_style == BROWSER_SHELF) {
        int top = layout_shelf_top(app);
        if (x < UI_BROWSER_LIST_LEFT || x >= UI_BROWSER_LIST_RIGHT || y < top ||
            y >= top + UI_SHELF_CARD_HEIGHT)
            return -1;
        for (int cell = layout_shelf_first_cell(app); cell < layout_shelf_end_cell(app); cell++) {
            int left = layout_shelf_card_x(app, cell);
            int index = app->locations[app->category].selected - 1 + cell;
            if (index >= 0 && index < app->entry_count && x >= left &&
                x < left + UI_SHELF_CARD_WIDTH)
                return index;
        }
        return -1;
    }
    int top = layout_list_top(app->category);
    x -= layout_grid_left(app);
    if (!layout_is_grid(app) || x < 0 || y < top || y >= layout_list_bottom(app))
        return -1;
    int width = layout_grid_cell_width(app), height = layout_row_height(app);
    int columns = layout_grid_columns(app), scroll = app->locations[app->category].scroll / columns;
    /* The last pixel of each rendered card cell is a separator. Match the
     * animated list offset so taps on these gaps do not move or open an item. */
    int local_y = navigation_motion_scroll(app, scroll) * height / 256 + y - top;
    if (x / width >= columns || x % width == width - 1 || local_y % height == height - 1)
        return -1;
    int index = local_y / height * columns + x / width;
    return index < app->entry_count ? index : -1;
}

static uint32_t entry_initial(const App *app, int index)
{
    const Entry *entry = &app->entries[index];
    /* Extension display never changes the first character. */
    const char *cursor =
        app->internal_titles && *entry->internal_title ? entry->internal_title : entry->name;
    uint32_t letter = text_next(&cursor);
    if (letter >= 'a' && letter <= 'z')
        letter -= 32;
    if ((letter >= 0xe0 && letter <= 0xf6) || (letter >= 0xf8 && letter <= 0xfe))
        letter -= 32;
    if (letter >= '0' && letter <= '9')
        return '#';
    return letter;
}

void browser_jump_initial(App *app, int direction)
{
    if (!direction || app->scan_directory || app->entry_count < 2)
        return;
    int selected = app->locations[app->category].selected;
    uint32_t initial = entry_initial(app, selected);
    int step = direction < 0 ? -1 : 1;
    for (int count = 1; count < app->entry_count; count++) {
        int target = (selected + step * count + app->entry_count) % app->entry_count;
        if (entry_initial(app, target) == initial)
            continue;
        if (step < 0) {
            uint32_t previous = entry_initial(app, target);
            while (target > 0 && entry_initial(app, target - 1) == previous)
                target--;
        }
        app_move(app, target - selected);
        return;
    }
}

/* Groups describe the published batch, independent of its current sort order.
 * Latin-1 accents join their base letter; other scripts share the Other group. */
int browser_index_group(const App *app, int index)
{
    if (index < 0 || index >= app->entry_count)
        return 0;
    ItemKind kind = app->entries[index].kind;
    if (kind == ITEM_DIRECTORY || kind == ITEM_CATEGORY || kind == ITEM_INSTALLED_LIBRARY)
        return 0;
    uint32_t c = entry_initial(app, index);
    if (c >= 0xc0 && c <= 0xc6)
        c = 'A';
    else if (c == 0xc7)
        c = 'C';
    else if (c >= 0xc8 && c <= 0xcb)
        c = 'E';
    else if (c >= 0xcc && c <= 0xcf)
        c = 'I';
    else if (c == 0xd1)
        c = 'N';
    else if ((c >= 0xd2 && c <= 0xd6) || c == 0xd8)
        c = 'O';
    else if (c >= 0xd9 && c <= 0xdc)
        c = 'U';
    else if (c == 0xdd || c == 0xff)
        c = 'Y';
    return c == '#' ? 1 : c >= 'A' && c <= 'Z' ? (int)(c - 'A') + 2 : 28;
}

void browser_index_rebuild(App *app)
{
    for (int group = 0; group < LIBRARY_INDEX_GROUPS; group++) {
        app->library_index_counts[group] = 0;
        app->library_index_first[group] = -1;
    }
    for (int i = 0; i < app->entry_count; i++) {
        int group = browser_index_group(app, i);
        if (!app->library_index_counts[group]++)
            app->library_index_first[group] = i;
    }
    app->library_index_dirty = false;
}

void browser_index_jump(App *app, int direction)
{
    if (!direction || !app->entry_count || app->scan_directory)
        return;
    if (app->library_index_dirty)
        browser_index_rebuild(app);
    int current = browser_index_group(app, app->locations[app->category].selected);
    for (int step = 1; step < LIBRARY_INDEX_GROUPS; step++) {
        int group = (current + (direction < 0 ? -step : step) + LIBRARY_INDEX_GROUPS) %
                    LIBRARY_INDEX_GROUPS;
        if (app->library_index_counts[group]) {
            app_move(app, app->library_index_first[group] - app->locations[app->category].selected);
            return;
        }
    }
}
