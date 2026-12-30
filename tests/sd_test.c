#include "sd_test.h"
#include "app.h"
#include "diagnostics.h"
#include "library_search.h"
#include "paths.h"
#include "settings.h"
#include "storage_state.h"
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static App app;
static unsigned now, interval = 16, writes, reads;
static bool corrupt, fail_write, fail_read;
static char scratch[PATH_CAP];

static unsigned clock_lines(void)
{
    now += interval;
    return now;
}
ssize_t __real_write(int fd, const void *buf, size_t n);
ssize_t __wrap_write(int fd, const void *buf, size_t n)
{
    if (n == 32768) {
        writes++;
        if (fail_write) {
            errno = ENOSPC;
            return -1;
        }
    }
    return __real_write(fd, buf, n);
}
ssize_t __real_read(int fd, void *buf, size_t n);
ssize_t __wrap_read(int fd, void *buf, size_t n)
{
    if (n != 4096 && n != 32768)
        return __real_read(fd, buf, n);
    reads++;
    if (fail_read) {
        errno = EIO;
        return -1;
    }
    ssize_t got = __real_read(fd, buf, n);
    if (corrupt && n == 4096 && got > 0)
        ((unsigned char *)buf)[0] ^= 1;
    return got;
}
static void drain(void)
{
    int limit = 110;
    while (app.sd_test.job) {
        unsigned io = writes + reads;
        assert(--limit > 0);
        app_tick(&app);
        assert(writes + reads <= io + 1);
    }
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    app_init(&app, argv[1], true, true);
    app.advanced_settings = true;
    settings_open(&app);
    const SettingsOption *option = NULL;
    for (int i = 0; i < settings_section_count(&app) && !option; i++)
        for (int j = 0; j < settings_option_count(&app, i); j++) {
            const SettingsOption *o = settings_option(&app, i, j);
            if (!strcmp(o->label, "SD speed test")) {
                option = o;
                app.settings.section = i;
                app.settings.selected = j;
                break;
            }
        }
    assert(option && path_preferences_file(scratch, app.root, "gloam-test.tmp"));
    assert(!sd_test_start(&app));
    assert(app_update_io_idle(&app));
    app.scan_directory = &app;
    assert(!app_update_io_idle(&app));
    app.scan_directory = NULL;
    app.picker.directory = &app;
    assert(!app_update_io_idle(&app));
    app.picker.directory = NULL;
    app.installed_catalog.scanning = true;
    assert(!app_update_io_idle(&app));
    app.installed_catalog.scanning = false;
    app.navigation_held = true;
    assert(!app_update_io_idle(&app));
    app.navigation_held = false;
    assert(app_update_io_idle(&app));
    static LibrarySearch search;
    app.search = &search;
    for (unsigned i = 0; i < 2000; ++i) {
        search.pending = i % 3 == 0;
        app.navigation_held = i % 5 == 0;
        app.scan_directory = i % 7 == 0 ? &app : NULL;
        app.picker.directory = i % 11 == 0 ? &app : NULL;
        app.installed_catalog.scanning = i % 13 == 0;
        assert(app_update_io_idle(&app) == (i % 3 && i % 5 && i % 7 && i % 11 && i % 13));
    }
    app.search = NULL;
    app.selection_idle_frames = INT_MAX;
    app_tick(&app);
    assert(app.selection_idle_frames == INT_MAX);
    app.selection_idle_frames = 0;
    app.storage_clock = clock_lines;
    app.updates.busy = true;
    assert(!sd_test_start(&app));
    assert(strstr(app.settings.status, "update check"));
    app.updates.busy = false;
    app.scan_directory = &app;
    assert(!sd_test_start(&app) && strstr(app.settings.status, "Close Settings"));
    app.scan_directory = NULL;
    app.installed_catalog.scanning = true;
    assert(!sd_test_start(&app) && strstr(app.settings.status, "Close Settings"));
    app.installed_catalog.scanning = false;
    app.recovery_mode = true;
    assert(!sd_test_start(&app));
    app.recovery_mode = false;
    app.simple_settings_lock = true;
    assert(!sd_test_start(&app));
    app.simple_settings_lock = false;
    assert(path_prepare_preferences_directory(app.root));
    FILE *f = fopen(scratch, "wb");
    assert(f && fputs("existing", f) >= 0 && !fclose(f));
    assert(sd_test_start(&app));
    drain();
    char data[16] = {0};
    f = fopen(scratch, "rb");
    assert(f && fread(data, 1, sizeof(data), f) == 8 && !fclose(f) && !strcmp(data, "existing"));
    assert(!remove(scratch));
    assert(sd_test_start(&app));
    sd_test_step(&app);
    sd_test_step(&app);
    assert(access(scratch, F_OK) == 0);
    sd_test_cancel(&app);
    assert(!app.sd_test.job && access(scratch, F_OK));
    for (int i = 0; i < 4; i++) {
        fail_read = i == 0;
        fail_write = i == 1;
        corrupt = i == 2;
        interval = i == 3 ? 100000 : 16;
        assert(sd_test_start(&app));
        drain();
        assert(!app.sd_test.ready && access(scratch, F_OK) && *app.settings.status);
        if (corrupt)
            assert(strstr(app.settings.status, "mismatch"));
    }
    interval = 16;
    now = ~0u - 100;
    writes = reads = 0;
    settings_activate(&app);
    assert(app.sd_test.job && !app_update_io_idle(&app));
    drain();
    assert(app.sd_test.ready && access(scratch, F_OK));
    assert(writes == 32 && reads == 64);
    assert(app.sd_test.read_kib == 31468 && app.sd_test.write_kib == 31468);
    assert(app.sd_test.mean_us == 1016 && app.sd_test.peak_us == 1016);
    assert(strstr(settings_option_text(&app, option, true), "31468 KiB/s"));
    assert(diagnostics_export(&app));
    assert(sd_test_start(&app));
    sd_test_step(&app);
    storage_observe(&app, false);
    assert(!app.sd_test.job && !app.sd_test.ready && app.storage_lost && !app_update_io_idle(&app));
    // After ejection, never delete by name on a possibly different card.
    assert(!remove(scratch));
    puts("PASS: SD timing, data verification, one transfer per tick, clock wrap, cancellation, "
         "removal, collision and I/O errors");
}
