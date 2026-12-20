#include "app.h"
#include "localization.h"
#include "paths.h"
#include "preferences.h"
#include "settings.h"
#include "tabs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
static App app, restored;
static void write_text(const char *root, const char *name, const char *text)
{
    char path[PATH_CAP];
    assert(path_preferences_file(path, root, name));
    FILE *f = fopen(path, "w");
    assert(f && fputs(text, f) >= 0 && !fclose(f));
}
int main(int argc, char **argv)
{
    assert(argc == 3 && path_prepare_preferences_directory(argv[1]));
    char directory[PATH_CAP];
    assert(path_preferences_file(directory, argv[1], "languages") && !mkdir(directory, 0777));
    write_text(argv[1], "language.ini", "version=1\nhome=Legacy home\n");
    write_text(argv[1], "languages/sample.ini", "version=1\nhome=Catalog home\n");
    write_text(argv[1], "languages/bad.ini", "version=99\nhome=Invalid\n");
    app_init(&app, argv[1], true, true);
    assert(!strcmp(app.interface_language, "auto") && !strcmp(tabs_label(&app, 0), "Legacy home"));
    settings_open(&app);
    assert(app.settings.locale_count == 0);
    localization_adjust(&app, 1);
    assert(app.settings.locale_count == 4);
    assert(!strcmp(app.settings.locales[2], "bad") && !strcmp(app.settings.locales[3], "sample"));
    assert(!strcmp(app.interface_language, "en") && !strcmp(tabs_label(&app, 0), "Home"));
    localization_adjust(&app, 1);
    assert(!strcmp(app.interface_language, "bad") && !app.language.loaded);
    assert(strstr(app.settings.status, "unavailable") && !strcmp(tabs_label(&app, 0), "Home"));
    localization_adjust(&app, 1);
    assert(!strcmp(app.interface_language, "sample") && app.language.loaded);
    assert(!strcmp(tabs_label(&app, 0), "Catalog home"));
    assert(app_save(&app));
    app_init(&restored, argv[1], true, true);
    assert(!strcmp(restored.interface_language, "sample") && restored.language.loaded);
    assert(!strcmp(tabs_label(&restored, 0), "Catalog home"));
    app_init_mode(&restored, argv[1], true, true, true);
    assert(!restored.language.loaded && !strcmp(tabs_label(&restored, 0), "Home"));
    assert(app_save(&restored));
    app_init(&restored, argv[1], true, true);
    assert(!strcmp(restored.interface_language, "sample") && restored.language.loaded);
    strcpy(restored.interface_language, "removed");
    localization_adjust(&restored, 1);
    assert(!strcmp(restored.interface_language, "auto"));
    strcpy(restored.interface_language, "removed");
    localization_adjust(&restored, -1);
    assert(!strcmp(restored.interface_language, "sample"));
    assert(!ui_locale_valid("../escape") && !ui_locale_valid("ja.ini") && !ui_locale_valid(""));
    assert(ui_locale_valid("pt-BR") && ui_locale_valid("zh_Hant"));
    ui_language_load_selected(&restored.language, argv[1], true, "../escape");
    assert(!restored.language.loaded);
    ui_language_load_selected(&restored.language, argv[2], true, "ja");
    assert(restored.language.loaded && !strcmp(ui_text(&restored.language, UI_HOME), "ホーム"));
    assert(!strcmp(ui_translate(&restored.language, "dialog.saved", "fallback"),
                   "設定を保存しました"));
    assert(!strcmp(ui_translate(&restored.language, "setting.splash_mode.label", "fallback"),
                   "起動画面"));
    ui_language_load_selected(&restored.language, argv[2], true, "es");
    assert(restored.language.loaded && strcmp(ui_text(&restored.language, UI_HOME), "Home"));
    assert(!strcmp(ui_translate(&restored.language, "setting.check_updates.label", "fallback"),
                   "Buscar actualizaciones"));
    assert(!strcmp(ui_translate(&restored.language, "dialog.game_screen_swap_label", "fallback"),
                   "Intercambiar pantallas"));
    /* Every shipped catalog must fit the real bounded native record/text pools. */
    static const char *locales[] = {"de", "es", "fr", "it", "ja", "nl", "pt-BR"};
    const SettingsOption *icons = NULL;
    for (int i = 0; i < settings_option_count(&restored, 0); ++i) {
        const SettingsOption *option = settings_option(&restored, 0, i);
        if (!strcmp(option->label, "Icon size"))
            icons = option;
    }
    assert(icons);
    restored.browser_style = BROWSER_GRID;
    restored.icon_size = ICON_MEDIUM;
    for (unsigned i = 0; i < sizeof locales / sizeof *locales; i++) {
        ui_language_load_selected(&restored.language, argv[2], true, locales[i]);
        assert(restored.language.loaded && restored.language.extra_count < UI_EXTRA_CAP);
        assert(restored.language.text_used < UI_TEXT_CAP);
        char displayed[96];
        settings_value(&restored, icons, displayed, sizeof displayed);
        assert(!strcmp(displayed, ui_translate(&restored.language, "value.medium", "missing")));
        assert(strcmp(ui_translate(&restored.language, "setting.auto_launch.help", "missing"),
                      "missing"));
        assert(strcmp(ui_translate(&restored.language, "dialog.game_manual.help", "missing"),
                      "missing"));
        assert(
            strcmp(ui_translate(&restored.language, "value.sidebar_left", "missing"), "missing"));
    }
    puts("PASS: external locale discovery, legacy catalog, English override, live labels, invalid "
         "fallback, persistence and recovery");
}
