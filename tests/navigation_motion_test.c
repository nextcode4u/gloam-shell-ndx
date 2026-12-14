#include "../arm9/source/ui/drawing.h"
#include "app.h"
#include "cheats.h"
#include "font_pack.h"
#include "frame_pacing.h"
#include "game_options.h"
#include "grid.h"
#include "layout.h"
#include "library_search.h"
#include "navigation_motion.h"
#include "picker.h"
#include "renderer.h"
#include "settings.h"
#include "themes.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static App app, baseline, snapshot;
static CheatState cheats;
static LibrarySearch search;
static Entry choices[24];
static struct {
    unsigned before;
    uint16_t pixels[256 * 192];
    unsigned after;
} top, bottom;
static uint16_t stationary[256 * 192], image[32 * 32];

static void rendered(void)
{
    snapshot = app;
    top.before = top.after = bottom.before = bottom.after = 0x12345678;
    render_app(&app, top.pixels, bottom.pixels, "12:00");
    assert(!memcmp(&snapshot, &app, sizeof app));
    assert(top.before == 0x12345678 && top.after == 0x12345678);
    assert(bottom.before == 0x12345678 && bottom.after == 0x12345678);
    assert(draw_clip_top == 0 && draw_clip_bottom == 192);
}
static void primitive_clipping(void)
{
    memset(bottom.pixels, 0, sizeof bottom.pixels);
    for (unsigned i = 0; i < 32 * 32; i++)
        image[i] = 0xffff;
    draw_clip_rows(50, 60);
    draw_rectangle(bottom.pixels, 0, 45, 256, 30, 0xffff);
    draw_icon_bitmap(bottom.pixels, image, 20, 40, 32);
    draw_text(bottom.pixels, 60, 46, "Clipped glyphs", 0xffff, 20);
    for (int y = 0; y < 192; y++)
        for (int x = 0; x < 256; x++)
            assert(bottom.pixels[y * 256 + x] == (y >= 50 && y < 60 ? 0xffff : 0));
    draw_clip_rows(70, 60); /* Empty/inverted viewport must remain empty. */
    draw_rectangle(bottom.pixels, 0, 0, 256, 192, 0x8888);
    assert(bottom.pixels[70 * 256] == 0);
    draw_clip_reset();
    draw_rectangle(bottom.pixels, 0, 0, 1, 1, 0x8888);
    assert(bottom.pixels[0] == 0x8888);
}
static void artwork_scaling(void)
{
    static Artwork art;
    const int sources[][2] = {{1, 1}, {32, 32}, {96, 104}, {96, 1}, {1, 104}, {73, 89}};
    for (unsigned i = 0; i < sizeof art.pixels / sizeof *art.pixels; i++)
        art.pixels[i] = (i % 7 ? 0x8000 : 0) | ((i * 97) & 0x7fff);
    art.ready = true;
    bottom.before = bottom.after = 0x12345678;
    for (unsigned source = 0; source < sizeof sources / sizeof *sources; source++) {
        art.width = sources[source][0];
        art.height = sources[source][1];
        const int bounds[][4] = {{-7, 5, art.width, art.height},
                                 {21, 13, 56, 76},
                                 {-43, -52, 108, 104},
                                 {249, 184, 19, 31},
                                 {0, 0, 256, 192},
                                 {-256, 0, 256, 192},
                                 {0, 0, 1, 1}};
        for (unsigned b = 0; b < sizeof bounds / sizeof *bounds; b++)
            for (int transparent = 0; transparent < 2; transparent++)
                for (int clip = 0; clip < 2; clip++) {
                    int x = bounds[b][0], y = bounds[b][1];
                    int width = bounds[b][2], height = bounds[b][3];
                    int top = clip ? 23 : 0, end = clip ? 157 : 192;
                    for (unsigned i = 0; i < 256 * 192; i++)
                        bottom.pixels[i] = stationary[i] = 0x8000 | ((i * 31) & 0x7fff);
                    draw_clip_rows(top, end);
                    draw_artwork_scaled(bottom.pixels, &art, x, y, width, height, transparent);
                    /* Reference preserves nearest-neighbor sampling and the
                     * caller's existing opaque/transparent copy semantics. */
                    for (int row = top; row < end; row++)
                        for (int column = 0; column < 256; column++) {
                            if (row < y || row >= y + height || column < x || column >= x + width)
                                continue;
                            uint16_t color =
                                art.pixels[((row - y) * art.height / height) * art.width +
                                           (column - x) * art.width / width];
                            if (!transparent || (color & 0x8000))
                                stationary[row * 256 + column] = color;
                        }
                    assert(!memcmp(bottom.pixels, stationary, sizeof stationary));
                    assert(bottom.before == 0x12345678 && bottom.after == 0x12345678);
                    draw_clip_reset();
                }
    }
    art.width = 97;
    draw_artwork_scaled(bottom.pixels, &art, 0, 0, 256, 192, false);
    assert(!memcmp(bottom.pixels, stationary, sizeof stationary));
    art.width = 73;
    art.ready = false;
    draw_artwork_scaled(bottom.pixels, &art, 0, 0, 256, 192, false);
    assert(!memcmp(bottom.pixels, stationary, sizeof stationary));
}
/* Verify every list uses a bounded viewport and does not repaint its chrome
 * when its first/last rows are only partly visible. */
static void scrolling(int *selected, int *scroll, int list_top, int height, int rows)
{
    *selected = 6;
    *scroll = 0;
    navigation_motion_tick(&app);
    *selected = 7;
    *scroll = 1;
    navigation_motion_tick_elapsed(&app, 7);
    int position = navigation_motion_scroll(&app, 1);
    assert(navigation_motion_active(&app));
    /* Releasing the D-pad while artwork decodes must still present motion. */
    assert(frame_pacing_draw_due(100, 100, true, navigation_motion_active(&app)));
    assert(position == 160);
    assert(navigation_motion_index(&app, 1, list_top, height, list_top) == 0);
    assert(navigation_motion_index(&app, 1, list_top, height, list_top + height) == 1);
    rendered();
    memcpy(stationary, bottom.pixels, sizeof stationary);
    app.reduced_motion = true;
    assert(!navigation_motion_active(&app));
    rendered();
    for (int y = 0; y < 192; y++)
        if (y < list_top || y >= list_top + height * rows)
            assert(!memcmp(stationary + y * 256, bottom.pixels + y * 256, 256 * 2));
    app.reduced_motion = false;
    *selected = 6;
    *scroll = 0;
    navigation_motion_tick(&app);
    assert(navigation_motion_scroll(&app, 0) < position);
    for (int frame = 0; frame < 12; frame++) {
        navigation_motion_tick(&app);
        rendered();
    }
    assert(navigation_motion_scroll(&app, 0) == 0);
    assert(!navigation_motion_active(&app));
    *selected = 20;
    *scroll = 13;
    navigation_motion_tick(&app);
    assert(navigation_motion_scroll(&app, 13) == 13 * 256); /* Page jumps snap. */
    assert(!navigation_motion_active(&app));
    app.reduced_motion = true;
    *selected = 21;
    *scroll = 14;
    navigation_motion_tick(&app);
    assert(navigation_motion_scroll(&app, 14) == 14 * 256);
}
static void tall_font_alignment(void)
{
    FontPack font = {0};
    font.height = 16;
    font_use(&font);
    app = baseline;
    DrawList list = draw_list_begin(&app, 6, 0, 41, 18, 7, false);
    assert(draw_list_text_y(&list, 6) >= draw_list_y(&list, 6));
    assert(draw_list_text_y(&list, 6) + 16 <= 167);
    draw_clip_reset();
    font_use(NULL);
}
static void views(void)
{
    app = baseline;
    app.settings.open = app.advanced_settings = true;
    app.settings.section = 0;
    assert(settings_option_count(&app, 0) > 7);
    scrolling(&app.settings.selected, &app.settings.scroll, SETTINGS_LIST_TOP, SETTINGS_ROW_HEIGHT,
              SETTINGS_VISIBLE_ROWS);
    app = baseline;
    app.game_editor.open = true;
    scrolling(&app.game_editor.selected, &app.game_editor.scroll, 41, 18, 7);
    app = baseline;
    app.themes.open = true;
    app.themes.count = 24;
    for (int i = 0; i < 24; i++)
        snprintf(app.themes.ids[i], THEME_ID_CAP, "Theme %d", i);
    scrolling(&app.themes.selected, &app.themes.scroll, THEME_LIST_TOP, THEME_ROW_HEIGHT,
              THEME_VISIBLE_ROWS);
    for (int kind = 0; kind <= PICKER_SPLASH; kind++) {
        app = baseline;
        app.picker.open = true;
        app.picker.kind = kind;
        app.picker.entries = choices;
        app.picker.count = 24;
        scrolling(&app.picker.selected, &app.picker.scroll, PICKER_TOP, PICKER_ROW_HEIGHT,
                  PICKER_VISIBLE_ROWS);
    }
    app = baseline;
    app.cheats = &cheats;
    cheats.count = 24;
    scrolling(&cheats.selected, &cheats.scroll, 41, 18, 7);
    app = baseline;
    app.association_editor.open = true;
    app.association_editor.option = -1;
    app.association_editor.count = 24;
    scrolling(&app.association_editor.selected, &app.association_editor.scroll, 41, 18, 7);
    for (int style = BROWSER_CLASSIC; style < BROWSER_STYLE_COUNT; style++) {
        if (style == BROWSER_SHELF)
            continue;
        app = baseline;
        app.category = CATEGORY_GAMES;
        app.browser_style = style;
        app.entry_count = 24;
        memcpy(app.entries, choices, sizeof choices);
        int columns = layout_is_grid(&app) ? layout_grid_columns(&app) : 1;
        Location *location = &app.locations[app.category];
        location->selected = (columns > 1 ? 2 : 6) * columns;
        location->scroll = 0;
        navigation_motion_tick(&app);
        location->selected += columns;
        location->scroll += columns;
        navigation_motion_tick(&app);
        assert(navigation_motion_scroll(&app, 1) > 0);
        assert(navigation_motion_scroll(&app, 1) < 256);
        rendered();
        if (layout_is_grid(&app))
            assert(grid_touch_index(&app, 12, layout_list_top(app.category)) == 0);
        strcpy(location->path, "sd:/roms/New folder");
        navigation_motion_tick(&app);
        assert(navigation_motion_scroll(&app, 1) == 256);
    }
    app = baseline;
    app.search = &search;
    search.count = 16;
    search.selected = 6;
    navigation_motion_tick(&app);
    search.selected = 7;
    search.scroll = 1;
    navigation_motion_tick(&app);
    rendered();
    app = baseline;
    app.panel = PANEL_QUICK;
    app.panel_age = 24;
    scrolling(&app.panel_selection, &app.panel_scroll, layout_panel_top(&app) + 27, 15,
              UI_PANEL_VISIBLE_ROWS);
    app = baseline;
    app_panel(&app, PANEL_ACTIONS);
    navigation_motion_tick(&app);
    app_panel_move(&app, 1);
    navigation_motion_tick(&app);
    assert(navigation_motion_active(&app));
    app_action_turn_page(&app, 1);
    navigation_motion_tick(&app);
    assert(app_action_page(&app) == ACTION_PAGE_LAUNCH && !navigation_motion_active(&app));
}
static void scrollbar_tracks_viewport(void)
{
    app = baseline;
    app.category = CATEGORY_GAMES;
    app.browser_style = BROWSER_GRID;
    app.icon_size = ICON_LARGE;
    app.themes.active.large_grid_columns = 3;
    app.grid_zoom = GRID_ZOOM_THEME;
    app.show_icon_labels = true;
    app.reduced_motion = true;
    app.entry_count = 17; /* Five full rows and a partial sixth. */
    Location *location = &app.locations[app.category];
    location->scroll = location->selected = 0;
    int top, size;
    assert(navigation_browser_scrollbar(&app, &top, &size) && top == 0);
    int original_size = size;
    location->selected = 4;
    assert(navigation_browser_scrollbar(&app, &top, &size) && top == 0 && size == original_size);
    int rows = layout_visible_rows(&app) / 3;
    assert(size == (layout_list_bottom(&app) - layout_list_top(app.category)) * rows / 6);
    location->scroll = (6 - rows) * 3;
    assert(navigation_browser_scrollbar(&app, &top, &size));
    assert(top + size == layout_list_bottom(&app) - layout_list_top(app.category));
    app.entry_count = layout_visible_rows(&app);
    assert(!navigation_browser_scrollbar(&app, &top, &size));
}

static void grid_zoom_reflows_selection_and_touch(void)
{
    app = baseline;
    app.category = CATEGORY_GAMES;
    app.browser_style = BROWSER_GRID;
    app.storage_ready = true;
    app.entry_count = 81;
    app.show_icon_labels = true;
    for (int i = 0; i < app.entry_count; i++)
        app.entries[i] = choices[i % 24];
    Location *location = &app.locations[app.category];
    location->selected = 79;
    app.grid_zoom = GRID_ZOOM_THEME;
    assert(grid_zoom_touch_direction(&app, UI_GRID_ZOOM_LEFT - 1, 10) == 0);
    assert(grid_zoom_touch_direction(&app, UI_GRID_ZOOM_LEFT, 10) == 1);
    assert(grid_zoom_touch_direction(&app, UI_GRID_ZOOM_LEFT + UI_GRID_ZOOM_BUTTON, 10) == -1);
    assert(grid_touch_index(&app, UI_GRID_ZOOM_LEFT, 10) == -1);
    grid_zoom_adjust(&app, -1, false);
    assert(app.grid_zoom == GRID_ZOOM_3X2);
    grid_zoom_adjust(&app, -1, false);
    assert(app.grid_zoom == GRID_ZOOM_3X2);
    assert(!grid_zoom_touch_direction(&app, UI_GRID_ZOOM_LEFT + UI_GRID_ZOOM_BUTTON, 10));
    const int counts[] = {6, 12, 24, 40, 60};
    for (int i = 0; i < 5; i++) {
        assert(layout_visible_rows(&app) == counts[i]);
        assert(location->selected == 79 && app.preferences_dirty);
        assert(!app.navigation_motion.ready);
        navigation_motion_tick(&app);
        int column_count = layout_grid_columns(&app);
        int offset = location->selected - location->scroll;
        assert(offset >= 0 && offset < counts[i] && location->scroll % column_count == 0);
        int x = UI_BROWSER_LIST_LEFT + (offset % column_count) * layout_grid_cell_width(&app) + 5;
        int y = layout_list_top(app.category) + offset / column_count * layout_row_height(&app) + 5;
        assert(grid_touch_index(&app, x, y) == 79);
        if (app.grid_zoom >= GRID_ZOOM_8X5)
            assert(!layout_grid_labels(&app));
        rendered();
        grid_zoom_adjust(&app, 1, false);
    }
    assert(app.grid_zoom == GRID_ZOOM_10X6 && ICON_CACHE_CAP >= layout_visible_rows(&app));
    assert(!grid_zoom_touch_direction(&app, UI_GRID_ZOOM_LEFT, 10));
    assert(grid_touch_index(&app, 6, layout_list_top(app.category)) == -1);
    assert(grid_touch_index(&app, layout_grid_left(&app), layout_list_top(app.category)) ==
           location->scroll);
    grid_zoom_adjust(&app, 1, true);
    assert(app.grid_zoom == GRID_ZOOM_THEME && location->selected == 79);
    app.icon_size = ICON_SMALL;
    int capacity = layout_visible_rows(&app);
    grid_zoom_adjust(&app, 1, false);
    assert(layout_visible_rows(&app) > capacity);
    app.panel = PANEL_ACTIONS;
    assert(!grid_zoom_touch_direction(&app, UI_GRID_ZOOM_LEFT, 10));
}

static void action_touch_bounds(void)
{
    app = baseline;
    app.panel = PANEL_ACTIONS;
    for (int age = 0; age < 7; age++) {
        app.panel_age = age;
        int top = layout_panel_list_top(&app);
        assert(app_panel_touch_index(&app, UI_PANEL_LIST_LEFT, top - 1) == -1);
        assert(app_panel_touch_index(&app, UI_PANEL_LIST_LEFT - 1, top) == -1);
        assert(app_panel_touch_index(&app, UI_PANEL_LIST_LEFT, top) == ACTION_OPEN);
        assert(app_panel_touch_index(&app, UI_PANEL_LIST_LEFT, top + 1) == ACTION_OPEN);
        assert(app_panel_touch_index(&app, UI_PANEL_LIST_LEFT, top + 7 * UI_PANEL_ROW_HEIGHT - 1) ==
               ACTION_CLEAR_ICON);
        assert(app_panel_touch_index(&app, UI_PANEL_LIST_LEFT, top + 7 * UI_PANEL_ROW_HEIGHT) ==
               -1);
    }
}

static void action_entry_motion(void)
{
    app = baseline;
    app.reduced_motion = false;
    app_panel(&app, PANEL_ACTIONS);
    app_tick_elapsed(&app, 8); /* Opening still gets a first paint after a slow frame. */
    assert(app.panel_age == 1 && layout_panel_top(&app) == 40);
    app_panel_move(&app, 1);
    assert(app.panel_selection == ACTION_INSPECT);
    app_tick_elapsed(&app, 2);
    assert(app.panel_age == 3 && layout_panel_top(&app) == 33);
    for (int i = 3; i < UI_PANEL_ENTRY_FRAMES; i++) {
        int old_y = layout_panel_top(&app);
        app_tick(&app);
        assert(layout_panel_top(&app) < old_y);
        rendered();
    }
    assert(layout_panel_top(&app) == 30 && !layout_panel_entering(&app));
    app_panel_activate(&app);
    assert(app.panel == PANEL_INFO && !layout_panel_entering(&app));
    app_back(&app);
    assert(app.panel == PANEL_ACTIONS && app.panel_selection == ACTION_INSPECT &&
           !layout_panel_entering(&app));
    app_back(&app);
    app.reduced_motion = true;
    app_panel(&app, PANEL_ACTIONS);
    assert(layout_panel_top(&app) == 30 && !layout_panel_entering(&app));
    app_tick(&app);
    assert(layout_panel_top(&app) == 30);
}

static void modal_controls_replace_browser_legend(void)
{
    app = baseline;
    app.panel = PANEL_QUICK;
    app.panel_age = 24;
    app.panel_selection = 0;
    app.panel_scroll = 0;
    app.reduced_motion = true;
    render_app(&app, top.pixels, bottom.pixels, "22:30");
    uint16_t selected_ink = themes_selection_text(&app.themes.active);
    unsigned value_ink = 0;
    int y = layout_panel_list_top(&app);
    for (int row = y; row < y + UI_PANEL_ROW_HEIGHT; row++)
        for (int x = 186; x < 243; x++)
            value_ink += bottom.pixels[row * 256 + x] == selected_ink;
    assert(value_ink > 0);
    /* The normal browser legend starts at 179. The modal footer is above it. */
    for (int row = 179; row < 190; row++)
        for (int x = 12; x < 210; x++)
            assert(bottom.pixels[row * 256 + x] != app.themes.active.palette.muted);
}

static void immediate_input(void)
{
    app = baseline;
    app.settings.open = app.advanced_settings = true;
    app.settings.selected = 0;
    navigation_motion_tick(&app);
    settings_move(&app, 1);
    assert(app.settings.selected == 1);
    navigation_motion_tick(&app);
    assert(navigation_motion_focus(&app, 1) < 256);
    settings_move(&app, 1);
    assert(app.settings.selected == 2); /* Does not wait for previous animation. */
    app.settings.section++;
    navigation_motion_tick(&app);
    assert(navigation_motion_focus(&app, 2) == 512);
    app.reduced_motion = true;
    settings_move(&app, 1);
    navigation_motion_tick(&app);
    assert(navigation_motion_focus(&app, 3) == 768);
}

static void fast_scroll_motion(void)
{
    app = baseline;
    app.category = CATEGORY_GAMES;
    app.scroll_speed = SCROLL_FAST;
    app.navigation_held = true;
    Location *location = &app.locations[app.category];
    location->selected = location->scroll = 0;
    navigation_motion_tick(&app);
    for (int row = 1; row <= 10; row++) {
        location->selected = location->scroll = row;
        navigation_motion_tick(&app);
        int lag = row * 256 - navigation_motion_scroll(&app, row);
        assert(lag >= 0 && lag < 40);
    }
    int old_position = navigation_motion_scroll(&app, 10);
    location->selected = location->scroll = 9;
    navigation_motion_tick(&app);
    assert(navigation_motion_scroll(&app, 9) < old_position);
    assert(navigation_motion_scroll(&app, 9) >= 9 * 256);
    app.navigation_held = false;
    navigation_motion_tick_elapsed(&app, 4);
    assert(!navigation_motion_active(&app));
    rendered();
}
static void touched_rows_stay_visible(void)
{
    app = baseline;
    app.settings.open = app.advanced_settings = true;
    app.settings.selected = 6;
    navigation_motion_tick(&app);
    settings_move(&app, 1);
    navigation_motion_tick(&app);
    settings_touch(&app, 20, SETTINGS_LIST_TOP);
    assert(app.settings.selected == 0 && app.settings.scroll == 0);

    app = baseline;
    app.game_editor.open = true;
    app.game_editor.selected = 6;
    navigation_motion_tick(&app);
    game_editor_move(&app, 1);
    navigation_motion_tick(&app);
    game_editor_touch(&app, 20, 41);
    assert(app.game_editor.selected == 0 && app.game_editor.scroll == 0);

    app = baseline;
    memset(&cheats, 0, sizeof cheats);
    app.cheats = &cheats;
    cheats.count = 24;
    for (int i = 0; i < cheats.count; i++)
        cheats.entries[i].group = -1;
    cheats.selected = 6;
    navigation_motion_tick(&app);
    cheats_move(&app, 1);
    navigation_motion_tick(&app);
    cheats_touch(&app, 20, 41);
    assert(cheats.selected == 0 && cheats.scroll == 0 && !cheats.entries[0].selected);

    app = baseline;
    memset(&search, 0, sizeof search);
    app.search = &search;
    search.count = 16;
    search.selected = 5;
    navigation_motion_tick(&app);
    library_search_move(&app, 0, 1);
    navigation_motion_tick(&app);
    library_search_touch(&app, 20, 48);
    assert(search.selected == 0 && search.scroll == 0 && !app.launch_requested);
}
static void collapsed_cheat_group_fills_window(void)
{
    app = baseline;
    memset(&cheats, 0, sizeof cheats);
    app.cheats = &cheats;
    cheats.count = 31;
    for (int i = 0; i < cheats.count; i++) {
        cheats.entries[i].group = i > 10 ? 10 : -1;
        snprintf(cheats.entries[i].name, sizeof cheats.entries[i].name, "Entry %d", i);
    }
    cheats.entries[10].folder = cheats.entries[10].expanded = true;
    cheats.selected = cheats.scroll = 10;
    navigation_motion_tick(&app);
    app.frame_count = 21;
    cheats_move(&app, 1);
    assert(cheats.text_started_frame == 21);
    cheats_move(&app, -1);
    cheats_activate(&app);
    assert(cheats_visible(&cheats, NULL) == 11);
    assert(cheats.selected == 10 && cheats.scroll == 4);
    navigation_motion_tick(&app);
    rendered();
    cheats_activate(&app);
    assert(cheats_visible(&cheats, NULL) == 31);
    assert(cheats.selected == 10 && cheats.scroll == 4);
    /* A short group legitimately leaves unused rows; never scroll below zero. */
    cheats.count = 6;
    cheats.selected = cheats.scroll = 0;
    cheats.entries[0].folder = cheats.entries[0].expanded = true;
    for (int i = 1; i < cheats.count; i++)
        cheats.entries[i].group = 0;
    cheats_activate(&app);
    assert(cheats_visible(&cheats, NULL) == 1 && cheats.scroll == 0);
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    app_init(&baseline, argv[1], false, true);
    for (int i = 0; i < 24; i++) {
        snprintf(choices[i].name, sizeof choices[i].name, "Item %d with a longer label", i);
        snprintf(choices[i].path, sizeof choices[i].path, "sd:/roms/Item%d.txt", i);
        choices[i].kind = ITEM_FILE;
    }
    primitive_clipping();
    artwork_scaling();
    tall_font_alignment();
    views();
    immediate_input();
    fast_scroll_motion();
    action_touch_bounds();
    action_entry_motion();
    scrollbar_tracks_viewport();
    grid_zoom_reflows_selection_and_touch();
    modal_controls_replace_browser_legend();
    touched_rows_stay_visible();
    collapsed_cheat_group_fills_window();
    puts("PASS: shared list motion, clipping, reversal, scope resets, immediate input and touch");
    return 0;
}
