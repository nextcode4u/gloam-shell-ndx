#include "ui_strings.h"
/* Dedicated two-screen picker view; all file access belongs to picker.c. */
#include "drawing.h"
#include "picker.h"
#include "themes.h"
#include <stdio.h>
#include <string.h>

static void draw_list_frame(const App *app, uint16_t *pixels)
{
    draw_theme_component(&app->themes.active, pixels, THEME_ARTWORK_FRAME, 4, PICKER_TOP - 2, 248,
                         PICKER_VISIBLE_ROWS * PICKER_ROW_HEIGHT + 4);
}

static void render_handlers(const App *app, uint16_t *top, uint16_t *bottom)
{
    const PickerState *picker = &app->picker;
    ThemePalette p = themes_palette(app);
    themes_background_draw(&app->themes.active, 0, top);
    draw_theme_chrome(&app->themes.active, top, 22);
    themes_background_draw(&app->themes.active, 1, bottom);
    draw_theme_chrome(&app->themes.active, bottom, 22);
    draw_theme_component(&app->themes.active, top, THEME_PANEL, 6, 49, 244, 103);
    draw_list_frame(app, bottom);
    draw_heading(&app->themes.active, top, 10, 8,
                 ui_translate(&app->language, "dialog.open_with", "OPEN WITH"),
                 themes_header_color(&app->themes.active, p.accent), 224);
    const char *name = strrchr(picker->target, '/');
    draw_text_scrolling(top, 10, 31, name ? name + 1 : picker->target, p.text, 231,
                        picker->idle_frames, !app->reduced_motion);
    draw_text(top, 10, 57,
              ui_translate(&app->language, "dialog.selected_application", "Selected application"),
              p.muted, 32);
    if (picker->count && picker->selected < picker->count) {
        const Entry *entry = &picker->entries[picker->selected];
        draw_text_scrolling(top, 10, 77, entry->name, p.accent, 231, picker->idle_frames,
                            !app->reduced_motion);
        draw_text_scrolling(top, 10, 98, entry->path, p.text, 231, picker->idle_frames,
                            !app->reduced_motion);
        const Association *profile = &app->associations[entry->target];
        draw_text(top, 10, 120,
                  ui_translate(&app->language, "dialog.preferred_folder", "Preferred folder"),
                  p.muted, 32);
        draw_text_scrolling(top, 10, 135,
                            *profile->content_root ? profile->content_root : "Any folder", p.text,
                            231, picker->idle_frames, !app->reduced_motion);
    }
    draw_text_scrolling(top, 10, 155,
                        *picker->status
                            ? picker->status
                            : "Several apps handle this file. Your choice applies to this launch.",
                        p.muted, 236, picker->idle_frames, !app->reduced_motion);
    draw_heading(&app->themes.active, bottom, 10, 7,
                 ui_translate(&app->language, "dialog.choose_application", "Choose application"),
                 themes_header_color(&app->themes.active, p.text), 224);
    draw_text(bottom, 10, 24,
              ui_translate(&app->language, "dialog.ambiguous_folder",
                           "Folder rules could not select one"),
              p.muted, 33);
    DrawList list = draw_list_begin(app, picker->selected, picker->scroll, PICKER_TOP,
                                    PICKER_ROW_HEIGHT, PICKER_VISIBLE_ROWS, true);
    draw_list_paint(&list, &app->themes.active, bottom, picker->selected, picker->count, 8, 240,
                    false);
    draw_theme_focus(app, bottom, 8,
                     draw_list_focus_y(&list, &app->themes.active, picker->selected), 240,
                     PICKER_ROW_HEIGHT, picker->idle_frames);
    for (int row = 0; row < list.rows; row++) {
        int index = list.first + row;
        if (index >= picker->count)
            break;
        int y = draw_list_y(&list, index);
        bool selected = index == picker->selected;
        draw_theme_icon(&app->themes.active, bottom, 14, y + 3, 12, PLACEHOLDER_APPLICATION,
                        selected ? p.accent : p.muted);
        draw_text_scrolling(bottom, 36, draw_list_text_y(&list, index), picker->entries[index].name,
                            selected ? themes_selection_text(&app->themes.active) : p.muted, 203,
                            picker->idle_frames, selected && !app->reduced_motion);
    }
    draw_clip_reset();
    draw_text(bottom, 10, 176,
              ui_translate(&app->language, "dialog.launch_cancel", "A launch  B / START cancel"),
              themes_footer_color(&app->themes.active, p.muted), 33);
}

void picker_render(const App *app, uint16_t *top, uint16_t *bottom)
{
    if (app->picker.kind == PICKER_HANDLER) {
        render_handlers(app, top, bottom);
        return;
    }
    const PickerState *picker = &app->picker;
    ThemePalette palette = themes_palette(app);
    uint16_t surface = palette.surface, text = palette.text;
    uint16_t muted = palette.muted, accent = palette.accent;
    themes_background_draw(&app->themes.active, 0, top);
    draw_theme_chrome(&app->themes.active, top, 22);
    themes_background_draw(&app->themes.active, 1, bottom);
    draw_theme_chrome(&app->themes.active, bottom, 22);
    draw_theme_component(&app->themes.active, top, THEME_PANEL, 6, 49, 244, 114);
    draw_list_frame(app, bottom);
    draw_heading(&app->themes.active, top, 10, 8,
                 (picker->kind == PICKER_TOP_BACKGROUND || picker->kind == PICKER_BOTTOM_BACKGROUND)
                     ? "WALLPAPER"
                 : picker->kind == PICKER_SPLASH        ? "STARTUP SPLASH"
                 : picker->kind == PICKER_ICON          ? "BROWSER ICON"
                 : picker->kind == PICKER_CONFIGURATION ? "IMPORT CONFIGURATION"
                 : picker->kind == PICKER_REPAIR        ? "LOCATE SHORTCUT"
                 : picker->kind == PICKER_AUDIO         ? "LAUNCHER MUSIC"
                 : picker->kind == PICKER_COVER         ? "COVER ASSIGNMENT"
                                                        : "APPLICATION FOR FILE",
                 themes_header_color(&app->themes.active, accent), 231);
    const char *target = strrchr(picker->target, '/');
    draw_text_scrolling(top, 10, 31, target ? target + 1 : picker->target, text, 231,
                        picker->idle_frames, !app->reduced_motion);
    if (picker->preview.ready) {
        int x = 10 + (96 - picker->preview.width) / 2, y = 54;
        draw_theme_component(&app->themes.active, top, THEME_ARTWORK_FRAME, x - 2, y - 2,
                             picker->preview.width + 4, picker->preview.height + 4);
        for (int row = 0; row < picker->preview.height; row++)
            memcpy(top + (y + row) * 256 + x, picker->preview.pixels + row * picker->preview.width,
                   picker->preview.width * sizeof *top);
    } else {
        if (!draw_theme_component(&app->themes.active, top, THEME_CARD, 10, 54, 96, 104))
            draw_rectangle(top, 10, 54, 96, 104, surface);
        PlaceholderIcon icon =
            picker->kind == PICKER_AUDIO           ? PLACEHOLDER_AUDIO
            : picker->kind == PICKER_CONFIGURATION ? PLACEHOLDER_CONFIG
            : picker->kind == PICKER_REPAIR        ? PLACEHOLDER_SHORTCUT
            : picker->kind == PICKER_APPLICATION || picker->kind == PICKER_EXTENSION_APPLICATION
                ? PLACEHOLDER_APPLICATION
                : PLACEHOLDER_IMAGE;
        draw_theme_icon(&app->themes.active, top, 34, 76, 48, icon, accent);
    }
    draw_text_wrapped(
        top, 116, 55,
        (picker->kind == PICKER_TOP_BACKGROUND || picker->kind == PICKER_BOTTOM_BACKGROUND)
            ? "Pick a PNG or JPEG. Center-cropped and dimmed to keep text readable."
        : picker->kind == PICKER_SPLASH
            ? "Choose a prepared .gsp splash. Both screens appear in the still preview. Select "
              "Preview splash in settings to play it."
        : picker->kind == PICKER_ICON
            ? "Choose a 32x32 PNG icon, up to 64 KiB. Browser icons and cover art stay separate."
        : picker->kind == PICKER_CONFIGURATION
            ? "Check a .dsconfig archive, then A again to import. Current settings are backed up. "
              "Apps and saves stay in place."
        : picker->kind == PICKER_REPAIR
            ? "Choose a replacement file, or Y for the current folder. No files are moved."
        : picker->kind == PICKER_AUDIO ? "Pick a mono PCM16 WAV track. Music loops in the launcher."
        : picker->kind == PICKER_COVER ? "Pick a PNG or JPEG for this item. Images stay in place."
        : picker->kind == PICKER_EXTENSION_APPLICATION
            ? "Choose the app for this extension in every folder. Overrides folder rules."
            : "Pick a homebrew app. This file becomes argv[1].",
        text, 18, 8);
    draw_text_scrolling(top, 10, 176, "START cancels. B opens the parent folder.",
                        themes_footer_color(&app->themes.active, muted), 236, picker->idle_frames,
                        !app->reduced_motion);
    draw_heading(
        &app->themes.active, bottom, 10, 7,
        (picker->kind == PICKER_TOP_BACKGROUND || picker->kind == PICKER_BOTTOM_BACKGROUND)
            ? "Choose wallpaper"
        : picker->kind == PICKER_SPLASH        ? "Choose splash"
        : picker->kind == PICKER_ICON          ? "Choose browser icon"
        : picker->kind == PICKER_CONFIGURATION ? "Choose configuration"
        : picker->kind == PICKER_REPAIR        ? "Locate replacement"
        : picker->kind == PICKER_AUDIO         ? "Choose music"
        : picker->kind == PICKER_COVER
            ? "Choose cover"
            : ui_translate(&app->language, "dialog.choose_application", "Choose application"),
        themes_header_color(&app->themes.active, text), 210);
    for (int direction = -1; direction <= 1; direction += 2) {
        if (!picker_can_batch(app, direction))
            continue;
        int x = (direction < 0 ? PICKER_BATCH_LEFT : PICKER_BATCH_RIGHT) + 5;
        ThemeComponent arrow = direction < 0 ? THEME_ARROW_LEFT : THEME_ARROW_RIGHT;
        if (!app->themes.active.header_text && themes_component(&app->themes.active, arrow))
            draw_theme_arrow(&app->themes.active, bottom, x, 7, arrow, muted);
        else
            draw_text_scrolling(bottom, x, 7, direction < 0 ? "<" : ">",
                                themes_header_color(&app->themes.active, muted), 14, 0, false);
    }
    draw_text_scrolling(bottom, 10, 24, picker->path, muted, 231, picker->idle_frames,
                        !app->reduced_motion);
    DrawList list = draw_list_begin(app, picker->selected, picker->scroll, PICKER_TOP,
                                    PICKER_ROW_HEIGHT, PICKER_VISIBLE_ROWS, true);
    draw_list_paint(&list, &app->themes.active, bottom, picker->selected, picker->count, 8, 240,
                    false);
    draw_theme_focus(app, bottom, 8,
                     draw_list_focus_y(&list, &app->themes.active, picker->selected), 240,
                     PICKER_ROW_HEIGHT, picker->idle_frames);
    for (int row = 0; row < list.rows; row++) {
        int index = list.first + row;
        if (index >= picker->count)
            break;
        int y = draw_list_y(&list, index);
        bool selected = index == picker->selected;
        const Entry *entry = &picker->entries[index];
        const uint16_t *folder = themes_folder_icon(&app->themes.active, entry);
        if (folder)
            draw_icon_bitmap(bottom, folder, 14, y + 3, 12);
        else
            draw_theme_icon(&app->themes.active, bottom, 14, y + 3, 12, entry_file_type(entry).icon,
                            selected ? accent : muted);
        draw_text_scrolling(bottom, 36, draw_list_text_y(&list, index), entry->name,
                            selected ? themes_selection_text(&app->themes.active) : muted, 203,
                            picker->idle_frames, selected && !app->reduced_motion);
    }
    draw_clip_reset();
    if (!picker->count)
        draw_text(bottom, 14, 62,
                  picker->directory ? "Reading folder..."
                  : picker->failed  ? "Folder unavailable"
                                    : "No matching files",
                  muted, 30);
    char batch[64];
    snprintf(batch, sizeof batch, "Batch %u  L/R batches  A choose", picker->batch + 1);
    draw_text_clipped(bottom, 10, 176,
                      *picker->status                        ? picker->status
                      : (picker->batch || picker->truncated) ? batch
                      : picker->kind == PICKER_REPAIR        ? "A open/file  Y folder  B parent"
                                                             : "A choose  B parent  START cancel",
                      themes_footer_color(&app->themes.active, muted), 33);
}
