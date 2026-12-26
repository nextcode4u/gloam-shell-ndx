#include "../arm9/source/ui/drawing.h"
#include "app.h"
#include "browser.h"
#include "font_pack.h"
#include "layout.h"
#include "paths.h"
#include "preferences.h"
#include "renderer.h"
#include "settings.h"
#include "themes.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static const char *deny_close_path;
static FILE *deny_close_stream;
FILE *__real_fopen(const char *path, const char *mode);
int __real_fclose(FILE *file);
FILE *__wrap_fopen(const char *path, const char *mode)
{
    FILE *opened = __real_fopen(path, mode);
    if (opened && deny_close_path && !strcmp(path, deny_close_path))
        deny_close_stream = opened;
    return opened;
}
int __wrap_fclose(FILE *file)
{
    bool fail = file == deny_close_stream;
    if (fail)
        deny_close_stream = NULL;
    int result = __real_fclose(file);
    if (fail) {
        errno = EIO;
        return EOF;
    }
    return result;
}

static App app, restored, recovery;
static uint16_t top[256 * 192], bottom[256 * 192];
static uint16_t component_over_clear(uint16_t pixel, const uint8_t *coverage, unsigned index)
{
    if (!(pixel & 0x8000))
        return 0;
    unsigned alpha = coverage ? (coverage[index / 4] >> ((index % 4) * 2)) & 3 : 3;
    unsigned result = 0x8000;
    for (unsigned shift = 0; shift < 15; shift += 5)
        result |= ((((pixel >> shift) & 31) * alpha + 1) / 3) << shift;
    return alpha ? result : 0;
}
static void write_text(const char *root, const char *relative, const char *text)
{
    char path[PATH_CAP];
    assert(path_join(path, root, relative));
    FILE *file = fopen(path, "w");
    assert(file && fputs(text, file) >= 0 && !fclose(file));
}
static void check_icon_scaling(void)
{
    static struct {
        uint32_t before;
        uint16_t pixels[256 * 192];
        uint32_t after;
    } screen;
    static uint16_t expected[256 * 192], image[32 * 32];
    const int sizes[] = {1, 8, 16, 24, 32, 40, 48, 64, 80, 96};
    const int positions[][2] = {{0, 0}, {-7, -9}, {240, 180}, {-96, 10}, {256, 0}, {0, 192}};
    for (unsigned i = 0; i < 32 * 32; i++)
        image[i] = i % 5 ? (uint16_t)(0x8000 | i) : 0;
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++)
        for (unsigned p = 0; p < sizeof positions / sizeof *positions; p++) {
            int size = sizes[i], x = positions[p][0], y = positions[p][1];
            screen.before = screen.after = 0x12345678;
            for (unsigned n = 0; n < 256 * 192; n++)
                screen.pixels[n] = expected[n] = 0xAAAA;
            /* Preserve the previous nearest-neighbor result, including holes
             * and clipped edges, while changing how samples are calculated. */
            for (int row = 0; row < size; row++)
                for (int column = 0; column < size; column++) {
                    uint16_t pixel = image[(row * 32 / size) * 32 + column * 32 / size];
                    if ((pixel & 0x8000) && x + column >= 0 && x + column < 256 && y + row >= 0 &&
                        y + row < 192)
                        expected[(y + row) * 256 + x + column] = pixel;
                }
            draw_icon_bitmap(screen.pixels, image, x, y, size);
            assert(!memcmp(screen.pixels, expected, sizeof expected));
            assert(screen.before == 0x12345678 && screen.after == 0x12345678);
        }
}
int main(int argc, char **argv)
{
    check_icon_scaling();
    assert(argc == 2);
    const char *root = argv[1];
    assert(themes_battery_component(-1, false) == THEME_BATTERY_UNKNOWN);
    assert(themes_battery_component(16, false) == THEME_BATTERY_UNKNOWN);
    assert(themes_battery_component(0, false) == THEME_BATTERY_EMPTY);
    assert(themes_battery_component(1, false) == THEME_BATTERY_LOW);
    assert(themes_battery_component(7, false) == THEME_BATTERY_HALF);
    assert(themes_battery_component(11, false) == THEME_BATTERY_HIGH);
    assert(themes_battery_component(15, false) == THEME_BATTERY_FULL);
    assert(themes_battery_component(0, true) == THEME_BATTERY_CHARGING);
    app_init(&app, root, true, true);
    /* The notification replaces only the wireless slot; labels/battery keep their bounds. */
    static uint16_t ordinary_status[256 * 192];
    memset(top, 0, sizeof top);
    draw_theme_status(&app, top);
    memcpy(ordinary_status, top, sizeof top);
    app.updates.available = true;
    draw_theme_status(&app, top);
    unsigned changed = 0;
    for (int y = 0; y < 192; y++)
        for (int x = 0; x < 256; x++) {
            if (x < 176 || x >= 192 || y < 4 || y >= 20)
                assert(top[y * 256 + x] == ordinary_status[y * 256 + x]);
            else
                changed += top[y * 256 + x] != ordinary_status[y * 256 + x];
        }
    assert(changed > 0);
    app.updates.available = false;

    char manifest[PATH_CAP];
    assert(path_join(manifest, root, "_nds/dsi-frontend/themes/copper/theme.ini"));
    FILE *layout = fopen(manifest, "a");
    assert(layout &&
           fputs("\n[theme]\nheader=Header "
                 "override\n[layout]\nview=grid\nicon_size=large\nrow_padding=6\nlarge_grid_"
                 "columns=3\ntop_"
                 "layout=sidebar_left\nchrome=minimal\ncontent_opacity=40\n[colors]\nselection_"
                 "text=#ffffff\ntab_text=#000000\n",
                 layout) >= 0 &&
           !fclose(layout));
    ThemePackage original = app.themes.active;
    assert(!themes_icon(&original, PLACEHOLDER_FOLDER));
    themes_open(&app);
    themes_preview(&app);
    assert(app.themes.count == 4 && app.themes.ready);
    themes_move(&app, 1);
    themes_preview(&app);
    assert(!strcmp(app.themes.candidate.id, "copper") && app.themes.candidate.external_font);
    assert(!strcmp(app.themes.candidate.header, "Header override"));
    assert(!memcmp(&original, &app.themes.active, sizeof original) && !app.preferences_dirty);
    assert(memcmp(&original.font, &app.themes.candidate.font, sizeof original.font));
    assert(app.themes.candidate.top_layout == 1 && app.themes.candidate.minimal_chrome);
    assert(app.themes.candidate.content_opacity == 40);
    assert(themes_selection_text(&app.themes.candidate) == 0xffff);
    assert(themes_tab_text(&app.themes.candidate) == 0x8000);
    const uint16_t *tab_home = themes_icon(&app.themes.candidate, THEME_TAB_ICON_FIRST);
    assert(tab_home && !themes_icon(&original, THEME_TAB_ICON_FIRST));
    memset(top, 0, sizeof top);
    assert(draw_theme_icon_asset(&app.themes.candidate, top, 4, 4, 16, THEME_TAB_ICON_FIRST));
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            uint16_t pixel = tab_home[(y * 2) * 32 + x * 2];
            assert(top[(y + 4) * 256 + x + 4] == ((pixel & 0x8000) ? pixel : 0));
        }
    assert(!draw_theme_icon_asset(&original, top, 4, 4, 16, THEME_TAB_ICON_FIRST));
    assert(!draw_theme_icon_asset(&app.themes.candidate, top, 4, 4, 16, THEME_ICON_COUNT));
    const uint16_t *component = themes_component(&app.themes.candidate, THEME_ROW_SELECTED);
    assert(component && !themes_component(&original, THEME_ROW_SELECTED));
    uint16_t expected_component[32 * 32];
    const uint8_t *expected_coverage =
        themes_component_alpha(&app.themes.candidate, THEME_ROW_SELECTED);
    memcpy(expected_component, component, sizeof expected_component);
    memset(top, 0, sizeof top);
    assert(draw_theme_component(&app.themes.candidate, top, THEME_ROW_SELECTED, 0, 0, 32, 32));
    const uint16_t *material_colors;
    const uint8_t *material =
        themes_component_material(&app.themes.candidate, THEME_ROW_SELECTED, &material_colors);
    for (unsigned y = 0; y < 32; y++)
        for (unsigned x = 0; x < 32; x++) {
            uint16_t color = expected_component[y * 32 + x];
            if (material && color == material_colors[8]) {
                unsigned screen = y * 256 + x;
                color = material_colors[(material[screen / 2] >> ((screen % 2) * 4)) & 15];
            }
            assert(top[y * 256 + x] == component_over_clear(color, expected_coverage, y * 32 + x));
        }
    struct {
        uint32_t before;
        uint16_t pixels[256 * 192];
        uint32_t after;
    } guard;
    for (unsigned border = 0; border <= 12; border++) {
        app.themes.candidate.component_border = border;
        for (int size = 1; size <= 65; size++) {
            guard.before = guard.after = 0xC0FFEE;
            memset(guard.pixels, 0, sizeof guard.pixels);
            assert(draw_theme_component(&app.themes.candidate, guard.pixels, THEME_ROW_SELECTED,
                                        -10, 180, size, size));
            assert(draw_theme_component(&app.themes.candidate, guard.pixels, THEME_ROW_SELECTED, 0,
                                        0, size, size));
            assert(guard.before == 0xC0FFEE && guard.after == 0xC0FFEE);
        }
    }
    app.themes.candidate.component_border = 8;
    memset(top, 0, sizeof top);
    assert(draw_theme_component(&app.themes.candidate, top, THEME_ROW_SELECTED, 0, 0, 32, 2));
    assert(top[8] == component_over_clear(expected_component[8], expected_coverage, 8));
    assert(top[256 + 8] ==
           component_over_clear(expected_component[31 * 32 + 8], expected_coverage, 31 * 32 + 8));
    Entry named = {.kind = ITEM_DIRECTORY, .path = "sd:/roms/Game Boy Advance", .name = "Favorite"};
    const uint16_t *custom = themes_folder_icon(&app.themes.candidate, &named);
    assert(custom && !memcmp(custom, themes_icon(&app.themes.candidate, PLACEHOLDER_GAME), 2048));
    assert(!themes_folder_icon(&original, &named));
    named.kind = ITEM_FILE;
    assert(!themes_folder_icon(&app.themes.candidate, &named));
    named.kind = ITEM_DIRECTORY;
    strcpy(named.path, "sd:/roms/space_TRADERS");
    assert(!memcmp(themes_folder_icon(&app.themes.candidate, &named),
                   themes_icon(&app.themes.candidate, PLACEHOLDER_AUDIO), 2048));
    strcpy(named.path, "sd:/roms/SEGA Mega Drive");
    assert(themes_folder_icon(&app.themes.candidate, &named));
    strcpy(named.path, "sd:/roms/SNES");
    assert(!themes_folder_icon(&app.themes.candidate, &named));
    strcpy(named.path, "sd:/roms/GBA/Other");
    assert(!themes_folder_icon(&app.themes.candidate, &named));
    strcpy(named.path, "sd:/roms/gba");
    assert(themes_folder_icon(&app.themes.candidate, &named) == custom);
    const uint16_t *folder = themes_icon(&app.themes.candidate, PLACEHOLDER_FOLDER);
    assert(folder && themes_icon(&app.themes.candidate, PLACEHOLDER_COUNT + 6));
    uint16_t expected[32 * 32];
    memcpy(expected, folder, sizeof expected);
    assert(!themes_icon(&original, PLACEHOLDER_FOLDER));
    memset(top, 0, sizeof top);
    draw_theme_icon(&app.themes.candidate, top, 0, 0, 32, PLACEHOLDER_FOLDER, 0xffff);
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++)
            assert(top[y * 256 + x] == expected[y * 32 + x]);
    draw_theme_icon(&app.themes.candidate, top, -10, 180, 64, PLACEHOLDER_FOLDER, 0xffff);
    render_app(&app, top, bottom, "12:00");
    themes_cancel(&app);
    assert(!app.themes.open && !*app.theme_id);
    assert(!themes_icon(&app.themes.candidate, PLACEHOLDER_FOLDER));
    assert(!themes_folder_icon(&app.themes.candidate, &named));
    assert(!themes_component(&app.themes.candidate, THEME_ROW_SELECTED));
    assert(font_row('A', 3) == original.font.rows['A' - 32][3]);
    themes_open(&app);
    themes_preview(&app);
    themes_move(&app, 1);
    themes_preview(&app);
    themes_apply(&app);
    assert(!app.themes.open && !strcmp(app.theme_id, "copper") && app.preferences_dirty);
    assert(themes_folder_icon(&app.themes.active, &named));
    assert(!memcmp(themes_icon(&app.themes.active, PLACEHOLDER_FOLDER), expected, sizeof expected));
    assert(!memcmp(themes_component(&app.themes.active, THEME_ROW_SELECTED), expected_component,
                   sizeof expected_component));
    /* Minimum versions are checked before asset decoding and never replace the active pack. */
    char saved_manifest[4097] = {0};
    FILE *requirements = fopen(manifest, "r");
    assert(requirements);
    size_t manifest_size = fread(saved_manifest, 1, sizeof saved_manifest - 1, requirements);
    assert(manifest_size && !fclose(requirements));
    const char *minimums[] = {"v999999.0.0", "v1.0.0", "v01.0.0"};
    for (unsigned requirement = 0; requirement < 3; requirement++) {
        write_text(root, "_nds/dsi-frontend/themes/copper/theme.ini", saved_manifest);
        requirements = fopen(manifest, "a");
        assert(requirements &&
               fprintf(requirements, "\n[theme]\nmin_frontend=%s\n", minimums[requirement]) > 0 &&
               !fclose(requirements));
        themes_open(&app);
        themes_preview(&app);
        assert(app.themes.ready == (requirement == 1));
        if (!requirement)
            assert(strstr(app.themes.status, "Needs Gloam v999999.0.0"));
        assert(!strcmp(app.theme_id, "copper"));
        themes_cancel(&app);
    }
    write_text(root, "_nds/dsi-frontend/themes/copper/theme.ini", saved_manifest);
    write_text(root, "_nds/dsi-frontend/themes/copper/components/row-selected.png", "broken PNG");
    /* Production packs may also have a prepared bank. A broken bank must fall
     * back to the editable PNGs, where these per-sprite failures are isolated. */
    write_text(root, "_nds/dsi-frontend/themes/copper/assets.gfx", "broken prepared bank");
    /* A bad or absent symbol must not reject the package or poison other icons. */
    write_text(root, "_nds/dsi-frontend/themes/copper/icons/folder.png", "broken PNG");
    assert(path_join(manifest, root, "_nds/dsi-frontend/themes/copper/icons/file.png"));
    assert(!remove(manifest));
    themes_open(&app);
    themes_preview(&app);
    assert(app.themes.ready);
    assert(!themes_component(&app.themes.candidate, THEME_ROW_SELECTED));
    assert(themes_component(&app.themes.candidate, THEME_HEADER));
    assert(!themes_icon(&app.themes.candidate, PLACEHOLDER_FOLDER));
    assert(!themes_icon(&app.themes.candidate, PLACEHOLDER_FILE));
    assert(themes_icon(&app.themes.candidate, PLACEHOLDER_AUDIO));
    themes_cancel(&app);
    assert(!memcmp(themes_icon(&app.themes.active, PLACEHOLDER_FOLDER), expected, sizeof expected));
    assert(app.themes.active.palette.bg != original.palette.bg);
    assert(app.browser_style == BROWSER_GRID && app.icon_size == ICON_LARGE);
    app.grid_zoom = GRID_ZOOM_THEME;
    assert(layout_grid_columns(&app) == 3 && layout_row_height(&app) == 48);
    assert(layout_visible_rows(&app) == 9); /* Home can fit three rows of three. */
    render_app(&app, top, bottom, "12:00");
    assert(app_save(&app));
    app_init(&restored, root, true, true);
    assert(!strcmp(restored.theme_id, "copper") && restored.themes.active.external_font);
    assert(!memcmp(&app.themes.active.font, &restored.themes.active.font, sizeof original.font));
    themes_open(&restored);
    themes_preview(&restored);
    restored.frame_count = 60;
    themes_move(&restored, 2); /* copper -> invalid package */
    assert(restored.themes.text_started_frame == 60);
    themes_preview(&restored);
    assert(!restored.themes.ready);
    themes_apply(&restored);
    assert(restored.themes.open && !strcmp(restored.theme_id, "copper"));
    themes_cancel(&restored);
    assert(font_row('A', 3) == restored.themes.active.font.rows['A' - 32][3]);
    restored.accent_index = 2;
    themes_accent_override(&restored);
    restored.icon_size = ICON_LARGE;
    restored.browser_style = BROWSER_LIST;
    restored.reduced_motion = false;
    restored.clock_12_hour = true;
    assert(app_save(&restored));
    app_init_mode(&recovery, root, true, true, true);
    assert(recovery.recovery_mode && recovery.category == CATEGORY_HOME);
    assert(recovery.icon_size == ICON_SMALL && recovery.browser_style == BROWSER_CLASSIC);
    assert(recovery.reduced_motion && !recovery.show_covers &&
           !recovery.themes.active.external_font);
    recovery.clock_12_hour = false;
    assert(!strcmp(recovery.theme_id, "copper"));
    app_adjust_control(&recovery, QUICK_ACCENT, 1);
    app_move(&recovery, 1);
    assert(app_save(&recovery));
    app_init(&restored, root, true, true);
    assert(restored.accent_index == 2 && restored.theme_accent_override);
    assert(restored.icon_size == ICON_LARGE && restored.browser_style == BROWSER_LIST);
    assert(!restored.reduced_motion && restored.themes.active.external_font);
    assert(restored.show_covers && restored.clock_12_hour);
    char path[PATH_CAP];
    assert(path_join(path, root, "_nds/dsi-frontend/themes/copper/fonts/ui.dsfont"));
    FontPack valid, untouched;
    assert(font_pack_load(&valid, path));
    untouched = valid;
    deny_close_path = path;
    assert(!font_pack_load(&valid, path));
    assert(!memcmp(&valid, &untouched, sizeof valid));
    deny_close_path = NULL;
    FILE *file = fopen(path, "r+b");
    assert(file && !fseek(file, 16, SEEK_SET));
    assert(fputc(255, file) == 255 && fputc(255, file) == 255 && !fclose(file));
    assert(!font_pack_load(&valid, path));
    assert(!memcmp(&valid, &untouched, sizeof valid));
    app_init_mode(&recovery, root, true, true, true);
    assert(!*recovery.themes.status && !*recovery.themes.active.id); /* Skips the broken file. */
    app_init(&restored, root, true, true);
    assert(*restored.themes.status && restored.panel == PANEL_MESSAGE);
    assert(!strcmp(restored.theme_id, "copper") && !*restored.themes.active.id);
    assert(app_save(&restored)); /* A missing package must not erase the requested ID. */
    app_init(&app, root, true, true);
    assert(!strcmp(app.theme_id, "copper"));
    write_text(root, "_nds/dsi-frontend/themes/zzzbad/theme.ini",
               "[theme]\nversion=1\n[layout]\nlarge_grid_columns=5\n");
    themes_open(&app);
    themes_preview(&app);
    themes_move(&app, 3);
    themes_preview(&app);
    assert(!app.themes.ready);
    themes_cancel(&app);
    const char *bad_layout[] = {"top_layout=unknown",
                                "top_layout=spotlight",
                                "top_layout=gallery",
                                "top_layout=journal",
                                "tabs_position=top",
                                "chrome=off",
                                "content_opacity=101",
                                "top_content_opacity=50",
                                "bottom_content_opacity=50",
                                "content_opacity=-1",
                                "scene_cover_x=240",
                                "scene_cover_height=91",
                                "scene_cover_y=0",
                                "tab_style=unknown",
                                "tab_highlight=unknown",
                                "tab_gap=9",
                                "tab_gap=-1",
                                "tab_visible=0",
                                "tab_visible=6"};
    for (unsigned i = 0; i < sizeof bad_layout / sizeof *bad_layout; i++) {
        char content[160];
        snprintf(content, sizeof content, "[theme]\nversion=1\n[layout]\n%s\n", bad_layout[i]);
        write_text(root, "_nds/dsi-frontend/themes/zzzbad/theme.ini", content);
        themes_open(&app);
        themes_preview(&app);
        themes_move(&app, 3);
        themes_preview(&app);
        assert(!app.themes.ready);
        themes_cancel(&app);
    }
    const char *compositions[] = {"spotlight", "gallery", "journal",
                                  "panorama",  "dossier", "portrait"};
    for (unsigned i = 0; i < sizeof compositions / sizeof *compositions; i++) {
        char content[160];
        snprintf(content, sizeof content,
                 "[theme]\nversion=2\n[layout]\n"
                 "tabs_position=top\nicon_size=medium\ntop_layout=%s\n",
                 compositions[i]);
        write_text(root, "_nds/dsi-frontend/themes/zzzbad/theme.ini", content);
        themes_open(&app);
        themes_preview(&app);
        themes_move(&app, 3);
        themes_preview(&app);
        assert(app.themes.ready && app.themes.candidate.top_layout == 4 + i);
        assert(app.themes.candidate.tabs_position == 1);
        assert(app.themes.candidate.default_icon_size == ICON_MEDIUM);
        themes_cancel(&app);
    }
    /* A NUL after a complete line must not make a corrupt suffix invisible. */
    char corrupt[PATH_CAP];
    assert(path_preferences_file(corrupt, root, "themes/zzzbad/theme.ini"));
    static const char embedded[] = "[theme]\nversion=2\nname=Corrupt\r\0hidden";
    FILE *bin = fopen(corrupt, "wb");
    assert(bin && fwrite(embedded, 1, sizeof embedded - 1, bin) == sizeof embedded - 1 &&
           !fclose(bin));
    themes_open(&app);
    themes_move(&app, app.themes.count - 1 - app.themes.selected);
    themes_preview(&app);
    assert(!app.themes.ready);
    themes_cancel(&app);

    const char *bad_positions[] = {"tabs_position=top\ntop_layout=scene",
                                   "tabs_position=left\ntop_layout=journal"};
    for (unsigned i = 0; i < 2; i++) {
        char content[160];
        snprintf(content, sizeof content, "[theme]\nversion=2\n[layout]\n%s\n", bad_positions[i]);
        write_text(root, "_nds/dsi-frontend/themes/zzzbad/theme.ini", content);
        themes_open(&app);
        themes_preview(&app);
        themes_move(&app, 3);
        themes_preview(&app);
        assert(!app.themes.ready);
        themes_cancel(&app);
    }
    const char *headers[] = {"", "My library"};
    for (unsigned i = 0; i < 2; i++) {
        char content[160];
        snprintf(content, sizeof content, "[theme]\nversion=1\nheader=%s\n", headers[i]);
        write_text(root, "_nds/dsi-frontend/themes/zzzbad/theme.ini", content);
        themes_open(&app);
        themes_preview(&app);
        themes_move(&app, 3);
        themes_preview(&app);
        assert(app.themes.ready && !strcmp(app.themes.candidate.header, headers[i]));
        themes_cancel(&app);
    }
    const char *bad_components[] = {"directory=../escape", "border=13", "border=-1",
                                    "border=bad",          "fill=tile", "fill=unknown"};
    for (unsigned i = 0; i < sizeof bad_components / sizeof *bad_components; i++) {
        char content[160];
        snprintf(content, sizeof content, "[theme]\nversion=1\n[components]\n%s\n",
                 bad_components[i]);
        write_text(root, "_nds/dsi-frontend/themes/zzzbad/theme.ini", content);
        themes_open(&app);
        themes_preview(&app);
        themes_move(&app, 3);
        themes_preview(&app);
        assert(!app.themes.ready);
        themes_cancel(&app);
    }
    write_text(root, "_nds/dsi-frontend/themes/zzzbad/theme.ini",
               "[theme]\nversion=2\n[layout]\ncontent_opacity=40\n"
               "top_content_opacity=0\nbottom_content_opacity=100\n");
    themes_open(&app);
    themes_preview(&app);
    themes_move(&app, 3);
    themes_preview(&app);
    assert(app.themes.ready && app.themes.candidate.format_version == 2);
    ThemePackage surfaces = app.themes.candidate;
    assert(themes_content_opacity(&surfaces, 0) == 0);
    assert(themes_content_opacity(&surfaces, 1) == 100);
    surfaces.background_strength = 100;
    for (int screen = 0; screen < 2; screen++)
        strcpy(surfaces.backgrounds[screen], "tests/fixtures/cover-example.png");
    themes_background_load(&surfaces, true);
    themes_background_draw(&surfaces, 0, top);
    themes_background_draw(&surfaces, 1, bottom);
    unsigned different = 0;
    for (int y = 4; y < 188; y++)
        for (int x = 6; x < 250; x++) {
            assert(bottom[y * 256 + x] == surfaces.palette.bg);
            different += top[y * 256 + x] != bottom[y * 256 + x];
        }
    assert(different > 0);
    themes_cancel(&app);
    write_text(root, "_nds/dsi-frontend/themes/zzzbad/theme.ini",
               "[theme]\nversion=2\n[backgrounds]\ntop_surface=paper-top.png\n"
               "bottom_surface=paper-bottom.png\n");
    themes_open(&app);
    themes_preview(&app);
    themes_move(&app, 3);
    themes_preview(&app);
    assert(app.themes.ready);
    assert(strstr(app.themes.candidate.reading_surfaces[0], "/paper-top.png"));
    assert(strstr(app.themes.candidate.reading_surfaces[1], "/paper-bottom.png"));
    themes_cancel(&app);
    const char *bad_surfaces[] = {"../escape.png", "/escape.png", "sd:/escape.png"};
    for (unsigned i = 0; i < 3; i++) {
        char content[160];
        snprintf(content, sizeof content, "[theme]\nversion=2\n[backgrounds]\ntop_surface=%s\n",
                 bad_surfaces[i]);
        write_text(root, "_nds/dsi-frontend/themes/zzzbad/theme.ini", content);
        themes_open(&app);
        themes_preview(&app);
        themes_move(&app, 3);
        themes_preview(&app);
        assert(!app.themes.ready);
        themes_cancel(&app);
    }
    write_text(root, "_nds/dsi-frontend/themes/zzzbad/theme.ini",
               "[theme]\nversion=1\nversion=2\n");
    themes_open(&app);
    themes_move(&app, app.themes.count - 1 - app.themes.selected);
    themes_preview(&app);
    assert(!app.themes.ready);
    themes_cancel(&app);
    /* More than a screenful or the installed limit must remain selectable,
     * sorted and bounded; retain the first installed-limit IDs deterministically. */
    for (int i = THEME_CAP + 4; i >= 0; i--) {
        char relative[128], directory[PATH_CAP];
        snprintf(relative, sizeof relative, "_nds/dsi-frontend/themes/cap-%03d", i);
        assert(path_join(directory, root, relative) && !mkdir(directory, 0777));
        strncat(relative, "/theme.ini", sizeof relative - strlen(relative) - 1);
        write_text(root, relative, "[theme]\nversion=1\n");
    }
    themes_open(&app);
    assert(app.themes.count == THEME_CAP && !*app.themes.ids[0]);
    assert(!strcmp(app.themes.ids[1], "cap-000"));
    char last_theme[32], last_theme_path[128];
    snprintf(last_theme, sizeof last_theme, "cap-%03d", THEME_CAP - 2);
    snprintf(last_theme_path, sizeof last_theme_path, "_nds/dsi-frontend/themes/%s/theme.ini",
             last_theme);
    assert(!strcmp(app.themes.ids[THEME_CAP - 1], last_theme));
    themes_move(&app, THEME_CAP - 1);
    assert(app.themes.selected == THEME_CAP - 1 && app.themes.scroll > 0);
    themes_preview(&app);
    assert(app.themes.ready && !strcmp(app.themes.candidate.id, last_theme));
    themes_apply(&app);
    assert(app_save(&app));
    app_init(&restored, root, true, true);
    assert(!strcmp(restored.theme_id, last_theme));
    themes_open(&app);
    themes_move(&app, 1);
    assert(app.themes.selected == 0);
    themes_cancel(&app);

    /* A lexically late active theme stays listed when the picker is full. */
    path_copy(app.theme_id, "cap-100", sizeof app.theme_id);
    themes_init(&app);
    assert(!strcmp(app.themes.active.id, "cap-100"));
    themes_open(&app);
    assert(app.themes.count == THEME_CAP && app.themes.selected == THEME_CAP - 1);
    assert(!strcmp(app.themes.ids[app.themes.selected], "cap-100"));
    assert(app.themes.ready && app.themes.reuse_active);
    themes_move(&app, -app.themes.count * 3);
    assert(app.themes.selected == THEME_CAP - 1 && app.themes.ready);
    themes_move(&app, -app.themes.count * 3 - 1);
    assert(app.themes.selected == THEME_CAP - 2 && !app.themes.ready);
    themes_cancel(&app);
    path_copy(app.theme_id, last_theme, sizeof app.theme_id);
    themes_init(&app);
    /* Preview status stays on its own surface, clear of all seven touch rows
     * and the footer, including glyphs that reach the bottom of a 12px face. */
    themes_open(&app);
    app.themes.ready = false;
    font_builtin(&app.themes.active.font);
    app.themes.active.font.rows['W' - 32][11] = 0x3fff;
    font_use(&app.themes.active.font);
    app.themes.status[0] = 0;
    render_app(&app, top, bottom, "12:00");
    uint16_t footer[256 * 16];
    memcpy(footer, bottom + 176 * 256, sizeof footer);
    strcpy(app.themes.status, "WWWW Press X to load this preview.");
    render_app(&app, top, bottom, "12:00");
    assert(!memcmp(footer, bottom + 176 * 256, sizeof footer));
    for (int y = 160; y < 176; y++)
        assert(bottom[y * 256 + 248] == app.themes.active.palette.bg);
    app.themes.selected = app.themes.scroll = 0;
    themes_touch(&app, 20, THEME_LIST_TOP + 6 * THEME_ROW_HEIGHT + 8);
    assert(app.themes.selected == 6);
    themes_touch(&app, 20, 162);
    assert(app.themes.selected == 6);
    themes_cancel(&app);
    /* Both lines of a selected Extended row use its configured readable ink. */
    app_category(&app, CATEGORY_HOME);
    app.browser_style = BROWSER_EXTENDED;
    app.settings.open = false;
    app.panel = PANEL_NONE;
    app.locations[CATEGORY_HOME].selected = app.locations[CATEGORY_HOME].scroll = 0;
    font_builtin(&app.themes.active.font);
    app.themes.active.selection_text = 0x801f;
    app.themes.active.palette.muted = 0xfc00;
    browser_reflow(&app);
    render_app(&app, top, bottom, "12:00");
    int metadata_y = layout_list_top(CATEGORY_HOME) + (layout_row_height(&app) - 26) / 2 + 13;
    bool selected_ink = false;
    for (int y = metadata_y; y < metadata_y + 12; y++)
        for (int x = 14 + layout_icon_size(&app) + 6; x < 234; x++)
            selected_ink |= bottom[y * 256 + x] == 0x801f;
    assert(selected_ink);
    app.advanced_settings = true;
    settings_open(&app);
    render_app(&app, top, bottom, "12:00");
    selected_ink = false;
    for (int y = 44; y < 56; y++)
        for (int x = 148; x < 218; x++)
            selected_ink |= bottom[y * 256 + x] == 0x801f;
    assert(selected_ink); /* A selected setting's value uses the same ink as its label. */
    settings_close(&app);
    assert(themes_header_color(&app.themes.active, 0x8abc) == 0x8abc);
    assert(themes_footer_color(&app.themes.active, 0x8abc) == 0x8abc);
    assert(themes_header_link_color(&app.themes.active) == app.themes.active.palette.accent);
    write_text(root, last_theme_path,
               "[theme]\nversion=2\n[colors]\nheader_text=#00ff00\n"
               "footer_text=#ff0000\nheader_link_text=#0000ff\n");
    app_init(&restored, root, true, true);
    assert(restored.themes.active.header_text == 0x83e0);
    assert(restored.themes.active.footer_text == 0x801f);
    assert(restored.themes.active.header_link_text == 0xfc00);
    render_app(&restored, top, bottom, "12:00");
    bool title_ink = false, link_ink = false, footer_ink = false;
    for (int y = 7; y < 20; y++) {
        for (int x = 10; x < 140; x++)
            title_ink |= top[y * 256 + x] == 0x83e0;
        for (int x = 188; x < 246; x++)
            link_ink |= bottom[y * 256 + x] == 0xfc00;
    }
    for (int y = 179; y < 192; y++)
        for (int x = 10; x < 65; x++)
            footer_ink |= top[y * 256 + x] == 0x801f;
    assert(title_ink && link_ink && footer_ink);
    write_text(root, last_theme_path, "[theme]\nversion=2\n[colors]\nheader_text=broken\n");
    app_init(&restored, root, true, true);
    assert(!*restored.themes.active.id); /* Malformed optional ink rejects the pack. */
    puts("PASS: theme preview/apply/cancel, validated fonts/contrast, persistence and recovery "
         "isolation");
}
