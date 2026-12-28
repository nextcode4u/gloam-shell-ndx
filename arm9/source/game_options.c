/* Sparse per-title options and defaults; existing game files are never edited. */
#include "game_options.h"
#include "paths.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char *keys[] = {"mode",        "cpu",    "vram",      "dma",        "async",
                             "language",    "slot",   "save_size", "hotkey",     "overlay_language",
                             "screen_swap", "manual", "region",    "sound_freq", "wpa_wifi"};
static const int minimum[] = {-1, -1, -1, -1, -1, -1, 0, -1, 0, -1, -1, -1, -1, -1, 0};
static const int maximum[] = {2, 1, 1, 1, 1, 7, 9, 10, 5, 30, 2, 1, GAME_REGION_KOREA, 1, 1};
void game_options_defaults(GameOptions *options, bool inherit)
{
    memset(options, 0, sizeof *options);
    for (int i = 0; i < GAME_OPTION_COUNT; i++)
        options->values[i] = inherit ? GAME_INHERIT : minimum[i];
}
static bool record_identity(const char *root, const char *path, char key[PATH_CAP])
{
    if (!*path) {
        path_copy(key, "defaults", PATH_CAP);
        return true;
    }
    if (!path_is_within_root(path, root))
        return false;
    const char *relative = path + strlen(root);
    while (*relative == '/')
        relative++;
    return *relative && path_resolve_sd(key, "sd:/", relative);
}
static bool record_path(char output[PATH_CAP], const char *root, const char *key,
                        const char *suffix)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const unsigned char *c = (const unsigned char *)key; *c; c++) {
        hash ^= *c;
        hash *= UINT64_C(1099511628211);
    }
    char relative[64];
    snprintf(relative, sizeof relative, "games/%016" PRIx64 ".%s", hash, suffix);
    return path_preferences_file(output, root, relative);
}
/* Only completely inspected damaged records may be replaced using a matching backup. */
typedef enum {
    RECORD_MISSING,
    RECORD_UNREADABLE,
    RECORD_INVALID,
    RECORD_PROTECTED,
    RECORD_VALID
} RecordStatus;
static bool valid_name(const char *s)
{
    for (int i = 0; i < 16; i++) {
        if (!s[i])
            return true;
        if ((unsigned char)s[i] < 32 || (unsigned char)s[i] > 126)
            return false;
    }
    return false;
}

static RecordStatus read_record(const char *file_path, const char *key, GameOptions *options)
{
    game_options_defaults(options, true);
    FILE *file = fopen(file_path, "rb");
    if (!file)
        return errno == ENOENT ? RECORD_MISSING : RECORD_UNREADABLE;
    struct stat info;
    bool valid = !fstat(fileno(file), &info) && S_ISREG(info.st_mode) && info.st_size >= 0 &&
                 info.st_size <= 4096;
    size_t bytes = valid ? (size_t)info.st_size : 0;
    char *contents = valid ? malloc(bytes + 1) : NULL;
    valid = contents && fread(contents, 1, bytes, file) == bytes && !ferror(file);
    if (fclose(file))
        valid = false;
    if (!valid || memchr(contents, 0, bytes)) {
        free(contents);
        return RECORD_UNREADABLE;
    }
    contents[bytes] = 0;
    bool version = false, identity = false, foreign = false, unsupported = false;
    unsigned seen = 0;
    char *cursor = contents;
    while (*cursor) {
        char *line = cursor, *next = strchr(cursor, '\n');
        cursor = next ? next + 1 : cursor + strlen(cursor);
        if (next)
            *next = 0;
        size_t length = strlen(line);
        if (length >= PATH_CAP + 31) {
            free(contents);
            return RECORD_UNREADABLE;
        }
        if (length && line[length - 1] == '\r')
            line[length - 1] = 0;
        char *value = strchr(line, '=');
        if (!value)
            continue;
        *value++ = 0;
        unsigned field = 0;
        if (!strcmp(line, "version")) {
            version = !strcmp(value, "1");
            unsupported |= *value && !version;
            valid &= version;
        } else if (!strcmp(line, "content")) {
            field = 1;
            identity = !strcmp(value, key);
            foreign |= *value && !identity;
        } else if (!strcmp(line, "ask_slot")) {
            field = GAME_OPTION_COUNT + 2;
            if (strcmp(value, "1") && strcmp(value, "0"))
                valid = false;
            else
                options->ask_slot = value[0] == '1';
        } else if (!strncmp(line, "slot_name_", 10) && line[10] >= '0' && line[10] <= '9' &&
                   !line[11]) {
            int index = line[10] - '0';
            field = GAME_OPTION_COUNT + 3 + index;
            if (!valid_name(value))
                valid = false;
            else
                strcpy(options->slot_names[index], value);
        } else {
            int i;
            for (i = 0; i < GAME_OPTION_COUNT && strcmp(line, keys[i]); i++) {
            }
            if (i == GAME_OPTION_COUNT)
                continue;
            field = (unsigned)i + 2;
            char *end;
            errno = 0;
            long number = strtol(value, &end, 10);
            if (errno || end == value || *end ||
                (number != GAME_INHERIT && (number < minimum[i] || number > maximum[i])))
                valid = false;
            else
                options->values[i] = (int)number;
        }
        valid &= !(seen & (1u << field));
        seen |= 1u << field;
    }
    free(contents);
    if (foreign || unsupported)
        return RECORD_PROTECTED;
    return valid && version && identity ? RECORD_VALID : RECORD_INVALID;
}

static RecordStatus load_options(const char *root, const char *path, GameOptions *options,
                                 bool for_edit)
{
    game_options_defaults(options, true);
    char key[PATH_CAP], record[PATH_CAP];
    if (!record_identity(root, path, key))
        return RECORD_UNREADABLE;
    RecordStatus result = RECORD_MISSING;
    for (int backup = 0; backup < 2; backup++) {
        GameOptions candidate;
        game_options_defaults(&candidate, true);
        RecordStatus status = record_path(record, root, key, backup ? "bak" : "ini")
                                  ? read_record(record, key, &candidate)
                                  : RECORD_UNREADABLE;
        /* An older backup cannot prove which fields an unreadable primary contains. */
        if (for_edit && !backup && (status == RECORD_UNREADABLE || status == RECORD_PROTECTED))
            return status;
        if (status == RECORD_VALID) {
            *options = candidate;
            return RECORD_VALID;
        }
        if (status != RECORD_MISSING)
            result = status;
    }
    return result;
}
bool game_options_read(const char *root, const char *path, GameOptions *options)
{
    return load_options(root, path, options, false) == RECORD_VALID;
}
bool game_options_load(const char *root, const char *path, GameOptions *options)
{
    GameOptions candidate;
    RecordStatus status = load_options(root, path, &candidate, true);
    if (status != RECORD_VALID && status != RECORD_MISSING)
        return false;
    *options = candidate;
    return true;
}
bool game_options_write(const char *root, const char *path, const GameOptions *options)
{
    for (int i = 0; i < GAME_OPTION_COUNT; i++)
        if (options->values[i] != GAME_INHERIT &&
            (options->values[i] < minimum[i] || options->values[i] > maximum[i]))
            return false;
    for (int slot = 0; slot < 10; slot++)
        if (!valid_name(options->slot_names[slot]))
            return false;
    if (options->ask_slot > 1)
        return false;
    char key[PATH_CAP], current[PATH_CAP], temporary[PATH_CAP], backup[PATH_CAP], dir[PATH_CAP];
    if (!record_identity(root, path, key) || !path_prepare_preferences_directory(root) ||
        !path_preferences_file(dir, root, "games"))
        return false;
    struct stat status;
    if (mkdir(dir, 0777) && (errno != EEXIST || stat(dir, &status) || !S_ISDIR(status.st_mode)))
        return false;
    if (!record_path(current, root, key, "ini") || !record_path(temporary, root, key, "tmp") ||
        !record_path(backup, root, key, "bak"))
        return false;
    GameOptions existing;
    bool exists = !stat(current, &status), recovered = false;
    if (!exists && errno != ENOENT)
        return false;
    if (exists) {
        RecordStatus record = read_record(current, key, &existing);
        if (record != RECORD_VALID) {
            if (record != RECORD_INVALID || read_record(backup, key, &existing) != RECORD_VALID)
                return false;
            recovered = true;
        }
        if (!recovered && !memcmp(existing.values, options->values, sizeof existing.values) &&
            existing.ask_slot == options->ask_slot &&
            !memcmp(existing.slot_names, options->slot_names, sizeof existing.slot_names))
            return true;
    }
    FILE *file = fopen(temporary, "w");
    if (!file)
        return false;
    fprintf(file, "version=1\ncontent=%s\n", key);
    for (int i = 0; i < GAME_OPTION_COUNT; i++)
        fprintf(file, "%s=%d\n", keys[i], options->values[i]);
    if (options->ask_slot)
        fprintf(file, "ask_slot=1\n");
    for (int slot = 0; slot < 10; slot++)
        if (*options->slot_names[slot])
            fprintf(file, "slot_name_%d=%s\n", slot, options->slot_names[slot]);
    bool written = !ferror(file);
    if (fclose(file))
        written = false;
    if (!written) {
        remove(temporary);
        return false;
    }
    /* Preserve the readable recovery copy rather than rotating damaged data over it. */
    if (recovered && remove(current) && errno != ENOENT) {
        remove(temporary);
        return false;
    }
    if (path_commit_file(temporary, current, backup) != FILE_COMMIT_OK)
        return false;
    return true;
}
static bool effective_options(const char *root, const char *path, GameOptions *options,
                              bool require_readable, unsigned *override_count,
                              unsigned *override_mask)
{
    GameOptions effective;
    unsigned count = 0, mask = 0;
    game_options_defaults(&effective, false);
    for (unsigned layer = 0; layer < (*path ? 2u : 1u); layer++) {
        GameOptions record;
        RecordStatus status = load_options(root, layer ? path : "", &record, false);
        if (status != RECORD_VALID && status != RECORD_MISSING && require_readable)
            return false;
        if (layer && status == RECORD_VALID) {
            effective.ask_slot = record.ask_slot;
            memcpy(effective.slot_names, record.slot_names, sizeof effective.slot_names);
        }
        if (status == RECORD_VALID)
            for (int i = 0; i < GAME_OPTION_COUNT; i++)
                if (record.values[i] != GAME_INHERIT) {
                    effective.values[i] = record.values[i];
                    if (layer) {
                        count++;
                        mask |= 1u << i;
                    }
                }
    }
    *options = effective;
    if (override_count)
        *override_count = count;
    if (override_mask)
        *override_mask = mask;
    return true;
}
void game_options_effective(const char *root, const char *path, GameOptions *options)
{
    effective_options(root, path, options, false, NULL, NULL);
}
bool game_options_resolve(const char *root, const char *path, GameOptions *options)
{
    return effective_options(root, path, options, true, NULL, NULL);
}
bool game_options_for_launch(const char *root, const char *path, GameOptions *options,
                             unsigned *title_overrides)
{
    return effective_options(root, path, options, true, NULL, title_overrides);
}
bool game_options_summary(const char *root, const char *path, GameOptions *options,
                          unsigned *override_count)
{
    return effective_options(root, path, options, true, override_count, NULL);
}
unsigned game_option_hotkey(int choice)
{
    static const unsigned masks[] = {0x284, 0x308, 0x304, 0x383, 0xB82, 0xF03};
    return masks[choice >= 0 && choice < 6 ? choice : 0];
}
unsigned game_option_screen_swap(int choice)
{
    static const unsigned masks[] = {0x740, 0x340, 0x700};
    return masks[choice >= 0 && choice < 3 ? choice : 0];
}
const char *game_option_overlay_language(int choice)
{
    static const char *codes[] = {"en",    "ja", "fr",    "de", "it", "es",  "zh-CN", "ko",
                                  "zh-TW", "pt", "pt-BR", "ar", "ca", "cs",  "da",    "el",
                                  "fi",    "he", "hu",    "id", "nl", "no",  "pl",    "ro",
                                  "ru",    "ry", "sv",    "tr", "uk", "val", "vi"};
    return choice >= 0 && choice < 31 ? codes[choice] : "";
}
const char *game_option_label(int option)
{
    static const char *labels[] = {
        "Run mode",    "CPU boost",   "VRAM boost",  "Card DMA",        "Async reads",
        "Language",    "Save slot",   "Save size",   "In-game menu",    "Menu language",
        "Screen swap", "Game manual", "Game region", "Sound frequency", "WPA Wi-Fi (NTR)"};
    return option >= 0 && option < GAME_OPTION_COUNT ? labels[option] : "";
}
void game_option_value(const GameOptions *options, int option, char output[48])
{
    int value = options->values[option];
    const char *text = NULL;
    if (value == GAME_INHERIT)
        text = "Use default";
    else if (value == -1)
        text = option >= GAME_OVERLAY_LANGUAGE ? "Keep INI" : "Auto";
    else if (option == GAME_MODE)
        text = value == 2 ? "Forced DSi" : value ? "DSi" : "DS";
    else if (option <= GAME_ASYNC || option == GAME_WPA)
        text = value ? "On" : "Off";
    else if (option == GAME_LANGUAGE) {
        static const char *languages[] = {"Japanese", "English", "French",  "German",
                                          "Italian",  "Spanish", "Chinese", "Korean"};
        text = languages[value];
    } else if (option == GAME_SAVE_SIZE) {
        if (!value)
            text = "No save";
        else {
            uint32_t bytes = game_option_save_bytes(value);
            snprintf(output, 48, bytes < 1024 ? "%lu bytes" : "%lu KiB",
                     (unsigned long)(bytes < 1024 ? bytes : bytes / 1024));
            return;
        }
    } else if (option == GAME_HOTKEY) {
        static const char *hotkeys[] = {"L+Down+Select", "L+R+Start",    "L+R+Select",
                                        "L+R+A+B+Down",  "L+R+B+Y+Down", "L+R+A+B+X+Y"};
        text = hotkeys[value];
    } else if (option == GAME_OVERLAY_LANGUAGE) {
        static const char *names[] = {
            "English",     "Japanese",   "French",      "German",     "Italian",      "Spanish",
            "Chinese (S)", "Korean",     "Chinese (T)", "Portuguese", "Brazilian PT", "Arabic",
            "Catalan",     "Czech",      "Danish",      "Greek",      "Finnish",      "Hebrew",
            "Hungarian",   "Indonesian", "Dutch",       "Norwegian",  "Polish",       "Romanian",
            "Russian",     "Ryukyuan",   "Swedish",     "Turkish",    "Ukrainian",    "Valencian",
            "Vietnamese"};
        text = names[value];
    } else if (option == GAME_SCREEN_SWAP) {
        static const char *hotkeys[] = {"L+R+Up+X", "L+R+Up", "L+R+X"};
        text = hotkeys[value];
    } else if (option == GAME_MANUAL) {
        text = value ? "Sidecar .txt" : "Off";
    } else if (option == GAME_REGION) {
        static const char *regions[] = {"ROM region", "Console region", "Japan", "USA",
                                        "Europe",     "Australia",      "China", "Korea"};
        text = regions[value];
    } else if (option == GAME_SOUND_FREQ) {
        text = value ? "48 kHz" : "32 kHz";
    } else {
        snprintf(output, 48, "%d", value);
        return;
    }
    path_copy(output, text, 48);
}
/* Keep adjustment bounds in one place alongside the persisted field contract. */
void game_editor_adjust(App *app, int direction)
{
    GameEditor *editor = &app->game_editor;
    int option = editor->selected;
    int low = editor->defaults ? minimum[option] : GAME_INHERIT;
    int value = editor->options.values[option] + (direction < 0 ? -1 : 1);
    /* -1 is reserved for Auto only on options that support it. */
    if (value == -1 && minimum[option] == 0)
        value += direction < 0 ? -1 : 1;
    if (value < low)
        value = maximum[option];
    if (value > maximum[option])
        value = low;
    editor->options.values[option] = value;
    editor->text_started_frame = app->frame_count;
    editor->status[0] = 0;
}
