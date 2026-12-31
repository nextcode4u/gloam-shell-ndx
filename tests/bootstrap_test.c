#include "app.h"
#include "arguments.h"
#include "bootstrap.h"
#include "browser.h"
#include "game_options.h"
#include "inspection.h"
#include "launch.h"
#include "paths.h"
#include "renderer.h"
#include "save_slots.h"
#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static const char *probe_path;
static unsigned probe_checks, fail_check;
static bool probe_nonregular;
static const char *watched_ini, *watched_backup;
static FILE *ini_stream;
static bool deny_ini_open, deny_ini_close, deny_ini_read, deny_ini_line;
static bool limit_record_failures;
static bool deny_dsi_sample, deny_title_write;
static unsigned record_reads, failed_record_reads;
FILE *__real_fopen(const char *, const char *);
int __real_fclose(FILE *);
size_t __real_fread(void *, size_t, size_t, FILE *);
char *__real_fgets(char *, int, FILE *);
FILE *__wrap_fopen(const char *path, const char *mode)
{
    if (deny_title_write && *mode == 'w' && strstr(path, "/games/")) {
        errno = EIO;
        return NULL;
    }
    bool watched = (watched_ini && !strcmp(path, watched_ini)) ||
                   (watched_backup && !strcmp(path, watched_backup));
    if (watched && *mode == 'r' && limit_record_failures && ++record_reads > failed_record_reads)
        watched = false;
    if (watched && *mode == 'r' && deny_ini_open) {
        errno = EIO;
        return NULL;
    }
    FILE *file = __real_fopen(path, mode);
    if (watched && *mode == 'r')
        ini_stream = file;
    return file;
}
int __wrap_fclose(FILE *file)
{
    bool deny = file == ini_stream && deny_ini_close;
    if (file == ini_stream)
        ini_stream = NULL;
    int result = __real_fclose(file);
    if (deny) {
        errno = EIO;
        return EOF;
    }
    return result;
}
size_t __wrap_fread(void *buffer, size_t size, size_t count, FILE *file)
{
    if (deny_dsi_sample && file == ini_stream && ftell(file) == 0xA000)
        return 0;
    return file == ini_stream && deny_ini_read ? 0 : __real_fread(buffer, size, count, file);
}
char *__wrap_fgets(char *text, int capacity, FILE *file)
{
    return file == ini_stream && deny_ini_line ? NULL : __real_fgets(text, capacity, file);
}
#ifdef __GLIBC__
size_t __real___fread_chk(void *, size_t, size_t, size_t, FILE *);
size_t __wrap___fread_chk(void *buffer, size_t capacity, size_t size, size_t count, FILE *file)
{
    if (deny_dsi_sample && file == ini_stream && ftell(file) == 0xA000)
        return 0;
    return file == ini_stream && deny_ini_read
               ? 0
               : __real___fread_chk(buffer, capacity, size, count, file);
}
char *__real___fgets_chk(char *, size_t, int, FILE *);
char *__wrap___fgets_chk(char *text, size_t capacity, int count, FILE *file)
{
    return file == ini_stream && deny_ini_line ? NULL
                                               : __real___fgets_chk(text, capacity, count, file);
}
#endif
int __real_stat(const char *, struct stat *);
int __wrap_stat(const char *path, struct stat *status)
{
    if (probe_path && !strcmp(path, probe_path) && ++probe_checks == fail_check) {
        errno = EIO;
        return -1;
    }
    int result = __real_stat(path, status);
    if (!result && probe_path && !strcmp(path, probe_path) && probe_nonregular)
        status->st_mode = (status->st_mode & ~S_IFMT) | S_IFDIR;
    return result;
}
static App app;
static LaunchPlan plan;
static uint16_t top[256 * 192], bottom[256 * 192];
static void put32(unsigned char *p, uint32_t n)
{
    for (int i = 0; i < 4; i++)
        p[i] = n >> (i * 8);
}
static uint16_t crc16(const unsigned char *p, int length)
{
    uint16_t crc = 0xFFFF;
    while (length--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xA001 : 0);
    }
    return crc;
}
static void write_file(const char *path, const void *data, size_t size)
{
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(data, 1, size, f) == size && !fclose(f));
}
static void read_text(const char *path, char output[4096])
{
    FILE *f = fopen(path, "rb");
    assert(f);
    size_t count = fread(output, 1, 4095, f);
    output[count] = 0;
    assert(!ferror(f));
    fclose(f);
}
static void ini_publish_failures(const char *root, const char *ini, const LaunchPlan *launch)
{
    char previous[PATH_CAP], expected[4096], actual[4096], error[160];
    assert(path_preferences_file(previous, root, "bootstrap-previous.ini"));
    read_text(ini, expected);
    const char *saved_backup = "Keep the previous backend configuration\n";
    write_file(previous, saved_backup, strlen(saved_backup));
    for (unsigned failure = 0; failure < 5; failure++) {
        watched_ini = ini;
        deny_ini_close = failure == 0;
        deny_ini_read = failure == 1;
        deny_ini_line = failure == 2;
        probe_path = failure >= 3 ? ini : NULL;
        probe_checks = 0;
        fail_check = failure == 3 ? 1 : 0;
        probe_nonregular = failure == 4;
        assert(!bootstrap_commit(root, launch, error));
        assert(*error);
        watched_ini = probe_path = NULL;
        deny_ini_close = deny_ini_read = deny_ini_line = probe_nonregular = false;
        fail_check = 0;
        read_text(ini, actual);
        assert(!strcmp(expected, actual));
        read_text(previous, actual);
        assert(!strcmp(saved_backup, actual));
    }
    assert(bootstrap_commit(root, launch, error));
    read_text(previous, actual);
    assert(!strcmp(expected, actual));
}
static void options_read_failures(const char *root, const char *game, const GameOptions *defaults,
                                  const GameOptions *title)
{
    char error[160];
    char homebrew[PATH_CAP], backend[PATH_CAP];
    unsigned char data[1024];
    FILE *file = fopen(game, "rb");
    assert(file && fread(data, 1, sizeof data, file) == sizeof data && !fclose(file));
    assert(path_join(backend, root, "_nds/nds-bootstrap-hb-release.nds"));
    memcpy(data + 12, "KBSE", 4);
    write_file(backend, data, sizeof data);
    assert(path_join(homebrew, root, "roms/Options homebrew.nds"));
    memcpy(data + 12, "####", 4);
    write_file(homebrew, data, sizeof data);
    LaunchPlan hb = {0};
    assert(bootstrap_prepare_homebrew(&app, homebrew, "", &hb, error));
    /* Both recovery copies must retain the same slot before injecting failures. */
    assert(game_options_write(root, "", defaults));
    assert(game_options_write(root, game, title));
    for (unsigned layer = 0; layer < 2; layer++) {
        char key[PATH_CAP], name[80], current[PATH_CAP], backup[PATH_CAP];
        if (layer)
            strcpy(key, "defaults");
        else {
            const char *relative = game + strlen(root);
            while (*relative == '/')
                relative++;
            assert(path_resolve_sd(key, "sd:/", relative));
        }
        uint64_t hash = UINT64_C(14695981039346656037);
        for (const unsigned char *p = (const unsigned char *)key; *p; p++) {
            hash ^= *p;
            hash *= UINT64_C(1099511628211);
        }
        snprintf(name, sizeof name, "games/%016" PRIx64 ".ini", hash);
        assert(path_preferences_file(current, root, name));
        strcpy(name + strlen(name) - 3, "bak");
        assert(path_preferences_file(backup, root, name));
        char original[4096], recovered[4096], actual[4096];
        read_text(current, original);
        write_file(backup, original, strlen(original));
        read_text(backup, recovered);
        for (unsigned failure = 0; failure < 3; failure++) {
            watched_ini = current;
            deny_ini_open = failure == 0;
            deny_ini_read = failure == 1;
            deny_ini_close = failure == 2;
            assert(launch_prepare(&app, game, &plan, error));
            assert(plan.options.values[GAME_SLOT] == 2 && strstr(plan.save, ".sav2"));
            watched_backup = backup;
            assert(!launch_prepare(&app, game, &plan, error) && strstr(error, "options"));
            if (layer)
                assert(!bootstrap_prepare_homebrew(&app, homebrew, "", &hb, error) &&
                       strstr(error, "options"));
            else
                assert(bootstrap_prepare_homebrew(&app, homebrew, "", &hb, error));
            GameOptions unchanged = *title;
            assert(!game_options_resolve(root, game, &unchanged));
            assert(!memcmp(&unchanged, title, sizeof unchanged));
            watched_ini = watched_backup = NULL;
            deny_ini_open = deny_ini_read = deny_ini_close = false;
            read_text(current, actual);
            assert(!strcmp(original, actual));
            read_text(backup, actual);
            assert(!strcmp(recovered, actual));
        }
        const char *broken = "version=1\nslot=not-a-number\n";
        write_file(current, broken, strlen(broken));
        assert(launch_prepare(&app, game, &plan, error) && plan.options.values[GAME_SLOT] == 2);
        write_file(backup, broken, strlen(broken));
        assert(!launch_prepare(&app, game, &plan, error) && strstr(error, "options"));
        write_file(current, original, strlen(original));
        write_file(backup, recovered, strlen(recovered));
        /* Truly absent optional settings still use defaults, without creating a record. */
        char held_current[PATH_CAP], held_backup[PATH_CAP];
        assert(snprintf(held_current, sizeof held_current, "%s.held", current) <
               (int)sizeof held_current);
        assert(snprintf(held_backup, sizeof held_backup, "%s.held", backup) <
               (int)sizeof held_backup);
        assert(!rename(current, held_current) && !rename(backup, held_backup));
        assert(launch_prepare(&app, game, &plan, error));
        assert(plan.options.values[GAME_SLOT] == (layer ? 2 : 0));
        struct stat info;
        assert(stat(current, &info) && errno == ENOENT);
        assert(stat(backup, &info) && errno == ENOENT);
        assert(!rename(held_current, current) && !rename(held_backup, backup));
    }
    assert(launch_prepare(&app, game, &plan, error) && plan.options.values[GAME_SLOT] == 2);
}
static void editor_read_failures(const char *root, const char *game)
{
    app_panel(&app, PANEL_NONE);
    for (unsigned defaults = 0; defaults < 2; defaults++) {
        const char *target = defaults ? "" : game;
        GameOptions stored, expected;
        assert(game_options_read(root, target, &stored));
        assert(game_options_write(root, target, &stored));
        assert(game_options_write(root, target, &stored));
        if (defaults)
            game_options_effective(root, "", &expected);
        else
            expected = stored;
        char key[PATH_CAP], name[80], current[PATH_CAP], backup[PATH_CAP];
        if (defaults)
            strcpy(key, "defaults");
        else {
            const char *relative = game + strlen(root);
            while (*relative == '/')
                relative++;
            assert(path_resolve_sd(key, "sd:/", relative));
        }
        uint64_t hash = UINT64_C(14695981039346656037);
        for (const unsigned char *p = (const unsigned char *)key; *p; p++) {
            hash ^= *p;
            hash *= UINT64_C(1099511628211);
        }
        snprintf(name, sizeof name, "games/%016" PRIx64 ".ini", hash);
        assert(path_preferences_file(current, root, name));
        strcpy(name + strlen(name) - 3, "bak");
        assert(path_preferences_file(backup, root, name));
        char original[4096], recovery[4096], actual[4096];
        read_text(current, original);
        write_file(backup, original, strlen(original));
        read_text(backup, recovery);
        for (unsigned failure = 0; failure < 4; failure++) {
            watched_ini = current;
            watched_backup = failure == 3 ? NULL : backup;
            limit_record_failures = true;
            record_reads = 0;
            failed_record_reads = failure == 3 ? 1 : defaults ? 4 : 2;
            deny_ini_open = failure == 0 || failure == 3;
            deny_ini_read = failure == 1;
            deny_ini_close = failure == 2;
            game_editor_open(&app, defaults != 0);
            assert(!app.game_editor.open && app.panel == PANEL_MESSAGE);
            assert(strstr(app.message, "options"));
            record_reads = 0;
            GameOptions unchanged = stored;
            assert(!game_options_load(root, target, &unchanged));
            assert(!memcmp(&unchanged, &stored, sizeof stored));
            watched_ini = watched_backup = NULL;
            limit_record_failures = deny_ini_open = deny_ini_read = deny_ini_close = false;
            read_text(current, actual);
            assert(!strcmp(original, actual));
            read_text(backup, actual);
            assert(!strcmp(recovery, actual));
            app_back(&app);
            game_editor_open(&app, defaults != 0);
            assert(app.game_editor.open);
            assert(!memcmp(&app.game_editor.options, &expected, sizeof expected));
            assert(game_editor_close(&app));
        }
        const char *damaged = "version=1\nslot=invalid\n";
        write_file(current, damaged, strlen(damaged));
        game_editor_open(&app, defaults != 0);
        assert(app.game_editor.open);
        assert(!memcmp(&app.game_editor.options, &expected, sizeof expected));
        assert(game_editor_close(&app));
        char held_current[PATH_CAP], held_backup[PATH_CAP];
        assert(snprintf(held_current, sizeof held_current, "%s.held", current) <
               (int)sizeof held_current);
        assert(snprintf(held_backup, sizeof held_backup, "%s.held", backup) <
               (int)sizeof held_backup);
        assert(!rename(current, held_current) && !rename(backup, held_backup));
        game_editor_open(&app, defaults != 0);
        assert(app.game_editor.open);
        GameOptions missing;
        game_options_defaults(&missing, !defaults);
        assert(!memcmp(&app.game_editor.options, &missing, sizeof missing));
        assert(game_editor_close(&app));
        assert(access(current, F_OK) && errno == ENOENT);
        assert(!rename(held_current, current) && !rename(held_backup, backup));
    }
}
static void save_preflight_failures(const char *root, const char *game)
{
    const char *names[] = {"roms/Game with spaces.sav", "roms/Game with spaces.nds.sav",
                           "roms/saves/Game with spaces.sav"};
    char paths[3][PATH_CAP], directory[PATH_CAP], error[160];
    assert(path_join(directory, root, "roms/saves") && !mkdir(directory, 0777));
    for (unsigned i = 0; i < 3; i++)
        assert(path_join(paths[i], root, names[i]));
    for (unsigned variant = 0; variant < 3; variant++) {
        /* Every recognized location must be inspected, even if it usually does not exist. */
        probe_path = paths[variant];
        probe_checks = 0;
        fail_check = 1;
        error[0] = 0;
        assert(!launch_prepare(&app, game, &plan, error) && strstr(error, "inspect"));
        probe_path = NULL;
        FILE *file = fopen(paths[variant], "wb");
        assert(file && fputc(0x37, file) == 0x37 && !fseek(file, 8191, SEEK_SET));
        assert(fputc(0xA5, file) == 0xA5 && !fclose(file));
        probe_path = paths[variant];
        probe_checks = 0;
        fail_check = 1;
        assert(!launch_prepare(&app, game, &plan, error) && strstr(error, "inspect"));
        fail_check = 2;
        probe_checks = 0;
        assert(launch_prepare(&app, game, &plan, error) && !strcmp(plan.save, paths[variant]));
        assert(probe_checks == 1);
        probe_path = NULL;
        file = fopen(paths[variant], "rb");
        assert(file && fgetc(file) == 0x37 && !fseek(file, 8191, SEEK_SET));
        assert(fgetc(file) == 0xA5 && !fclose(file));
        assert(!remove(paths[variant]));
    }
    GameOptions options;
    game_options_defaults(&options, true);
    options.values[GAME_SLOT] = 1;
    assert(game_options_write(root, game, &options));
    assert(path_join(directory, root, "roms/saves/Game with spaces.sav1"));
    probe_path = directory;
    probe_checks = 0;
    fail_check = 1;
    error[0] = 0;
    assert(!launch_prepare(&app, game, &plan, error) && strstr(error, "inspect"));
    probe_path = NULL;
    assert(!mkdir(directory, 0777));
    error[0] = 0;
    assert(!launch_prepare(&app, game, &plan, error) && strstr(error, "directory"));
    assert(!rmdir(directory));
    game_options_defaults(&options, true);
    assert(game_options_write(root, game, &options));
    assert(launch_prepare(&app, game, &plan, error));
    struct stat status;
    for (unsigned i = 0; i < 3; i++)
        assert(stat(paths[i], &status) && errno == ENOENT);
}
static void ds_warning(const char *root, const char *game, const char *ini)
{
    GameOptions original, saved;
    char before[4096], after[4096];
    assert(game_options_read(root, game, &original));
    read_text(ini, before);
    app_launch_file(&app, game);
    assert(app_ds_warning_pending(&app));
    render_app(&app, top, bottom, "12:00");
    app_ds_warning_input(&app, false, false, false);
    assert(app_ds_warning_pending(&app));
    app_ds_warning_input(&app, true, true, true);
    assert(!app.launch_requested && !app_ds_warning_pending(&app));
    read_text(ini, after);
    assert(!strcmp(before, after));

    app_launch_file(&app, game);
    app.startup_due = true;
    app.launch.log_once = true;
    app_ds_warning_input(&app, true, false, false);
    assert(!app_ds_warning_pending(&app) && app.launch_requested && !app.startup_due);
    assert(app.launch.options.values[GAME_MODE] == 0 && app.launch.log_once);
    assert(game_options_read(root, game, &saved));
    assert(!memcmp(&saved.values, &original.values, sizeof saved.values));

    app_launch_file(&app, game);
    assert(app_ds_warning_pending(&app));
    deny_title_write = true;
    app_ds_warning_input(&app, false, true, false);
    deny_title_write = false;
    assert(!app.launch_requested && app.panel == PANEL_MESSAGE);
    app_panel_close(&app);
    assert(game_options_read(root, game, &saved));
    assert(!memcmp(&saved.values, &original.values, sizeof saved.values));

    app_launch_file(&app, game);
    assert(app_ds_warning_pending(&app));
    app_ds_warning_input(&app, false, true, false);
    assert(!app_ds_warning_pending(&app) && app.launch_requested);
    assert(game_options_read(root, game, &saved));
    GameOptions expected = original;
    expected.values[GAME_MODE] = 0;
    assert(!memcmp(&saved.values, &expected.values, sizeof saved.values));
    app_launch_file(&app, game);
    assert(app.launch_requested && !app.launch.ds_fallback);
    assert(app.launch.options.values[GAME_MODE] == 0);
    app.launch_requested = false;
    assert(game_options_write(root, game, &original));
}

static void enhanced_modes(const char *root, const unsigned char *base)
{
    static unsigned char rom[0xB000];
    char game[PATH_CAP], ini[PATH_CAP], text[4096], error[160];
    assert(path_join(game, root, "roms/Enhanced.nds"));
    assert(path_join(ini, root, "_nds/nds-bootstrap.ini"));
    memcpy(rom, base, 0x200);
    memcpy(rom + 12, "ASME", 4);
    rom[0x12] = 2;
    uint16_t crc = crc16(rom, 0x15E);
    rom[0x15E] = crc;
    rom[0x15F] = crc >> 8;
    put32(rom + 0x1C0, 0x9000);
    put32(rom + 0x1CC, 0x1000);
    put32(rom + 0x1D0, 0xA000);
    put32(rom + 0x1DC, 0x1000);
    for (unsigned i = 0; i < 32; i++) {
        rom[0x8000 + i] = i;
        rom[0x9000 + i] = i + 1;
        rom[0xA000 + i] = i + 2;
    }
    GameOptions settings;
    game_options_defaults(&settings, true);
    settings.values[GAME_SAVE_SIZE] = 0;
    assert(game_options_write(root, game, &settings));
    write_file(game, rom, sizeof rom);
    assert(launch_prepare(&app, game, &plan, error) && !plan.ds_fallback);
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "DSI_MODE=1\n"));
    watched_ini = game;
    deny_dsi_sample = true;
    assert(!bootstrap_prepare(&app, game, &plan, error) && strstr(error, "Check SD access"));
    settings.values[GAME_MODE] = 0;
    assert(game_options_write(root, game, &settings));
    assert(bootstrap_prepare(&app, game, &plan, error) && !plan.ds_fallback);
    watched_ini = NULL;
    deny_dsi_sample = false;
    settings.values[GAME_MODE] = GAME_INHERIT;
    assert(game_options_write(root, game, &settings));

    for (unsigned cpu = 0; cpu < 2; cpu++) {
        unsigned offset = 0x9000 + cpu * 0x1000;
        unsigned char original[32];
        memcpy(original, rom + offset, 32);
        for (unsigned kind = 0; kind < 3; kind++) {
            if (kind == 0)
                memcpy(rom + offset, rom + 0x8000, 32);
            else
                memset(rom + offset, kind == 1 ? 0 : 255, 32);
            write_file(game, rom, sizeof rom);
            assert(launch_prepare(&app, game, &plan, error));
            assert(plan.ds_fallback && plan.options.values[GAME_MODE] == 0);
        }
        memcpy(rom + offset, original, 32);
    }
    ds_warning(root, game, ini);
    assert(inspection_launch_summary(&app, game));
    assert(app.inspection->ds_fallback && app.inspection->options.values[GAME_MODE] == 0);
    inspection_close(&app);
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "DSI_MODE=0\n"));
    assert(game_options_read(root, game, &settings));
    assert(settings.values[GAME_MODE] == GAME_INHERIT);
    settings.values[GAME_MODE] = 2;
    settings.values[GAME_WPA] = 1;
    assert(game_options_write(root, game, &settings));
    assert(!launch_prepare(&app, game, &plan, error) && strstr(error, "Auto or DS"));
    settings.values[GAME_WPA] = GAME_INHERIT;
    settings.values[GAME_MODE] = 1;
    assert(game_options_write(root, game, &settings));
    assert(!launch_prepare(&app, game, &plan, error) && strstr(error, "Auto or DS"));
    write_file(game, rom, sizeof rom);
    assert(launch_prepare(&app, game, &plan, error) && !plan.ds_fallback);
    settings.values[GAME_MODE] = -1;
    assert(game_options_write(root, game, &settings));
    write_file(game, rom, sizeof rom - 1);
    assert(launch_prepare(&app, game, &plan, error) && plan.ds_fallback);
    put32(rom + 0x1D0, 0x9000);
    write_file(game, rom, sizeof rom);
    assert(launch_prepare(&app, game, &plan, error) && plan.ds_fallback);
    put32(rom + 0x1D0, UINT32_MAX);
    write_file(game, rom, sizeof rom);
    assert(launch_prepare(&app, game, &plan, error) && plan.ds_fallback);
    settings.values[GAME_MODE] = 0;
    assert(game_options_write(root, game, &settings));
    assert(launch_prepare(&app, game, &plan, error) && !plan.ds_fallback);
    assert(plan.options.values[GAME_MODE] == 0);

    // Generation V launch contract only. Gameplay requires a separate backend test.
    const char *codes[] = {"IRBO", "IRAO", "IREO", "IRDO"};
    settings.values[GAME_WPA] = 1;
    for (unsigned i = 0; i < sizeof codes / sizeof *codes; i++) {
        memcpy(rom + 12, codes[i], 4);
        crc = crc16(rom, 0x15E);
        rom[0x15E] = crc;
        rom[0x15F] = crc >> 8;
        put32(rom + 0x1D0, 0xA000);
        write_file(game, rom, sizeof rom);
        settings.values[GAME_MODE] = 2;
        assert(game_options_write(root, game, &settings));
        assert(launch_prepare(&app, game, &plan, error) && !plan.ntr && !plan.ds_fallback);
        assert(bootstrap_commit(root, &plan, error));
        read_text(ini, text);
        assert(strstr(text, "DSI_MODE=1\n") && !strstr(text, "DSI_WIFI"));
        write_file(game, rom, 0xA000);
        assert(!launch_prepare(&app, game, &plan, error) && strstr(error, "Auto or DS"));
        settings.values[GAME_MODE] = -1;
        assert(game_options_write(root, game, &settings));
        assert(launch_prepare(&app, game, &plan, error) && plan.ds_fallback);
        settings.values[GAME_MODE] = 0;
        assert(game_options_write(root, game, &settings));
        assert(launch_prepare(&app, game, &plan, error) && !plan.ds_fallback);
        assert(bootstrap_commit(root, &plan, error));
        read_text(ini, text);
        assert(strstr(text, "DSI_MODE=0\n") && !strstr(text, "DSI_WIFI"));
    }
    assert(!remove(ini));
    assert(!remove(game));
}

static void tap_key(unsigned index)
{
    NameKeyBox k = slots_key_box(index);
    slots_touch(&app, k.x + k.width / 2, k.y + k.height / 2);
}

static void test_name_keyboard(SaveManager *manager)
{
    static const char letters[] = "1234567890qwertyuiopasdfghjkl";
    for (unsigned i = 0; i < NAME_KEYS; i++) {
        NameKeyBox k = slots_key_box(i);
        assert(k.x >= 0 && k.x + k.width <= 256 && k.y >= 52 && k.y + k.height <= 192);
        if (i < NAME_SHIFT)
            assert(slots_letter(i, false) == letters[i]);
        if (i > NAME_SHIFT && i < NAME_ERASE)
            assert(slots_letter(i, false) == "zxcvbnm"[i - NAME_SHIFT - 1]);
    }
    slots_input(&app, SLOT_X);
    assert(manager->mode == SLOT_NAME && manager->shift);
    slots_input(&app, SLOT_LEFT);
    assert(slots_letter(manager->cursor, true) == 'P');
    slots_input(&app, SLOT_RIGHT);
    slots_input(&app, SLOT_DOWN);
    assert(slots_letter(manager->cursor, true) == 'A');
    slots_input(&app, SLOT_RIGHT);
    slots_input(&app, SLOT_RIGHT);
    slots_input(&app, SLOT_A);
    assert(!manager->shift);
    tap_key(22);
    slots_input(&app, SLOT_L);
    tap_key(20);
    assert(!strcmp(manager->edit, "Dad"));
    slots_input(&app, SLOT_R);
    tap_key(NAME_SPACE);
    tap_key(21);
    tap_key(18);
    tap_key(35);
    assert(!strcmp(manager->edit, "Dad Son"));
    slots_touch(&app, 8, 34);
    assert(manager->caret == 0);
    slots_input(&app, SLOT_Y);
    tap_key(NAME_SHIFT);
    tap_key(10);
    assert(!strcmp(manager->edit, "QDad Son"));
    tap_key(NAME_ERASE);
    assert(!strcmp(manager->edit, "Dad Son"));
    slots_touch(&app, 245, 34);
    tap_key(NAME_DASH);
    for (int i = 0; i < 8; i++)
        tap_key(i);
    assert(!strcmp(manager->edit, "Dad Son-1234567") && *manager->status);
    tap_key(NAME_CANCEL);
    assert(manager->mode == SLOT_PICK && !*manager->options.slot_names[2]);
    slots_input(&app, SLOT_X);
    tap_key(34);
    tap_key(NAME_SAVE);
    assert(!strcmp(manager->options.slot_names[2], "B"));
    slots_input(&app, SLOT_X);
    slots_input(&app, SLOT_X);
    slots_input(&app, SLOT_A);
    assert(!strcmp(manager->edit, "BQ"));
    slots_input(&app, SLOT_Y);
    slots_input(&app, SLOT_START);
    assert(manager->mode == SLOT_PICK && !strcmp(manager->options.slot_names[2], "B"));
}

static void ntr_wireless(const char *root, const char *game, const char *ini, const char *backend,
                         const unsigned char *base)
{
    char path[PATH_CAP], text[4096], error[160];
    GameOptions o;
    LaunchPlan p;
    game_options_defaults(&o, true);
    o.values[GAME_MODE] = 2;
    o.values[GAME_SAVE_SIZE] = 0;
    assert(game_options_write(root, game, &o));
    const char *shared = "[NDS-BOOTSTRAP]\nDSI_WIFI=1\n[other]\nDSI_WIFI=8\n";
    write_file(ini, shared, strlen(shared));
    assert(launch_prepare(&app, game, &p, error) && p.ntr && !p.options.values[GAME_WPA]);
    assert(bootstrap_commit(root, &p, error));
    read_text(ini, text);
    assert(strstr(text, "DSI_MODE=2\n") && strstr(text, "DSI_WIFI=0 ; Gloam title override") &&
           strstr(text, "[other]\nDSI_WIFI=8"));
    o.values[GAME_WPA] = 1;
    assert(game_options_write(root, game, &o));
    assert(!launch_prepare(&app, game, &p, error) && strstr(error, "newer nds-bootstrap"));
    unsigned char test[1024];
    memcpy(test, base, sizeof test);
    put32(test + 0x40, 768);
    put32(test + 0x44, 22);
    put32(test + 768, 8);
    memcpy(test + 776, "\014dsiwifi.lz77", 13);
    write_file(backend, test, sizeof test);
    assert(!launch_prepare(&app, game, &p, error) && strstr(error, ".ini"));
    uint16_t id = crc16(base + 576, 64);
    assert(p.wifi_crc == id);
    assert(path_join(path, root, "_nds/nds-bootstrap"));
    assert(!mkdir(path, 0777) || errno == EEXIST);
    assert(path_join(path, root, "_nds/nds-bootstrap/dsiWifi"));
    assert(!mkdir(path, 0777) || errno == EEXIST);
    char file[80];
    snprintf(file, sizeof file, "_nds/nds-bootstrap/dsiWifi/%04X.ini", id);
    assert(path_join(path, root, file));
    write_file(path, "broken", 6);
    assert(!launch_prepare(&app, game, &p, error));
    write_file(path, "1,2\n", 4);
    assert(!launch_prepare(&app, game, &p, error) && strstr(error, ".bin"));
    snprintf(file, sizeof file, "_nds/nds-bootstrap/dsiWifi/%04X.bin", id);
    assert(path_join(path, root, file));
    write_file(path, "test", 4);
    assert(launch_prepare(&app, game, &p, error) && p.options.values[GAME_MODE] == 2);
    assert(inspection_launch_summary(&app, game) && app.inspection->wifi_crc == id);
    inspection_close(&app);
    assert(bootstrap_commit(root, &p, error));
    read_text(ini, text);
    assert(strstr(text, "DSI_WIFI=1 ; Gloam title override") && !strstr(text, "DSI_WIFI=0 ;"));
    assert(remove(path) == 0);
    assert(!bootstrap_commit(root, &p, error) && strstr(error, ".bin"));
    assert(path_join(path, root, "_nds/nds-bootstrap/dsiWifi/7FBD.bin"));
    static unsigned char fallback[0x25db0];
    write_file(path, fallback, sizeof fallback);
    char table[230];
    for (int i = 0; i < 115; i++)
        memcpy(table + 2 * i, "1\n", 2);
    assert(path_join(path, root, "_nds/nds-bootstrap/dsiWifi/7FBD.off"));
    write_file(path, table, sizeof table);
    assert(!launch_prepare(&app, game, &p, error));
    snprintf(file, sizeof file, "_nds/nds-bootstrap/dsiWifi/%04X.off", id);
    assert(path_join(path, root, file));
    write_file(path, table, sizeof table);
    assert(launch_prepare(&app, game, &p, error));
    game_options_defaults(&o, true);
    assert(game_options_write(root, game, &o));
    write_file(backend, base, 1024);
    assert(launch_prepare(&app, game, &p, error) && bootstrap_commit(root, &p, error));
    read_text(ini, text);
    assert(strstr(text, "\nDSI_WIFI=1\n") && !strstr(text, "; Gloam") &&
           strstr(text, "DSI_MODE=1\n"));
    puts("PASS: NTR forced mode, WPA gating, matching ARM7 files, fallback offsets and INI "
         "restoration");
}

// A migrated library may have a same-named save in a shared TWiLight Menu++
// folder. Verify the exact paths handed off, using synthetic header and data.
static void nested_save_slots(const char *root, const unsigned char base[1024])
{
    char path[PATH_CAP], game[PATH_CAP], local[PATH_CAP], global[PATH_CAP], ini[PATH_CAP];
    char error[160], text[4096];
    const char *dirs[] = {"roms/nds", "roms/nds/saves", "_nds/TWiLightMenu",
                          "_nds/TWiLightMenu/saves"};
    for (unsigned i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
        assert(path_join(path, root, dirs[i]) && !mkdir(path, 0777));
    }
    unsigned char header[1024];
    memcpy(header, base, sizeof header);
    memcpy(header + 12, "ADAE", 4);
    uint16_t crc = crc16(header, 0x15E);
    header[0x15E] = crc;
    header[0x15F] = crc >> 8;
    assert(path_join(game, root, "roms/nds/Diamond test.nds"));
    assert(path_join(global, root, "_nds/TWiLightMenu/saves/Diamond test.sav"));
    assert(path_join(ini, root, "_nds/nds-bootstrap.ini"));
    write_file(game, header, sizeof header);
    static unsigned char data[524288], copy[524288];
    memset(data, 0xAA, sizeof data);
    write_file(global, data, sizeof data);
    GameOptions options;
    game_options_defaults(&options, true);
    for (int slot = 0; slot < 10; slot++) {
        char relative[64] = "roms/nds/saves/Diamond test.sav", expected[96];
        if (slot)
            snprintf(relative, sizeof relative, "roms/nds/saves/Diamond test.sav%d", slot);
        snprintf(expected, sizeof expected, "SAV_PATH=sd:/%s\n", relative);
        assert(path_join(local, root, relative));
        memset(data, slot + 1, sizeof data);
        write_file(local, data, sizeof data);
        options.values[GAME_SLOT] = slot;
        assert(game_options_write(root, game, &options));
        assert(launch_prepare(&app, game, &plan, error));
        assert(!strcmp(plan.save, local) && plan.save_bytes == sizeof data);
        assert(bootstrap_commit(root, &plan, error));
        read_text(ini, text);
        assert(strstr(text, expected));
        FILE *f = fopen(local, "rb");
        assert(f && fread(copy, 1, sizeof copy, f) == sizeof copy && fgetc(f) == EOF);
        assert(!fclose(f) && !memcmp(data, copy, sizeof copy));
    }
    FILE *f = fopen(global, "rb");
    memset(data, 0xAA, sizeof data);
    assert(f && fread(copy, 1, sizeof copy, f) == sizeof copy && fgetc(f) == EOF);
    assert(!fclose(f) && !memcmp(data, copy, sizeof copy));
    puts("PASS: synthetic ADAE save handoff, ten nested slots and separate shared save");
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *root = argv[1];
    char path[PATH_CAP], game[PATH_CAP], backend[PATH_CAP], error[160], ini[PATH_CAP], text[4096];
    const char *dirs[] = {"roms", "_nds", "_nds/dsi-frontend"};
    for (unsigned i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
        assert(path_join(path, root, dirs[i]));
        assert(!mkdir(path, 0777));
    }
    unsigned char data[1024] = {0};
    memcpy(data + 12, "ASME", 4);
    put32(data + 0x20, 512);
    put32(data + 0x24, 0x02000000);
    put32(data + 0x28, 0x02000000);
    put32(data + 0x2C, 64);
    put32(data + 0x30, 576);
    put32(data + 0x34, 0x037F8000);
    put32(data + 0x38, 0x037F8000);
    put32(data + 0x3C, 64);
    uint16_t crc = crc16(data, 0x15E);
    data[0x15E] = crc;
    data[0x15F] = crc >> 8;
    assert(path_join(game, root, "roms/Game with spaces.nds"));
    write_file(game, data, sizeof data);
    assert(path_join(backend, root, "_nds/nds-bootstrap-release.nds"));
    memcpy(data + 12, "KBSE", 4);
    write_file(backend, data, sizeof data);
    app_init(&app, root, true, true);
    nested_save_slots(root, data);
    enhanced_modes(root, data);
    bool known;
    assert(game_save_size(0x454D5341, &known) == 8192 && known);
    assert(!game_save_size(0x30303030, &known) && !known);
    assert(launch_prepare(&app, game, &plan, error));
    assert(plan.route == LAUNCH_BOOTSTRAP && plan.save_bytes == 8192 && plan.arguments.count == 1);
    assert(strstr(plan.save, "/saves/Game with spaces.sav"));
    struct stat status;
    assert(stat(plan.save, &status)); /* Preflight never creates a save. */
    save_preflight_failures(root, game);
    assert(path_join(ini, root, "_nds/nds-bootstrap.ini"));
    const char *old = "; keep "
                      "comment\n[NDS-BOOTSTRAP]\nNDS_PATH=old\nSAV_PATH=old.sav\nAPP_PATH=stale."
                      "app\nDONOR5_NDS_PATH=sd:/donor.nds\nDEBUG=1\n[OTHER]\nNDS_PATH=other\n";
    write_file(ini, old, strlen(old));
    /* Neither the initial nor final absence check may treat I/O errors as ENOENT. */
    for (unsigned failure = 2; failure <= 3; failure++) {
        probe_path = plan.save;
        probe_checks = 0;
        fail_check = failure;
        assert(!bootstrap_commit(root, &plan, error));
        probe_path = NULL;
        assert(stat(plan.save, &status) && errno == ENOENT);
    }
    assert(bootstrap_commit(root, &plan, error));
    assert(!stat(plan.save, &status) && status.st_size == 8192);
    FILE *save = fopen(plan.save, "rb");
    assert(save);
    for (int i = 0; i < 8192; i++)
        assert(fgetc(save) == 255);
    fclose(save);
    read_text(ini, text);
    assert(strstr(text, "; keep comment") && strstr(text, "DONOR5_NDS_PATH=sd:/donor.nds") &&
           strstr(text, "DEBUG=1"));
    assert(strstr(text, "[OTHER]\nNDS_PATH=other") &&
           strstr(text, "NDS_PATH=sd:/roms/Game with spaces.nds") &&
           strstr(text, "QUIT_PATH=sd:/BOOT.NDS") && !strstr(text, "stale.app"));
    assert(!strstr(text, "LOGGING="));
    ini_publish_failures(root, ini, &plan);
    /* Relaunching must not accumulate empty sections or blank lines. */
    char stable_ini[sizeof text];
    strcpy(stable_ini, text);
    for (int launch = 0; launch < 32; launch++) {
        assert(bootstrap_commit(root, &plan, error));
        read_text(ini, text);
        assert(!strcmp(text, stable_ini));
    }
    ntr_wireless(root, game, ini, backend, data);
    write_file(ini, stable_ini, strlen(stable_ini));
    /* VRAM Auto must not serialize as -1: the backend casts that value to true.
     * Switching back to Auto must also remove a previously explicit boost. */
    assert(!strstr(text, "BOOST_VRAM="));
    for (int boost = 0; boost <= 1; boost++) {
        plan.options.values[GAME_VRAM] = boost;
        assert(bootstrap_commit(root, &plan, error));
        read_text(ini, text);
        assert(strstr(text, boost ? "BOOST_VRAM=1\n" : "BOOST_VRAM=0\n"));
    }
    plan.options.values[GAME_VRAM] = -1;
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(!strstr(text, "BOOST_VRAM="));
    /* Auto preserves the shared logging value; explicit choices replace only backend keys. */
    const char *custom_logging = "[NDS-BOOTSTRAP]\nlogging=1\nLOGGING=9\n"
                                 "[OTHER]\nLOGGING=7\n";
    write_file(ini, custom_logging, strlen(custom_logging));
    assert(launch_prepare(&app, game, &plan, error) &&
           plan.bootstrap_logging == BOOTSTRAP_LOG_KEEP);
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "logging=1\nLOGGING=9\n"));
    for (int logging = BOOTSTRAP_LOG_ON; logging <= BOOTSTRAP_LOG_OFF; logging++) {
        write_file(ini, custom_logging, strlen(custom_logging));
        app.bootstrap_logging = logging;
        assert(launch_prepare(&app, game, &plan, error) && plan.bootstrap_logging == logging);
        assert(bootstrap_commit(root, &plan, error));
        read_text(ini, text);
        assert(strstr(text, "[OTHER]\nLOGGING=7\n") && !strstr(text, "logging=1\n") &&
               !strstr(text, "LOGGING=9\n"));
        const char *written =
            strstr(text, logging == BOOTSTRAP_LOG_ON ? "LOGGING=1\n" : "LOGGING=0\n");
        assert(written && !strstr(written + 1, "LOGGING="));
    }
    app.bootstrap_logging = BOOTSTRAP_LOG_KEEP;
    assert(launch_prepare(&app, game, &plan, error));
    /* Capture keeps an existing root log, saves the new one, and restores Auto on retry. */
    char root_log[PATH_CAP], archive[PATH_CAP], archived_previous[PATH_CAP], marker[PATH_CAP];
    assert(path_join(root_log, root, "NDSBTSRP.LOG"));
    assert(path_preferences_file(archive, root, "last-bootstrap.log"));
    assert(path_preferences_file(archived_previous, root, "previous-bootstrap.log"));
    assert(path_preferences_file(marker, root, "bootstrap-log.pending"));
    write_file(root_log, "old log", 7);
    write_file(ini, custom_logging, strlen(custom_logging));
    plan.log_once = true;
    assert(bootstrap_commit(root, &plan, error));
    assert(stat(root_log, &status) && !stat(marker, &status));
    read_text(ini, text);
    assert(strstr(text, "LOGGING=1 ; Gloam one-launch capture") &&
           strstr(text, "; Gloam saved logging: logging=1"));
    write_file(root_log, "new log", 7);
    assert(bootstrap_collect_log(root));
    assert(stat(marker, &status) && stat(root_log, &status));
    read_text(archive, text);
    assert(!strcmp(text, "new log"));
    read_text(archived_previous, text);
    assert(!strcmp(text, "old log"));
    assert(launch_prepare(&app, game, &plan, error) && !plan.log_once);
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "logging=1\nLOGGING=9\n") && !strstr(text, "Gloam saved") &&
           !strstr(text, "Gloam one-launch"));
    /* Region and frequency overrides cannot leak to a title using the shared settings. */
    const char *shared_av = "[NDS-BOOTSTRAP]\nregion=1\nUSE_ROM_REGION=0\nSOUND_FREQ=0\n"
                            "[OTHER]\nREGION=5\nSOUND_FREQ=9\n";
    write_file(ini, shared_av, strlen(shared_av));
    plan.options.values[GAME_REGION] = GAME_REGION_JAPAN;
    plan.options.values[GAME_SOUND_FREQ] = 1;
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "REGION=0 ; Gloam title override\n") &&
           strstr(text, "USE_ROM_REGION=0 ; Gloam title override\n") &&
           strstr(text, "SOUND_FREQ=1 ; Gloam title override\n") &&
           strstr(text, "[OTHER]\nREGION=5\nSOUND_FREQ=9\n"));
    char av_snapshot[4096];
    strcpy(av_snapshot, text);
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(!strcmp(text, av_snapshot));
    plan.options.values[GAME_REGION] = GAME_REGION_ROM;
    plan.options.values[GAME_SOUND_FREQ] = -1;
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "REGION=-1 ; Gloam title override\n") &&
           strstr(text, "USE_ROM_REGION=1 ; Gloam title override\n") &&
           strstr(text, "SOUND_FREQ=0\n") && !strstr(text, "SOUND_FREQ=1 ;"));
    assert(launch_prepare(&app, game, &plan, error));
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "region=1\nUSE_ROM_REGION=0\nSOUND_FREQ=0\n") &&
           strstr(text, "[OTHER]\nREGION=5\nSOUND_FREQ=9\n") && !strstr(text, "; Gloam"));
    /* Optional overlay controls replace duplicate backend keys only when selected. */
    const char *custom_overlay = "[NDS-BOOTSTRAP]\nGUI_LANGUAGE=fr\nSCREEN_SWAP_HOTKEY=123\n";
    write_file(ini, custom_overlay, strlen(custom_overlay));
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "GUI_LANGUAGE=fr\n") && strstr(text, "SCREEN_SWAP_HOTKEY=123\n"));
    plan.options.values[GAME_OVERLAY_LANGUAGE] = 1;
    for (int swap = 0; swap < 3; swap++) {
        plan.options.values[GAME_SCREEN_SWAP] = swap;
        assert(bootstrap_commit(root, &plan, error));
        read_text(ini, text);
        char expected[48];
        snprintf(expected, sizeof expected, "SCREEN_SWAP_HOTKEY=%X\n",
                 game_option_screen_swap(swap));
        assert(strstr(text, "GUI_LANGUAGE=ja\n") && !strstr(text, "GUI_LANGUAGE=fr\n"));
        assert(strstr(text, expected) && !strstr(text, "SCREEN_SWAP_HOTKEY=123\n"));
        assert(!strstr(strstr(text, "GUI_LANGUAGE=") + 1, "GUI_LANGUAGE="));
    }
    /* Sidecar discovery never reuses another game's manual, and fails closed on I/O errors. */
    char manual[PATH_CAP];
    assert(path_join(manual, root, "roms/Game with spaces.txt"));
    const char *custom_manual = "[NDS-BOOTSTRAP]\nMANUAL_PATH=sd:/custom.txt\n";
    write_file(ini, custom_manual, strlen(custom_manual));
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "MANUAL_PATH=sd:/custom.txt\n"));
    plan.options.values[GAME_MANUAL] = 1;
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "MANUAL_PATH=\n") && !strstr(text, "sd:/custom.txt"));
    write_file(manual, "A title manual\n", 15);
    char book[PATH_CAP], resolved[PATH_CAP];
    assert(inspection_find_manual(&app, game, resolved) && !strcmp(manual, resolved));
    assert(path_join(book, root, "roms/manuals") && !mkdir(book, 0777));
    assert(path_join(book, root, "roms/manuals/Game with spaces.epub"));
    write_file(book, "test", 4);
    assert(inspection_find_manual(&app, game, resolved) && !strcmp(book, resolved));
    app.storage_lost = true;
    assert(!inspection_find_manual(&app, game, resolved) && !*resolved);
    app.storage_lost = false;
    assert(!remove(book));
    assert(inspection_find_manual(&app, game, resolved) && !strcmp(manual, resolved));
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "MANUAL_PATH=sd:/roms/Game with spaces.txt\n"));
    char before_manual_failure[sizeof text];
    strcpy(before_manual_failure, text);
    probe_path = manual;
    probe_checks = 0;
    fail_check = 1;
    assert(!bootstrap_commit(root, &plan, error) && strstr(error, "manual"));
    probe_path = NULL;
    read_text(ini, text);
    assert(!strcmp(text, before_manual_failure));
    write_file(manual, "", 0);
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "MANUAL_PATH=\n"));
    assert(!remove(manual) && !mkdir(manual, 0777));
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "MANUAL_PATH=\n"));
    assert(!rmdir(manual));
    write_file(manual, "A title manual\n", 15);
    plan.options.values[GAME_MANUAL] = 0;
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "MANUAL_PATH=\n"));
    GameOptions defaults, item, effective;
    game_options_defaults(&defaults, false);
    defaults.values[GAME_CPU] = 1;
    defaults.values[GAME_LANGUAGE] = 2;
    defaults.values[GAME_OVERLAY_LANGUAGE] = 30;
    defaults.values[GAME_SCREEN_SWAP] = 2;
    defaults.values[GAME_MANUAL] = 1;
    defaults.values[GAME_SOUND_FREQ] = 1;
    assert(game_options_write(root, "", &defaults));
    game_options_defaults(&item, true);
    item.values[GAME_CPU] = 0;
    item.values[GAME_REGION] = GAME_REGION_CONSOLE;
    item.values[GAME_SLOT] = 2;
    assert(game_options_write(root, game, &item));
    game_options_effective(root, game, &effective);
    assert(effective.values[GAME_CPU] == 0 && effective.values[GAME_LANGUAGE] == 2 &&
           effective.values[GAME_SLOT] == 2 && effective.values[GAME_OVERLAY_LANGUAGE] == 30 &&
           effective.values[GAME_SCREEN_SWAP] == 2 && effective.values[GAME_MANUAL] == 1);
    options_read_failures(root, game, &defaults, &item);
    assert(launch_prepare(&app, game, &plan, error) && strstr(plan.save, ".sav2"));
    assert(bootstrap_commit(root, &plan, error));
    assert(!stat(plan.save, &status) && status.st_size == 8192);
    char slot2[PATH_CAP];
    path_copy(slot2, plan.save, PATH_CAP);
    app_category(&app, CATEGORY_GAMES);
    browser_restore_selection(&app, game);
    app_panel(&app, PANEL_ACTIONS);
    app_action_turn_page(&app, 1);
    app_panel_move(&app, 2);
    assert(app.panel_selection == ACTION_SAVE_SLOTS);
    app_panel_activate(&app);
    assert(app.slots);
    for (int i = 0; i < 10; i++)
        slots_tick(&app);
    SaveManager *manager = app.slots;
    assert(manager->active == 2 && manager->info[2].state == SLOT_USED &&
           manager->info[2].bytes == 8192);
    assert(manager->info[9].state == SLOT_EMPTY);
    static uint16_t slot_top[256 * 192], slot_bottom[256 * 192];
    render_app(&app, slot_top, slot_bottom, "12:00");
    assert(slot_bottom[(26 + 2 * 14 + 4) * 256 + 10] != slot_bottom[(26 + 3 * 14 + 4) * 256 + 10]);
    test_name_keyboard(manager);
    slots_input(&app, SLOT_R);
    assert(manager->options.ask_slot);
    slots_input(&app, SLOT_Y);
    manager->selected = 9;
    slots_input(&app, SLOT_A);
    slots_input(&app, SLOT_A);
    assert(manager->mode == SLOT_COPY);
    slots_tick(&app);
    slots_input(&app, SLOT_B);
    for (int i = 0; i < 10; i++)
        slots_tick(&app);
    assert(manager->info[9].state == SLOT_EMPTY);
    for (int pass = 0; pass < 2; pass++) {
        manager->selected = 2;
        slots_input(&app, SLOT_Y);
        manager->selected = 9;
        slots_input(&app, SLOT_A);
        assert(manager->mode == SLOT_CONFIRM);
        slots_input(&app, SLOT_A);
        for (int i = 0; i < 20; i++)
            slots_tick(&app);
        assert(manager->info[9].state == SLOT_USED);
    }
    char copy[PATH_CAP];
    path_copy(copy, slot2, sizeof copy);
    copy[strlen(copy) - 1] = '9';
    assert(!stat(copy, &status) && status.st_size == 8192);
    assert(!remove(copy));
    strcat(copy, ".bak1");
    assert(!stat(copy, &status) && status.st_size == 8192);
    assert(!remove(copy));
    slots_input(&app, SLOT_B);
    assert(app.panel == PANEL_ACTIONS && app.panel_selection == ACTION_SAVE_SLOTS);
    app_back(&app);
    app_launch_file(&app, game);
    assert(app.slots && app.slots->prompt && !app.launch_requested);
    slots_input(&app, SLOT_B);
    assert(!app.slots && !app.launch_requested);
    app_launch_file(&app, game);
    for (int i = 0; i < 10; i++)
        slots_tick(&app);
    slots_input(&app, SLOT_DOWN);
    slots_input(&app, SLOT_A);
    assert(!app.slots && app.launch_requested && strstr(app.launch.save, ".sav3"));
    app.launch_requested = false;
    GameOptions selected;
    assert(game_options_load(root, game, &selected) && selected.values[GAME_SLOT] == 3 &&
           selected.ask_slot && !strcmp(selected.slot_names[2], "B"));
    assert(game_options_write(root, game, &item));
    write_file(slot2, "test", 4);
    assert(!launch_prepare(&app, game, &plan, error) && strstr(error, "size differs"));
    read_text(slot2, text);
    assert(!strcmp(text, "test"));
    item.values[GAME_SLOT] = 0;
    assert(game_options_write(root, game, &item));
    assert(path_join(path, root, "roms/Game with spaces.sav"));
    write_file(path, "conflict", 8);
    assert(!launch_prepare(&app, game, &plan, error) && strstr(error, "Multiple"));
    assert(!remove(path));
    item.values[GAME_SAVE_SIZE] = 0;
    assert(game_options_write(root, game, &item));
    assert(launch_prepare(&app, game, &plan, error) && !plan.save_bytes && !*plan.save);
    item.values[GAME_SAVE_SIZE] = GAME_INHERIT;
    item.values[GAME_LANGUAGE] = 999;
    assert(!game_options_write(root, game, &item));
    item.values[GAME_LANGUAGE] = GAME_INHERIT;
    assert(!game_options_write(root, "/outside/game.nds", &item));
    app_category(&app, CATEGORY_GAMES);
    for (int i = 0; i < app.entry_count; i++)
        if (!strcmp(app.entries[i].path, game))
            app.locations[1].selected = i;
    char pre_summary_ini[4096];
    read_text(ini, pre_summary_ini);
    assert(path_join(path, root, "_nds/release-bootstrap.ver"));
    write_file(path, "Release fixture\n", strlen("Release fixture\n"));
    app_panel(&app, PANEL_ACTIONS);
    app.panel_selection = ACTION_LAUNCH_SUMMARY;
    app_panel_activate(&app);
    assert(app.panel == PANEL_LAUNCH_SUMMARY && app.inspection && !app.launch_requested);
    assert(!strcmp(app.inspection->version, "Release fixture"));
    assert(app.inspection->title_overrides & (1u << GAME_CPU));
    assert(app.inspection->options.values[GAME_REGION] == GAME_REGION_CONSOLE &&
           (app.inspection->title_overrides & (1u << GAME_REGION)));
    assert(app.inspection->options.values[GAME_SOUND_FREQ] == 1 &&
           !(app.inspection->title_overrides & (1u << GAME_SOUND_FREQ)));
    render_app(&app, top, bottom, "12:00");
    const char *bad_versions[] = {
        "Release fixture with a very long version name over 47 characters",
        "Release fixture\nextra line",
        "Release fixture\0hidden",
    };
    for (unsigned i = 0; i < sizeof bad_versions / sizeof *bad_versions; i++) {
        size_t bytes = strlen(bad_versions[i]) + (i == 2 ? sizeof "hidden" : 0);
        write_file(path, bad_versions[i], bytes);
        assert(inspection_launch_summary(&app, game));
        assert(!strcmp(app.inspection->version, "Version file unavailable"));
    }
    write_file(path, "Release fixture\r\n", strlen("Release fixture\r\n"));
    assert(inspection_launch_summary(&app, game));
    assert(!strcmp(app.inspection->version, "Release fixture"));
    app_back(&app);
    assert(app.panel == PANEL_ACTIONS && app.panel_selection == ACTION_LAUNCH_SUMMARY);
    app.panel_selection = ACTION_LAUNCH_LOGGED;
    app_panel_activate(&app);
    assert(app.launch_requested && app.launch.log_once &&
           app.bootstrap_logging == BOOTSTRAP_LOG_KEEP);
    app.launch_requested = false;
    app_back(&app);
    read_text(ini, text);
    assert(!strcmp(text, pre_summary_ini)); /* Neither action commits until launch. */
    editor_read_failures(root, game);
    game_editor_open(&app, false);
    assert(app.game_editor.open);
    for (int i = 0; i < 40; i++) {
        game_editor_move(&app, 1);
        game_editor_adjust(&app, -1);
        render_app(&app, top, bottom, "12:00");
    }
    assert(game_editor_close(&app) && !app.game_editor.open);
    /* SELECT submenus return to their original menu row and keep saved edits. */
    app_panel(&app, PANEL_ACTIONS);
    app_action_turn_page(&app, 1);
    int actions_scroll = app.panel_scroll;
    app_panel_activate(&app);
    assert(app.game_editor.open);
    game_editor_adjust(&app, 1);
    GameOptions edited = app.game_editor.options;
    app_back(&app);
    assert(!app.game_editor.open && app.panel == PANEL_ACTIONS);
    assert(app_action_page(&app) == ACTION_PAGE_LAUNCH &&
           app.panel_selection == ACTION_TITLE_OPTIONS && app.panel_scroll == actions_scroll);
    GameOptions saved;
    assert(game_options_read(root, game, &saved) && !memcmp(&saved, &edited, sizeof saved));
    app_panel_activate(&app);
    game_editor_adjust(&app, 1);
    path_copy(app.game_editor.path, "/outside/title.nds", PATH_CAP);
    app_back(&app);
    assert(app.game_editor.open && *app.game_editor.status); /* Save failure stays in editor. */
    path_copy(app.game_editor.path, game, PATH_CAP);
    app_back(&app);
    assert(!app.game_editor.open && app.panel == PANEL_ACTIONS);
    app_back(&app);
    assert(app.panel == PANEL_NONE);
    game_editor_open(&app, true);
    assert(app.game_editor.open && app.game_editor.defaults);
    assert(game_editor_close(&app));
    /* A malformed INI must not be replaced even if the ROM passes preflight. */
    game_options_defaults(&item, true);
    assert(game_options_write(root, game, &item));
    assert(launch_prepare(&app, game, &plan, error));
    write_file(ini, "[broken\n", 8);
    assert(!bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(!strcmp(text, "[broken\n"));
    const char binary_ini[] = "[NDS-BOOTSTRAP]\nDEBUG=1\0NDS_PATH=damaged\n";
    write_file(ini, binary_ini, sizeof binary_ini - 1);
    assert(!bootstrap_commit(root, &plan, error) && strstr(error, "binary data"));
    FILE *unchanged_ini = fopen(ini, "rb");
    assert(unchanged_ini &&
           fread(text, 1, sizeof binary_ini - 1, unchanged_ini) == sizeof binary_ini - 1);
    assert(!memcmp(text, binary_ini, sizeof binary_ini - 1));
    fclose(unchanged_ini);
    write_file(ini, old, strlen(old));
    char hb[PATH_CAP], hb_backend[PATH_CAP];
    assert(path_join(hb, root, "roms/HB target.nds"));
    memcpy(data + 12, "####", 4);
    write_file(hb, data, sizeof data);
    assert(path_join(hb_backend, root, "_nds/nds-bootstrap-hb-release.nds"));
    memcpy(data + 12, "KBSE", 4);
    write_file(hb_backend, data, sizeof data);
    memset(&plan, 0, sizeof plan);
    app.bootstrap_logging = BOOTSTRAP_LOG_ON;
    assert(bootstrap_prepare_homebrew(&app, hb, game, &plan, error));
    assert(plan.route == LAUNCH_BOOTSTRAP_HB && !strcmp(plan.homebrew_argument, game));
    assert(bootstrap_commit(root, &plan, error));
    read_text(ini, text);
    assert(strstr(text, "HOMEBREW_ARG=sd:/roms/Game with spaces.nds"));
    assert(strstr(text, "LOGGING=1\n"));
    assert(strstr(text, "RAM_DRIVE_PATH=\nRAM_DRIVE_SIZE=0"));
    assert(!bootstrap_prepare_homebrew(&app, "/outside/app.nds", game, &plan, error));
    puts("PASS: bootstrap preflight/INI preservation, known save sizes, isolated slots, no-resize "
         "conflicts and game defaults/overrides/editor");
}
