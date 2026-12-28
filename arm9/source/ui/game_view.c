#include "drawing.h"
#include "game_options.h"
#include "save_slots.h"
#include "themes.h"
#include "ui_strings.h"
#include <stdio.h>
#include <string.h>
void game_editor_render(const App *app, uint16_t *top, uint16_t *bottom)
{
    const GameEditor *editor = &app->game_editor;
    ThemePalette p = themes_palette(app);
    themes_background_draw(&app->themes.active, 0, top);
    draw_theme_chrome(&app->themes.active, top, 22);
    themes_background_draw(&app->themes.active, 1, bottom);
    draw_theme_chrome(&app->themes.active, bottom, 22);
    draw_heading(&app->themes.active, top, 10, 8,
                 editor->defaults
                     ? ui_translate(&app->language, "dialog.game_defaults_title", "GAME DEFAULTS")
                     : ui_translate(&app->language, "dialog.title_options_title", "TITLE OPTIONS"),
                 themes_header_color(&app->themes.active, p.accent), 224);
    const char *name = strrchr(editor->path, '/');
    draw_text_wrapped(top, 10, 30,
                      editor->defaults ? "Applies to nds-bootstrap launches"
                                       : (name ? name + 1 : editor->path),
                      p.text, 33, 3);
    static const char *help[] = {
        "Forced DSi runs standard DS games in DSi mode. Enhanced games still need valid DSi data. "
        "Auto asks before falling back to DS.",
        "CPU boost requests the DSi's faster CPU through nds-bootstrap. It does not alter direct "
        "emulator launches.",
        "VRAM boost is a backend option. Auto keeps backend defaults; some games require it "
        "disabled.",
        "Card DMA controls backend ROM reads. Disable it when diagnosing loading compatibility.",
        "Asynchronous reads are backend-specific. Auto uses its defaults; disabling may help "
        "compatibility.",
        "Override the language passed to the game. Auto uses the console/backend language.",
        "Slot 0 reuses recognized saves. Slots 1-9 use independent .savN files, or .pubN/.prvN "
        "for DSiWare. Existing saves are not replaced.",
        "Auto uses the DS save database or DSiWare public/private header sizes. Unknown DS games "
        "need an explicit size. Existing saves are never resized.",
        "Opens nds-bootstrap's in-game menu. Return depends on backend/game compatibility; "
        "QUIT_PATH points to BOOT.NDS.",
        "Language for nds-bootstrap's in-game menu, independent of the game's language. "
        "Keep INI preserves a manually configured backend value or its default.",
        "Hold this combination to swap screens through nds-bootstrap. Keep INI preserves "
        "the configured combination or the backend default L+R+Up+X.",
        "Sidecar .txt uses Game.txt beside Game.nds in the backend menu. Missing or empty "
        "manuals clear the previous title's path. Off clears it; Keep INI leaves it unchanged.",
        "Set the region requested by nds-bootstrap. Separate from game language and does not "
        "change the console's region. Keep INI uses the shared setting.",
        "Request 32 kHz or 48 kHz sound and microphone frequency where supported. "
        "Keep INI uses the shared setting.",
        "For standard DS games only. Requires Forced DSi, a compatible nds-bootstrap and matching "
        "ARM7 patches. Off by default."};
    static const char *help_keys[] = {
        "dialog.game_mode.help",        "dialog.game_cpu.help",
        "dialog.game_vram.help",        "dialog.game_dma.help",
        "dialog.game_async.help",       "dialog.game_language.help",
        "dialog.game_slot.help",        "dialog.game_size.help",
        "dialog.game_hotkey.help",      "dialog.game_overlay_language.help",
        "dialog.game_screen_swap.help", "dialog.game_manual.help",
        "dialog.game_region.help",      "dialog.game_sound_freq.help",
        "dialog.game_wpa.help"};
    draw_text_wrapped(
        top, 10, 77,
        ui_translate(&app->language, help_keys[editor->selected], help[editor->selected]), p.text,
        33, 7);
    bool plain_footer =
        app->themes.active.minimal_chrome || !themes_component(&app->themes.active, THEME_FOOTER);
    if (plain_footer)
        draw_rectangle(top, 4, 176, 248, 16, p.bg);
    draw_text_clipped(
        top, 10, 180,
        ui_translate(&app->language, "dialog.backend_options", "nds-bootstrap launch options"),
        plain_footer ? p.text : themes_footer_color(&app->themes.active, p.text), 33);
    draw_heading(&app->themes.active, bottom, 10, 7,
                 editor->defaults
                     ? ui_translate(&app->language, "dialog.game_defaults", "Game defaults")
                     : ui_translate(&app->language, "dialog.title_options", "Title options"),
                 themes_header_color(&app->themes.active, p.text), 224);
    draw_text(bottom, 10, 24,
              ui_translate(&app->language, "dialog.change_reset", "< > change  Y reset"), p.muted,
              33);
    static const char *label_keys[] = {
        "dialog.game_mode_label",        "dialog.game_cpu_label",
        "dialog.game_vram_label",        "dialog.game_dma_label",
        "dialog.game_async_label",       "dialog.game_language_label",
        "dialog.game_slot_label",        "dialog.game_size_label",
        "dialog.game_hotkey_label",      "dialog.game_overlay_language_label",
        "dialog.game_screen_swap_label", "dialog.game_manual_label",
        "dialog.game_region_label",      "dialog.game_sound_freq_label",
        "dialog.game_wpa_label"};
    DrawList list = draw_list_begin(app, editor->selected, editor->scroll, 41, 18, 7, true);
    draw_list_paint(&list, &app->themes.active, bottom, editor->selected, GAME_OPTION_COUNT, 6, 244,
                    false);
    for (int row = 0; row < list.rows; row++) {
        int option = list.first + row;
        if (option >= GAME_OPTION_COUNT)
            break;
        bool selected = option == editor->selected;
        unsigned elapsed = app->frame_count - editor->text_started_frame;
        draw_text_scrolling(
            bottom, 14, draw_list_text_y(&list, option),
            ui_translate(&app->language, label_keys[option], game_option_label(option)),
            selected ? themes_selection_text(&app->themes.active) : p.text, 110, elapsed,
            selected && !app->reduced_motion);
        char value[48];
        game_option_value(&editor->options, option, value);
        if (!editor->defaults && editor->options.values[option] == GAME_INHERIT) {
            char effective[48];
            game_option_value(&editor->inherited, option, effective);
            snprintf(value, sizeof value, "Default: %.38s", effective);
        }
        draw_text_scrolling(bottom, 132, draw_list_text_y(&list, option), value,
                            selected ? themes_selection_text(&app->themes.active) : p.accent, 112,
                            elapsed, selected && !app->reduced_motion);
    }
    draw_clip_reset();
    draw_text_clipped(bottom, 10, 167, editor->status, p.muted, 33);
    draw_text(bottom, 10, 180,
              ui_translate(&app->language, "dialog.save_back", "B / START save and back"),
              themes_footer_color(&app->themes.active, p.muted), 33);
}

static const char *slot_state(SlotState state)
{
    switch (state) {
    case SLOT_USED:
        return "Used";
    case SLOT_EMPTY:
        return "Empty";
    case SLOT_BLOCKED:
        return "Check";
    default:
        return "...";
    }
}

static void name_keyboard(const SaveManager *s, const ThemePackage *theme, ThemePalette p,
                          uint16_t *bottom)
{
    char title[32];
    snprintf(title, sizeof title, "Name slot %d", s->selected);
    draw_heading(theme, bottom, 9, 6, title, themes_header_color(theme, p.text), 160);
    snprintf(title, sizeof title, "%u / 15", (unsigned)strlen(s->edit));
    draw_text_scrolling(bottom, 246 - draw_text_width(title), 6, title,
                        themes_header_color(theme, p.text), 100, 0, false);
    draw_rectangle(bottom, 0, 22, 256, 170, p.bg);
    draw_rectangle(bottom, 4, 25, 248, 26, p.surface);
    draw_rectangle(bottom, 4, 50, 248, 1, p.accent);
    int pen = 8;
    for (unsigned i = 0; s->edit[i]; i++) {
        if (i == s->caret)
            pen += 2;
        char letter[] = {s->edit[i], 0};
        draw_text_scrolling(bottom, pen, 31, letter, p.text, 16, 0, false);
        pen += draw_text_width(letter);
    }
    int caret = 8;
    for (unsigned i = 0; i < s->caret; i++)
        caret += font_advance(font_current(), (unsigned char)s->edit[i]);
    draw_rectangle(bottom, caret, 29, 2, 18, p.accent);
    for (int i = 0; i < NAME_KEYS; i++) {
        NameKeyBox box = slots_key_box(i);
        char letter[] = {slots_letter(i, s->shift), 0};
        const char *label = i == NAME_SPACE    ? "Space"
                            : i == NAME_SAVE   ? "Save"
                            : i == NAME_CANCEL ? "Cancel"
                                               : letter;
        KeyboardSymbol symbol = i == NAME_SHIFT ? KB_SHIFT : i == NAME_ERASE ? KB_ERASE : KB_TEXT;
        draw_keyboard_key(bottom, p, box.x + 1, box.y + 1, box.width - 2, box.height - 2, label,
                          symbol, s->cursor == i, (i == NAME_SHIFT && s->shift) || i == NAME_SAVE);
    }
}

void slots_render(const App *app, uint16_t *top, uint16_t *bottom)
{
    const SaveManager *s = app->slots;
    int index = s->selected;
    const SlotInfo *info = &s->info[index];
    const ThemePackage *t = &app->themes.active;
    ThemePalette p = themes_palette(app);
    for (int i = 0; i < 2; i++) {
        uint16_t *pixels = i ? bottom : top;
        themes_background_draw(t, i, pixels);
        draw_theme_chrome(t, pixels, 22);
        draw_rectangle(pixels, 5, 24, 246, 145, p.surface);
    }
    draw_heading(t, top, 10, 7, s->prompt ? "Choose a save" : "Save slots",
                 themes_header_color(t, p.text), 230);
    const char *leaf = strrchr(s->title, '/');
    draw_text_scrolling(top, 11, 30, leaf ? leaf + 1 : s->title, p.text, 232, app->frame_count,
                        !app->reduced_motion);
    char text[96];
    snprintf(text, sizeof text, "Slot %d   %s%s", index, slot_state(info->state),
             index == s->active ? "   Active" : "");
    draw_text_scrolling(top, 11, 51, text, p.accent, 232, 0, false);
    snprintf(text, sizeof text, "%s", s->options.slot_names[index]);
    draw_text_scrolling(top, 11, 68, text, p.text, 232, 0, false);
    if (info->state == SLOT_USED) {
        snprintf(text, sizeof text, "%lu bytes", (unsigned long)info->bytes);
        draw_text_scrolling(top, 11, 85, text, p.text, 232, 0, false);
        draw_text_scrolling(top, 11, 101, *s->date ? s->date : "Date unavailable", p.muted, 232, 0,
                            false);
    } else if (info->state == SLOT_BLOCKED) {
        draw_text_wrapped(top, 11, 85, "Check save paths, sizes and SD access.", p.text, 31, 2);
    } else if (info->state == SLOT_EMPTY) {
        draw_text_wrapped(top, 11, 85, "Start fresh without changing other slots.", p.text, 30, 2);
    }
    if (s->mode == SLOT_COPY) {
        snprintf(text, sizeof text, "Copy + verify   %u%%",
                 (unsigned)((uint64_t)s->done * 100 / s->total));
        draw_text_scrolling(top, 11, 125, text, p.accent, 232, 0, false);
        draw_rectangle(top, 11, 150, 232, 5, p.line);
        if (s->done)
            draw_rectangle(top, 11, 150, (uint64_t)s->done * 232 / s->total, 5, p.accent);
    } else if (s->mode == SLOT_CONFIRM) {
        snprintf(text, sizeof text, "Copy %d to %d?", s->source, index);
        draw_text_scrolling(top, 11, 122, text, p.accent, 232, 0, false);
        draw_text_wrapped(top, 11, 138,
                          info->state == SLOT_USED
                              ? "Back up the destination, then replace its save."
                              : "Create an independent copy.",
                          p.text, 31, 2);
    } else if (s->mode == SLOT_NAME) {
        draw_text_scrolling(top, 11, 124, "X Shift    Y Backspace", p.text, 232, 0, false);
        draw_text_scrolling(top, 11, 145, "L/R or tap to move cursor", p.text, 232, 0, false);
    } else {
        const char *help = s->mode == SLOT_TARGET ? "Choose a different slot."
                           : s->prompt            ? "A selects and launches."
                                                  : "X Name     Y Copy";
        draw_text_scrolling(top, 11, 124, help, p.text, 232, 0, false);
        if (s->mode == SLOT_PICK && !s->prompt)
            draw_text_scrolling(
                top, 11, 145, s->options.ask_slot ? "R Ask on launch: On" : "R Ask on launch: Off",
                p.accent, 232, 0, false);
    }
    draw_text_scrolling(top, 10, 175,
                        *s->status             ? s->status
                        : s->mode == SLOT_NAME ? "A Type   B Cancel   START Save"
                        : s->ware              ? "DSiWare / SD"
                                               : "Nintendo DS / SD",
                        themes_footer_color(t, p.text), 235, app->frame_count,
                        !app->reduced_motion);
    if (s->mode == SLOT_NAME) {
        name_keyboard(s, t, p, bottom);
        return;
    }
    snprintf(text, sizeof text, "Copy slot %d to...", s->source);
    draw_heading(t, bottom, 10, 7,
                 s->mode == SLOT_TARGET    ? text
                 : s->mode == SLOT_CONFIRM ? "Confirm copy"
                 : s->mode == SLOT_COPY    ? "Keep SD inserted"
                                           : "* Active save",
                 themes_header_color(t, p.text), 230);
    for (int i = 0; i < 10; i++) {
        int y = 26 + 14 * i;
        uint16_t color = p.text;
        if (index == i) {
            if (draw_theme_component(t, bottom, THEME_ROW_SELECTED, 6, y, 244, 14))
                color = themes_selection_text(t);
            else {
                draw_rectangle(bottom, 6, y, 244, 14, p.accent);
                color = p.ink;
            }
        }
        snprintf(text, sizeof text, "%c %d", i == s->active ? '*' : ' ', i);
        draw_text_scrolling(bottom, 10, y + 1, text, color, 30, 0, false);
        draw_text_scrolling(bottom, 42, y + 1, s->options.slot_names[i], color, 136, 0, false);
        draw_text_scrolling(bottom, 183, y + 1, slot_state(s->info[i].state), color, 62, 0, false);
    }
    const char *hint = s->mode == SLOT_COPY      ? "B Cancel copy"
                       : s->mode == SLOT_CONFIRM ? "A Confirm    B Cancel"
                       : s->mode == SLOT_TARGET  ? "A Choose    B Cancel"
                       : s->prompt               ? "A Launch    B Back"
                                                 : "A Use slot    B Back";
    draw_text_scrolling(bottom, 10, 175, hint, themes_footer_color(t, p.text), 235, 0, false);
}
