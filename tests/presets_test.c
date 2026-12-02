/* Exercise every supplied extension through the runtime parser in both modes. */
#include "app.h"
#include "associations.h"
#include "paths.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static App app;
static bool count_size_seeks;
static unsigned size_seeks;
int __real_fseek(FILE *, long, int);
int __wrap_fseek(FILE *file, long offset, int whence)
{
    if (count_size_seeks && whence == SEEK_END)
        size_seeks++;
    return __real_fseek(file, offset, whence);
}
int main(int argc, char **argv)
{
    assert(argc == 3);
    unsigned checked = 0;
    for (int mode = 0; mode <= 1; mode++) {
        app_init(&app, argv[1], true, mode != 0);
        count_size_seeks = true;
        associations_load(&app);
        count_size_seeks = false;
        assert(!size_seeks);
        assert(app.association_count == 37);
        FILE *file = fopen(argv[2], "r");
        assert(file);
        char line[1024];
        while (fgets(line, sizeof line, file)) {
            int expected_mode;
            char content_relative[PATH_CAP], relative[PATH_CAP];
            assert(sscanf(line, "%d\t%767[^\t]\t%767[^\n]", &expected_mode, content_relative,
                          relative) == 3);
            if (expected_mode != mode)
                continue;
            char content[PATH_CAP], actual[PATH_CAP], expected[PATH_CAP];
            assert(path_join(content, argv[1], content_relative));
            if (!strcmp(relative, "-")) {
                const Association *choices[ASSOCIATION_CAP];
                assert(association_registered(&app, content));
                assert(association_choices(&app, content, choices) == 0);
            } else {
                assert(association_icon_application(&app, content, actual));
                assert(path_join(expected, argv[1], relative));
                assert(!strcmp(actual, expected));
            }
            checked++;
        }
        assert(fclose(file) == 0);

        char disk[PATH_CAP];
        const Association *choices[ASSOCIATION_CAP];
        assert(path_join(disk, argv[1], "roms/Unknown/Mystery.dsk"));
        assert(association_choices(&app, disk, choices) == 3);
        assert(path_join(disk, argv[1], "roms/MSX backups/Content.dsk"));
        assert(association_choices(&app, disk, choices) == 3);
        assert(path_join(disk, argv[1], "roms/msx/Collection/Disk.DSK"));
        assert(association_choices(&app, disk, choices) == 1);
        assert(strstr(choices[0]->application, "/ColecoDS.nds"));

        // A pre-update SugarDS profile can keep its global .dsk entry.
        for (int i = 0; i < app.association_count; i++) {
            Association *profile = &app.associations[i];
            if (!*profile->content_root && strstr(profile->application, "/SugarDS.nds"))
                strcpy(profile->extensions, "cpr,dan,dsk");
        }
        assert(path_join(disk, argv[1], "roms/Unknown/Mystery.dsk"));
        assert(association_choices(&app, disk, choices) == 3);
        assert(path_join(disk, argv[1], "roms/TI99/Collection/Disk.DSK"));
        assert(association_choices(&app, disk, choices) == 0);
        assert(path_join(disk, argv[1], "roms/Tandy CoCo/Collection/Disk.DSK"));
        assert(association_choices(&app, disk, choices) == 1);
        assert(strstr(choices[0]->application, "/DracoDS.nds"));
    }
    assert(checked == 168);
    puts("PASS: all 84 configured entries and shared-disk routing in DS and DSi modes");
    return 0;
}
