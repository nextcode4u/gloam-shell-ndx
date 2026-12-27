/* Manual SD measurement. One bounded transfer per tick, with no reserved
 * timer, persistent benchmark file or changes to launcher preferences. */
#include "sd_test.h"
#include "app.h"
#include "folder_cache.h"
#include "paths.h"
#include "ui_strings.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

enum { BLOCK = 32768, BLOCKS = 32, SAMPLE = 4096, PROBES = 32, LINES_PER_SECOND = 15734 };
struct SdTestJob {
    char path[PATH_CAP];
    int fd;
    unsigned step, write_lines, read_lines, random_lines, worst;
    bool owned;
    uint32_t data[BLOCK / 4];
};

static void finish(App *app, const char *status)
{
    struct SdTestJob *job = app->sd_test.job;
    if (job) {
        if (job->fd >= 0 && close(job->fd))
            status = "SD close failed";
        if (job->owned && !app->storage_lost && remove(job->path))
            status = "Remove gloam-test.tmp manually";
        free(job);
        app->sd_test.job = NULL;
    }
    app->sd_test.progress = 0;
    if (status)
        app->sd_test.ready = false;
    path_copy(app->settings.status, status ? status : "", sizeof app->settings.status);
}

void sd_test_cancel(App *app)
{
    if (app->sd_test.job)
        finish(app, ui_translate(&app->language, "dialog.sd_cancel", "SD test cancelled"));
}

bool sd_test_start(App *app)
{
    if (app->sd_test.job)
        return false;
    if (!app->storage_ready || app->storage_lost || app->recovery_mode || !app->storage_clock ||
        !app->settings.open || app->simple_settings_lock) {
        path_copy(app->settings.status, "SD test unavailable", sizeof app->settings.status);
        return false;
    }
    if (app->scan_directory || app->installed_catalog.scanning) {
        path_copy(app->settings.status, "Close Settings to finish scan",
                  sizeof app->settings.status);
        return false;
    }
    if (app->updates.busy || app->updates.requested) {
        path_copy(app->settings.status, "Wait for update check", sizeof app->settings.status);
        return false;
    }
    folder_cache_stop(app);
    struct SdTestJob *job = calloc(1, sizeof *job);
    if (!job) {
        finish(app, "Not enough memory for SD test");
        return false;
    }
    job->fd = -1;
    app->sd_test.job = job;
    app->sd_test.ready = false;
    app->settings.status[0] = 0;
    if (!path_preferences_file(job->path, app->root, "gloam-test.tmp")) {
        finish(app, "SD test path too long");
        return false;
    }
    return true;
}

// Every sector has a distinct pattern, including random probes. Preparation
// and verification are excluded from the transfer timings.
static uint32_t pattern(unsigned offset)
{
    return (offset * 2654435761u) ^ 0x574f4c47u;
}

static unsigned kib_per_second(unsigned lines)
{
    return (unsigned)((uint64_t)(BLOCKS * BLOCK / 1024) * LINES_PER_SECOND / (lines ? lines : 1));
}

static unsigned usec(unsigned lines, unsigned samples)
{
    return (unsigned)((uint64_t)lines * 1000000 / (samples * LINES_PER_SECOND));
}

void sd_test_step(App *app)
{
    struct SdTestJob *j = app->sd_test.job;
    if (!j)
        return;
    if (!app->settings.open || !app->storage_ready || app->storage_lost || app->updates.busy ||
        !app->storage_clock) {
        sd_test_cancel(app);
        return;
    }
    if (!j->owned) {
        if (!path_prepare_preferences_directory(app->root)) {
            finish(app, "Cannot open the Gloam folder");
            return;
        }
        struct stat st;
        if (!stat(j->path, &st) || errno != ENOENT) {
            finish(app, "Check existing gloam-test.tmp");
            return;
        }
        j->fd = open(j->path, O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (j->fd < 0) {
            finish(app, "Check free space and SD lock");
            return;
        }
        j->owned = true;
        return;
    }
    if (j->fd < 0) {
        j->fd = open(j->path, O_RDONLY);
        if (j->fd < 0)
            finish(app, "Cannot reopen SD test file");
        return;
    }
    bool writing = j->step < BLOCKS;
    bool random = j->step >= 2 * BLOCKS;
    unsigned length = random ? SAMPLE : BLOCK;
    unsigned offset = random
                          ? ((j->step - 2 * BLOCKS) * 97 + 17) % (BLOCKS * BLOCK / SAMPLE) * SAMPLE
                          : (j->step % BLOCKS) * BLOCK;
    if (writing)
        for (unsigned i = 0; i < BLOCK / 4; i++)
            j->data[i] = pattern(offset / 4 + i);
    unsigned start = app_storage_now(app);
    if (random && lseek(j->fd, offset, SEEK_SET) != (off_t)offset) {
        finish(app, "SD seek failed");
        return;
    }
    ssize_t bytes = writing ? write(j->fd, j->data, length) : read(j->fd, j->data, length);
    if (bytes != (ssize_t)length) {
        finish(app, writing ? "SD write failed. Check space." : "SD read failed");
        return;
    }
    if (j->step + 1 == BLOCKS) {
        int rc = close(j->fd);
        j->fd = -1;
        if (rc) {
            finish(app, "SD test write failed on close");
            return;
        }
    }
    unsigned elapsed = app_storage_now(app) - start;
    if (elapsed > 5 * LINES_PER_SECOND) {
        finish(app, "SD access exceeded 5 seconds");
        return;
    }
    if (!writing)
        for (unsigned i = 0; i < length / 4; i++)
            if (j->data[i] != pattern(offset / 4 + i)) {
                finish(app, "Data mismatch. Back up SD");
                return;
            }
    if (random) {
        j->random_lines += elapsed;
        if (elapsed > j->worst)
            j->worst = elapsed;
    } else if (writing)
        j->write_lines += elapsed;
    else
        j->read_lines += elapsed;
    unsigned total = 2 * BLOCKS + PROBES;
    app->sd_test.progress = (++j->step) * 100 / total;
    if (j->step != total)
        return;
    if (!j->read_lines || !j->write_lines || !j->random_lines) {
        finish(app, "SD test timing unavailable");
        return;
    }
    unsigned r = kib_per_second(j->read_lines), w = kib_per_second(j->write_lines);
    unsigned avg = usec(j->random_lines, PROBES), peak = usec(j->worst, 1);
    app->sd_test.read_kib = r;
    app->sd_test.write_kib = w;
    app->sd_test.mean_us = avg;
    app->sd_test.peak_us = peak;
    snprintf(app->sd_test.detail, sizeof app->sd_test.detail,
             "%s %u KiB/s\n%s %u KiB/s\n4 KiB %s %u.%02u ms\n%s %u.%02u ms",
             ui_translate(&app->language, "value.sd_read", "Read"), r,
             ui_translate(&app->language, "value.sd_write", "Write"), w,
             ui_translate(&app->language, "value.sd_mean", "mean"), avg / 1000, avg % 1000 / 10,
             ui_translate(&app->language, "value.sd_peak", "Slowest"), peak / 1000,
             peak % 1000 / 10);
    app->sd_test.ready = true;
    finish(app, NULL);
}
