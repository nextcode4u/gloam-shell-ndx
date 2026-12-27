#include "renderer.h"
#include "app.h"
#include "artwork.h"
#include "association_editor.h"
#include "associations.h"
#include "browser.h"
#include "cheats.h"
#include "dashboard.h"
#include "game_options.h"
#include "grid.h"
#include "icons.h"
#include "inspection.h"
#include "layout.h"
#include "library_search.h"
#include "navigation_motion.h"
#include "picker.h"
#include "save_slots.h"
#include "settings.h"
#include "storage_state.h"
#include "tabs.h"
#include "theme_composition.h"
#include "theme_motion.h"
#include "themes.h"
#include "top_content.h"
#include "ui_strings.h"

#include "drawing.h"
#include "paths.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef ThemePalette Palette;

static void draw_browser_icon(const App *app, uint16_t *pixels, int index, int x, int y, int size,
                              uint16_t color);
static void draw_preview_icon(const App *app, uint16_t *pixels, int index, int x, int y, int size,
                              uint16_t color);

static void draw_library_index(const App *app, uint16_t *pixels, Palette colors, int offset)
{
    int active = browser_index_group(app, app->locations[app->category].selected);
    unsigned folders = app->entry_count ? app->library_index_counts[0] : 0;
    bool selected = active == 0 && folders;
    if (selected)
        draw_rectangle(pixels, offset + 12, 49, 154, 16, colors.accent);
    char label[40];
    snprintf(label, sizeof label, "Folders  %u", folders);
    draw_text(pixels, offset + 15, 51, label,
              selected  ? colors.ink
              : folders ? colors.text
                        : colors.line,
              21);
    for (int group = 1; group < LIBRARY_INDEX_GROUPS; group++) {
        int x = offset + 12 + ((group - 1) % 7) * 22, y = 69 + ((group - 1) / 7) * 18;
        unsigned count = app->entry_count ? app->library_index_counts[group] : 0;
        bool focused = count && group == active;
        if (focused)
            draw_rectangle(pixels, x, y, 20, 16, colors.accent);
        char letter[2] = {group == 1 ? '#' : group == 28 ? '*' : (char)('A' + group - 2), 0};
        draw_text(pixels, x + 6, y + 2, letter,
                  focused ? colors.ink
                  : count ? colors.text
                          : colors.line,
                  1);
    }
    char group_name[16];
    if (active == 0 || active == 1 || active == 28)
        snprintf(group_name, sizeof group_name, "%s",
                 active == 0   ? "Folders"
                 : active == 1 ? "Numbers"
                               : "Other");
    else
        snprintf(group_name, sizeof group_name, "%c", 'A' + active - 2);
    snprintf(label, sizeof label, "%s: %u", group_name,
             app->entry_count ? app->library_index_counts[active] : 0);
    draw_text(pixels, offset + 12, 148, app->scan_directory ? "Reading folder..." : label,
              colors.muted, 22);
    draw_text(pixels, offset + 12, 164,
              app->truncated || app->locations[app->category].batch
                  ? ui_translate(&app->language, "dialog.current_batch", "Current batch only")
                  : ui_translate(&app->language, "dialog.group_hint", "Left/right: groups"),
              colors.muted, 22);
}

/* Facts use cached entries/metadata only: no file access in rendering. */
static void draw_item_information(const App *app, uint16_t *pixels, Palette colors, ThemeBox box,
                                  const char *name, bool supplemental)
{
    const Entry *entry = app_selected(app);
    int index = app->locations[app->category].selected;
    char size[32] = "", extra[48] = "", facts[80] = "";
    const char *type = entry ? entry_type(entry)
                             : ui_translate(&app->language, "dialog.no_selection", "No selection");
    const char *storage = "SD card";
    const char *title =
        entry ? entry->name : ui_translate(&app->language, "dialog.choose_item", "Choose an item");
    const char *hint = ui_translate(&app->language, "dialog.open_selection", "A: open selection");
    if (entry) {
        /* Directory context already appears on the bottom screen. */
        if ((entry->kind == ITEM_FILE || entry->kind == ITEM_DIRECTORY) && entry->modified > 0) {
            time_t modified = (time_t)entry->modified;
            struct tm date;
            if ((int64_t)modified == entry->modified && localtime_r(&modified, &date))
                strftime(extra, sizeof extra, "Modified: %Y-%m-%d", &date);
        }
        if (!*extra)
            snprintf(extra, sizeof extra, "Favorite: %s",
                     app_is_favorite(app, entry->path) ? "Yes" : "No");
        if (entry->kind == ITEM_FILE || entry->kind == ITEM_INSTALLED_TITLE) {
            if (entry->size >= 1024 * 1024)
                snprintf(size, sizeof size, "%lu.%lu MiB", (unsigned long)(entry->size / 1048576),
                         (unsigned long)((entry->size % 1048576) * 10ULL / 1048576));
            else if (entry->size >= 1024)
                snprintf(size, sizeof size, "%lu KiB", (unsigned long)(entry->size / 1024));
            else
                snprintf(size, sizeof size, "%lu bytes", (unsigned long)entry->size);
        }
        if (entry->kind == ITEM_FILE) {
            hint = ui_translate(&app->language, "dialog.check_launch", "A: check and launch");
            if (icon_is_ds_title(entry->path)) {
                if (app->info_header_valid) {
                    snprintf(extra, sizeof extra, "ROM revision: %u", app->info_revision);
                    type = app->info_unit == 0   ? "Nintendo DS"
                           : app->info_unit == 2 ? "DSi enhanced"
                           : app->info_unit == 3 ? "DSi only"
                                                 : "Unknown DS header";
                }
                if (*app->info_title)
                    title = app->info_title;
                snprintf(facts, sizeof facts, "%s%s", *app->info_code ? "Game code: " : "",
                         *app->info_code    ? app->info_code
                         : app->info_loaded ? "Code unavailable"
                                            : "Reading metadata...");
            } else {
                const Association *choices[ASSOCIATION_CAP];
                int count = association_choices(app, entry->path, choices);
                if (count == 1) {
                    title = *choices[0]->name ? choices[0]->name : choices[0]->application;
                    snprintf(facts, sizeof facts, "%s / %s",
                             choices[0]->bootstrap || choices[0]->hbargv ? "nds-bootstrap"
                                                                         : "Direct",
                             choices[0]->use_argv || choices[0]->hbargv ? "argv" : "no argv");
                } else
                    snprintf(facts, sizeof facts, "%s",
                             count > 1 ? ui_translate(&app->language, "dialog.choose_on_launch",
                                                      "Choose app on launch")
                                       : ui_translate(&app->language, "dialog.no_association",
                                                      "No file association"));
            }
        } else if (entry->kind == ITEM_INSTALLED_TITLE && entry->target >= 0 &&
                   (unsigned)entry->target < app->installed_catalog.count) {
            const NativeTitle *native = &app->installed_catalog.titles[entry->target].title;
            storage = "NAND";
            snprintf(facts, sizeof facts, "ID %08lX%08lX", (unsigned long)native->high,
                     (unsigned long)native->low);
            hint = ui_translate(&app->language, "dialog.launch_nand", "A: launch from NAND");
        } else if (entry->kind == ITEM_SYSTEM) {
            storage = entry->target == 6 ? "Slot-1" : "NAND";
            hint =
                entry->target == 5 ? "A: Nintendo Menu"
                : entry->target == 6
                    ? ui_translate(&app->language, "dialog.launch_card", "A: launch card")
                    : ui_translate(&app->language, "dialog.launch_system", "A: launch system app");
            if (entry->target == 6 && *app->slot1.title)
                title = app->slot1.title;
        } else if (entry->kind == ITEM_DIRECTORY || entry->kind == ITEM_CATEGORY) {
            unsigned files = 0, folders = 0;
            for (int i = 0; i < app->entry_count; i++) {
                files += app->entries[i].kind == ITEM_FILE;
                folders += app->entries[i].kind == ITEM_DIRECTORY;
            }
            title = "Current browser batch";
            snprintf(facts, sizeof facts, "%u files / %u folders", files, folders);
        } else if (entry->kind == ITEM_INSTALLED_LIBRARY) {
            storage = "NAND";
            snprintf(facts, sizeof facts, "%u discovered titles", app->installed_catalog.count);
        }
    }
    const ThemePackage *theme = &app->themes.active;
    /* Give inspection its own reading surface instead of putting generic
     * sidebar text over the boxes painted into the theme's wallpaper. */
    draw_rectangle(pixels, box.x, box.y, box.width, box.height, colors.surface);
    draw_theme_component(theme, pixels, THEME_PANEL, box.x, box.y, box.width, box.height);
    int padding = theme->component_border > 6 ? theme->component_border : 6;
    int x = box.x + padding, width = box.width - 2 * padding;
    unsigned elapsed = app->selection_idle_frames;
    bool motion = !app->reduced_motion;
    int y = box.y + padding, bottom = box.y + box.height - padding;
    const FontPack *heading = theme->custom_heading ? &theme->heading_font : font_current();
    int body = (int)font_height(font_current()), step = body + 2;

    draw_clip_rows(y, bottom);
    draw_heading_scrolling(theme, pixels, x, y + ((int)font_height(heading) - FONT_HEIGHT) / 2,
                           name, colors.text, width, elapsed, motion);
    y += (int)font_height(heading) + 3;

    int icon_size = 2 * body + 2;
    if (icon_size > 32)
        icon_size = 32;
    int inset = entry ? icon_size + 6 : 0;
    if (entry)
        draw_browser_icon(app, pixels, index, x, y, icon_size, colors.accent);
    if (supplemental && *app->top.handler && entry && !icon_is_ds_title(entry->path))
        type = app->top.handler;
    draw_text_scrolling(pixels, x + inset, y, type, colors.accent, width - inset, elapsed, motion);
    char summary[56];
    snprintf(summary, sizeof summary, "%s%s%s", storage, *size ? " / " : "", size);
    draw_text_scrolling(pixels, x + inset, y + step, summary, colors.muted, width - inset, elapsed,
                        motion);
    y += step * 2 + 2;

    char credits[224];
    snprintf(credits, sizeof credits, "%s%s%s%s%s", app->top.developer,
             *app->top.developer && *app->top.genre ? " / " : "", app->top.genre,
             (*app->top.developer || *app->top.genre) && *app->top.year ? " / " : "",
             app->top.year);
    const char *lines[] = {
        app->detail_tab ? app->top.options : "",
        facts,
        extra,
        strcmp(title, name) ? title : "",
        supplemental ? app->top.title : "",
        supplemental ? credits : "",
        supplemental ? app->top.route : "",
        supplemental && !app->detail_tab ? app->top.options : "",
        supplemental ? app->top.save : "",
        supplemental
            ? (app->top.metadata_invalid ? "Invalid optional metadata" : app->top.description)
            : "",
        hint,
    };
    int footer = bottom - body;
    for (unsigned i = 0; i < sizeof lines / sizeof *lines && y + body <= footer - 2; i++) {
        if (!*lines[i])
            continue;
        draw_text_scrolling(pixels, x, y, lines[i], colors.muted, width, elapsed, motion);
        y += step;
    }
    const char *close =
        app->browser_style == BROWSER_INDEX && top_content_overview_mode(app) == TOP_CONTENT_THEME
            ? ui_translate(&app->language, "dialog.library_index", "Y: library index")
        : !app->show_covers && !supplemental && box.width == 162
            ? ui_translate(&app->language, "dialog.covers_disabled", "Covers disabled")
            : "Y: overview";
    draw_text_scrolling(pixels, x, footer, close, colors.accent, width, elapsed, motion);
    draw_clip_reset();
}

/* Tab presentation is independent of navigation state and the browser layout. */
static PlaceholderIcon tab_icon(int index)
{
    static const PlaceholderIcon icons[] = {PLACEHOLDER_SHORTCUT,    PLACEHOLDER_GAME,
                                            PLACEHOLDER_APPLICATION, PLACEHOLDER_AUDIO,
                                            PLACEHOLDER_SYSTEM,      PLACEHOLDER_FOLDER};
    return index >= 0 && index < CATEGORY_COUNT ? icons[index] : PLACEHOLDER_FOLDER;
}

static void draw_tab_icon(const ThemePackage *theme, uint16_t *pixels, int x, int y, int size,
                          int index, uint16_t color)
{
    int asset = THEME_TAB_ICON_FIRST + (index < CATEGORY_COUNT ? index : CATEGORY_COUNT);
    if (!draw_theme_icon_asset(theme, pixels, x, y, size, asset))
        draw_theme_icon(theme, pixels, x, y, size, tab_icon(index), color);
}

static uint16_t draw_tab_highlight(const ThemePackage *theme, uint16_t *pixels, Palette colors,
                                   int x, int y, int width, int height)
{
    if (theme->tab_highlight == 1) {
        draw_rectangle(pixels, x, y + height - 2, width, 2, colors.accent);
    } else if (theme->tab_highlight == 2) {
        draw_rectangle(pixels, x, y, width, 1, colors.accent);
        draw_rectangle(pixels, x, y + height - 1, width, 1, colors.accent);
        draw_rectangle(pixels, x, y, 1, height, colors.accent);
        draw_rectangle(pixels, x + width - 1, y, 1, height, colors.accent);
    } else {
        if (!draw_theme_component(theme, pixels, THEME_TAB_SELECTED, x, y, width, height))
            draw_rectangle(pixels, x, y, width, height, colors.accent);
        return themes_tab_text(theme);
    }
    return colors.text;
}

static int tab_window_start(const App *app, int focus, int visible)
{
    int start = focus - visible / 2;
    if (start > app->tab_count - visible)
        start = app->tab_count - visible;
    return start < 0 ? 0 : start;
}

static int draw_tab_number(uint16_t *pixels, int x, int y, int index, uint16_t color, int available)
{
    char number[16];
    snprintf(number, sizeof number, "%02d", index + 1);
    int width = (int)draw_text_width(number);
    if (width > available)
        width = available;
    draw_text_scrolling(pixels, x, y, number, color, width, 0, false);
    return width;
}

static void draw_context_tabs_at(const App *app, uint16_t *pixels, Palette colors, int y)
{
    const ThemePackage *theme = &app->themes.active;
    int focus = app->rail_focus ? app->rail_selected : app->category;
    unsigned elapsed = app->frame_count - app->tab_text_started_frame;
    if (theme->tab_style == 3) {
        uint16_t color = draw_tab_highlight(theme, pixels, colors, 30, y, 196, 18);
        draw_text(pixels, 10, y + 3, "<", colors.accent, 1);
        draw_text(pixels, 239, y + 3, ">", colors.accent, 1);
        char position[16];
        snprintf(position, sizeof position, "%d/%d", focus + 1, app->tab_count);
        int position_x = 218 - (int)draw_text_width(position);
        draw_text_scrolling(pixels, 38, y + 3, tabs_label(app, focus), color, position_x - 43,
                            elapsed, !app->reduced_motion);
        draw_text_scrolling(pixels, position_x, y + 3, position, color, 218 - position_x, 0, false);
        return;
    }
    int visible = theme->tab_visible, gap = theme->tab_gap;
    int width = (242 - gap * (visible - 1)) / visible;
    int position = tabs_visual_start(app, visible);
    int start = position / TAB_POSITION_SCALE;
    int shift = (position % TAB_POSITION_SCALE) * (width + gap) / TAB_POSITION_SCALE;
    /* Drawing primitives clip to the screen. Preserve the seven-pixel side
     * margins too, so partial incoming/outgoing cells cannot cover theme trim.
     * Body glyphs are at most 16 pixels high, starting three pixels below y. */
    uint16_t edges[20][14];
    if (shift)
        for (int row = 0; row < 20; row++) {
            memcpy(edges[row], pixels + (y + row) * 256, 7 * sizeof(uint16_t));
            memcpy(edges[row] + 7, pixels + (y + row) * 256 + 249, 7 * sizeof(uint16_t));
        }
    int visual = tabs_visual_focus(app);
    int selected_x = 7 + (visual - position) * (width + gap) / TAB_POSITION_SCALE;
    uint16_t selected_color = draw_tab_highlight(theme, pixels, colors, selected_x, y, width, 18);
    int colored_focus = (visual + TAB_POSITION_SCALE / 2) / TAB_POSITION_SCALE;
    for (int cell = 0; cell < visible + (shift != 0); cell++) {
        int index = start + cell;
        if (index >= app->tab_count)
            break;
        int x = 7 + cell * (width + gap) - shift;
        bool active = index == focus;
        uint16_t color = index == colored_focus ? selected_color : colors.muted;
        if (theme->tab_style == 1) {
            draw_tab_icon(theme, pixels, x + (width - 16) / 2, y + 1, 16, index, color);
        } else {
            int inset = 4;
            if (theme->tab_style == 2) {
                int number_width = draw_tab_number(pixels, x + 3, y + 3, index, color, width - 6);
                inset = 3 + number_width + 4;
            }
            draw_text_scrolling(pixels, x + inset, y + 3, tabs_label(app, index), color,
                                width - inset - 4, elapsed, active && !app->reduced_motion);
        }
    }
    if (shift)
        for (int row = 0; row < 20; row++) {
            memcpy(pixels + (y + row) * 256, edges[row], 7 * sizeof(uint16_t));
            memcpy(pixels + (y + row) * 256 + 249, edges[row] + 7, 7 * sizeof(uint16_t));
        }
    if (theme->tab_style == 1)
        draw_text_scrolling(pixels, 12, y + 20, tabs_label(app, focus), colors.text, 232, elapsed,
                            !app->reduced_motion);
}

static void draw_context_tabs(const App *app, uint16_t *pixels, Palette colors)
{
    draw_context_tabs_at(app, pixels, colors, app->themes.active.tab_style == 1 ? 144 : 155);
}

static void draw_side_tabs(const App *app, uint16_t *pixels, Palette colors, int rail)
{
    const ThemePackage *theme = &app->themes.active;
    int focus = app->rail_focus ? app->rail_selected : app->category;
    unsigned elapsed = app->frame_count - app->tab_text_started_frame;
    if (theme->tab_style == 3) {
        uint16_t color = draw_tab_highlight(theme, pixels, colors, rail + 182, 60, 65, 76);
        draw_tab_icon(theme, pixels, rail + 202, 68, 24, focus, color);
        draw_text_scrolling(pixels, rail + 186, 101, tabs_label(app, focus), color, 57, elapsed,
                            !app->reduced_motion);
        char position[16];
        snprintf(position, sizeof position, "%d/%d", focus + 1, app->tab_count);
        int position_width = (int)draw_text_width(position);
        if (position_width > 59)
            position_width = 59;
        draw_text_scrolling(pixels, rail + 182 + (65 - position_width) / 2, 119, position, color,
                            position_width, elapsed, !app->reduced_motion);
        draw_text(pixels, rail + 188, 40, "< L/R >", colors.muted, 7);
        return;
    }
    int position = theme->tab_style == 1
                       ? tab_window_start(app, focus, TAB_VISIBLE_COUNT) * TAB_POSITION_SCALE
                       : tabs_visual_start(app, TAB_VISIBLE_COUNT);
    int start = position / TAB_POSITION_SCALE;
    int shift = (position % TAB_POSITION_SCALE) * 20 / TAB_POSITION_SCALE;
    int visual = tabs_visual_focus(app);
    int colored_focus = (visual + TAB_POSITION_SCALE / 2) / TAB_POSITION_SCALE;
    draw_clip_rows(36, 156);
    uint16_t side_highlight = colors.accent;
    if (theme->tab_style != 1)
        side_highlight =
            draw_tab_highlight(theme, pixels, colors, rail + 182,
                               36 + (visual - position) * 20 / TAB_POSITION_SCALE, 65, 16);
    for (int row = 0; row < TAB_VISIBLE_COUNT + (shift != 0); row++) {
        int index = start + row;
        if (index >= app->tab_count)
            break;
        bool focused = index == focus;
        if (theme->tab_style == 1) {
            int x = rail + 181 + (row % 2) * 35, y = 38 + (row / 2) * 34;
            uint16_t color =
                focused ? draw_tab_highlight(theme, pixels, colors, x, y, 32, 32) : colors.muted;
            draw_tab_icon(theme, pixels, x + 6, y + 6, 20, index, color);
        } else {
            int y = 38 + row * 20 - shift;
            uint16_t color = index == colored_focus ? side_highlight : colors.muted;
            int inset = 188;
            if (theme->tab_style == 2) {
                int number_width = draw_tab_number(pixels, rail + 185, y, index, color, 59);
                inset = 185 + number_width + 4;
            }
            draw_text_scrolling(pixels, rail + inset, y, tabs_label(app, index), color, 244 - inset,
                                elapsed, focused && !app->reduced_motion);
        }
    }
    draw_clip_reset();
    if (theme->tab_style == 1)
        draw_text_scrolling(pixels, rail + 188, 144, tabs_label(app, focus), colors.text, 56,
                            elapsed, !app->reduced_motion);
    if (start > 0)
        draw_text(pixels, rail + 209, 24, "^", colors.muted, 1);
    if (start + TAB_VISIBLE_COUNT < app->tab_count)
        draw_text(pixels, rail + 209, 158, "v", colors.muted, 1);
}

/* Banner fallbacks are icons, not cover art. Keeping them on the icon path
 * preserves the themed card while asynchronous artwork metadata resolves. */
static bool preview_has_cover(const App *app)
{
    return app->artwork.ready && strcmp(app->artwork.source, "NDS banner") != 0;
}

static void draw_poster(const App *app, uint16_t *pixels, Palette colors)
{
    const ThemePackage *theme = &app->themes.active;
    const Entry *entry = app_selected(app);
    /* Icon docks begin at y=144; include the two-pixel artwork frame
     * when reserving space above them. Other tab styles begin at y=155. */
    int artwork_height = theme->tab_style == 1 ? 92 : 104;
    int selected = app->locations[app->category].selected;
    bool native = entry && (entry->kind == ITEM_SYSTEM || entry->kind == ITEM_INSTALLED_TITLE) &&
                  icons_for_entry(app, selected);
    if (!native && preview_has_cover(app)) {
        int width = 108, height = app->artwork.height * 108 / app->artwork.width;
        if (height > artwork_height) {
            height = artwork_height;
            width = app->artwork.width * artwork_height / app->artwork.height;
        }
        if (width < 1)
            width = 1;
        if (height < 1)
            height = 1;
        int x = 10 + (108 - width) / 2, y = 48 + (artwork_height - height) / 2;
        draw_theme_component(theme, pixels, THEME_ARTWORK_FRAME, x - 2, y - 2, width + 4,
                             height + 4);
        draw_artwork_scaled(pixels, &app->artwork, x, y, width, height, false);
    } else {
        draw_theme_component(theme, pixels, THEME_CARD, 10, 48, 108, artwork_height);
        draw_preview_icon(app, pixels, selected, 24, 48 + (artwork_height - 80) / 2, 80,
                          colors.accent);
    }
    draw_text_block(pixels, 130, 53, entry ? entry_type(entry) : "Browse", colors.accent, 112, 83);
    char size[32] = "";
    if (entry && entry->size)
        snprintf(size, sizeof size, "%lu KiB", (unsigned long)(entry->size / 1024));
    draw_text(pixels, 130, 86, size, colors.text, 16);
    draw_text(pixels, 130, 105, app->dsi_mode ? "Nintendo DSi" : "Nintendo DS", colors.muted, 16);
    draw_text(pixels, 130, 131, ui_translate(&app->language, "dialog.details_hint", "Y: details"),
              colors.muted, 16);
    draw_context_tabs(app, pixels, colors);
}

/* Theme illustration remains visible above a compact, live item inspector. */
static void draw_scene(const App *app, uint16_t *pixels, Palette colors, const char *name)
{
    const ThemePackage *theme = &app->themes.active;
    const Entry *entry = app_selected(app);
    themes_background_scene_draw(theme, pixels);
    int box_x = theme->scene_cover_x, box_y = theme->scene_cover_y;
    int box_width = theme->scene_cover_width, box_height = theme->scene_cover_height;
    if (entry && app->show_covers) {
        if (preview_has_cover(app)) {
            int width = box_width, height = app->artwork.height * width / app->artwork.width;
            if (height > box_height) {
                height = box_height;
                width = app->artwork.width * height / app->artwork.height;
            }
            if (width < 1)
                width = 1;
            if (height < 1)
                height = 1;
            int x = box_x + (box_width - width) / 2, y = box_y + (box_height - height) / 2;
            draw_theme_component(theme, pixels, THEME_ARTWORK_FRAME, x - 2, y - 2, width + 4,
                                 height + 4);
            draw_artwork_scaled(pixels, &app->artwork, x, y, width, height, false);
        } else {
            int size = box_width < box_height ? box_width : box_height;
            int x = box_x + (box_width - size) / 2, y = box_y + (box_height - size) / 2;
            draw_theme_component(theme, pixels, THEME_CARD, x - 2, y - 2, size + 4, size + 4);
            draw_preview_icon(app, pixels, app->locations[app->category].selected, x, y, size,
                              colors.accent);
        }
    }
    ThemeBox panel = theme_scene_panel(theme, name);
    const FontPack *heading = theme->custom_heading ? &theme->heading_font : &theme->font;
    int heading_height = (int)font_height(heading);
    if (!draw_theme_component(theme, pixels, THEME_PANEL, panel.x, panel.y, panel.width,
                              panel.height))
        draw_rectangle(pixels, panel.x, panel.y, panel.width, panel.height, colors.bg);
    int padding = theme->tab_style == 1
                      ? 4
                      : (panel.height - heading_height - (int)font_height(&theme->font) - 2) / 2;
    int title_y = panel.y + padding + (heading_height - FONT_HEIGHT) / 2;
    draw_heading_scrolling(theme, pixels, panel.x + 6, title_y, name, colors.text, panel.width - 12,
                           app->selection_idle_frames, !app->reduced_motion);
    char facts[80];
    if (entry && entry->size)
        snprintf(facts, sizeof facts, "%s / %lu KiB", entry_type(entry),
                 (unsigned long)(entry->size / 1024));
    else
        snprintf(facts, sizeof facts, "%s / Y: details", entry ? entry_type(entry) : "Browse");
    if (theme->tab_style != 1)
        draw_text_scrolling(pixels, 12, panel.y + padding + 2 + heading_height, facts, colors.muted,
                            232, app->selection_idle_frames, !app->reduced_motion);
    draw_context_tabs(app, pixels, colors);
}

/* Every region comes from the shared composition bounds. Native banners keep
 * their card surface even after asynchronous artwork resolution. */
static void draw_composition(const App *app, uint16_t *pixels, Palette colors, const char *name,
                             unsigned layout)
{
    const ThemePackage *theme = &app->themes.active;
    ThemeComposition composition = theme_composition_for_layout(theme, layout);
    ThemeBox box = composition.artwork, title = composition.title;
    const Entry *entry = app_selected(app);
    int selected = app->locations[app->category].selected;
    bool native = entry && (entry->kind == ITEM_SYSTEM || entry->kind == ITEM_INSTALLED_TITLE) &&
                  icons_for_entry(app, selected);
    if (!native && preview_has_cover(app)) {
        int width = box.width, height = app->artwork.height * width / app->artwork.width;
        if (height > box.height) {
            height = box.height;
            width = app->artwork.width * height / app->artwork.height;
        }
        if (width < 1)
            width = 1;
        if (height < 1)
            height = 1;
        int x = box.x + (box.width - width) / 2, y = box.y + (box.height - height) / 2;
        draw_theme_component(theme, pixels, THEME_ARTWORK_FRAME, x - 2, y - 2, width + 4,
                             height + 4);
        draw_artwork_scaled(pixels, &app->artwork, x, y, width, height, false);
    } else {
        if (!draw_theme_component(theme, pixels, THEME_CARD, box.x, box.y, box.width, box.height))
            draw_rectangle(pixels, box.x, box.y, box.width, box.height, colors.surface);
        int size = (box.width < box.height ? box.width : box.height) - 12;
        if (size > 80)
            size = 80;
        int x = box.x + (box.width - size) / 2, y = box.y + (box.height - size) / 2;
        draw_preview_icon(app, pixels, selected, x, y, size, colors.accent);
    }
    draw_heading_scrolling(theme, pixels, title.x, title.y + 2, name, colors.text, title.width,
                           app->selection_idle_frames, !app->reduced_motion);
    ThemeBox info = composition.information;
    if (info.width) {
        draw_text_block(pixels, info.x, info.y, entry ? entry_type(entry) : "Browse", colors.accent,
                        info.width, info.y + (info.height < 28 ? info.height : 28));
        char size[32] = "";
        if (entry && entry->size)
            snprintf(size, sizeof size, "%lu KiB", (unsigned long)(entry->size / 1024));
        if (info.height >= 42)
            draw_text(pixels, info.x, info.y + 30, size, colors.text, info.width / FONT_WIDTH);
        if (info.height >= 60)
            draw_text(pixels, info.x, info.y + 48,
                      entry && (entry->kind == ITEM_INSTALLED_TITLE || entry->kind == ITEM_SYSTEM)
                          ? "System title"
                          : "SD card",
                      colors.muted, info.width / FONT_WIDTH);
        if (info.height >= 78)
            draw_text(pixels, info.x, info.y + 66,
                      ui_translate(&app->language, "dialog.details_hint", "Y: details"),
                      colors.muted, info.width / FONT_WIDTH);
    }
    draw_context_tabs_at(app, pixels, colors, composition.tabs_y);
}

static void draw_top_screen(const App *app, uint16_t *pixels, Palette colors, const char *clock)
{
    const ThemePackage *theme = &app->themes.active;
    bool supplemental = top_content_overview_mode(app) != TOP_CONTENT_THEME;
    unsigned layout = top_content_layout(app);
    int offset = layout == TOP_SIDEBAR_LEFT ? 78 : 0;
    int rail = layout == TOP_SIDEBAR_LEFT ? -178 : 0;
    bool scene = layout == TOP_SCENE && app->browser_style != BROWSER_INDEX;
    bool poster = layout == TOP_POSTER && app->show_covers && app->browser_style != BROWSER_INDEX;
    bool composed =
        layout >= TOP_SPOTLIGHT && app->show_covers && app->browser_style != BROWSER_INDEX;
    themes_background_draw(&app->themes.active, 0, pixels);
    draw_theme_chrome(&app->themes.active, pixels, 22);
    draw_heading_scrolling(theme, pixels, 10, 7, app->recovery_mode ? "RECOVERY" : theme->header,
                           themes_header_color(theme, colors.text),
                           *theme->ambient_path ? 122 : 138, app->frame_count,
                           !app->reduced_motion);
    draw_theme_ambient(app, pixels);
    draw_theme_status(app, pixels);
    char tab_position[16];
    snprintf(tab_position, sizeof tab_position, "%d/%d", app->category + 1, app->tab_count);
    draw_text(pixels, 205, 7, tab_position, themes_header_color(theme, colors.muted), 6);
    if (!theme->minimal_chrome)
        draw_rectangle(pixels, 10, 23, 236, 1, colors.line);
    if (!supplemental && !poster && !scene && !composed && !theme->minimal_chrome)
        draw_rectangle(pixels, offset ? 78 : 174, 33, 1, 133, colors.line);
    const Entry *entry = app_selected(app);
    const char *name =
        entry ? entry->name
        : app->storage_ready
            ? ui_translate(&app->language, "dialog.nothing_here", "Nothing here yet")
            : ui_translate(&app->language, "dialog.sd_unavailable", "SD card unavailable");
    if (entry && entry->kind == ITEM_SYSTEM && entry->target == 6 && app->slot1.icon.ready &&
        *app->slot1.title)
        name = app->slot1.title;
    bool information =
        app->detail_tab ||
        (!app->show_covers && app->browser_style != BROWSER_INDEX && !supplemental && !scene);
    if (!information && !supplemental && !scene && !composed)
        draw_heading_scrolling(theme, pixels, offset + 12, 31, name, colors.text,
                               poster ? 232 : 154, app->selection_idle_frames,
                               !app->reduced_motion);
    if (information) {
        ThemeBox panel = {offset + 9, 30, 162, 142};
        if (supplemental || scene || poster || composed) {
            int tabs_y = theme->tab_style == 1 ? 144 : 155;
            int top = 26, bottom = tabs_y - 4;
            if (composed && !supplemental) {
                ThemeComposition bounds = theme_composition_for_layout(theme, layout);
                tabs_y = bounds.tabs_y;
                if (tabs_y < 100) {
                    top = tabs_y + bounds.tabs_height + 4;
                    bottom = 173;
                } else {
                    bottom = tabs_y - 4;
                }
            }
            panel = (ThemeBox){6, top, 244, bottom - top};
            draw_item_information(app, pixels, colors, panel, name, supplemental);
            draw_context_tabs_at(app, pixels, colors, tabs_y);
        } else {
            draw_item_information(app, pixels, colors, panel, name, false);
        }
    } else if (supplemental) {
        top_content_render(app, pixels, draw_preview_icon);
        draw_context_tabs(app, pixels, colors);
    } else if (composed) {
        draw_composition(app, pixels, colors, name, layout);
    } else if (scene) {
        draw_scene(app, pixels, colors, name);
    } else if (poster) {
        draw_poster(app, pixels, colors);
    } else if (app->browser_style == BROWSER_INDEX) {
        draw_library_index(app, pixels, colors, offset);
    } else {
        int x = offset + 15, y = 53, w = 96, h = 104;
        int selected = app->locations[app->category].selected;
        bool native = entry && (entry->kind == ITEM_SYSTEM || entry->kind == ITEM_INSTALLED_TITLE);
        if (!native && preview_has_cover(app)) {
            w = app->artwork.width;
            h = app->artwork.height;
            if (w == 32 && h == 32) {
                w = h = 64;
            }
            x = offset + 15 + (96 - w) / 2;
            y = 53 + (104 - h) / 2;
            if (!draw_theme_component(theme, pixels, THEME_ARTWORK_FRAME, x - 2, y - 2, w + 4,
                                      h + 4))
                draw_rectangle(pixels, x + 3, y + 3, w, h, colors.line);
            draw_artwork_scaled(pixels, &app->artwork, x, y, w, h, false);
        } else {
            if (!draw_theme_component(theme, pixels, THEME_CARD, x, y, w, h)) {
                draw_rectangle(pixels, x + 3, y + 3, w, h, colors.line);
                draw_rectangle(pixels, x, y, w, h, colors.surface);
                draw_rectangle(pixels, x, y, 3, h, colors.accent);
            }
            /* One footprint for theme, native and associated icons. Keep both
             * caption lines inside the card, including taller theme fonts. */
            int padding = theme->component_border > 4 ? theme->component_border : 4;
            int text_height = (int)font_height(font_current());
            int suffix_y = y + h - padding - text_height;
            int label_y = suffix_y - text_height - 2;
            int outer = label_y - 2 - (y + padding);
            if (outer > w - 2 * padding)
                outer = w - 2 * padding;
            if (outer > 68)
                outer = 68;
            draw_preview_icon(app, pixels, selected, x + (w - outer) / 2 + 2, y + padding + 2,
                              outer - 4, colors.accent);
            EntryFileType type = entry_file_type(entry);
            bool title =
                entry && (native || (entry->kind == ITEM_FILE && icon_is_ds_title(entry->path)));
            const char *label =
                title ? (entry->kind == ITEM_INSTALLED_TITLE           ? "NAND TITLE"
                         : entry->kind == ITEM_FILE                    ? "TITLE ICON"
                         : entry->target == 6 && app->slot1.icon.ready ? "CARD ICON"
                                                                       : "SYSTEM ICON")
                : !app->artwork_resolved && app->selection_idle_frames >= 7
                    ? "LOADING"
                    : placeholder_label(type.icon);
            draw_text_scrolling(pixels, x + padding, label_y, label,
                                title ? colors.muted : colors.text, w - 2 * padding,
                                app->selection_idle_frames, !app->reduced_motion);
            char suffix[9] = "";
            if (entry && entry->kind == ITEM_FILE) {
                const char *extension = path_extension(entry->name);
                for (int i = 0; i < 8 && extension[i]; i++)
                    suffix[i] = (char)toupper((unsigned char)extension[i]);
            }
            draw_text_scrolling(pixels, x + padding, suffix_y, suffix, colors.muted,
                                w - 2 * padding, app->selection_idle_frames, !app->reduced_motion);
        }
        /* Preserve the theme's readable font: type labels such as SYSTEM APP
         * wrap inside the metadata column instead of becoming SYSTE.. . */
        draw_text_block(pixels, offset + 119, 59, entry ? entry_type(entry) : "BROWSE",
                        colors.accent, 49, 96);
        if (entry && (entry->kind == ITEM_FILE || entry->kind == ITEM_INSTALLED_TITLE) &&
            entry->size) {
            char b[24];
            if (entry->size > 1024 * 1024)
                snprintf(b, sizeof b, "%lu MB", (unsigned long)(entry->size / (1024 * 1024)));
            else
                snprintf(b, sizeof b, "%lu KB", (unsigned long)(entry->size / 1024));
            draw_text(pixels, offset + 119, 97, b, colors.text, 7);
        }
        draw_text(pixels, offset + 119, 115, app->dsi_mode ? "DSi" : "DS", colors.muted, 7);
        draw_text(pixels, offset + 119, 131,
                  entry && app_is_favorite(app, entry->path) ? "STARRED"
                  : entry && entry->kind == ITEM_SYSTEM ? (entry->target == 6 ? "SLOT-1" : "NAND")
                  : entry && (entry->kind == ITEM_INSTALLED_TITLE ||
                              entry->kind == ITEM_INSTALLED_LIBRARY)
                      ? "NAND"
                      : "SD CARD",
                  colors.muted, 8);
        bool installed_library = app->category == CATEGORY_SYSTEM && app->installed_open;
        draw_text_scrolling(pixels, offset + 12, 164,
                            installed_library    ? app->installed_catalog.status
                            : app->title[0]      ? app->title
                            : app->artwork.ready ? app->artwork.source
                                                 : "Y: item details",
                            colors.muted, 154,
                            app->selection_idle_frames * (installed_library ? 3u : 1u),
                            !app->reduced_motion);
    }
    if (!supplemental && !poster && !scene && !composed)
        draw_side_tabs(app, pixels, colors, rail);
    if (!theme->minimal_chrome)
        draw_rectangle(pixels, 10, 176, 236, 1, colors.line);
    const char *mode = app->dsi_mode ? "DSi" : "DS";
    const char *storage = app->storage_ready ? "SD OK" : "NO SD";
    int mode_x = 246 - (int)draw_text_width(mode);
    int storage_x = mode_x - 9 - (int)draw_text_width(storage);
    int clock_width = (int)draw_text_width(clock);
    if (clock_width > storage_x - 14)
        clock_width = storage_x - 14;
    int hint_x = 10 + clock_width + 8;
    int preferred_hint = app->clock_12_hour ? 76 : 54;
    if (hint_x < preferred_hint)
        hint_x = preferred_hint;
    uint16_t footer = themes_footer_color(theme, colors.muted);
    draw_text_scrolling(pixels, 10, 179, clock, footer, clock_width, 0, false);
    draw_text_scrolling(pixels, hint_x, 179, ui_text(&app->language, UI_TAB_HINT), footer,
                        storage_x - hint_x - 8, app->frame_count, !app->reduced_motion);
    draw_text_scrolling(
        pixels, storage_x, 179, storage,
        themes_footer_color(theme, app->storage_ready ? colors.accent : colors.muted),
        mode_x - storage_x - 9, 0, false);
    draw_text_scrolling(pixels, mode_x, 179, mode, footer, 246 - mode_x, 0, false);
}
static void draw_overlay(const App *app, uint16_t *pixels, Palette colors)
{
    if (app->panel == PANEL_NONE)
        return;
    int y = layout_panel_top(app);
    int height = app->panel == PANEL_QUICK || app->panel == PANEL_ACTIONS ? 156 : 141;
    int footer = y + height - 20;
    int visible = height < 192 - y ? height : 192 - y;
    if (!draw_theme_component(&app->themes.active, pixels, THEME_PANEL, 4, y, 248, visible)) {
        draw_rectangle(pixels, 4, y + 3, 248, visible, draw_rgb555(5, 8, 13));
        draw_rectangle(pixels, 4, y, 248, visible, colors.surface);
        draw_rectangle(pixels, 4, y, 248, 2, colors.accent);
    }
    bool paged = app->panel == PANEL_ACTIONS;
    ItemActionPage page = paged ? app_action_page(app) : ACTION_PAGE_ITEM;
    const char *title;
    if (paged) {
        const char *pages[ACTION_PAGE_COUNT] = {
            [ACTION_PAGE_ITEM] =
                ui_translate(&app->language, "dialog.actions_item", "Item & artwork"),
            [ACTION_PAGE_LAUNCH] =
                ui_translate(&app->language, "dialog.actions_launch", "Launch options"),
            [ACTION_PAGE_BROWSE] =
                ui_translate(&app->language, "dialog.actions_browse", "Browse & shortcuts"),
        };
        title = pages[page];
        char counter[16];
        snprintf(counter, sizeof counter, "%u/%u", (unsigned)page + 1, (unsigned)ACTION_PAGE_COUNT);
        int width = (int)draw_text_width(counter);
        draw_text(pixels, 242 - width, y + 10, counter, colors.muted, 7);
    } else
        title = app->panel == PANEL_QUICK
                    ? ui_translate(&app->language, "dialog.quick_controls", "QUICK CONTROLS")
                : app->panel == PANEL_INFO
                    ? ui_translate(&app->language, "dialog.item_details", "ITEM DETAILS")
                    : "GLOAM SHELL NDX";
    draw_heading(&app->themes.active, pixels, 14, y + 9, title, colors.accent, paged ? 188 : 210);
    if (app->panel == PANEL_MESSAGE) {
        draw_text_block(pixels, 14, y + 29, app->message, colors.text, 228, footer - 3);
        draw_text(pixels, 14, footer,
                  ui_translate(&app->language, "dialog.close_hint", "A / B  close"), colors.muted,
                  30);
        return;
    }
    if (app->panel == PANEL_INFO) {
        const Entry *entry = app_selected(app);
        draw_text_block(pixels, 14, y + 29,
                        entry ? entry->path
                              : ui_translate(&app->language, "dialog.no_selection", "No selection"),
                        colors.text, 228, y + 96);
        draw_text(pixels, 14, y + 99, entry ? entry_type(entry) : "", colors.accent, 36);
        draw_text(pixels, 14, footer,
                  inspection_available(app)
                      ? "Left/right: why  B: back"
                      : ui_translate(&app->language, "dialog.close_hint", "A / B  close"),
                  colors.muted, 30);
        return;
    }
    const char *quick[] = {
        ui_translate(&app->language, "setting.accent.label", "Accent"),
        ui_translate(&app->language, "setting.motion.label", "Reduced motion"),
        ui_translate(&app->language, "setting.speed.label", "Scroll speed"),
        ui_translate(&app->language, "setting.icons.label", "Icon size"),
        ui_translate(&app->language, "setting.view.label", "Browser view"),
        ui_translate(&app->language, "dialog.open_dashboard", "Open dashboard"),
        ui_translate(&app->language, "dialog.system_apps", "System applications"),
        ui_translate(&app->language, "dialog.return_menu", "Return to DSi System Menu"),
        ui_translate(&app->language, "dialog.save_preferences", "Save preferences"),
        ui_translate(&app->language, "dialog.all_settings", "All settings"),
        ui_translate(&app->language, "dialog.search_library", "Search library")};
    const Entry *entry = app_selected(app);
    const char *actions[] = {
        entry && (entry->kind == ITEM_DIRECTORY || entry->kind == ITEM_CATEGORY ||
                  entry->kind == ITEM_INSTALLED_LIBRARY)
            ? "Open"
            : "Launch",
        entry && app_is_favorite(app, entry->path)
            ? ui_translate(&app->language, "dialog.remove_favorite", "Remove favorite")
            : ui_translate(&app->language, "dialog.add_favorite", "Add favorite"),
        ui_translate(&app->language, "dialog.inspect_item", "Inspect item / path"),
        ui_translate(&app->language, "dialog.choose_cover", "Choose cover image"),
        ui_translate(&app->language, "dialog.clear_cover", "Clear cover assignment"),
        ui_translate(&app->language, "dialog.choose_handler", "Choose app for this file"),
        ui_translate(&app->language, "dialog.clear_handler", "Clear application choice"),
        ui_translate(&app->language, "dialog.edit_associations", "Edit file associations"),
        ui_translate(&app->language, "dialog.title_options", "Title options"),
        ui_translate(&app->language, "dialog.title_cheats", "Title cheats"),
        ui_translate(&app->language, "dialog.locate_target", "Locate missing target"),
        ui_translate(&app->language, "dialog.remove_shortcut", "Remove shortcut"),
        ui_translate(&app->language, "dialog.next_batch", "Next folder batch"),
        ui_translate(&app->language, "dialog.previous_batch", "Previous folder batch"),
        ui_translate(&app->language, "dialog.choose_icon", "Choose browser icon"),
        ui_translate(&app->language, "dialog.clear_icon", "Clear browser icon"),
        [ACTION_SEARCH] = ui_translate(&app->language, "dialog.search_library", "Search library"),
        [ACTION_CHOOSE_TAB] = ui_translate(&app->language, "dialog.choose_tab", "Choose tab"),
        [ACTION_LAUNCH_SUMMARY] =
            ui_translate(&app->language, "dialog.launch_summary", "Launch settings"),
        [ACTION_SAVE_SLOTS] = "Save slots",
        [ACTION_LAUNCH_LOGGED] =
            ui_translate(&app->language, "dialog.launch_logged", "Launch once with logging")};
    int count = paged ? app_action_count(page) : QUICK_CONTROL_COUNT;
    int selected_row = paged ? app_action_row(app) : app->panel_selection;
    int scroll = paged ? 0 : app->panel_scroll;
    DrawList list = draw_list_begin(app, selected_row, scroll, layout_panel_list_top(app),
                                    UI_PANEL_ROW_HEIGHT, UI_PANEL_VISIBLE_ROWS, true);
    draw_list_paint(&list, &app->themes.active, pixels, selected_row, count, UI_PANEL_LIST_LEFT,
                    UI_PANEL_LIST_WIDTH, false);
    for (int visible = 0; visible < list.rows; visible++) {
        int index = list.first + visible;
        if (index >= count)
            break;
        int i = paged ? (int)app_action_at(page, index) : index;
        int row = draw_list_text_y(&list, index);
        bool enabled = app->panel == PANEL_QUICK || app->action_enabled[i];
        bool selected = index == selected_row;
        bool has_value = app->panel == PANEL_QUICK && i <= QUICK_BROWSER_STYLE;
        uint16_t ink = selected  ? themes_selection_text(&app->themes.active)
                       : enabled ? colors.text
                                 : colors.muted;
        draw_text_scrolling(pixels, 16, row, app->panel == PANEL_QUICK ? quick[i] : actions[i], ink,
                            has_value ? 162 : 217, app->selection_idle_frames,
                            selected && !app->reduced_motion);
        if (!enabled)
            draw_text(pixels, 239, row, "-", ink, 1);
        if (has_value) {
            const char *value = "";
            switch (i) {
            case QUICK_ACCENT:
                value = *app->themes.active.id && !app->theme_accent_override
                            ? ui_translate(&app->language, "value.theme", "Theme")
                            : themes_accent_name(app->accent_index);
                break;
            case QUICK_REDUCED_MOTION:
                value = app->reduced_motion ? ui_translate(&app->language, "value.on", "On")
                                            : ui_translate(&app->language, "value.off", "Off");
                break;
            case QUICK_SCROLL_SPEED: {
                const char *values[] = {ui_translate(&app->language, "value.slow", "Slow"),
                                        ui_translate(&app->language, "value.normal", "Normal"),
                                        ui_translate(&app->language, "value.fast", "Fast")};
                value = values[app->scroll_speed];
                break;
            }
            case QUICK_ICON_SIZE:
                value = !layout_has_icons(app)
                            ? ui_translate(&app->language, "value.hidden", "Hidden")
                        : app->icon_size == ICON_LARGE
                            ? ui_translate(&app->language, "value.large", "Large")
                        : app->icon_size == ICON_MEDIUM
                            ? ui_translate(&app->language, "value.medium", "Medium")
                            : ui_translate(&app->language, "value.small", "Small");
                break;
            case QUICK_BROWSER_STYLE: {
                const char *values[] = {ui_translate(&app->language, "value.classic", "Classic"),
                                        ui_translate(&app->language, "value.extended", "Extended"),
                                        ui_translate(&app->language, "value.list", "List"),
                                        ui_translate(&app->language, "value.grid", "Grid"),
                                        ui_translate(&app->language, "value.shelf", "Shelf"),
                                        ui_translate(&app->language, "value.index", "Index")};
                value = values[app->browser_style];
                break;
            }
            }
            draw_text_scrolling(pixels, 186, row, value,
                                selected                                         ? ink
                                : i == QUICK_ICON_SIZE && !layout_has_icons(app) ? colors.muted
                                                                                 : colors.accent,
                                57, app->selection_idle_frames, selected && !app->reduced_motion);
        }
    }
    draw_clip_reset();
    if (app->panel == PANEL_QUICK) {
        if (app->panel_scroll > 0)
            draw_theme_arrow(&app->themes.active, pixels, 232, y + 9, THEME_ARROW_UP, colors.muted);
        if (app->panel_scroll + UI_PANEL_VISIBLE_ROWS < count)
            draw_theme_arrow(&app->themes.active, pixels, 232, footer, THEME_ARROW_DOWN,
                             colors.muted);
    }
    const char *hint =
        app->panel == PANEL_QUICK && app->panel_selection <= QUICK_BROWSER_STYLE
            ? ui_translate(&app->language, "dialog.settings_adjust", "< > change  A next  B close")
            : ui_translate(&app->language, "dialog.select_close", "A select   B close");
    if (paged)
        hint = ui_translate(&app->language, "dialog.actions_page_hint",
                            "L/R Pages A OK B Back X Search");
    if (app->panel == PANEL_QUICK && app->panel_selection == QUICK_ICON_SIZE &&
        !layout_has_icons(app))
        hint = ui_translate(&app->language, "dialog.icons_hidden", "Icons hidden in List view");
    draw_text_scrolling(pixels, 14, footer, hint, colors.muted, 228, 0, false);
}
static void draw_icon_image(const App *app, uint16_t *pixels, int index, int x, int y, int size,
                            uint16_t color)
{
    const BrowserIcon *icon = icons_for_entry(app, index);
    if (icon) {
        const uint16_t *image = icon->pixels;
        if (icon->system_fallback && app->entries[index].kind == ITEM_SYSTEM) {
            const uint16_t *themed =
                themes_icon(&app->themes.active, PLACEHOLDER_COUNT + app->entries[index].target);
            if (themed)
                image = themed;
        }
        draw_icon_bitmap(pixels, image, x, y, size);
        return;
    }
    const Entry *entry = index >= 0 && index < app->entry_count ? &app->entries[index] : NULL;
    const uint16_t *folder = themes_folder_icon(&app->themes.active, entry);
    if (folder)
        draw_icon_bitmap(pixels, folder, x, y, size);
    else
        draw_theme_icon(&app->themes.active, pixels, x, y, size, entry_file_type(entry).icon,
                        color);
}

/* Browser cells keep their existing footprint and touch geometry. */
static void draw_browser_icon(const App *app, uint16_t *pixels, int index, int x, int y, int size,
                              uint16_t color)
{
    /* Compact rows keep a one-pixel bezel inside the row border. Larger rows
     * and tiles retain the full two-pixel frame around the unscaled icon. */
    int bezel = !layout_is_grid(app) && layout_row_height(app) < size + 6 ? 1 : 2;
    draw_theme_component(&app->themes.active, pixels, THEME_ICON_FRAME, x - bezel, y - bezel,
                         size + 2 * bezel, size + 2 * bezel);
    draw_icon_image(app, pixels, index, x, y, size, color);
}

/* A preview's frame owns its border; opaque banners must not paint over it. */
static void draw_preview_icon(const App *app, uint16_t *pixels, int index, int x, int y, int size,
                              uint16_t color)
{
    const ThemePackage *theme = &app->themes.active;
    bool framed =
        draw_theme_component(theme, pixels, THEME_ICON_FRAME, x - 2, y - 2, size + 4, size + 4);
    bool card = themes_component(theme, THEME_CARD) != NULL;
    int inset = (framed || card) && theme->component_border > 2 ? theme->component_border - 2 : 0;
    if (size > 2 * inset)
        draw_icon_image(app, pixels, index, x + inset, y + inset, size - 2 * inset, color);
}

/* Fixed-size jackets on a continuous shelf. Banners remain native icons,
 * rather than becoming oversized cover artwork once their preview resolves. */
static void draw_shelf(const App *app, uint16_t *pixels, Palette colors)
{
    const Location *location = &app->locations[app->category];
    int top = layout_shelf_top(app), base = top + UI_SHELF_CARD_HEIGHT;
    draw_rectangle(pixels, 10, base, 236, 2, colors.line);
    for (int cell = layout_shelf_first_cell(app); cell < layout_shelf_end_cell(app); cell++) {
        int index = location->selected - 1 + cell;
        if (index < 0 || index >= app->entry_count)
            continue;
        int x = layout_shelf_card_x(app, cell);
        if (x + UI_SHELF_CARD_WIDTH <= 0 || x >= 256)
            continue;
        bool selected = index == location->selected;
        const Artwork *art = artwork_shelf_for_entry(app, index);
        if (!draw_theme_component(&app->themes.active, pixels,
                                  selected ? THEME_CARD_SELECTED : THEME_CARD, x, top,
                                  UI_SHELF_CARD_WIDTH, UI_SHELF_CARD_HEIGHT)) {
            draw_rectangle(pixels, x, top, UI_SHELF_CARD_WIDTH, UI_SHELF_CARD_HEIGHT,
                           colors.surface);
            draw_rectangle(pixels, x, top, UI_SHELF_CARD_WIDTH, 1, colors.line);
        }
        if (selected)
            draw_theme_focus(app, pixels, x, top, UI_SHELF_CARD_WIDTH, UI_SHELF_CARD_HEIGHT,
                             app->selection_idle_frames);
        if (app->show_covers && art && art->ready && strcmp(art->source, "NDS banner")) {
            int width = 56, height = art->height * width / art->width;
            if (height > UI_SHELF_CARD_HEIGHT - 8) {
                height = UI_SHELF_CARD_HEIGHT - 8;
                width = art->width * height / art->height;
            }
            if (width < 1)
                width = 1;
            if (height < 1)
                height = 1;
            int left = x + 4 + (56 - width) / 2, y = top + (UI_SHELF_CARD_HEIGHT - height) / 2;
            draw_artwork_scaled(pixels, art, left, y, width, height, true);
        } else {
            int size = layout_shelf_icon_size(app);
            draw_browser_icon(app, pixels, index, x + (UI_SHELF_CARD_WIDTH - size) / 2,
                              top + (UI_SHELF_CARD_HEIGHT - size) / 2, size,
                              selected ? colors.accent : colors.muted);
        }
        if (selected)
            draw_rectangle(pixels, x, base + 3, UI_SHELF_CARD_WIDTH, 2, colors.accent);
    }
    char name[256], position[24];
    snprintf(position, sizeof position, "%d / %d", location->selected + 1, app->entry_count);
    draw_text(pixels, 12, top - 14, position, colors.muted, 24);
    browser_display_name(app, &app->entries[location->selected], name);
    if (app->show_icon_labels)
        draw_text_scrolling(pixels, 12, base + 11, name, colors.text, 230,
                            app->selection_idle_frames, !app->reduced_motion);
    draw_rectangle(pixels, 12, base + 28, 232, 1, colors.line);
    int progress = app->entry_count > 1 ? 224 * location->selected / (app->entry_count - 1) : 112;
    draw_rectangle(pixels, 12 + progress, base + 27, 8, 3, colors.accent);
}

static void draw_grid(const App *app, uint16_t *pixels, Palette colors)
{
    const Location *location = &app->locations[app->category];
    int height = layout_row_height(app), size = layout_icon_size(app);
    int columns = layout_grid_columns(app), width = layout_grid_cell_width(app);
    int label_height = layout_grid_font_height(app), bezel = layout_grid_bezel(app);
    const GridPreset *preset = layout_active_grid_preset(app);
    bool labels = layout_grid_labels(app);
    bool stacked = preset->rows || app->icon_size != ICON_SMALL;
    if (preset->rows)
        size = preset->icon_size;
    int label_y = stacked ? height - label_height - 2 : (height - label_height) / 2;
    int icon_space = labels && stacked ? label_y - 2 * bezel : height - 2 * bezel;
    if (size > icon_space)
        size = icon_space;
    if (preset->rows && size > width - 2 * bezel - 2)
        size = width - 2 * bezel - 2;
    int icon_y = bezel + (icon_space - size) / 2;
    int icon_x = labels && !stacked ? 4 : (width - size) / 2;
    int label_x = stacked ? 5 : icon_x + size + bezel + 2;
    DrawList list = draw_list_begin(app, location->selected / columns, location->scroll / columns,
                                    layout_list_top(app->category), height,
                                    layout_visible_rows(app) / columns, app->panel == PANEL_NONE);
    int left = layout_grid_left(app);
    for (int cell = 0; cell < list.rows * columns; cell++) {
        int index = list.first * columns + cell;
        if (index >= app->entry_count)
            break;
        int x = left + (cell % columns) * width;
        int y = draw_list_y(&list, index / columns);
        bool selected = index == location->selected;
        bool skinned = draw_theme_component(&app->themes.active, pixels,
                                            selected ? THEME_CARD_SELECTED : THEME_CARD, x, y,
                                            width - 1, height - 1);
        if (selected && !skinned)
            draw_theme_selection(&app->themes.active, pixels, x, y, width - 1, height - 1);
        if (selected)
            draw_theme_focus(app, pixels, x, y, width - 1, height - 1, app->selection_idle_frames);
        draw_browser_icon(app, pixels, index, x + icon_x, y + icon_y, size,
                          selected ? colors.accent : colors.muted);
        if (labels) {
            char name[256];
            browser_display_name(app, &app->entries[index], name);
            draw_text_scrolling(pixels, x + label_x, y + label_y, name,
                                selected ? themes_selection_text(&app->themes.active) : colors.text,
                                width - label_x - 5, app->selection_idle_frames,
                                selected && !app->reduced_motion);
        }
    }
    draw_clip_reset();
}

static void render_content(const App *app, uint16_t *top, uint16_t *bottom, const char *clock)
{
    if (app->storage_lost) {
        storage_render(app, top, bottom);
        return;
    }
    if (app->search) {
        if (app->picker.open)
            picker_render(app, top, bottom);
        else {
            library_search_render(app, top, bottom);
            draw_overlay(app, bottom, themes_palette(app));
        }
        return;
    }
    if (app->cheats) {
        cheats_render(app, top, bottom);
        return;
    }
    if (app->game_editor.open) {
        game_editor_render(app, top, bottom);
        return;
    }
    if (app->themes.open) {
        themes_render(app, top, bottom);
        return;
    }
    if (app->picker.open) {
        picker_render(app, top, bottom);
        return;
    }
    if (app->dashboard.open) {
        dashboard_render(app, top, bottom);
        return;
    }
    if (app->association_editor.open) {
        association_editor_render(app, top, bottom);
        return;
    }
    if (app->settings.open) {
        settings_render(app, top, bottom);
        return;
    }
    if (app->panel == PANEL_LAUNCH_SUMMARY && app->inspection) {
        inspection_summary_render(app, top, bottom);
        return;
    }
    if (app->panel == PANEL_INFO && app->panel_selection && app->inspection) {
        inspection_render(app, top, bottom);
        return;
    }
    Palette colors = themes_palette(app);
    draw_top_screen(app, top, colors, clock);
    themes_background_draw(&app->themes.active, 1, bottom);
    draw_theme_chrome(&app->themes.active, bottom, layout_has_path(app->category) ? 34 : 22);
    draw_heading_scrolling(&app->themes.active, bottom, 10, 7,
                           app->category == CATEGORY_HOME && app->collection_open >= 0
                               ? app->collections.groups[app->collection_open].label
                           : app->category == CATEGORY_SYSTEM && app->installed_open
                               ? ui_text(&app->language, UI_INSTALLED_TITLES)
                               : tabs_label(app, app->category),
                           themes_header_color(&app->themes.active, colors.text),
                           app->browser_style == BROWSER_GRID ? UI_GRID_ZOOM_LEFT - 16 : 161,
                           app->frame_count - app->tab_text_started_frame, !app->reduced_motion);
    if (app->browser_style == BROWSER_GRID && app->panel == PANEL_NONE && !app->rail_focus) {
        for (int button = 0; button < 2; button++) {
            int x = UI_GRID_ZOOM_LEFT + button * UI_GRID_ZOOM_BUTTON;
            int y = (UI_GRID_ZOOM_TOP + UI_GRID_ZOOM_BOTTOM) / 2;
            if (!grid_zoom_touch_direction(app, x, y))
                continue;
            uint16_t color = themes_header_link_color(&app->themes.active);
            draw_rectangle(bottom, x + 5, y, 14, 2, color);
            if (button)
                draw_rectangle(bottom, x + 11, y - 6, 2, 14, color);
        }
    }
    draw_text_scrolling(bottom, 188, 7, ui_text(&app->language, UI_SETTINGS),
                        themes_header_link_color(&app->themes.active), 58, app->frame_count,
                        !app->reduced_motion);
    const Location *location = &app->locations[app->category];
    int list_top = layout_list_top(app->category);
    int visible_rows = layout_visible_rows(app);
    int row_height = layout_row_height(app);
    int icon_size = layout_icon_size(app);
    int list_height = layout_list_bottom(app) - list_top;
    if (layout_has_path(app->category)) {
        draw_text_scrolling(bottom, 10, 22,
                            app->scan_directory ? ui_text(&app->language, UI_READING_FOLDER)
                            : app->truncated    ? "512+ items / SELECT: folder batches"
                                                : location->path,
                            themes_header_color(&app->themes.active, colors.muted), 231,
                            app->selection_idle_frames, !app->reduced_motion);
    }
    if (!app->themes.active.minimal_chrome)
        draw_rectangle(bottom, 10, list_top - 5, 236, 1, colors.line);
    if (!app->entry_count) {
        if (app->scan_directory || app->installed_catalog.scanning)
            draw_theme_sprite(&app->themes.active, bottom, THEME_BUSY, 230, 83, 12, 12);
        draw_text_block(
            bottom, 16, 65,
            app->category == CATEGORY_SYSTEM && app->installed_open
                ? (*app->installed_catalog.status
                       ? app->installed_catalog.status
                       : ui_translate(&app->language, "dialog.nand_reading",
                                      "Reading NAND titles..."))
            : app->storage_ready
                ? (app->scan_directory ? ui_text(&app->language, UI_READING_FOLDER)
                   : app->directory_error
                       ? ui_translate(&app->language, "dialog.folder_unavailable",
                                      "Folder unavailable")
                       : ui_text(&app->language, UI_EMPTY_FOLDER))
                : ui_translate(&app->language, "dialog.sd_unmounted", "SD card not mounted"),
            colors.text, 210, 103);
        draw_text_scrolling(
            bottom, 16, 108,
            ui_translate(&app->language, "dialog.empty_navigation", "B back   L/R change tab"),
            colors.muted, 226, app->frame_count, !app->reduced_motion);
    } else {
        if (app->browser_style == BROWSER_SHELF)
            draw_shelf(app, bottom, colors);
        else if (layout_is_grid(app))
            draw_grid(app, bottom, colors);
        else {
            DrawList list = draw_list_begin(app, location->selected, location->scroll, list_top,
                                            row_height, visible_rows, app->panel == PANEL_NONE);
            int sy = draw_list_focus_y(&list, &app->themes.active, location->selected);
            for (int row = 0; row < list.rows && list.first + row < app->entry_count; row++)
                draw_theme_component(&app->themes.active, bottom, THEME_ROW, 6,
                                     draw_list_y(&list, list.first + row), 244, row_height);
            draw_theme_selection(&app->themes.active, bottom, 6, sy, 244, row_height);
            draw_theme_focus(app, bottom, 6, sy, 244, row_height, app->selection_idle_frames);
            for (int row = 0; row < list.rows; row++) {
                int i = list.first + row;
                if (i >= app->entry_count)
                    break;
                const Entry *entry = &app->entries[i];
                int y = draw_list_y(&list, i);
                bool extended = app->browser_style == BROWSER_EXTENDED;
                if (extended && i != location->selected)
                    draw_rectangle(bottom, 10, y + row_height - 1, 236, 1, colors.line);
                if (layout_has_icons(app))
                    draw_browser_icon(app, bottom, i, 14, y + (row_height - icon_size) / 2,
                                      icon_size,
                                      i == location->selected ? colors.accent : colors.muted);
                int text_x = layout_has_icons(app) ? 14 + icon_size + 6 : 14;
                int text_y = y + (row_height - layout_text_height(app)) / 2;
                char display_name[256];
                browser_display_name(app, entry, display_name);
                if (app->show_icon_labels || !layout_has_icons(app))
                    draw_text_scrolling(bottom, text_x, text_y, display_name,
                                        i == location->selected
                                            ? themes_selection_text(&app->themes.active)
                                            : colors.muted,
                                        234 - text_x, app->selection_idle_frames,
                                        i == location->selected && !app->reduced_motion);
                if (extended && app->show_icon_labels) {
                    char metadata[64];
                    if (entry->kind != ITEM_FILE)
                        snprintf(metadata, sizeof metadata, "%s", entry_type(entry));
                    else if (entry->size < 1024)
                        snprintf(metadata, sizeof metadata, "%s / %lu B", entry_type(entry),
                                 (unsigned long)entry->size);
                    else if (entry->size < 1024 * 1024)
                        snprintf(metadata, sizeof metadata, "%s / %lu KB", entry_type(entry),
                                 (unsigned long)(entry->size / 1024));
                    else
                        snprintf(
                            metadata, sizeof metadata, "%s / %lu.%lu MB", entry_type(entry),
                            (unsigned long)(entry->size / (1024 * 1024)),
                            (unsigned long)((entry->size % (1024 * 1024)) * 10 / (1024 * 1024)));
                    draw_text_clipped(bottom, text_x, text_y + layout_text_line_height(), metadata,
                                      i == location->selected
                                          ? themes_selection_text(&app->themes.active)
                                          : colors.muted,
                                      (234 - text_x) / 7);
                }
                if (entry->kind == ITEM_DIRECTORY || entry->kind == ITEM_CATEGORY)
                    draw_theme_arrow(&app->themes.active, bottom, 239, y + (row_height - 12) / 2,
                                     THEME_ARROW_RIGHT, colors.muted);
                else if (app_is_favorite(app, entry->path))
                    draw_text(bottom, 239, y + (row_height - 12) / 2, "*", colors.accent, 1);
            }
            draw_clip_reset();
        }
        int thumb_offset, thumb_height;
        if (navigation_browser_scrollbar(app, &thumb_offset, &thumb_height))
            draw_theme_scrollbar(&app->themes.active, bottom, 253, list_top, list_height,
                                 list_top + thumb_offset, thumb_height);
    }
    /* A translucent modal can still reveal the browser. Its controls replace
     * the browser legend, which otherwise ghosts through the modal footer. */
    if (app->panel == PANEL_NONE) {
        draw_rectangle(bottom, 10, 176, 236, 1, colors.line);
        /* Older catalogs' browser_hint describes the original X binding. */
        const char *hint = app->library_jump_held ? "Y + Up/Down: jump initials"
                           : app->rail_focus      ? "Up/Down tabs  A choose  B/X back"
                           : app->browser_style == BROWSER_INDEX
                               ? ui_translate(&app->language, "dialog.index_search_hint",
                                              "< > Groups A Open X Search")
                               : ui_translate(&app->language, "dialog.browser_search_hint",
                                              "A Open B Back X Search Y Info SEL");
        draw_text_scrolling(bottom, 10, 179, hint,
                            themes_footer_color(&app->themes.active, colors.muted), 236,
                            app->frame_count, !app->reduced_motion);
    }
    if (app->startup_countdown) {
        char countdown[40];
        snprintf(countdown, sizeof countdown, "Auto launch in %u seconds",
                 (app->startup_countdown + 59) / 60);
        draw_rectangle(bottom, 10, 142, 236, 30, colors.surface);
        draw_rectangle(bottom, 10, 142, 236, 1, colors.accent);
        draw_text(bottom, 16, 145, countdown, colors.accent, 32);
        draw_text(bottom, 16, 158,
                  ui_translate(&app->language, "dialog.cancel_any", "Any button cancels"),
                  colors.text, 32);
    }
    draw_overlay(app, bottom, colors);
}

static void draw_ds_warning(const App *app, uint16_t *bottom)
{
    Palette colors = themes_palette(app);
    const char *name = strrchr(app->launch.target, '/');
    draw_rectangle(bottom, 4, 4, 248, 184, colors.surface);
    draw_rectangle(bottom, 4, 4, 248, 2, colors.accent);
    draw_text_scrolling(bottom, 12, 12, name ? name + 1 : app->launch.target, colors.accent, 232,
                        app->selection_idle_frames, !app->reduced_motion);
    draw_text_block(bottom, 12, 35,
                    ui_translate(&app->language, "dialog.ds_missing.help",
                                 "The DSi binaries are missing or incomplete. Use a clean dump of "
                                 "this ROM, or launch in DS mode."),
                    colors.text, 232, 121);
    draw_rectangle(bottom, 12, 122, 232, 1, colors.line);
    draw_text_block(bottom, 12, 127,
                    ui_translate(&app->language, "dialog.ds_once", "Y  Launch in DS mode"),
                    colors.text, 232, 146);
    draw_text_block(bottom, 12, 147,
                    ui_translate(&app->language, "dialog.ds_always", "X  Always launch in DS mode"),
                    colors.text, 232, 166);
    draw_text_block(bottom, 12, 167, ui_translate(&app->language, "dialog.ds_back", "B  Back"),
                    colors.muted, 232, 187);
}

void render_app(const App *app, uint16_t *top, uint16_t *bottom, const char *clock)
{
    if (app->slots) {
        slots_render(app, top, bottom);
        return;
    }
    render_content(app, top, bottom, clock);
    if (app_ds_warning_pending(app)) {
        draw_ds_warning(app, bottom);
        return;
    }
    if (!app->system_notice_active)
        return;
    Palette colors = themes_palette(app);
    draw_rectangle(bottom, 10, 108, 236, 66, colors.surface);
    draw_rectangle(bottom, 10, 108, 236, 1, colors.accent);
    draw_text(bottom, 16, 113, "Language-patched menu", colors.accent, 30);
    draw_text_wrapped(bottom, 16, 130, "White screen? Wait a moment, then press any button.",
                      colors.text, 30, 2);
    draw_text(bottom, 16, 159, "A: continue  B: cancel", colors.muted, 30);
}
