#include "app.h"
#include "paths.h"
#include "picker.h"
#include "preferences.h"
#include "settings.h"
#include "splash_preferences.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
/* Observe only splash_load, not fixture creation or the surrounding app. */
static bool watch_input;
static unsigned input_calls, fail_input, end_seeks;
static size_t input_bytes, allocation_bytes;
size_t __real_fread(void *, size_t, size_t, FILE *);
#ifdef __GLIBC__
size_t __real___fread_chk(void *, size_t, size_t, size_t, FILE *);
#endif
void *__real_malloc(size_t);
int __real_fseek(FILE *, long, int);
static bool stop_read(size_t bytes)
{
    if (!watch_input)
        return false;
    input_bytes += bytes;
    return ++input_calls == fail_input;
}
size_t __wrap_fread(void *buffer, size_t size, size_t count, FILE *file)
{
    return __real_fread(buffer, size, stop_read(size * count) ? count / 2 : count, file);
}
#ifdef __GLIBC__
size_t __wrap___fread_chk(void *buffer, size_t capacity, size_t size, size_t count, FILE *file)
{
    return __real___fread_chk(buffer, capacity, size, stop_read(size * count) ? count / 2 : count,
                              file);
}
#endif
void *__wrap_malloc(size_t bytes)
{
    if (watch_input)
        allocation_bytes += bytes;
    return __real_malloc(bytes);
}
int __wrap_fseek(FILE *file, long offset, int origin)
{
    if (watch_input && origin == SEEK_END)
        end_seeks++;
    return __real_fseek(file, offset, origin);
}
static void input_checks(const char *root)
{
    char valid[PATH_CAP], bad[PATH_CAP];
    assert(path_join(valid, root, "valid.gsp") && path_join(bad, root, "bad-input.gsp"));
    unsigned char header[16];
    FILE *file = fopen(valid, "rb");
    assert(file && fread(header, 1, sizeof header, file) == sizeof header && !fclose(file));
    Splash splash = {0};
    /* Wrong magic, mismatched length, too small, and too large must fail before allocation. */
    const size_t sizes[] = {SPLASH_FILE_CAP, SPLASH_FILE_CAP, 63, SPLASH_FILE_CAP + 1};
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        unsigned char candidate[16];
        memcpy(candidate, header, sizeof candidate);
        if (!i) {
            candidate[0] = '?';
            for (unsigned byte = 0; byte < 4; byte++)
                candidate[8 + byte] = (unsigned char)(sizes[i] >> (8 * byte));
        }
        file = fopen(bad, "wb");
        assert(file && fwrite(candidate, 1, sizeof candidate, file) == sizeof candidate);
        assert(!ftruncate(fileno(file), sizes[i]) && !fclose(file));
        input_calls = fail_input = end_seeks = 0;
        input_bytes = allocation_bytes = 0;
        watch_input = true;
        bool loaded = splash_load(&splash, bad);
        watch_input = false;
        assert(!loaded && !splash.data && !splash.sound);
        assert(!allocation_bytes && !end_seeks && input_bytes <= sizeof header);
    }
    /* Interrupted header/body reads must leave no partial package or decoded layers. */
    for (unsigned failure = 1; failure <= 2; failure++) {
        input_calls = end_seeks = 0;
        fail_input = failure;
        watch_input = true;
        bool loaded = splash_load(&splash, valid);
        watch_input = false;
        assert(!loaded && !splash.data && !splash.bytes && !splash.count && !splash.sound);
        assert(input_calls == failure && !end_seeks);
        for (unsigned i = 0; i < SPLASH_LAYER_CAP; i++)
            assert(!splash.layers[i].decoded);
    }
    fail_input = 0;
    assert(splash_load(&splash, valid)); /* A failed load must not poison a later retry. */
    splash_close(&splash);
    assert(!remove(bad));
}
static App app, restored;
static struct {
    unsigned before;
    uint16_t pixels[256 * 192];
    unsigned after;
} top, bottom;
static void draw(Splash *splash, unsigned tick, bool reduced)
{
    top.before = top.after = bottom.before = bottom.after = 0x12345678;
    assert(splash_prepare(splash, tick, reduced));
    splash_render(splash, tick, reduced, top.pixels, bottom.pixels);
    assert(top.before == 0x12345678 && top.after == 0x12345678);
    assert(bottom.before == 0x12345678 && bottom.after == 0x12345678);
}
static void compressed_checks(const char *root)
{
    Splash splash = {0};
    char path[PATH_CAP];
    const char *valid[] = {"compressed.gsp", "compressed-direct.gsp"};
    for (unsigned i = 0; i < 2; i++) {
        assert(path_join(path, root, valid[i]) && splash_load(&splash, path));
        unsigned char *buffer = splash.layers[0].decoded;
        assert(buffer && splash.layers[0].decoded_frame == UINT32_MAX);
        draw(&splash, 0, false);
        assert(top.pixels[0] == 0x801F && bottom.pixels[0] == 0x8000);
        draw(&splash, 3, false);
        assert(top.pixels[0] == 0x83E0);
        draw(&splash, 6, false);
        assert(top.pixels[0] == 0xFC00);
        draw(&splash, 9, false);
        assert(top.pixels[0] == 0x801F);
        draw(&splash, 0, true);
        assert(top.pixels[0] == 0xFC00 && splash.layers[0].decoded == buffer);
        /* A second render of the same frame does not decode again. */
        buffer[0] = 0;
        assert(splash_prepare(&splash, 0, true) && buffer[0] == 0);
        splash_close(&splash);
    }
    const char *bad_frames[] = {"short", "large", "adler", "truncated"};
    for (unsigned i = 0; i < 4; i++) {
        char name[64];
        snprintf(name, sizeof name, "bad-frame-%s.gsp", bad_frames[i]);
        assert(path_join(path, root, name) && splash_load(&splash, path));
        draw(&splash, 0, false);
        assert(!splash_prepare(&splash, 3, false));
        assert(splash.layers[0].decoded_frame == UINT32_MAX);
        splash_close(&splash);
    }
    const char *bad_tables[] = {"codec", "start", "end", "reserved"};
    for (unsigned i = 0; i < 4; i++) {
        char name[64];
        snprintf(name, sizeof name, "bad-packed-%s.gsp", bad_tables[i]);
        assert(path_join(path, root, name));
        assert(!splash_load(&splash, path) && !splash.data);
    }
}
static void motion_checks(const char *root)
{
    char path[PATH_CAP];
    Splash splash = {0};
    assert(path_join(path, root, "motion.gsp") && splash_load(&splash, path));
    assert(splash.layers[0].motion && splash.background == 0x801F);
    draw(&splash, 11, false);
    assert(top.pixels[96 * 256 + 128] == 0x801F);
    draw(&splash, 42, false);
    assert(top.pixels[96 * 256 + 128] == 0x83E0);
    assert(top.pixels[0] == 0x801F); /* Bottom layers cannot spill to the upper display. */
    draw(&splash, 72, false);
    assert(top.pixels[96 * 256 + 128] == 0x801F);
    draw(&splash, 0, true);
    assert(top.pixels[96 * 256 + 128] == 0x83E0);
    assert(splash_needs_frame(&splash, 42, 43, false));
    assert(!splash_needs_frame(&splash, 42, 43, true));
    const unsigned scales[] = {0, 1, 25, 100, 400};
    for (unsigned reveal = 0; reveal < 5; reveal++)
        for (unsigned easing = 0; easing < 4; easing++)
            for (unsigned repeat = 0; repeat < 3; repeat++)
                for (unsigned i = 0; i < 5; i++) {
                    SplashLayer *layer = &splash.layers[0];
                    layer->effect = reveal;
                    layer->easing = easing;
                    layer->repeat = repeat;
                    layer->start_scale = scales[i];
                    layer->end_scale = scales[4 - i];
                    layer->start_x = -512;
                    layer->start_y = 512;
                    layer->end_x = 512;
                    layer->end_y = -512;
                    for (unsigned tick = 0; tick < 180; tick += 13)
                        draw(&splash, tick, false);
                }
    splash_close(&splash);
    const char *bad[] = {"scale",    "alpha",    "easing",     "repeat",   "sequence",
                         "reserved", "position", "background", "zero-time"};
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {
        char name[64];
        snprintf(name, sizeof name, "bad-motion-%s.gsp", bad[i]);
        assert(path_join(path, root, name));
        assert(!splash_load(&splash, path) && !splash.data);
    }
}

static bool option(const char *name)
{
    for (int page = 0; page < settings_section_count(&app); page++)
        for (int row = 0; row < settings_option_count(&app, page); row++)
            if (!strcmp(settings_option(&app, page, row)->label, name)) {
                app.settings.section = page;
                app.settings.selected = row;
                return true;
            }
    return false;
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    input_checks(argv[1]);
    motion_checks(argv[1]);
    char valid[PATH_CAP], bad[PATH_CAP];
    assert(path_join(valid, argv[1], "valid.gsp") && path_join(bad, argv[1], "bad.gsp"));
    Splash splash = {0};
    assert(splash_load(&splash, valid));
    assert(splash.duration == 120 && splash.count == 3 && !splash.sound);
    assert(splash_playing(&splash, 0, true, false, false));
    assert(!splash_playing(&splash, 0, false, false, false));
    assert(splash_playing(&splash, 119, false, true, false));
    assert(!splash_playing(&splash, 120, false, true, false));
    assert(!splash_playing(&splash, 0, true, true, true));
    assert(splash_needs_frame(&splash, UINT32_MAX, 0, false));
    assert(splash_needs_frame(&splash, 0, 30, false));
    assert(!splash_needs_frame(&splash, 30, 110, false));
    assert(!splash_needs_frame(&splash, 0, 30, true));
    draw(&splash, 0, false);
    assert(top.pixels[96 * 256 + 128] == 0x801f);
    draw(&splash, 30, false);
    assert(top.pixels[96 * 256 + 128] == 0x83e0);
    assert(bottom.pixels[96 * 256 + 128] == 0xfc00);
    draw(&splash, 0, true);
    assert(top.pixels[96 * 256 + 128] == 0x83e0);
    size_t bytes = splash.bytes;
    unsigned char *original = malloc(bytes);
    assert(original);
    memcpy(original, splash.data, bytes);
    splash_close(&splash);
    for (unsigned i = 0; i < 80; i++) {
        unsigned char saved = original[i];
        original[i] ^= 0x81;
        FILE *file = fopen(bad, "wb");
        assert(file && fwrite(original, 1, bytes, file) == bytes && !fclose(file));
        assert(!splash_load(&splash, bad) && !splash.data && !splash.sound);
        original[i] = saved;
    }
    free(original);
    const char *invalid[] = {"duration", "layers", "width", "frames", "offset", "sound"};
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; i++) {
        char name[64];
        snprintf(name, sizeof name, "bad-%s.gsp", invalid[i]);
        assert(path_join(bad, argv[1], name));
        assert(!splash_load(&splash, bad) && !splash.data);
    }
    assert(path_join(bad, argv[1], "sound.gsp"));
    assert(splash_load(&splash, bad));
    assert(splash.sound && splash.sound_bytes == 32000);
    assert(((uintptr_t)splash.sound & 3) == 0 && splash.sound[0] == 2000);
    splash_close(&splash);
    assert(path_join(bad, argv[1], "missing.gsp"));
    assert(splash_thumbnail(&app.artwork, valid));
    assert(app.artwork.width == 64 && app.artwork.height == 96);
    assert(splash_load(&splash, valid));
    draw(&splash, 0, true);
    for (int y = 0; y < 48; y++)
        for (int x = 0; x < 64; x++) {
            assert(app.artwork.pixels[y * 64 + x] == top.pixels[y * 4 * 256 + x * 4]);
            assert(app.artwork.pixels[(y + 48) * 64 + x] == bottom.pixels[y * 4 * 256 + x * 4]);
        }
    splash_close(&splash);
    app_init(&app, argv[1], true, true);
    assert(app.splash_mode == SPLASH_THEME && !app.splash_once && !app.splash_sound);
    path_copy(app.splash_path, valid, PATH_CAP);
    app.splash_mode = SPLASH_CUSTOM;
    assert(splash_load_selected(&splash, &app, false));
    assert(splash.layers[0].format == 1 && splash.count == 3);
    strcpy(app.theme_id, "probe");
    path_copy(app.splash_path, bad, PATH_CAP);
    assert(splash_load_selected(&splash, &app, false) && splash.layers[0].format == 0);
    assert(path_join(app.splash_path, argv[1], "bad-frame-first.gsp"));
    assert(splash_load_selected(&splash, &app, false) && splash.layers[0].format == 0);
    strcpy(app.theme_id, "missing");
    assert(splash_load_selected(&splash, &app, false) && splash.layers[0].decoded);
    char shared[PATH_CAP];
    assert(path_join(shared, argv[1], "_nds/dsi-frontend/themes/default/splash.gsp"));
    assert(!remove(shared));
    assert(splash_load_selected(&splash, &app, false) && splash.count == 1 &&
           !splash.layers[0].decoded);
    app.splash_mode = SPLASH_OFF;
    assert(!splash_load_selected(&splash, &app, false));
    assert(splash_load_selected(&splash, &app, true) && app.splash_mode == SPLASH_OFF);
    app.splash_mode = SPLASH_CUSTOM;
    path_copy(app.splash_path, valid, PATH_CAP);
    app.theme_id[0] = 0;
    app.recovery_mode = true;
    assert(!splash_load_selected(&splash, &app, false) && !splash.data);
    assert(!splash_load_selected(&splash, &app, true) && !splash.data);
    app.recovery_mode = false;
    settings_open(&app);
    assert(option("Splash playback"));
    settings_adjust(&app, 1);
    assert(app.splash_once);
    assert(option("Splash sound"));
    settings_adjust(&app, 1);
    assert(app.splash_sound);
    assert(option("Preview splash"));
    settings_activate(&app);
    assert(app.splash_preview_requested);
    assert(app_save(&app));
    app_init(&restored, argv[1], true, true);
    assert(restored.splash_once && restored.splash_sound && restored.splash_mode == SPLASH_CUSTOM);
    assert(!strcmp(restored.splash_path, valid));
    assert(picker_open_splash(&app));
    int index = 0;
    while (index < app.picker.count && strcmp(app.picker.entries[index].name, "valid.gsp"))
        index++;
    assert(index < app.picker.count);
    picker_move(&app, index);
    for (int i = 0; i < 7; i++)
        picker_tick(&app);
    assert(app.picker.preview.ready);
    picker_activate(&app);
    assert(!app.picker.open && app.splash_mode == SPLASH_CUSTOM);
    compressed_checks(argv[1]);
    puts("PASS: compressed/raw splash pixels, timing, skip, reduced motion, mutation rejection, "
         "preview "
         "picker and persistence");
    return 0;
}
