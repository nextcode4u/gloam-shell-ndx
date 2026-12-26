/* Optional PNG symbols are decoded during theme changes, never while drawing.
 * Two banks preserve the applied pack while previewing another. Missing or bad
 * images retain the built-in symbol independently of the rest of the pack. */
#include "app.h"
#include "icons.h"
#include "image_job.h"
#include "paths.h"
#include "theme_assets.h"
#include "themes.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
    char key[64];
    uint16_t *pixels;
} FolderIcon;

typedef struct {
    FolderIcon *folders;
    unsigned count;
    char directory[PATH_CAP];
    uint16_t *images[THEME_ICON_COUNT];
} IconBank;
static IconBank banks[2];
static const char *const names[THEME_ICON_COUNT] = {
    "file",      "folder",        "game",        "application", "audio",     "video",
    "book",      "text",          "image",       "save",        "config",    "archive",
    "shortcut",  "system",        "missing",     "settings",    "camera",    "sound",
    "pictochat", "download-play", "system-menu", "slot1",       "tab-home",  "tab-games",
    "tab-apps",  "tab-media",     "tab-system",  "tab-files",   "tab-folder"};

static void clear_bank(IconBank *bank)
{
    for (int i = 0; i < THEME_ICON_COUNT; i++)
        free(bank->images[i]);
    for (unsigned i = 0; i < bank->count; i++)
        free(bank->folders[i].pixels);
    free(bank->folders);
    memset(bank, 0, sizeof *bank);
}
// Match a single folder name. Never derive an SD path from a browser entry.
static bool folder_key(char key[64], const char *name, size_t bytes)
{
    if (!bytes || bytes > 63)
        return false;
    unsigned used = 0;
    for (size_t i = 0; i < bytes; i++) {
        unsigned char c = name[i];
        if (c == ' ' || c == '-' || c == '_' || c == '.')
            continue;
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        key[used++] = c;
    }
    key[used] = 0;
    return used != 0;
}

static int compare_folder(const void *left, const void *right)
{
    return strcmp(((const FolderIcon *)left)->key, ((const FolderIcon *)right)->key);
}

static void load_folders(IconBank *bank)
{
    char root[PATH_CAP];
    if (!path_join(root, bank->directory, "folders"))
        return;
    DIR *dir = opendir(root);
    if (!dir)
        return;
    bank->folders = calloc(THEME_FOLDER_LIMIT, sizeof *bank->folders);
    for (unsigned i = 0;
         bank->folders && i < 128 && bank->count < THEME_FOLDER_LIMIT && !image_job_cancelled();
         i++) {
        const struct dirent *entry = readdir(dir);
        if (!entry || !*entry->d_name)
            break;
        const char *name = entry->d_name;
        size_t length = strlen(name);
        FolderIcon *slot = &bank->folders[bank->count];
        char path[PATH_CAP];
        if (*name == '.' || length <= 4 || strcasecmp(name + length - 4, ".png") ||
            !folder_key(slot->key, name, length - 4) || !path_join(path, root, name))
            continue;
        unsigned j = 0;
        while (j < bank->count && strcmp(bank->folders[j].key, slot->key))
            j++;
        if (j < bank->count)
            continue;
        uint16_t *pixels = malloc(32 * 32 * sizeof *pixels);
        if (!pixels)
            break;
        if (icon_load_png(path, pixels)) {
            slot->pixels = pixels;
            bank->count++;
        } else
            free(pixels);
        app_loading_checkpoint();
    }
    closedir(dir);
    if (bank->count)
        qsort(bank->folders, bank->count, sizeof *bank->folders, compare_folder);
}

void themes_icons_load(const ThemePackage *package, bool preview)
{
    IconBank *bank = &banks[preview ? 1 : 0];
    clear_bank(bank);
    if (!*package->icon_directory)
        return;
    path_copy(bank->directory, package->icon_directory, PATH_CAP);
    for (int i = 0; i < THEME_ICON_COUNT && !image_job_cancelled(); i++) {
        char filename[40], path[PATH_CAP];
        snprintf(filename, sizeof filename, "%s.png", names[i]);
        if (!path_join(path, bank->directory, filename))
            continue;
        uint16_t *image = malloc(32 * 32 * sizeof *image);
        if (image &&
            (theme_assets_copy(package, false, i, image, NULL) || icon_load_png(path, image)))
            bank->images[i] = image;
        else
            free(image);
        app_loading_checkpoint();
    }
    if (!image_job_cancelled())
        load_folders(bank);
}
void themes_icons_accept(void)
{
    clear_bank(&banks[0]);
    banks[0] = banks[1];
    memset(&banks[1], 0, sizeof banks[1]);
}
void themes_icons_cancel(void)
{
    clear_bank(&banks[1]);
}
static const IconBank *bank_for(const ThemePackage *package)
{
    if (!*package->icon_directory)
        return NULL;
    for (int i = 1; i >= 0; i--)
        if ((!i || themes_preview_visible()) &&
            !strcmp(banks[i].directory, package->icon_directory))
            return &banks[i];
    return NULL;
}

const uint16_t *themes_icon(const ThemePackage *package, int index)
{
    const IconBank *bank = bank_for(package);
    return bank && (unsigned)index < THEME_ICON_COUNT ? bank->images[index] : NULL;
}

static const uint16_t *lookup_folder(const IconBank *bank, const char *key)
{
    unsigned lo = 0, hi = bank->count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        int cmp = strcmp(key, bank->folders[mid].key);
        if (!cmp)
            return bank->folders[mid].pixels;
        if (cmp < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return NULL;
}

const uint16_t *themes_folder_icon(const ThemePackage *package, const Entry *entry)
{
    if (!entry || entry->kind != ITEM_DIRECTORY)
        return NULL;
    const IconBank *bank = bank_for(package);
    if (!bank || !bank->count)
        return NULL;
    const char *name = strrchr(entry->path, '/');
    name = name && name[1] ? name + 1 : entry->name;
    char key[64];
    if (!folder_key(key, name, strlen(name)))
        return NULL;
    const uint16_t *image = lookup_folder(bank, key);
    if (image)
        return image;
    static const struct {
        const char *name, *short_name;
    } aliases[] = {{"gameboyadvance", "gba"},
                   {"gameboycolor", "gbc"},
                   {"gameboy", "gb"},
                   {"nintendods", "nds"},
                   {"ds", "nds"},
                   {"supernintendo", "snes"},
                   {"supernintendoentertainmentsystem", "snes"},
                   {"superfamicom", "snes"},
                   {"nintendoentertainmentsystem", "nes"},
                   {"famicom", "nes"},
                   {"megadrive", "genesis"},
                   {"segamegadrive", "genesis"},
                   {"segagenesis", "genesis"},
                   {"segamastersystem", "sms"},
                   {"mastersystem", "sms"},
                   {"gamegear", "gg"},
                   {"segagamegear", "gg"},
                   {"commodore64", "c64"},
                   {"pcengine", "pce"},
                   {"turbografx16", "pce"},
                   {"neogeopocket", "ngp"},
                   {"wonderswan", "ws"},
                   {"homebrewgames", "homebrew"},
                   {"atari2600", "atari"},
                   {"amstradcpc", "cpc"},
                   {"nintendodsiware", "dsiware"},
                   {"zxspectrum", "spectrum"}};
    for (unsigned i = 0; i < sizeof aliases / sizeof *aliases; i++)
        if (!strcmp(key, aliases[i].name))
            return lookup_folder(bank, aliases[i].short_name);
    return NULL;
}
