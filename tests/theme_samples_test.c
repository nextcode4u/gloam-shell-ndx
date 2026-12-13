/* Exercise the shipped packages through the real loader, renderer and WAV reader. */
#include "app.h"
#include "appearance.h"
#include "audio.h"
#include "browser.h"
#include "layout.h"
#include "navigation_motion.h"
#include "picker.h"
#include "preferences.h"
#include "renderer.h"
#include "script_fonts.h"
#include "settings.h"
#include "theme_composition.h"
#include "themes.h"
#include "top_content.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static App app, restored;
static uint16_t stationary_rows[256 * 192];
static struct {
    uint32_t before;
    uint16_t pixels[256 * 192];
    uint32_t after;
} top, bottom;

static void choose(const char *id)
{
    themes_open(&app);
    themes_preview(&app);
    int index = 0;
    while (index < app.themes.count && strcmp(app.themes.ids[index], id))
        index++;
    assert(index < app.themes.count);
    themes_move(&app, index - app.themes.selected);
    themes_preview(&app);
    assert(app.themes.ready);
}
static void draw(void)
{
    top.before = bottom.before = 0x12345678;
    top.after = bottom.after = 0x87654321;
    render_app(&app, top.pixels, bottom.pixels, "11:59 PM");
    assert(top.before == 0x12345678 && bottom.before == 0x12345678);
    assert(top.after == 0x87654321 && bottom.after == 0x87654321);
}

static void picker_material_bounds(void)
{
    PickerState saved = app.picker;
    static Entry entries[2];
    memset(entries, 0, sizeof entries);
    strcpy(entries[0].name, "A long first cover or application name.png");
    strcpy(entries[1].name, "Second choice.png");
    memset(&app.picker, 0, sizeof app.picker);
    app.picker.open = true;
    app.picker.entries = entries;
    app.picker.count = 2;
    strcpy(app.picker.path, "sd:/media/artwork");
    strcpy(app.picker.target, "sd:/roms/Example title.nds");
    for (int kind = PICKER_COVER; kind <= PICKER_SPLASH; kind++) {
        app.picker.kind = kind;
        for (int selected = 0; selected < 2; selected++) {
            app.picker.selected = selected;
            draw();
            assert(app.picker.selected == selected && app.picker.count == 2);
        }
    }
    app.picker.kind = PICKER_COVER;
    app.picker.preview.ready = true;
    for (int size = 0; size < 2; size++) {
        app.picker.preview.width = size ? 96 : 32;
        app.picker.preview.height = size ? 104 : 32;
        for (unsigned pixel = 0; pixel < 96 * 104; pixel++)
            app.picker.preview.pixels[pixel] = 0x83e0;
        draw();
        int x = 10 + (96 - app.picker.preview.width) / 2;
        assert(top.pixels[54 * 256 + x] == 0x83e0);
        assert(
            top.pixels[(53 + app.picker.preview.height) * 256 + x + app.picker.preview.width - 1] ==
            0x83e0);
    }
    app.picker = saved;
}

/* Resolving a banner fallback must not replace the existing card with a
 * cover frame or matte. Real covers must still take their separate route. */
static void banner_preview_surface(void)
{
    app_category(&app, CATEGORY_GAMES);
    app.browser_style = BROWSER_CLASSIC;
    app.show_covers = true;
    app.detail_tab = 0;
    app.rail_focus = false;
    app.reduced_motion = true;
    app.entry_count = 1;
    app.locations[app.category].selected = app.locations[app.category].scroll = 0;
    memset(&app.entries[0], 0, sizeof app.entries[0]);
    strcpy(app.entries[0].name, "Synthetic title");
    strcpy(app.title, "Synthetic banner metadata");
    app.entry_icons[0] = 0;
    memset(&app.icons[0], 0, sizeof app.icons[0]);
    app.icons[0].ready = true;
    /* A small transparent banner with a fully opaque central symbol. */
    for (int y = 8; y < 24; y++)
        for (int x = 8; x < 24; x++)
            app.icons[0].pixels[y * 32 + x] = 0x83E0;
    const char *paths[] = {"sd:/title.nds", "sd:/title.dsi", "sd:/title.srl", "nand:/title.app",
                           "nand:/settings.app"};
    for (unsigned kind = 0; kind < 5; kind++) {
        strcpy(app.entries[0].path, paths[kind]);
        app.entries[0].kind = kind == 3   ? ITEM_INSTALLED_TITLE
                              : kind == 4 ? ITEM_SYSTEM
                                          : ITEM_FILE;
        for (unsigned layout = 0; layout < TOP_LAYOUT_COUNT; layout++) {
            app.themes.active.top_layout = layout;
            app.artwork.ready = false;
            draw();
            memcpy(stationary_rows, top.pixels, sizeof stationary_rows);
            app.artwork.ready = true;
            app.artwork.width = app.artwork.height = 32;
            strcpy(app.artwork.source, "NDS banner");
            for (int pixel = 0; pixel < 32 * 32; pixel++)
                app.artwork.pixels[pixel] = 0xFC1F;
            draw();
            assert(!memcmp(stationary_rows, top.pixels, sizeof stationary_rows));
            if (kind < 3) {
                strcpy(app.artwork.source, "Sidecar PNG");
                draw();
                assert(memcmp(stationary_rows, top.pixels, sizeof stationary_rows));
            }
        }
    }
}

/* Every icon source occupies the same preview slot. Fully opaque banners are
 * the worst case: transparent theme padding must not be what protects a frame. */
static void preview_icon_bounds(void)
{
    app_category(&app, CATEGORY_GAMES);
    app.browser_style = BROWSER_CLASSIC;
    app.show_covers = true;
    app.detail_tab = 0;
    app.rail_focus = false;
    app.reduced_motion = true;
    app.entry_count = 1;
    app.locations[app.category].selected = app.locations[app.category].scroll = 0;
    memset(&app.entries[0], 0, sizeof app.entries[0]);
    strcpy(app.entries[0].name, "Preview test");
    app.entry_icons[0] = 0;
    app.icons[0].ready = true;
    app.icons[0].system_fallback = false;
    app.artwork.ready = false;
    for (unsigned layout = 0; layout < TOP_LAYOUT_COUNT; layout++) {
        app.themes.active.top_layout = layout;
        ThemeBox previous = {0};
        for (unsigned kind = 0; kind < 5; kind++) {
            app.entries[0].kind = kind == 0   ? ITEM_DIRECTORY
                                  : kind == 3 ? ITEM_INSTALLED_TITLE
                                  : kind == 4 ? ITEM_SYSTEM
                                              : ITEM_FILE;
            strcpy(app.entries[0].path, kind == 1 ? "sd:/test.nds" : "sd:/test.sfc");
            for (int pixel = 0; pixel < 32 * 32; pixel++)
                app.icons[0].pixels[pixel] = 0x801f;
            draw();
            memcpy(stationary_rows, top.pixels, sizeof stationary_rows);
            for (int pixel = 0; pixel < 32 * 32; pixel++)
                app.icons[0].pixels[pixel] = 0xfc00;
            draw();
            int left = 256, right = -1, top_y = 192, bottom_y = -1;
            for (int y = 0; y < 192; y++)
                for (int x = 0; x < 256; x++)
                    if (top.pixels[y * 256 + x] != stationary_rows[y * 256 + x]) {
                        if (x < left)
                            left = x;
                        if (x > right)
                            right = x;
                        if (y < top_y)
                            top_y = y;
                        if (y > bottom_y)
                            bottom_y = y;
                    }
            assert(right >= left && bottom_y >= top_y);
            ThemeBox footprint = {left, top_y, right - left + 1, bottom_y - top_y + 1};
            assert(footprint.width == footprint.height);
            if (kind)
                assert(!memcmp(&previous, &footprint, sizeof footprint));
            previous = footprint;
            if (layout <= TOP_SIDEBAR_LEFT) {
                int offset = layout == TOP_SIDEBAR_LEFT ? 78 : 0;
                unsigned border = app.themes.active.component_border;
                assert(left >= offset + 15 + (int)border && right < offset + 111 - (int)border);
                assert(top_y >= 53 + (int)border);
                assert(bottom_y + 2 * (int)font_height(font_current()) + 2 < 157 - (int)border);
            }
        }
    }
}

static void proportional_tab_numbers(void)
{
    app_category(&app, CATEGORY_GAMES);
    ThemePackage saved = app.themes.active;
    ThemePackage *theme = &app.themes.active;
    theme->tab_style = 2;
    theme->tab_visible = 3;
    theme->tab_gap = 4;
    theme->tabs_position = 2;
    theme->font.proportional = true;
    theme->font.width = 9;
    theme->font.advance['0' - 32] = theme->font.advance['2' - 32] = 9;
    theme->font.advance['1' - 32] = 4;
    font_use(&theme->font);
    app.show_covers = true;
    app.rail_focus = false;
    app.detail_tab = 0;
    app.browser_style = BROWSER_CLASSIC;
    app.artwork.ready = false;
    /* A narrow 1 fits the old two-cell budget, while 02 needs 18 pixels.
     * The marker at the right edge of 2 must survive in every tab placement. */
    const unsigned layouts[] = {TOP_JOURNAL, TOP_SIDEBAR, TOP_SIDEBAR_LEFT};
    for (unsigned i = 0; i < sizeof layouts / sizeof *layouts; i++) {
        theme->top_layout = layouts[i];
        for (int row = 0; row < FONT_HEIGHT; row++)
            theme->font.rows['2' - 32][row] = 0;
        draw();
        memcpy(stationary_rows, top.pixels, sizeof stationary_rows);
        for (int row = 0; row < FONT_HEIGHT; row++)
            theme->font.rows['2' - 32][row] = 3u << 16;
        draw();
        int x, y;
        if (layouts[i] == TOP_JOURNAL) {
            x = 7 + (242 - 2 * 4) / 3 + 4 + 3 + 9 + 8;
            y = theme_composition(theme).tabs_y + 3 + 7;
        } else {
            x = (layouts[i] == TOP_SIDEBAR_LEFT ? -178 : 0) + 185 + 9 + 8;
            y = 38 + 20 + 7;
        }
        if (top.pixels[y * 256 + x] == stationary_rows[y * 256 + x])
            fprintf(stderr, "Missing wide tab digit: %s layout=%u at %d,%d\n", theme->id,
                    layouts[i], x, y);
        assert(top.pixels[y * 256 + x] != stationary_rows[y * 256 + x]);
    }
    app.themes.active = saved;
    font_use(&app.themes.active.font);
}

static bool overlaps(ThemeBox a, ThemeBox b)
{
    return a.width && b.width && a.x < b.x + b.width && b.x < a.x + a.width &&
           a.y < b.y + b.height && b.y < a.y + a.height;
}

static void composition_bounds(void)
{
    app_category(&app, CATEGORY_GAMES);
    app.browser_style = BROWSER_CLASSIC;
    app.detail_tab = 0;
    app.show_covers = true;
    for (unsigned style = 0; style < 4; style++) {
        app.themes.active.tab_style = style;
        ThemeBox panel = theme_scene_panel(&app.themes.active, "Adventure");
        const FontPack *heading = app.themes.active.custom_heading ? &app.themes.active.heading_font
                                                                   : &app.themes.active.font;
        int text_height = (int)font_height(heading);
        assert(panel.width >= 24 && panel.width <= 244);
        assert(panel.x == (256 - panel.width) / 2);
        assert(panel.height == (style == 1 ? text_height + 8 : 34));
        if (style != 1) {
            assert(panel.x == 6 && panel.width == 244);
            assert(panel.y >= 119);
            assert(text_height + (int)font_height(&app.themes.active.font) + 2 <= panel.height);
        } else {
            ThemeBox long_title = theme_scene_panel(
                &app.themes.active,
                "This is a deliberately long title that needs the full available screen width");
            assert(long_title.x == 6 && long_title.width == 244);
            assert(panel.width < long_title.width);
        }
        assert(panel.y + panel.height <= (style == 1 ? 144 : 155) - 2);
    }
    for (unsigned layout = TOP_SPOTLIGHT; layout < TOP_LAYOUT_COUNT; layout++)
        for (unsigned position = 0; position < 3; position++)
            for (unsigned style = 0; style < 4; style++) {
                app.themes.active.top_layout = layout;
                app.themes.active.tabs_position = position;
                app.themes.active.tab_style = style;
                ThemeComposition c = theme_composition(&app.themes.active);
                ThemeBox dock = {0, c.tabs_y, 256, c.tabs_height};
                ThemeBox frame = {c.artwork.x - 2, c.artwork.y - 2, c.artwork.width + 4,
                                  c.artwork.height + 4};
                assert(frame.x >= 0 && frame.x + frame.width <= 256);
                assert(frame.y >= 25 && frame.y + frame.height <= 176);
                assert(!overlaps(frame, dock) && !overlaps(c.title, dock));
                assert(!overlaps(frame, c.title) && !overlaps(c.information, dock));
                assert(!overlaps(frame, c.information));
                app.artwork.ready = false;
                draw();
                memcpy(stationary_rows, top.pixels, sizeof stationary_rows);
                app.artwork.ready = true;
                strcpy(app.artwork.source, "Sidecar PNG");
                app.artwork.width = 96;
                for (int height = 16; height <= 104; height += 88) {
                    app.artwork.height = height;
                    draw();
                    assert(!memcmp(stationary_rows + c.tabs_y * 256, top.pixels + c.tabs_y * 256,
                                   c.tabs_height * 256 * sizeof *top.pixels));
                }
            }
    app.themes.active.tabs_position = 0;
}

static int luminance(uint16_t color)
{
    return (3 * (color & 31) + 6 * ((color >> 5) & 31) + ((color >> 10) & 31)) / 10;
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *ids[] = {"folio", "nocturne", "tide",   "phosphor", "eclipse", "prism",
                         "ember", "glacier",  "garnet", "copper",   "slate"};
    int views[] = {BROWSER_LIST, BROWSER_EXTENDED, BROWSER_GRID,     BROWSER_CLASSIC,
                   BROWSER_GRID, BROWSER_GRID,     BROWSER_EXTENDED, BROWSER_GRID,
                   BROWSER_LIST, BROWSER_CLASSIC,  BROWSER_CLASSIC};
    int sizes[] = {ICON_SMALL, ICON_SMALL, ICON_LARGE, ICON_SMALL, ICON_LARGE, ICON_LARGE,
                   ICON_LARGE, ICON_LARGE, ICON_SMALL, ICON_SMALL, ICON_SMALL};
    int columns[] = {4, 4, 3, 4, 2, 4, 4, 3, 4, 4, 4};
    int padding[] = {0, 2, 6, 0, 12, 0, 4, 4, 2, 0, 0};
    for (unsigned theme = 0; theme < sizeof ids / sizeof *ids; theme++) {
        app_init(&app, argv[1], true, true);
        ThemePackage previous = app.themes.active;
        int previous_view = app.browser_style, previous_size = app.icon_size;
        choose(ids[theme]);
        for (int icon = 0; icon < THEME_ICON_COUNT; icon++)
            assert(themes_icon(&app.themes.candidate, icon));
        draw();
        themes_cancel(&app);
        assert(!memcmp(&previous, &app.themes.active, sizeof previous));
        assert(app.browser_style == previous_view && app.icon_size == previous_size);
        app.browser_style = BROWSER_CLASSIC;
        app.icon_size = ICON_SMALL;
        choose(ids[theme]);
        themes_apply(&app);
        assert(!strcmp(app.theme_id, ids[theme]) && app.browser_style == views[theme]);
        assert(app.icon_size == sizes[theme]);
        assert(app.themes.active.external_font);
        if (theme == 1 || theme == 4 || (theme >= 6 && theme <= 8))
            assert(app.themes.active.font.glyph_count == FONT_GLYPHS);
        assert(app.themes.active.row_padding == padding[theme]);
        app.grid_zoom = GRID_ZOOM_THEME;
        if (sizes[theme] == ICON_LARGE && views[theme] == BROWSER_GRID)
            assert(layout_grid_columns(&app) == columns[theme]);
        for (int screen = 0; screen < 2; screen++) {
            themes_background_draw(&app.themes.active, screen, top.pixels);
            bool varied = false;
            for (int pixel = 1; pixel < 256 * 192; pixel++)
                varied |= top.pixels[pixel] != top.pixels[0];
            assert(varied == (*app.themes.active.backgrounds[screen] != 0));
        }
        ThemePalette original_palette = app.themes.active.palette;
        uint16_t resolved[THEME_ACCENT_COUNT];
        for (int accent = 0; accent < THEME_ACCENT_COUNT; accent++) {
            app.accent_index = accent;
            themes_accent_override(&app);
            assert(strlen(themes_accent_name(accent)) <= 6);
            char value[16];
            app.advanced_settings = true;
            settings_value(&app, settings_option(&app, 0, 0), value, sizeof value);
            assert(!strcmp(value, themes_accent_name(accent)));
            ThemePalette palette = app.themes.active.palette;
            assert(abs(luminance(palette.accent) - luminance(palette.bg)) >= 8);
            assert(abs(luminance(palette.ink) - luminance(palette.accent)) >= 8);
            resolved[accent] = palette.accent;
            for (int earlier = 0; earlier < accent; earlier++)
                assert(resolved[accent] != resolved[earlier]);
        }
        assert(app_save(&app));
        app_init(&restored, argv[1], true, true);
        assert(restored.accent_index == THEME_ACCENT_COUNT - 1);
        assert(restored.themes.active.palette.accent == resolved[THEME_ACCENT_COUNT - 1]);
        assert(appearance_save(&app, 2));
        app.accent_index = 0;
        themes_accent_override(&app);
        assert(appearance_load(&app, 2));
        assert(app.accent_index == THEME_ACCENT_COUNT - 1);
        app.accent_index = 0;
        app.theme_accent_override = false;
        app.themes.active.palette = original_palette;
        assert(app_save(&app));
        app_init(&restored, argv[1], true, true);
        assert(!strcmp(restored.theme_id, ids[theme]) && restored.browser_style == views[theme]);
        app.audio.mode = MUSIC_THEME;
        app.audio.effects_enabled = true;
        audio_reload(&app);
        /* Every bundled pack now supplies arranged music. Its length varies by
         * recording, but decoded PCM must remain bounded and DS-word aligned. */
        assert(app.audio.music.samples && !*app.audio.status);
        assert(app.audio.music.bytes > 0 && app.audio.music.bytes <= 1024 * 1024);
        assert(app.audio.music.bytes % 4 == 0);
        for (int sound = 0; sound < 3; sound++) {
            if (*app.themes.active.sounds[sound])
                assert(app.audio.effects[sound].samples && app.audio.effects[sound].bytes);
            else
                assert(!app.audio.effects[sound].samples);
            audio_free_clip(&app.audio.effects[sound]);
        }
        audio_free_clip(&app.audio.music);
        /* Artwork, its frame and the placeholder card must stay out of the
         * icon dock. Changing only the preview must leave every dock pixel intact. */
        app_category(&app, CATEGORY_GAMES);
        app.themes.active.top_layout = 2;
        app.themes.active.tab_style = 1;
        app.detail_tab = 0;
        app.show_covers = true;
        Artwork previous_artwork = app.artwork;
        app.artwork.ready = false;
        draw();
        memcpy(stationary_rows, top.pixels, sizeof stationary_rows);
        app.artwork.ready = true;
        app.artwork.width = 96;
        for (unsigned pixel = 0; pixel < 96 * 104; pixel++)
            app.artwork.pixels[pixel] = 0x83e0;
        for (int height = 16; height <= 104; height += 88) {
            app.artwork.height = height;
            draw();
            assert(!memcmp(stationary_rows + 144 * 256, top.pixels + 144 * 256,
                           32 * 256 * sizeof *top.pixels));
        }
        app.artwork = previous_artwork;
        /* Shared script faces must remain usable with every theme's body/heading metrics. */
        script_fonts_prepare_text("本体設定");
        assert(font_advance(&app.themes.active.font, 0x672c) == 12);
        /* Shared geometry must still fit with every personal view/size override. */
        for (int category = 0; category <= CATEGORY_SYSTEM; category++) {
            app_category(&app, category);
            char saved_name[256] = "";
            if (app.entry_count) {
                strcpy(saved_name, app.entries[0].name);
                strcpy(app.entries[0].name, "本体設定 Japanese long title for clipping checks.nds");
            }
            for (int view = 0; view < BROWSER_STYLE_COUNT; view++)
                for (int size = 0; size < ICON_SIZE_COUNT; size++) {
                    app.browser_style = view;
                    app.icon_size = size;
                    browser_reflow(&app);
                    for (int labels = 0; labels < 2; labels++) {
                        app.show_icon_labels = labels;
                        draw();
                        for (unsigned content = 1; content < TOP_CONTENT_COUNT; content++) {
                            app.top_content = content;
                            draw();
                        }
                        app.top_content = TOP_CONTENT_THEME;
                    }
                    app.show_icon_labels = true;
                    if (!layout_is_grid(&app)) {
                        int text_height = layout_text_height(&app);
                        assert(layout_row_height(&app) >= text_height + 2);
                        if (layout_has_icons(&app))
                            assert(layout_row_height(&app) >=
                                   layout_icon_size(&app) +
                                       (themes_component(&app.themes.active, THEME_ICON_FRAME)
                                            ? 4
                                            : 2));
                        navigation_motion_tick(&app);
                        draw();
                        memcpy(stationary_rows, bottom.pixels, sizeof stationary_rows);
                        int previous_position = app.navigation_motion.focus_fixed;
                        app.navigation_motion.focus_fixed += 128;
                        draw();
                        assert(!memcmp(stationary_rows, bottom.pixels, sizeof stationary_rows));
                        app.navigation_motion.focus_fixed = previous_position;
                    }
                    for (int frame = 0; frame < 16; frame++)
                        app_tick(&app);
                    for (unsigned composition = 0; composition < TOP_LAYOUT_COUNT; composition++) {
                        app.themes.active.top_layout = composition;
                        app.themes.active.scene_cover_x = composition == 3 ? 158 : 14;
                        app.themes.active.scene_cover_y = composition == 3 ? 26 : 34;
                        app.themes.active.scene_cover_width = composition == 3 ? 96 : 48;
                        app.themes.active.scene_cover_height = composition == 3 ? 90 : 72;
                        for (int detail = 0; detail < 2; detail++) {
                            app.detail_tab = detail;
                            draw();
                        }
                        app.rail_focus = true;
                        app.rail_selected = app.tab_count - 1;
                        draw();
                        app.rail_focus = false;
                    }
                }
            if (app.entry_count)
                strcpy(app.entries[0].name, saved_name);
        }
        /* Exercise every tab presentation with long custom labels and both ends
         * of a full tab collection; renderers must never change selection. */
        int saved_count = app.tab_count;
        app.tab_count = TAB_CAP;
        for (int i = saved_count; i < TAB_CAP; i++)
            snprintf(app.tabs[i].label, sizeof app.tabs[i].label, "Long custom library label %02d",
                     i);
        app.rail_focus = true;
        app.detail_tab = 0;
        app.browser_style = BROWSER_CLASSIC;
        for (unsigned composition = 0; composition < TOP_LAYOUT_COUNT; composition++)
            for (unsigned style = 0; style < 4; style++)
                for (unsigned highlight = 0; highlight < 3; highlight++)
                    for (unsigned visible = 3; visible <= 5; visible++) {
                        app.themes.active.top_layout = composition;
                        app.themes.active.tab_style = style;
                        app.themes.active.tab_highlight = highlight;
                        app.themes.active.tab_visible = visible;
                        app.themes.active.tab_gap = 8;
                        for (int focus = 0; focus < TAB_CAP; focus += TAB_CAP - 1) {
                            app.rail_selected = focus;
                            draw();
                            assert(app.rail_selected == focus && app.tab_count == TAB_CAP);
                        }
                    }
        /* Tile captions use the sidebar text inset, including animated long
         * names. No caption pixel may escape into the frame or main workspace. */
        app.themes.active.tab_style = 1;
        app.rail_selected = TAB_CAP - 1;
        for (unsigned side = 0; side < 2; side++) {
            app.themes.active.top_layout = side;
            int caption_left = side ? 10 : 188;
            for (int motion = 0; motion < 2; motion++) {
                app.reduced_motion = motion;
                for (unsigned frame = 0; frame < 900; frame += 120) {
                    app.frame_count = app.tab_text_started_frame + frame;
                    app.tabs[TAB_CAP - 1].label[0] = 0;
                    draw();
                    memcpy(stationary_rows, top.pixels, sizeof stationary_rows);
                    strcpy(app.tabs[TAB_CAP - 1].label, "A very long custom library name");
                    draw();
                    for (int y = 144; y < 156; y++)
                        for (int x = 0; x < 256; x++)
                            if (x < caption_left || x >= caption_left + 56)
                                assert(top.pixels[y * 256 + x] == stationary_rows[y * 256 + x]);
                }
            }
        }
        app.reduced_motion = false;
        app.tab_count = saved_count;
        app.rail_focus = false;
        for (int level = -1; level <= 16; level++) {
            app.battery_level = level;
            app.battery_charging = false;
            draw();
            app.battery_charging = true;
            draw();
        }
        app.advanced_settings = true;
        settings_open(&app);
        for (int section = 0; section < SETTINGS_SECTION_COUNT; section++) {
            draw();
            settings_section(&app, 1);
        }
        settings_close(&app);
        picker_material_bounds();
        banner_preview_surface();
        preview_icon_bounds();
        composition_bounds();
        proportional_tab_numbers();
    }
    puts("PASS: shipped themes preview/cancel/apply/restart, Latin-1 font, PNG/JPEG wallpapers, "
         "audio and all browser sizes/views/settings framebuffer bounds");
    return 0;
}
