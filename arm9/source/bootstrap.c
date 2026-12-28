/* nds-bootstrap adapter. Preflight is read-only; commit runs just before handoff. */
#include "bootstrap.h"
#include "arguments.h"
#include "cheats.h"
#include "dsiware.h"
#include "game_options.h"
#include "launch.h"
#include "paths.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static uint32_t le32(const unsigned char *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint16_t crc_update(uint16_t crc, const unsigned char *data, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xA001 : 0);
    }
    return crc;
}
static uint16_t header_crc(const unsigned char *data, size_t size)
{
    return crc_update(0xffff, data, size);
}
static bool regular_size(const char *path, uint32_t *size)
{
    struct stat status;
    if (stat(path, &status) || !S_ISREG(status.st_mode) || status.st_size < 0 ||
        (uint64_t)status.st_size > UINT32_MAX)
        return false;
    *size = (uint32_t)status.st_size;
    return true;
}
bool bootstrap_save_path(const char *target, LaunchPlan *plan, char error[160])
{
    char directory[PATH_CAP], stem[PATH_CAP], candidate[PATH_CAP], name[PATH_CAP];
    path_copy(directory, target, PATH_CAP);
    char *slash = strrchr(directory, '/');
    if (!slash)
        return false;
    path_copy(stem, slash + 1, PATH_CAP);
    slash[1] = 0;
    char *dot = strrchr(stem, '.');
    if (dot)
        *dot = 0;
    struct stat status;
    int slot = plan->options.values[GAME_SLOT];
    if (slot) {
        if (snprintf(name, sizeof name, "saves/%s.sav%d", stem, slot) >= (int)sizeof name ||
            !path_join(plan->save, directory, name))
            return false;
        if (stat(plan->save, &status)) {
            if (errno == ENOENT)
                return true;
            snprintf(error, 160, "Cannot inspect a save path. Check SD access and retry.");
            return false;
        }
    } else {
        int found = 0;
        for (int variant = 0; variant < 3; variant++) {
            int length = snprintf(name, sizeof name,
                                  variant == 0   ? "%s.sav"
                                  : variant == 1 ? "%s.sav"
                                                 : "saves/%s.sav",
                                  variant == 1 ? strrchr(target, '/') + 1 : stem);
            if (length >= (int)sizeof name || !path_join(candidate, directory, name))
                return false;
            struct stat candidate_status;
            if (!stat(candidate, &candidate_status)) {
                if (!S_ISREG(candidate_status.st_mode)) {
                    snprintf(error, 160, "A save path is occupied by a directory.");
                    return false;
                }
                path_copy(plan->save, candidate, PATH_CAP);
                status = candidate_status;
                found++;
            } else if (errno != ENOENT) {
                snprintf(error, 160, "Cannot inspect a save path. Check SD access and retry.");
                return false;
            }
        }
        if (found > 1) {
            snprintf(error, 160,
                     "Multiple slot-0 saves exist. Keep the intended save at one recognized path; "
                     "no files were changed.");
            return false;
        }
        if (!found) {
            /* The final candidate is the default path for a new slot-0 save. */
            path_copy(plan->save, candidate, PATH_CAP);
            return true;
        }
    }
    if (!S_ISREG(status.st_mode)) {
        snprintf(error, 160, "A save path is occupied by a directory or unsupported file type.");
        return false;
    }
    if (status.st_size <= 0 || (uint64_t)status.st_size > 64 * 1024 * 1024) {
        snprintf(error, 160,
                 "Existing save is empty or exceeds 64 MiB. Back it up and restore a valid "
                 "copy before retrying; it was left unchanged.");
        return false;
    }
    uint32_t existing = (uint32_t)status.st_size;
    if (plan->save_bytes && existing != plan->save_bytes) {
        snprintf(error, 160,
                 "Existing save size differs from the expected size. Check title options; no "
                 "resize was attempted.");
        return false;
    }
    plan->save_bytes = existing;
    return true;
}
/* Some older dumps repeat DS data throughout the DSi area. Compare short
 * samples, as in TWiLight Menu++'s missing-binary check, without scanning a ROM. */
typedef enum { DSI_PRESENT, DSI_MISSING, DSI_READ_ERROR } DsiBinaryStatus;

static DsiBinaryStatus inspect_dsi_binaries(FILE *file, const unsigned char *header, uint32_t size)
{
    enum { SAMPLE = 32 };
    uint32_t start[2], length[2];
    for (int i = 0; i < 2; i++) {
        const unsigned char *part = header + 0x1C0 + 16 * i;
        start[i] = le32(part);
        length[i] = le32(part + 12);
        if (start[i] < 0x8000 || start[i] > size || length[i] < SAMPLE ||
            length[i] > size - start[i])
            return DSI_MISSING;
    }
    if (start[0] < start[1] + length[1] && start[1] < start[0] + length[0])
        return DSI_MISSING;

    unsigned char reference[SAMPLE], sample[SAMPLE];
    if (fseek(file, 0x8000, SEEK_SET) || fread(reference, 1, SAMPLE, file) != SAMPLE)
        return DSI_READ_ERROR;
    for (int i = 0; i < 2; i++) {
        if (start[i] > LONG_MAX || fseek(file, (long)start[i], SEEK_SET) ||
            fread(sample, 1, SAMPLE, file) != SAMPLE)
            return DSI_READ_ERROR;
        if (!memcmp(sample, reference, SAMPLE))
            return DSI_MISSING;
        if ((sample[0] == 0 || sample[0] == 0xFF) && !memcmp(sample, sample + 1, SAMPLE - 1))
            return DSI_MISSING;
    }
    return DSI_PRESENT;
}

static char *trim(char *text);
// The development backend ships a dsiwifi.lz77 resource at the NitroFS root.
// Inspect only its bounded filename table, never scan an executable for text.
static bool wifi_backend(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    unsigned char header[0x48], name[128];
    uint32_t size;
    bool found = false;
    if (launch_read_header_stream(f, header, sizeof header, &size)) {
        uint32_t start = le32(header + 0x40), length = le32(header + 0x44);
        if (start >= 0x200 && start <= size && length <= size - start && length >= 8 &&
            length <= 65536 && !fseek(f, start, SEEK_SET) && fread(name, 1, 8, f) == 8) {
            uint32_t pos = le32(name);
            if (pos >= 8 && pos < length && !fseek(f, start + pos, SEEK_SET)) {
                while (pos < length) {
                    int n = fgetc(f);
                    if (n <= 0)
                        break;
                    ++pos;
                    unsigned bytes = (n & 127) + ((n & 128) ? 2 : 0);
                    if (!(n & 127) || bytes > sizeof name || bytes > length - pos ||
                        fread(name, 1, bytes, f) != bytes)
                        break;
                    if (n == 12 && !memcmp(name, "dsiwifi.lz77", 12)) {
                        found = true;
                        break;
                    }
                    pos += bytes;
                }
            }
        }
    }
    bool bad = ferror(f);
    return !fclose(f) && !bad && found;
}

static bool wifi_table(const char *path, bool offsets)
{
    uint32_t bytes;
    if (!regular_size(path, &bytes) || !bytes || bytes > 32768)
        return false;
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    unsigned count = 0, used = 0;
    bool ok = true;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        used += n;
        if (n >= 255 || !n) {
            ok = false;
            break;
        }
        line[strcspn(line, "#")] = 0;
        char *p = trim(line);
        if (!*p)
            continue;
        for (int i = 0; i < (offsets ? 1 : 2); i++) {
            if (!strncasecmp(p, "0x", 2))
                p += 2;
            size_t digits = strspn(p, "0123456789abcdefABCDEF");
            if (!digits || digits > 8 || (!i && (!offsets || !count) && strspn(p, "0") == digits)) {
                ok = false;
                break;
            }
            p += digits;
            if (!offsets && !i) {
                if (*p != ',') {
                    ok = false;
                    break;
                }
                p = trim(p + 1);
            }
        }
        if (!ok || *p || ++count > (offsets ? 115u : 63u)) {
            ok = false;
            break;
        }
    }
    ok = ok && !ferror(f) && used == bytes && (offsets ? count == 115 : count > 0);
    return !fclose(f) && ok;
}

static bool wifi_file(char path[PATH_CAP], const char *root, unsigned id, const char *ext)
{
    char relative[64];
    snprintf(relative, sizeof relative, "_nds/nds-bootstrap/dsiWifi/%04X.%s", id, ext);
    return path_join(path, root, relative);
}

static bool wifi_ready(const char *root, const LaunchPlan *plan, char error[160])
{
    unsigned id = plan->wifi_crc;
    char path[PATH_CAP];
    uint32_t size;
    if (!wifi_backend(plan->application)) {
        snprintf(error, 160,
                 "WPA needs a newer nds-bootstrap with DSi Wi-Fi support. Turn off WPA Wi-Fi to "
                 "launch.");
        return false;
    }
    if (!wifi_file(path, root, id, "ini") || !wifi_table(path, false)) {
        snprintf(error, 160,
                 "Missing or invalid dsiWifi/%04X.ini. Import matching WPA files in SD Setup.", id);
        return false;
    }
    if (!wifi_file(path, root, id, "bin"))
        return false;
    struct stat st;
    if (stat(path, &st) == 0) {
        if (S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= 0x3F7E0)
            return true;
    } else if (errno == ENOENT && id != 0x7FBD && wifi_file(path, root, 0x7FBD, "bin") &&
               regular_size(path, &size) && size == 0x25DB0 &&
               wifi_file(path, root, 0x7FBD, "off") && wifi_table(path, true) &&
               wifi_file(path, root, id, "off") && wifi_table(path, true)) {
        return true;
    }
    snprintf(error, 160, "Check dsiWifi/%04X.bin or the 7FBD fallback and both offset files.", id);
    return false;
}

static bool prepare_header(const App *app, const char *target, LaunchPlan *plan, FILE *file,
                           unsigned char header[0x240], uint32_t size, bool ware, char error[160])
{
    if (header_crc(header, 0x15E) != (uint16_t)(header[0x15E] | header[0x15F] << 8)) {
        snprintf(error, 160, "Game header CRC does not match. Check the selected file.");
        return false;
    }
    if (!cheats_backend_available(app->root, error))
        return false;
    for (int cpu = 0; cpu < 2; cpu++) {
        uint32_t offset = le32(header + 0x20 + cpu * 16), length = le32(header + 0x2C + cpu * 16);
        if (!length || offset < 0x200 || offset > size || length > size - offset) {
            snprintf(error, 160, "Game has invalid ARM binary file ranges.");
            return false;
        }
    }
    plan->route = LAUNCH_BOOTSTRAP;
    plan->bootstrap_logging = app->bootstrap_logging;
    path_copy(plan->target, target, PATH_CAP);
    if (!game_options_for_launch(app->root, target, &plan->options, &plan->title_overrides)) {
        snprintf(error, 160,
                 "Could not read title options or their backup. Check SD access or restore the "
                 "affected options before launching.");
        return false;
    }
    plan->ds_fallback = false;
    plan->ds_confirmed = false;
    plan->ntr = header[0x12] == 0;
    plan->wifi_crc = 0;
    if (plan->options.values[GAME_MODE] == 2 && !plan->ntr)
        plan->options.values[GAME_MODE] = 1;
    if (plan->ntr && plan->options.values[GAME_MODE] == 2 && plan->options.values[GAME_WPA] == 1) {
        unsigned char block[1024];
        uint32_t left = le32(header + 0x3c), start = le32(header + 0x30);
        if (left > 0x3f7e0 || start > LONG_MAX || fseek(file, (long)start, SEEK_SET)) {
            snprintf(error, 160, "Cannot inspect this ARM7 binary for WPA Wi-Fi.");
            return false;
        }
        uint16_t crc = 0xffff;
        while (left) {
            unsigned n = left > sizeof block ? sizeof block : left;
            if (fread(block, 1, n, file) != n) {
                snprintf(error, 160, "Cannot read ARM7 data for WPA Wi-Fi.");
                return false;
            }
            crc = crc_update(crc, block, n);
            left -= n;
        }
        plan->wifi_crc = crc;
    }
    if (ware || header[0x12] != 2 || plan->options.values[GAME_MODE] == 0)
        return true;
    DsiBinaryStatus status = inspect_dsi_binaries(file, header, size);
    if (status == DSI_READ_ERROR) {
        snprintf(error, 160, "Cannot read DSi data. Check SD access and retry.");
        return false;
    }
    if (status == DSI_MISSING) {
        if (plan->options.values[GAME_MODE] == 1) {
            snprintf(error, 160,
                     "DSi data is missing or invalid. Set Run mode to Auto or DS in Title options, "
                     "or use a complete dump.");
            return false;
        }
        plan->options.values[GAME_MODE] = 0;
        plan->ds_fallback = true;
    }
    return true;
}

bool bootstrap_prepare(const App *app, const char *target, LaunchPlan *plan, char error[160])
{
    if (!path_is_within_root(target, app->root) || strchr(target, '\n') || strchr(target, '\r'))
        return false;
    unsigned char header[0x240];
    uint32_t size;
    FILE *file = fopen(target, "rb");
    if (!file || !launch_read_header_stream(file, header, sizeof header, &size)) {
        if (file)
            fclose(file);
        snprintf(error, 160,
                 "Game header is incomplete or unreadable. Check the SD card and file, then "
                 "refresh this folder.");
        return false;
    }
    bool ware = header[0x12] == 3 || (header[0x12] && (header[0x1BF] & 0x10));
    bool ready = prepare_header(app, target, plan, file, header, size, ware, error);
    bool read_error = ferror(file);
    if (fclose(file) || read_error) {
        snprintf(error, 160, "Cannot finish reading the game. Check SD access and retry.");
        return false;
    }
    if (!ready)
        return false;
    if (ware) {
        uint32_t extended_size = le32(header + 0x210);
        if (extended_size > size) {
            snprintf(error, 160, "DSiWare file is shorter than its declared ROM size.");
            return false;
        }
        if (!dsiware_prepare(app, target, header, plan, error))
            return false;
    } else {
        bool known = false;
        plan->save_bytes = plan->options.values[GAME_SAVE_SIZE] < 0
                               ? game_save_size(le32(header + 12), &known)
                               : game_option_save_bytes(plan->options.values[GAME_SAVE_SIZE]);
        bool wants_save =
            plan->options.values[GAME_SAVE_SIZE] != 0 && !(known && plan->save_bytes == 0);
        if (wants_save && !bootstrap_save_path(target, plan, error))
            return false;
        if (plan->options.values[GAME_SAVE_SIZE] < 0 && !known && !plan->save_bytes) {
            snprintf(
                error, 160,
                "Unknown save type. Set the correct size in Title options before creating a save.");
            return false;
        }
    }
    uint32_t existing;
    if (!path_join(plan->application, app->root, "_nds/nds-bootstrap-release.nds"))
        return false;
    if (!regular_size(plan->application, &existing)) {
        snprintf(error, 160,
                 "Missing /_nds/nds-bootstrap-release.nds. Run desktop Setup > Update Gloam + "
                 "backends, or copy it from sd.zip.");
        return false;
    }
    if (plan->ntr && plan->options.values[GAME_MODE] == 2 && plan->options.values[GAME_WPA] == 1)
        return wifi_ready(app->root, plan, error);
    return true;
}
static bool sd_path(char output[PATH_CAP], const char *root, const char *path)
{
    if (!path_is_within_root(path, root) || strchr(path, '\n') || strchr(path, '\r'))
        return false;
    const char *relative = path + strlen(root);
    while (*relative == '/')
        relative++;
    return path_resolve_sd(output, "sd:/", relative);
}
bool bootstrap_prepare_homebrew(const App *app, const char *target, const char *argument,
                                LaunchPlan *plan, char error[160])
{
    char reference[PATH_CAP];
    if (!sd_path(reference, app->root, target) || strlen(reference) >= 256 ||
        (*argument && (!sd_path(reference, app->root, argument) || strlen(reference) >= 256))) {
        snprintf(
            error, 160,
            "The homebrew backend requires SD application/content paths shorter than 256 bytes.");
        return false;
    }
    unsigned char header[0x200];
    uint32_t bytes;
    bool valid = launch_read_header(target, header, sizeof header, &bytes);
    valid = valid && memcmp(header + 12, "KBSE", 4) && launch_is_homebrew_file(target);
    for (int cpu = 0; valid && cpu < 2; cpu++) {
        uint32_t offset = le32(header + 0x20 + cpu * 16), length = le32(header + 0x2C + cpu * 16);
        valid = length && offset >= 0x200 && offset <= bytes && length <= bytes - offset;
    }
    if (!valid) {
        snprintf(error, 160, "The selected HB backend target is not readable supported homebrew.");
        return false;
    }
    if (*argument && !regular_size(argument, &bytes)) {
        snprintf(error, 160,
                 "Homebrew content is missing or unreadable. Check its path in the selected file "
                 "handler.");
        return false;
    }
    if (!path_join(plan->application, app->root, "_nds/nds-bootstrap-hb-release.nds") ||
        !regular_size(plan->application, &bytes)) {
        snprintf(error, 160,
                 "Missing /_nds/nds-bootstrap-hb-release.nds. Run desktop Setup > Update Gloam + "
                 "backends, or copy it from sd.zip.");
        return false;
    }
    plan->route = LAUNCH_BOOTSTRAP_HB;
    plan->bootstrap_logging = app->bootstrap_logging;
    path_copy(plan->target, target, PATH_CAP);
    path_copy(plan->homebrew_argument, argument, PATH_CAP);
    if (!game_options_for_launch(app->root, target, &plan->options, &plan->title_overrides)) {
        snprintf(error, 160,
                 "Could not read title options or their backup. Check SD access or restore the "
                 "affected options before launching.");
        return false;
    }
    if (plan->options.values[GAME_MODE] == 2)
        plan->options.values[GAME_MODE] = -1;
    return true;
}
static bool make_save(const LaunchPlan *plan, char error[160])
{
    if (!plan->save_bytes)
        return true;
    uint32_t existing;
    if (regular_size(plan->save, &existing)) {
        if (existing == plan->save_bytes)
            return true;
        snprintf(error, 160, "Save changed since preflight. It was left untouched.");
        return false;
    }
    struct stat status;
    if (!stat(plan->save, &status) || errno != ENOENT) {
        snprintf(error, 160,
                 "Cannot confirm the save is absent. Existing saves were left untouched.");
        return false;
    }
    char directory[PATH_CAP], temporary[PATH_CAP];
    path_copy(directory, plan->save, PATH_CAP);
    char *slash = strrchr(directory, '/');
    if (!slash)
        return false;
    *slash = 0;
    if (mkdir(directory, 0777) &&
        (errno != EEXIST || stat(directory, &status) || !S_ISDIR(status.st_mode)))
        return false;
    if (snprintf(temporary, sizeof temporary, "%s.frontend-new", plan->save) >=
        (int)sizeof temporary)
        return false;
    /* Exclusive creation protects another installation's unfinished save. */
    FILE *file = fopen(temporary, "wx");
    if (!file) {
        snprintf(error, 160,
                 "Cannot create save temporary file. Check SD space or an interrupted launch.");
        return false;
    }
    unsigned char erased[4096];
    memset(erased, 0xFF, sizeof erased);
    uint32_t remaining = plan->save_bytes;
    bool written = true;
    while (remaining) {
        size_t count = remaining < sizeof erased ? remaining : sizeof erased;
        if (fwrite(erased, 1, count, file) != count) {
            written = false;
            break;
        }
        remaining -= count;
    }
    if (fclose(file))
        written = false;
    if (!written || !stat(plan->save, &status) || errno != ENOENT ||
        rename(temporary, plan->save)) {
        remove(temporary);
        snprintf(error, 160, "Could not finish the new save. Existing saves were not changed.");
        return false;
    }
    return true;
}
static char *trim(char *text)
{
    while (isspace((unsigned char)*text))
        text++;
    char *end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1]))
        *--end = 0;
    return text;
}
static bool valid_ini_text(FILE *file)
{
    unsigned char block[512];
    size_t total = 0, count;
    while ((count = fread(block, 1, sizeof block, file)) != 0) {
        total += count;
        if (total > 65536)
            return false;
        for (size_t i = 0; i < count; i++)
            if (block[i] < 0x20 && block[i] != '\t' && block[i] != '\r' && block[i] != '\n')
                return false;
    }
    return feof(file) && !ferror(file) && fseek(file, 0, SEEK_SET) == 0;
}
/* Prefix-owned INI entries are inert to the backend. Retain the actual previous
 * logging lines so Auto can restore them on the next Gloam handoff. */
static const char once_key[] = "LOGGING=1 ; Gloam one-launch capture";
static const char saved_log_key[] = "; Gloam saved logging: ";
static const char saved_title_key[] = "; Gloam saved title value: ";
static const char title_key_suffix[] = " ; Gloam title override";

static int title_ini_option(const char *key)
{
    if (!strcasecmp(key, "REGION") || !strcasecmp(key, "USE_ROM_REGION"))
        return GAME_REGION;
    if (!strcasecmp(key, "DSI_WIFI"))
        return GAME_WPA;
    if (!strcasecmp(key, "SOUND_FREQ"))
        return GAME_SOUND_FREQ;
    return -1;
}
static bool overrides_title_option(const LaunchPlan *plan, int option)
{
    if (option == GAME_WPA)
        return plan->route == LAUNCH_BOOTSTRAP && plan->ntr && plan->options.values[GAME_MODE] == 2;
    return option >= 0 && plan->route != LAUNCH_BOOTSTRAP_HB && plan->options.values[option] >= 0;
}
static bool has_suffix(const char *text, const char *suffix)
{
    size_t length = strlen(text), suffix_length = strlen(suffix);
    return length >= suffix_length && !strcmp(text + length - suffix_length, suffix);
}
/* Only mark a line when its original text can be kept intact. */
static bool prefix_ini_line(char line[2048], const char *prefix)
{
    size_t length = strlen(line), prefix_length = strlen(prefix);
    if (length + prefix_length + 1 >= 2048)
        return false;
    memmove(line + prefix_length, line, length + 1);
    memcpy(line, prefix, prefix_length);
    return true;
}

static bool archive_root_log(const char *root)
{
    char source[PATH_CAP], saved[PATH_CAP], backup[PATH_CAP];
    if (!path_join(source, root, "NDSBTSRP.LOG") ||
        !path_preferences_file(saved, root, "last-bootstrap.log") ||
        !path_preferences_file(backup, root, "previous-bootstrap.log"))
        return false;
    struct stat info;
    if (stat(source, &info))
        return errno == ENOENT;
    return S_ISREG(info.st_mode) && path_commit_file(source, saved, backup) == FILE_COMMIT_OK;
}

bool bootstrap_collect_log(const char *root)
{
    char pending[PATH_CAP];
    if (!path_preferences_file(pending, root, "bootstrap-log.pending"))
        return false;
    struct stat info;
    if (stat(pending, &info))
        return errno == ENOENT;
    return S_ISREG(info.st_mode) && !info.st_size && archive_root_log(root) &&
           (remove(pending) == 0 || errno == ENOENT);
}

static bool arm_log_capture(const char *root, char pending[PATH_CAP])
{
    if (!path_preferences_file(pending, root, "bootstrap-log.pending") || !archive_root_log(root))
        return false;
    FILE *file = fopen(pending, "wbx");
    if (!file)
        return false;
    if (fclose(file)) {
        remove(pending);
        return false;
    }
    return true;
}

static bool overrides_logging(const LaunchPlan *plan)
{
    return plan->bootstrap_logging == BOOTSTRAP_LOG_ON ||
           plan->bootstrap_logging == BOOTSTRAP_LOG_OFF;
}
static bool owned_key(const char *key, const LaunchPlan *plan)
{
    if (!strcasecmp(key, "LOGGING"))
        return overrides_logging(plan);
    if (plan->route != LAUNCH_BOOTSTRAP_HB &&
        ((!strcasecmp(key, "GUI_LANGUAGE") && plan->options.values[GAME_OVERLAY_LANGUAGE] >= 0) ||
         (!strcasecmp(key, "SCREEN_SWAP_HOTKEY") && plan->options.values[GAME_SCREEN_SWAP] >= 0) ||
         (!strcasecmp(key, "MANUAL_PATH") && plan->options.values[GAME_MANUAL] >= 0)))
        return true;
    if (plan->route == LAUNCH_BOOTSTRAP_HB &&
        (!strcasecmp(key, "RAM_DRIVE_PATH") || !strcasecmp(key, "RAM_DRIVE_SIZE")))
        return true;
    static const char *keys[] = {
        "NDS_PATH",   "SAV_PATH", "QUIT_PATH",     "DSI_MODE",        "BOOST_CPU",
        "BOOST_VRAM", "LANGUAGE", "CARD_READ_DMA", "ASYNC_CARD_READ", "HOTKEY",
        "APP_PATH",   "PRV_PATH", "HOMEBREW_ARG",  "BNR_PATH",        "DSIWARE_SLOT1_MODE"};
    for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (!strcasecmp(key, keys[i]))
            return true;
    return false;
}
/* Resolve only the selected title's sidecar. No directory scan or document read. */
static bool manual_path(const char *root, const LaunchPlan *plan, char output[PATH_CAP])
{
    output[0] = 0;
    if (plan->route == LAUNCH_BOOTSTRAP_HB || plan->options.values[GAME_MANUAL] != 1)
        return true;
    char path[PATH_CAP];
    path_copy(path, plan->target, sizeof path);
    char *dot = strrchr(path, '.');
    char *slash = strrchr(path, '/');
    if (!dot || (slash && dot < slash))
        return false;
    size_t stem = (size_t)(dot - path);
    if (stem + 5 > sizeof path)
        return false;
    memcpy(path + stem, ".txt", 5);
    struct stat info;
    if (stat(path, &info))
        return errno == ENOENT; /* Missing manuals are optional; I/O errors are not. */
    if (!S_ISREG(info.st_mode) || info.st_size <= 0)
        return true;
    return sd_path(output, root, path);
}
bool bootstrap_commit(const char *root, const LaunchPlan *plan, char error[160])
{
    if (plan->route == LAUNCH_DIRECT)
        return true;
    error[0] = 0;
    // The card contents may have changed while the launch dialog was open.
    if (overrides_title_option(plan, GAME_WPA) && plan->options.values[GAME_WPA] == 1 &&
        !wifi_ready(root, plan, error))
        return false;
    char pending_log[PATH_CAP] = "";
    bool log_armed = false;
    char target[PATH_CAP], save[PATH_CAP] = "", manual[PATH_CAP], current[PATH_CAP],
                           temporary[PATH_CAP], backup[PATH_CAP];
    if (!sd_path(target, root, plan->target) || (*plan->save && !sd_path(save, root, plan->save)) ||
        !path_join(current, root, "_nds/nds-bootstrap.ini") ||
        !path_prepare_preferences_directory(root) ||
        !path_preferences_file(temporary, root, "bootstrap-next.ini") ||
        !path_preferences_file(backup, root, "bootstrap-previous.ini"))
        goto failure;
    if (!bootstrap_collect_log(root)) {
        snprintf(error, 160, "Could not preserve the previous bootstrap log. Check SD access.");
        return false;
    }
    if (!manual_path(root, plan, manual)) {
        snprintf(error, 160, "Could not check the title manual. Check its path and SD card.");
        return false;
    }
    char app_alias[64] = "", private_alias[64] = "", public_alias[64] = "";
    if (plan->route == LAUNCH_DSIWARE) {
        if (!dsiware_create_save(plan->save, plan->save_bytes, error) ||
            !dsiware_create_save(plan->private_save, plan->private_bytes, error))
            goto failure;
        if (!dsiware_alias(root, plan->target, app_alias) ||
            !dsiware_alias(root, plan->save, public_alias) ||
            !dsiware_alias(root, plan->private_save, private_alias)) {
            snprintf(error, 160,
                     "DSiWare requires existing FAT short paths shorter than 62 bytes. Shorten "
                     "folder nesting; saves stay in place.");
            goto failure;
        }
    }
    FILE *original = fopen(current, "r");
    if (!original && errno != ENOENT)
        goto failure;
    if (original && !valid_ini_text(original)) {
        fclose(original);
        snprintf(error, 160,
                 "Backend INI is unreadable, oversized or contains binary data. Restore a known "
                 "good backup; the original was left unchanged.");
        goto failure;
    }
    FILE *output = fopen(temporary, "w");
    if (!output) {
        if (original)
            fclose(original);
        goto failure;
    }
    bool in_section = false, output_in_section = false, line_ended = true, valid = true;
    char line[2048], parsed[2048];
    size_t total = 0;
    while (original && fgets(line, sizeof line, original)) {
        total += strlen(line);
        if (total > 65536 || (!strchr(line, '\n') && !feof(original))) {
            valid = false;
            break;
        }
        path_copy(parsed, line, sizeof parsed);
        char *text = trim(parsed);
        if (*text == '[') {
            char *end = strchr(text, ']');
            if (!end || *trim(end + 1)) {
                valid = false;
                break;
            }
            *end = 0;
            in_section = !strcasecmp(trim(text + 1), "NDS-BOOTSTRAP");
            if (in_section)
                continue;
            output_in_section = false;
        } else if (in_section && !strcmp(text, once_key)) {
            continue;
        } else if (in_section && !strncmp(text, saved_log_key, sizeof saved_log_key - 1)) {
            if (!plan->log_once) {
                if (overrides_logging(plan))
                    continue;
                /* The prefix always starts in column zero in our own writes. */
                if (strncmp(line, saved_log_key, sizeof saved_log_key - 1)) {
                    valid = false;
                    break;
                }
                memmove(line, line + sizeof saved_log_key - 1,
                        strlen(line + sizeof saved_log_key - 1) + 1);
            }
        } else if (in_section && !strncmp(line, saved_title_key, sizeof saved_title_key - 1)) {
            char *saved = text + sizeof saved_title_key - 1;
            char *equals = strchr(saved, '=');
            if (!equals) {
                valid = false;
                break;
            }
            *equals = 0;
            int option = title_ini_option(trim(saved));
            if (option >= 0 && !overrides_title_option(plan, option))
                memmove(line, line + sizeof saved_title_key - 1,
                        strlen(line + sizeof saved_title_key - 1) + 1);
        } else if (in_section && *text != ';' && *text != '#') {
            char *equals = strchr(text, '=');
            if (equals) {
                bool generated_title = has_suffix(equals + 1, title_key_suffix);
                *equals = 0;
                const char *key = trim(text);
                int title_option = title_ini_option(key);
                if (title_option >= 0 && generated_title)
                    continue;
                if (overrides_title_option(plan, title_option)) {
                    if (!prefix_ini_line(line, saved_title_key)) {
                        valid = false;
                        break;
                    }
                } else if (!strcasecmp(key, "LOGGING") && plan->log_once) {
                    if (!prefix_ini_line(line, saved_log_key)) {
                        valid = false;
                        break;
                    }
                } else if (owned_key(trim(text), plan))
                    continue;
            }
        }
        if (in_section) {
            if (!*text)
                continue;
            if (!output_in_section) {
                fputs("[NDS-BOOTSTRAP]\n", output);
                output_in_section = true;
            }
        }
        fputs(line, output);
        line_ended = line[strlen(line) - 1] == '\n';
    }
    if (original) {
        valid = valid && feof(original) && !ferror(original);
        if (fclose(original))
            valid = false;
    }
    /* Reuse the final backend section when possible. Empty managed sections
     * are omitted above so repeated launches do not grow the shared INI. */
    if (!line_ended)
        fputc('\n', output);
    if (!output_in_section)
        fputs("[NDS-BOOTSTRAP]\n", output);
    fprintf(output, "NDS_PATH=%s\nSAV_PATH=%s\nQUIT_PATH=sd:/BOOT.NDS\n", target,
            plan->route == LAUNCH_DSIWARE ? public_alias
            : plan->save_bytes            ? save
                                          : "");
    if (plan->log_once)
        fprintf(output, "%s\n", once_key);
    else if (overrides_logging(plan))
        fprintf(output, "LOGGING=%d\n", plan->bootstrap_logging == BOOTSTRAP_LOG_ON);
    const GameOptions *o = &plan->options;
    fprintf(output, "DSI_MODE=%d\nBOOST_CPU=%d\n",
            o->values[GAME_MODE] < 0 ? (plan->route == LAUNCH_BOOTSTRAP_HB ? 0 : 1)
                                     : o->values[GAME_MODE],
            o->values[GAME_CPU]);
    /* Unlike CPU/DMA options, nds-bootstrap parses BOOST_VRAM as a bool:
     * -1 would enable it. Omit Auto so the backend supplies its actual default. */
    if (o->values[GAME_VRAM] >= 0)
        fprintf(output, "BOOST_VRAM=%d\n", o->values[GAME_VRAM]);
    fprintf(output, "LANGUAGE=%d\nCARD_READ_DMA=%d\nASYNC_CARD_READ=%d\nHOTKEY=%X\n",
            o->values[GAME_LANGUAGE], o->values[GAME_DMA], o->values[GAME_ASYNC],
            game_option_hotkey(o->values[GAME_HOTKEY]));
    if (plan->route != LAUNCH_BOOTSTRAP_HB) {
        if (overrides_title_option(plan, GAME_WPA))
            fprintf(output, "DSI_WIFI=%d%s\n", o->values[GAME_WPA] == 1, title_key_suffix);
        int region = o->values[GAME_REGION];
        if (region >= 0)
            fprintf(output, "REGION=%d%s\nUSE_ROM_REGION=%d%s\n",
                    region >= GAME_REGION_JAPAN ? region - GAME_REGION_JAPAN : -1, title_key_suffix,
                    region == GAME_REGION_ROM, title_key_suffix);
        if (o->values[GAME_SOUND_FREQ] >= 0)
            fprintf(output, "SOUND_FREQ=%d%s\n", o->values[GAME_SOUND_FREQ], title_key_suffix);
        if (o->values[GAME_OVERLAY_LANGUAGE] >= 0)
            fprintf(output, "GUI_LANGUAGE=%s\n",
                    game_option_overlay_language(o->values[GAME_OVERLAY_LANGUAGE]));
        if (o->values[GAME_SCREEN_SWAP] >= 0)
            fprintf(output, "SCREEN_SWAP_HOTKEY=%X\n",
                    game_option_screen_swap(o->values[GAME_SCREEN_SWAP]));
        if (o->values[GAME_MANUAL] >= 0)
            fprintf(output, "MANUAL_PATH=%s\n", manual);
    }
    if (plan->route == LAUNCH_DSIWARE)
        fprintf(output, "APP_PATH=%s\nPRV_PATH=%s\nBNR_PATH=\nDSIWARE_SLOT1_MODE=0\n", app_alias,
                private_alias);
    if (plan->route == LAUNCH_BOOTSTRAP_HB) {
        char argument[PATH_CAP] = "";
        if (*plan->homebrew_argument && !sd_path(argument, root, plan->homebrew_argument))
            valid = false;
        fprintf(output, "HOMEBREW_ARG=%s\nRAM_DRIVE_PATH=\nRAM_DRIVE_SIZE=0\n", argument);
    }
    valid = valid && !ferror(output);
    if (fclose(output))
        valid = false;
    if (!valid) {
        remove(temporary);
        goto failure;
    }
    if (plan->route != LAUNCH_BOOTSTRAP_HB &&
        ((plan->route != LAUNCH_DSIWARE && !make_save(plan, error)) ||
         !cheats_backend_commit(root, plan->target, error))) {
        remove(temporary);
        goto failure;
    }
    struct stat status;
    bool had_current = !stat(current, &status);
    /* An access failure is not evidence that the shared INI disappeared. */
    if ((!had_current && errno != ENOENT) || (had_current && !S_ISREG(status.st_mode))) {
        remove(temporary);
        goto failure;
    }
    if (plan->log_once) {
        if (!arm_log_capture(root, pending_log)) {
            remove(temporary);
            snprintf(error, 160, "Could not arm a one-launch bootstrap log. Check SD access.");
            goto failure;
        }
        log_armed = true;
    }
    if (had_current) {
        if (remove(backup) && errno != ENOENT)
            goto failure;
        if (rename(current, backup))
            goto failure;
    }
    if (rename(temporary, current)) {
        if (had_current)
            rename(backup, current);
        goto failure;
    }
    return true;
failure:
    if (log_armed)
        remove(pending_log);
    if (!*error)
        snprintf(
            error, 160,
            "Could not prepare nds-bootstrap configuration. Check SD access; no handoff occurred.");
    return false;
}
