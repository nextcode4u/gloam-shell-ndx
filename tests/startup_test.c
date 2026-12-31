#include "app.h"
#include "dashboard.h"
#include "paths.h"
#include "preferences.h"
#include "startup.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
static App app, restored;
static void put32(unsigned char *p, unsigned value)
{
    for (int i = 0; i < 4; i++)
        p[i] = value >> (i * 8);
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *root = argv[1];
    unsigned char binary[0x1200] = {0};
    memcpy(binary + 12, "####", 4);
    for (int cpu = 0; cpu < 2; cpu++) {
        unsigned char *part = binary + 0x20 + cpu * 16;
        unsigned address = cpu ? 0x037F8000 : 0x02000000;
        put32(part, 0x1000 + cpu * 0x100);
        put32(part + 4, address);
        put32(part + 8, address);
        put32(part + 12, 0x100);
    }
    char target[PATH_CAP], missing[PATH_CAP];
    assert(path_join(target, root, "Probe.nds"));
    FILE *file = fopen(target, "wb");
    assert(file && fwrite(binary, 1, sizeof binary, file) == sizeof binary && !fclose(file));
    app_init(&app, root, true, true);
    assert(!app.auto_launch_delay && !app.startup_countdown);
    assert(dashboard_record_request(&app, target));
    assert(!startup_shortcut(&app, BOOT_LAST));
    app.boot_recent = true;
    strcpy(app.boot_favorite[0], target);
    assert(!startup_shortcut(&app, BOOT_LEFT));
    strcpy(app.favorites[0], target);
    app.favorite_count = 1;
    app.simple_settings_lock = true;
    assert(!startup_shortcut(&app, BOOT_LEFT) && !startup_shortcut(&app, BOOT_LAST));
    app.simple_settings_lock = false;
    assert(app_save(&app));
    app_init(&restored, root, true, true);
    assert(restored.boot_recent && !strcmp(restored.boot_favorite[0], target));
    assert(!startup_shortcut(&restored, BOOT_RIGHT));
    assert(startup_shortcut(&restored, BOOT_LEFT) && restored.launch_requested);
    assert(!strcmp(restored.launch.content, target));
    startup_cancel(&restored);
    assert(startup_shortcut(&restored, BOOT_LAST) && restored.launch_requested);
    startup_cancel(&restored);
    restored.favorite_count = 0;
    assert(!startup_shortcut(&restored, BOOT_LEFT));
    restored.recovery_mode = true;
    assert(!startup_shortcut(&restored, BOOT_LAST));
    app.auto_launch_delay = 3;
    app.dashboard.config.enabled[DASH_RECENT] = false;
    startup_prepare(&app);
    assert(!app.startup_countdown);
    app.dashboard.config.enabled[DASH_RECENT] = true;
    assert(app_save(&app));
    app_init(&restored, root, true, false);
    assert(!restored.startup_countdown);
    restored.startup_countdown = 1;
    startup_tick(&restored);
    assert(restored.startup_cancelled && !restored.launch_requested);
    app_init(&restored, root, true, true);
    assert(restored.startup_countdown == 180 && restored.auto_launch_delay == 3);
    for (int i = 0; i < 179; i++)
        startup_tick(&restored);
    assert(!restored.launch_requested && restored.startup_countdown == 1);
    startup_tick(&restored);
    assert(restored.launch_requested && restored.startup_due && restored.startup_cancelled);
    startup_cancel(&restored); /* Cancellation also wins on the final pending frame. */
    assert(!restored.launch_requested && !restored.startup_due);
    for (int i = 0; i < 200; i++)
        startup_tick(&restored);
    assert(!restored.launch_requested);
    char hidden[PATH_CAP];
    assert(path_join(hidden, root, ".utilities/Probe.nds"));
    assert(dashboard_record_request(&app, hidden));
    app_init(&restored, root, true, true);
    assert(!restored.startup_countdown);
    assert(!startup_shortcut(&restored, BOOT_LAST));
    restored.show_hidden = true;
    startup_prepare(&restored);
    assert(restored.startup_countdown == 180);
    app_init_mode(&restored, root, true, true, true);
    assert(restored.recovery_mode && !restored.startup_countdown &&
           restored.auto_launch_delay == 3);
    char folder[PATH_CAP];
    assert(path_join(folder, root, "Folder.nds") && !mkdir(folder, 0777));
    assert(dashboard_record_request(&app, folder));
    app_init(&restored, root, true, true);
    restored.startup_countdown = 1;
    startup_tick(&restored);
    assert(restored.startup_cancelled && !restored.launch_requested &&
           restored.panel == PANEL_NONE);
    assert(path_join(missing, root, "Missing.nds"));
    assert(dashboard_record_request(&app, missing));
    assert(app_save(&app));
    app_init(&restored, root, true, true);
    for (int i = 0; i < 180; i++)
        startup_tick(&restored);
    assert(!restored.launch_requested && restored.panel == PANEL_MESSAGE && *restored.message);
    assert(!restored.startup_countdown && restored.startup_cancelled);
    startup_prepare(&restored);
    assert(!restored.startup_countdown); /* Error prompts require attention first. */
    puts("PASS: optional countdown, persistence, final-frame input cancellation, early recovery "
         "bypass and failed auto-launch without a restart loop");
}
