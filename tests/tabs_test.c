#include "app.h"
#include "browser.h"
#include "font_pack.h"
#include "frame_pacing.h"
#include "paths.h"
#include "preferences.h"
#include "renderer.h"
#include "tabs.h"
#include "theme_composition.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static App app, restored;
static bool count_size_seeks;
static unsigned size_seeks;
int __real_fseek(FILE *, long, int);
int __wrap_fseek(FILE *file, long offset, int whence)
{
    if (count_size_seeks && whence == SEEK_END)
        size_seeks++;
    return __real_fseek(file, offset, whence);
}
static struct {
    unsigned before;
    uint16_t pixels[256 * 192];
    unsigned after;
} top, bottom;

static void write_file(const char *root, const char *name, const char *contents)
{
    char path[PATH_CAP];
    assert(path_join(path, root, name));
    FILE *file = fopen(path, "wb");
    assert(file);
    assert(fputs(contents, file) >= 0);
    assert(fclose(file) == 0);
}
static void make_directory(const char *root, const char *name)
{
    char path[PATH_CAP];
    assert(path_join(path, root, name));
    assert(mkdir(path, 0777) == 0);
}
static void check_rail(void)
{
    assert(app.tab_scroll >= 0);
    assert(app.category >= app.tab_scroll);
    assert(app.category < app.tab_scroll + TAB_VISIBLE_COUNT);
    assert(app.tab_scroll <=
           (app.tab_count > TAB_VISIBLE_COUNT ? app.tab_count - TAB_VISIBLE_COUNT : 0));
    top.before = top.after = bottom.before = bottom.after = 0x12345678;
    render_app(&app, top.pixels, bottom.pixels, "12:00");
    assert(top.before == 0x12345678 && top.after == 0x12345678);
    assert(bottom.before == 0x12345678 && bottom.after == 0x12345678);
    for (int y = 36; y < 152; y++)
        for (int x = 248; x < 256; x++)
            assert(top.pixels[y * 256 + x] == top.pixels[0]);
}

static void check_display_preferences(const char *root)
{
    const char *config = "_nds/dsi-frontend/tabs.ini";
    write_file(root, config,
               "[tabs]\nversion=1\n[tab.books]\npath=roms/A\n"
               "[tab.music]\npath=roms/B\n");
    /* An existing installation starts every tab with its previous global choices. */
    write_file(root, "_nds/dsi-frontend/state.ini",
               "version=1\nbrowser_style=3\nicon_size=2\nshow_icon_labels=0\n");
    app_init(&app, root, true, true);
    for (int i = 0; i < app.tab_count; i++) {
        app_category(&app, i);
        assert(app.browser_style == BROWSER_GRID && app.icon_size == ICON_MEDIUM &&
               !app.show_icon_labels && app.grid_zoom == GRID_ZOOM_THEME);
    }
    app_category(&app, CATEGORY_GAMES);
    app.browser_style = BROWSER_SHELF;
    app.icon_size = ICON_LARGE;
    app.show_icon_labels = true;
    app.grid_zoom = GRID_ZOOM_6X4;
    app_category(&app, CATEGORY_APPS);
    assert(app.browser_style == BROWSER_GRID && app.icon_size == ICON_MEDIUM);
    app.browser_style = BROWSER_LIST;
    app_category(&app, tabs_find(&app, "books"));
    app.browser_style = BROWSER_EXTENDED;
    app.icon_size = ICON_SMALL;
    assert(tabs_sort(&app) == app.sort_mode);
    app.tab_display[app.category].sort_override = SORT_MODIFIED + 1;
    app.grid_zoom = GRID_ZOOM_8X5;
    assert(app_save(&app));
    /* ID-based records survive custom-tab reordering and startup-tab overrides. */
    write_file(root, config,
               "[tabs]\nversion=1\n[tab.music]\npath=roms/B\n"
               "[tab.books]\npath=roms/A\n");
    app_init(&restored, root, true, true);
    assert(restored.category == tabs_find(&restored, "books"));
    assert(tabs_sort(&restored) == SORT_MODIFIED);
    assert(restored.grid_zoom == GRID_ZOOM_8X5);
    assert(restored.browser_style == BROWSER_EXTENDED && restored.icon_size == ICON_SMALL);
    app_category(&restored, CATEGORY_GAMES);
    assert(tabs_sort(&restored) == restored.sort_mode && restored.sort_mode != SORT_MODIFIED);
    assert(restored.browser_style == BROWSER_SHELF && restored.icon_size == ICON_LARGE &&
           restored.show_icon_labels && restored.grid_zoom == GRID_ZOOM_6X4);
    app_category(&restored, CATEGORY_APPS);
    assert(restored.browser_style == BROWSER_LIST && restored.icon_size == ICON_MEDIUM &&
           !restored.show_icon_labels && restored.grid_zoom == GRID_ZOOM_THEME);
    strcpy(restored.startup_tab, "games");
    assert(app_save(&restored));
    app_init(&app, root, true, true);
    assert(app.category == CATEGORY_GAMES && app.browser_style == BROWSER_SHELF);
    /* Recovery uses safe display values without overwriting any saved tab. */
    app_init_mode(&app, root, true, true, true);
    assert(app.browser_style == BROWSER_CLASSIC && app.icon_size == ICON_SMALL);
    app_category(&app, CATEGORY_APPS);
    assert(app.browser_style == BROWSER_CLASSIC && app_save(&app));
    app_init(&restored, root, true, true);
    assert(restored.browser_style == BROWSER_SHELF);
    app_category(&restored, CATEGORY_APPS);
    assert(restored.browser_style == BROWSER_LIST);
    write_file(root, "_nds/dsi-frontend/state.ini",
               "version=1\nactive_tab=games\nbrowser_style=1\nicon_size=2\n"
               "tab_display=games,99,0,1\ntab_display=apps,1,99,1\n"
               "tab_display=books,1,0,2\ntab_display=music,0,0,1junk\n"
               "tab_display=missing,0,0,1\n"
               "tab_grid_zoom=games,6\ntab_grid_zoom=apps,3junk\n");
    app_init(&app, root, true, true);
    for (int i = 0; i < app.tab_count; i++) {
        app_category(&app, i);
        assert(app.browser_style == BROWSER_EXTENDED && app.icon_size == ICON_MEDIUM);
        assert(app.grid_zoom == GRID_ZOOM_THEME);
    }
}

static void check_dock_motion(const char *root)
{
    static App motion;
    static uint16_t still[256 * 192];
    app_init(&motion, root, false, true);
    motion.tab_count = 14;
    for (int i = 0; i < motion.tab_count; i++)
        snprintf(motion.tabs[i].label, sizeof motion.tabs[i].label, "%d", i + 1);
    motion.category = 3;
    motion.tab_focus_fixed = 2 * TAB_POSITION_SCALE;
    motion.frame_count = 100;
    motion.tab_text_started_frame = 100;
    assert(tabs_motion_active(&motion));
    assert(!tabs_idle_for_discovery(&motion));
    assert(frame_pacing_draw_due(100, 100, true, tabs_motion_active(&motion)));
    assert(tabs_visual_start(&motion, 5) == 0);
    unsigned previous = 0;
    for (int step = 0; step < 9; step++) {
        motion.frame_count++;
        tabs_motion_tick(&motion);
        unsigned start = tabs_visual_start(&motion, 5);
        assert(start >= previous && start <= TAB_POSITION_SCALE);
        if (step == 0)
            assert(start == 5 * TAB_POSITION_SCALE / 8);
        previous = start;
    }
    assert(motion.tab_focus_fixed == 3 * TAB_POSITION_SCALE);
    assert(!tabs_motion_active(&motion));
    assert(tabs_idle_for_discovery(&motion));
    motion.navigation_held = true;
    assert(!tabs_idle_for_discovery(&motion));
    motion.navigation_held = false;
    /* Reverse while the strip is moving; keep its current visual position. */
    motion.category = 4;
    motion.tab_text_started_frame = motion.frame_count;
    for (int step = 0; step < 2; step++) {
        motion.frame_count++;
        tabs_motion_tick(&motion);
    }
    int halfway = motion.tab_focus_fixed;
    assert(halfway > 3 * TAB_POSITION_SCALE && halfway < 4 * TAB_POSITION_SCALE);
    motion.category = 3;
    motion.tab_text_started_frame = motion.frame_count;
    motion.frame_count++;
    tabs_motion_tick(&motion);
    assert(motion.tab_focus_fixed < halfway && motion.tab_focus_fixed > 3 * TAB_POSITION_SCALE);
    for (int step = 0; step < 6; step++) {
        int before = motion.tab_focus_fixed;
        motion.frame_count++;
        tabs_motion_tick(&motion);
        assert(motion.tab_focus_fixed <= before);
    }
    assert(motion.tab_focus_fixed == 3 * TAB_POSITION_SCALE);
    motion.reduced_motion = true;
    motion.category = 4;
    motion.tab_text_started_frame = motion.frame_count;
    assert(!tabs_idle_for_discovery(&motion));
    assert(tabs_visual_start(&motion, 5) == 2 * TAB_POSITION_SCALE);
    assert(!tabs_motion_active(&motion));
    tabs_motion_tick(&motion);
    assert(motion.tab_focus_fixed == 4 * TAB_POSITION_SCALE);
    motion.reduced_motion = false;
    motion.category = 13;
    assert(tabs_visual_start(&motion, 5) == 9 * TAB_POSITION_SCALE);
    tabs_motion_tick(&motion);
    motion.category = 0;
    assert(tabs_visual_start(&motion, 5) == 0);
    tabs_motion_tick(&motion);
    assert(motion.tab_focus_fixed == 0);
    /* Motion no longer depends on the text marquee clock or its wrap. */
    motion.category = 3;
    motion.tab_focus_fixed = 2 * TAB_POSITION_SCALE;
    motion.frame_count = motion.tab_text_started_frame = UINT_MAX;
    motion.frame_count++;
    tabs_motion_tick_elapsed(&motion, 8);
    assert(motion.tab_focus_fixed == 2 * TAB_POSITION_SCALE + 5 * TAB_POSITION_SCALE / 8);
    motion.frame_count++;
    tabs_motion_tick_elapsed(&motion, 4);
    assert(motion.tab_focus_fixed == 3 * TAB_POSITION_SCALE && !tabs_motion_active(&motion));
    /* Partial cells remain inside the dock, including text, numbered and icon
     * styles with maximum font height, gaps and either dock position. */
    motion.themes.active.top_layout = TOP_DOSSIER;
    motion.themes.active.font.height = FONT_MAX_HEIGHT;
    motion.entry_count = 0;
    motion.category = 4;
    motion.frame_count = motion.tab_text_started_frame = 0;
    for (int style = 0; style < 3; style++)
        for (int visible = 3; visible <= 5; visible++)
            for (int gap = 0; gap <= 8; gap += 4)
                for (int above = 1; above <= 2; above++) {
                    motion.themes.active.tab_style = style;
                    motion.themes.active.tab_visible = visible;
                    motion.themes.active.tab_gap = gap;
                    motion.themes.active.tabs_position = above;
                    motion.reduced_motion = true;
                    render_app(&motion, top.pixels, bottom.pixels, "12:00");
                    memcpy(still, top.pixels, sizeof still);
                    motion.reduced_motion = false;
                    motion.tab_focus_fixed = 3 * TAB_POSITION_SCALE + TAB_POSITION_SCALE / 2;
                    top.before = top.after = bottom.before = bottom.after = 0x12345678;
                    render_app(&motion, top.pixels, bottom.pixels, "12:00");
                    assert(top.before == 0x12345678 && top.after == 0x12345678);
                    assert(bottom.before == 0x12345678 && bottom.after == 0x12345678);
                    int y = theme_composition(&motion.themes.active).tabs_y;
                    for (int row = 0; row < 192; row++)
                        for (int x = 0; x < 256; x++)
                            if (x < 7 || x >= 249 || row < y || row >= y + 20)
                                assert(top.pixels[row * 256 + x] == still[row * 256 + x]);
                }
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *root = argv[1];
    make_directory(root, "_nds");
    make_directory(root, "_nds/dsi-frontend");
    make_directory(root, "roms");
    make_directory(root, "roms/A");
    make_directory(root, "roms/A/Sub");
    make_directory(root, "roms/B");
    write_file(root, "roms/A/Sub/one.txt", "one");
    write_file(root, "roms/A/Sub/two.txt", "two");
    app_init(&app, root, true, true);
    assert(app.tab_count == CATEGORY_COUNT && app.tab_config_skipped == 0);
    /* Built-in libraries stop at their defaults, including absent folders. */
    for (int category = CATEGORY_GAMES; category <= CATEGORY_MEDIA; category++) {
        app_category(&app, category);
        Location before = app.locations[category];
        app_back(&app);
        assert(app.category == category);
        assert(!memcmp(&before, &app.locations[category], sizeof before));
    }
    const char *config = "_nds/dsi-frontend/tabs.ini";
    write_file(root, config,
               "[tabs]\nversion=1\n[tab.snes]\nlabel=Super Nintendo\npath=sd:/roms/A\n"
               "[tab.music]\nlabel=Music\npath=/media/music\n"
               "[tab.work]\nlabel=A long custom tab label with spaces\nfolder=roms/B\n");
    app_init(&app, root, true, true);
    count_size_seeks = true;
    tabs_load(&app);
    count_size_seeks = false;
    assert(!size_seeks);
    assert(app.tab_count == 9 && !app.tab_config_skipped);
    assert(tabs_find(&app, "SNES") == 6 && tabs_find(&app, "work") == 8);
    assert(!strcmp(tabs_label(&app, 8), "A long custom tab label with spaces"));
    /* L/R-style movement scrolls the window and wraps at both ends. */
    for (int index = 0; index < app.tab_count; index++) {
        app_category(&app, index);
        check_rail();
    }
    assert(app.tab_scroll == 3);
    app_category(&app, app.category + 1);
    assert(app.category == 0 && app.tab_scroll == 0);
    app_category(&app, -1);
    assert(app.category == 8 && app.tab_scroll == 3);
    for (int index = app.tab_count - 1; index >= 0; index--) {
        app_category(&app, index);
        check_rail();
    }
    /* Folder tabs remember nested navigation by ID, not their current index. */
    app_category(&app, tabs_find(&app, "snes"));
    assert(app.entry_count == 1 && app.entries[0].kind == ITEM_DIRECTORY);
    app_open(&app);
    assert(strstr(app.locations[app.category].path, "/roms/A/Sub"));
    app_move(&app, 1);
    assert(app_save(&app));
    write_file(root, config,
               "[tabs]\nversion=1\n[tab.work]\nlabel=Work\npath=roms/B\n"
               "[tab.music]\npath=media/music\n[tab.snes]\nlabel=SNES renamed\npath=roms/A\n");
    app_init(&restored, root, true, true);
    assert(restored.category == 8 && !strcmp(restored.tabs[8].id, "snes"));
    assert(strstr(restored.locations[8].path, "/roms/A/Sub"));
    assert(restored.locations[8].selected == 1 && restored.tab_scroll == 3);
    app_back(&restored);
    assert(strstr(restored.locations[8].path, "/roms/A"));
    app_back(&restored);
    assert(restored.category == 8 && !strcmp(restored.locations[8].path, restored.tabs[8].home));
    /* Moving the assigned root does not resurrect an unrelated old folder. */
    write_file(root, config, "[tabs]\nversion=1\n[tab.snes]\npath=roms/B\n");
    app_init(&restored, root, true, true);
    assert(restored.category == 6 && strstr(restored.locations[6].path, "/roms/B"));
    assert(restored.locations[6].selected == 0);
    write_file(root, config, "[tabs]\nversion=1\n[tab.other]\npath=roms/B\n");
    app_init(&restored, root, true, true);
    assert(restored.category == CATEGORY_HOME); /* Removed active ID. */
    write_file(root, config,
               "[tabs]\nversion=1\n[tab.good]\npath=sd:/roms//A/./\n"
               "[tab.good]\npath=roms/B\n[tab.home]\npath=roms/A\n"
               "[tab.escape]\npath=../outside\n[tab.device]\npath=fat:/roms/A\n"
               "[tab.missing]\npath=roms/Not installed\n");
    app_init(&app, root, true, true);
    assert(app.tab_count == 8 && app.tab_config_skipped == 4);
    assert(app.panel == PANEL_MESSAGE);
    app_category(&app, tabs_find(&app, "missing"));
    assert(app.directory_error && app.entry_count == 0);
    app_back(&app);
    assert(app.category == tabs_find(&app, "missing") && app.directory_error);
    write_file(root, "_nds/dsi-frontend/state.ini",
               "version=1\nactive_tab=good\ntab_location=good,0,0,/etc\n");
    app_init(&restored, root, true, true);
    assert(restored.category == 6 && strstr(restored.locations[6].path, "/roms/A"));
    /* Root overrides reset stale sibling paths but retain nested locations. */
    write_file(root, config,
               "[tabs]\nversion=1\n[roots]\ngames=roms/A\napps=sd:/roms/B\nmedia=/media/music\n"
               "[tab.nested]\npath=roms/A/Sub\n");
    char state[4096];
    snprintf(state, sizeof state,
             "version=1\nactive_tab=games\nlocation=1,4,2,%s/roms/A/.setup\n"
             "location=2,3,1,%s/roms/B/.private\nfolder_batch=games,2\nshow_hidden=0\n",
             root, root);
    write_file(root, "_nds/dsi-frontend/state.ini", state);
    app_init(&restored, root, true, true);
    assert(!strcmp(restored.locations[1].path, restored.tabs[1].home));
    assert(!restored.locations[1].batch && restored.check_location[2]);
    app_category(&restored, CATEGORY_APPS);
    assert(!strcmp(restored.locations[2].path, restored.tabs[2].home));
    assert(!restored.check_location[2]);
    snprintf(state, sizeof state,
             "version=1\nactive_tab=games\nlocation=1,4,2,%s/roms/B\n"
             "location=2,0,0,%s/roms/B\nlocation=3,0,0,%s/roms/A\nfolder_batch=games,2\n",
             root, root, root);
    write_file(root, "_nds/dsi-frontend/state.ini", state);
    app_init(&restored, root, true, true);
    assert(restored.category == CATEGORY_GAMES && restored.navigation_dirty &&
           !restored.preferences_dirty);
    assert(restored.locations[CATEGORY_GAMES].batch == 0);
    assert(!strcmp(restored.locations[1].path, restored.tabs[1].home));
    assert(strstr(restored.tabs[1].home, "/roms/A"));
    assert(strstr(restored.tabs[2].home, "/roms/B"));
    assert(strstr(restored.locations[3].path, "/media/music"));
    app_open(&restored);
    assert(strstr(restored.locations[1].path, "/roms/A/Sub"));
    assert(app_save(&restored));
    app_init(&app, root, true, true);
    assert(strstr(app.locations[1].path, "/roms/A/Sub"));
    app_back(&app);
    app_back(&app);
    assert(app.category == CATEGORY_GAMES && !strcmp(app.locations[1].path, app.tabs[1].home));
    /* A forged directory entry and an invalid in-memory location cannot escape. */
    app.entries[0].kind = ITEM_DIRECTORY;
    assert(path_join(app.entries[0].path, root, "roms/B"));
    app.entry_count = 1;
    app.locations[1].selected = 0;
    app_open(&app);
    assert(app.panel == PANEL_MESSAGE && !strcmp(app.locations[1].path, app.tabs[1].home));
    app.panel = PANEL_NONE;
    assert(path_join(app.locations[1].path, root, "roms/A-sibling"));
    app_scan(&app);
    assert(!strcmp(app.locations[1].path, app.tabs[1].home));
    app_category(&app, CATEGORY_FILES);
    assert(!strcmp(app.locations[CATEGORY_FILES].path, root) ||
           strlen(app.locations[CATEGORY_FILES].path) == strlen(root) + 1);
    app_back(&app);
    assert(app.category == CATEGORY_HOME);
    write_file(root, config,
               "[tabs]\nversion=1\n[roots]\ngames=../outside\napps=fat:/apps\nfiles=roms/A\n");
    app_init(&app, root, true, true);
    assert(app.tab_config_skipped == 3);
    char default_root[PATH_CAP];
    path_default_category(default_root, root, CATEGORY_GAMES);
    assert(!strcmp(app.tabs[CATEGORY_GAMES].home, default_root));

    /* Bound excessive configurations without losing any built-in destination. */
    char large[16384] = "[tabs]\nversion=1\n";
    size_t used = strlen(large);
    for (int index = 0; index < TAB_CAP; index++)
        used += (size_t)snprintf(large + used, sizeof large - used,
                                 "[tab.extra%02d]\nlabel=Extra %02d\npath=roms/A\n", index, index);
    write_file(root, config, large);
    app_init(&app, root, true, true);
    assert(app.tab_count == TAB_CAP && app.tab_config_skipped == CATEGORY_COUNT);
    for (int index = 0; index < TAB_CAP; index++) {
        app_category(&app, index);
        check_rail();
    }
    app_category(&app, 2);
    Location origin = app.locations[2];
    int scroll = app.tab_scroll;
    app.frame_count = 123;
    app_panel(&app, PANEL_ACTIONS);
    assert(app.action_enabled[ACTION_CHOOSE_TAB]);
    app.panel_selection = ACTION_CHOOSE_TAB;
    app_panel_activate(&app);
    assert(app.panel == PANEL_NONE);
    assert(app.tab_text_started_frame == 123);
    assert(app.rail_focus && app.rail_selected == 2);
    for (int i = 0; i < 20; i++)
        app_rail_move(&app, 1);
    assert(app.rail_selected == 22 && app.category == 2);
    assert(app.tab_scroll + TAB_VISIBLE_COUNT > app.rail_selected);
    render_app(&app, top.pixels, bottom.pixels, "12:00");
    app_back(&app);
    assert(!app.rail_focus && app.tab_scroll == scroll && app.category == 2);
    assert(!memcmp(&origin, &app.locations[2], sizeof origin));
    app_rail_toggle(&app);
    app_rail_move(&app, -1);
    app_rail_commit(&app);
    assert(app.category == 1 && !app.rail_focus);
    app_toggle_details(&app);
    int detail = app.detail_tab;
    app_category(&app, 2);
    app_toggle_details(&app);
    app_toggle_details(&app);
    app_category(&app, 1);
    assert(app.detail_tab == detail);
    assert(app_save(&app));
    app_init(&restored, root, true, true);
    assert(restored.detail_tab == detail && restored.tab_details[1] == detail);
    write_file(root, config,
               "\xEF\xBB\xBF[tabs]\r\nversion=1\r\n[tab.music]\r\npath=media/music\r\n");
    app_init(&app, root, true, true);
    assert(app.tab_count == CATEGORY_COUNT + 1 && !app.tab_config_skipped);
    write_file(root, config, "[tabs]\nversion=999\n[tab.invalid]\npath=roms/A\n");
    app_init(&app, root, true, true);
    assert(app.tab_count == CATEGORY_COUNT && app.tab_config_skipped > 0);
    char path[PATH_CAP];
    assert(path_preferences_file(path, root, "tabs.ini"));
    FILE *file = fopen(path, "wb");
    assert(file);
    for (int index = 0; index < 65537; index++)
        assert(fputc('x', file) != EOF);
    assert(fclose(file) == 0);
    app_init(&app, root, true, true);
    assert(app.tab_count == CATEGORY_COUNT && app.tab_config_skipped > 0);
    assert(path_resolve_sd(path, root, "sd:/roms//A/./Sub/"));
    assert(strstr(path, "/roms/A/Sub"));
    assert(!path_resolve_sd(path, root, "roms/A/../B"));
    assert(!path_resolve_sd(path, root, "roms\\A"));
    check_display_preferences(root);
    check_dock_motion(root);
    puts("PASS: configured tabs, independent display/recovery/migration, L/R rail scrolling/wrap, "
         "ID persistence, folder roots and invalid "
         "config recovery");
    return 0;
}
