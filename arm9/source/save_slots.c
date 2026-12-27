/* Per-title SD saves. Only an explicit manager or launch prompt scans slots. */
#include "save_slots.h"
#include "app.h"
#include "bootstrap.h"
#include "dsiware.h"
#include "folder_cache.h"
#include "game_options.h"
#include "inspection.h"
#include "paths.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Key geometry is shared by the renderer, touch and directional navigation.
static const unsigned row_start[] = {0, 10, 20, NAME_SHIFT, NAME_CANCEL, NAME_KEYS};

static unsigned key_row(unsigned index)
{
    unsigned row = 0;
    while (row < 4 && index >= row_start[row + 1])
        row++;
    return row;
}

NameKeyBox slots_key_box(unsigned index)
{
    if (index >= NAME_KEYS)
        return (NameKeyBox){0};
    unsigned row = key_row(index), column = index - row_start[row];
    int x = 3 + 25 * column, width = 25;
    if (row == 2)
        x += 12;
    if (row == 3) {
        if (index == NAME_SHIFT)
            width = 38;
        else {
            x += 13;
            if (index == NAME_ERASE)
                width = 37;
        }
    }
    if (row == 4) {
        static const int edges[] = {3, 63, 90, 193, 253};
        x = edges[column];
        width = edges[column + 1] - x;
    }
    return (NameKeyBox){x, 55 + 27 * (int)row, width, 27};
}

char slots_letter(unsigned index, bool shift)
{
    static const char keys[] = "1234567890qwertyuiopasdfghjkl zxcvbnm";
    if (index == NAME_DASH)
        return '-';
    if (index == NAME_SPACE)
        return ' ';
    if (index >= NAME_ERASE || index == NAME_SHIFT)
        return 0;
    char ch = keys[index];
    return shift && ch >= 'a' && ch <= 'z' ? ch - 'a' + 'A' : ch;
}

static void move_key(SaveManager *s, SlotKey key)
{
    unsigned row = key_row(s->cursor), start = row_start[row], end = row_start[row + 1];
    unsigned current = s->cursor;
    if (key == SLOT_LEFT || key == SLOT_RIGHT) {
        s->cursor = key == SLOT_LEFT ? (current == start ? end - 1 : current - 1)
                                     : (current + 1 == end ? start : current + 1);
        return;
    }
    NameKeyBox box = slots_key_box(current);
    int center = box.x + box.width / 2;
    row = (row + (key == SLOT_UP ? 4 : 1)) % 5;
    int best = 257;
    for (unsigned i = row_start[row]; i < row_start[row + 1]; i++) {
        box = slots_key_box(i);
        int distance = abs(center - (box.x + box.width / 2));
        if (distance < best) {
            s->cursor = i;
            best = distance;
        }
    }
}

typedef struct {
    char from[PATH_CAP], to[PATH_CAP], temp[PATH_CAP], backup[PATH_CAP];
    bool owned, moved, published;
    uint32_t bytes;
} Part;
typedef struct SlotCopy {
    Part parts[2];
    unsigned count, index;
    FILE *src;
    int fd;
    bool verify;
    uint32_t offset;
    unsigned char buffer[8192], check[8192];
} SlotCopy;

static void status(SaveManager *s, const char *text)
{
    path_copy(s->status, text, sizeof s->status);
}
static void date(SaveManager *s)
{
    time_t stamp = s->info[s->selected].modified;
    struct tm tm;
    s->date[0] = 0;
    if (stamp > 0 && localtime_r(&stamp, &tm))
        strftime(s->date, sizeof s->date, "%Y-%m-%d %H:%M", &tm);
}
static bool resolve(SaveManager *s, int index, SlotInfo *info)
{
    LaunchPlan *p = &s->scratch;
    char error[160] = "";
    p->save[0] = p->private_save[0] = 0;
    p->save_bytes = s->sizes[0];
    p->private_bytes = s->sizes[1];
    p->options.values[GAME_SLOT] = index;
    if (!(s->ware ? dsiware_slot_paths(s->title, p, error)
                  : bootstrap_save_path(s->title, p, error)))
        return false;
    SlotInfo result = {.state = SLOT_EMPTY};
    unsigned needed = 0, found = 0;
    for (int part = 0; part < 2; part++) {
        const char *path = part ? p->private_save : p->save;
        if (!*path)
            continue;
        needed++;
        struct stat st;
        if (stat(path, &st)) {
            if (errno != ENOENT)
                return false;
            continue;
        }
        if (!S_ISREG(st.st_mode) || st.st_size <= 0 || (uint64_t)st.st_size != s->sizes[part])
            return false;
        found++;
        result.bytes += st.st_size;
        if (st.st_mtime > result.modified)
            result.modified = st.st_mtime;
    }
    if (!needed || (found && found != needed))
        return false;
    if (found)
        result.state = SLOT_USED;
    *info = result;
    return true;
}
static bool unchanged(SaveManager *s, int index)
{
    SlotInfo before = s->info[index], now;
    return resolve(s, index, &now) && before.state == now.state && before.bytes == now.bytes &&
           before.modified == now.modified;
}
static void release_copy(SaveManager *s, bool cleanup)
{
    SlotCopy *c = s->copy;
    if (!c)
        return;
    if (c->src)
        fclose(c->src);
    if (c->fd >= 0)
        close(c->fd);
    if (cleanup)
        for (unsigned i = 0; i < c->count; i++)
            if (c->parts[i].owned)
                remove(c->parts[i].temp);
    free(c);
    s->copy = NULL;
}
void slots_close(App *app)
{
    if (!app->slots)
        return;
    release_copy(app->slots, !app->storage_lost && app->storage_ready);
    free(app->slots);
    app->slots = NULL;
}
bool slots_open(App *app, const char *path, bool prompt)
{
    if (app->slots || !app->storage_ready || app->storage_lost || app->recovery_mode || !path ||
        !path_is_within_root(path, app->root)) {
        path_copy(app->message, "Save slots need a writable SD and a normal startup.",
                  sizeof app->message);
        return false;
    }
    SaveManager *s = calloc(1, sizeof *s);
    if (!s) {
        path_copy(app->message, "Not enough memory for save slots.", sizeof app->message);
        return false;
    }
    path_copy(s->title, path, PATH_CAP);
    LaunchPlan *plan = prompt ? &app->launch : &s->scratch;
    if (!prompt && !inspection_bootstrap_plan(app, s->title, plan, app->message)) {
        free(s);
        return false;
    }
    if ((plan->route != LAUNCH_BOOTSTRAP && plan->route != LAUNCH_DSIWARE) ||
        (!*plan->save && !*plan->private_save) || strcmp(plan->target, s->title) ||
        !game_options_load(app->root, s->title, &s->options)) {
        path_copy(app->message, "No editable SD saves for this title. Check Title options.",
                  sizeof app->message);
        free(s);
        return false;
    }
    s->ware = plan->route == LAUNCH_DSIWARE;
    s->sizes[0] = plan->save_bytes;
    s->sizes[1] = plan->private_bytes;
    s->selected = s->active = plan->options.values[GAME_SLOT];
    s->prompt = prompt;
    s->logged = prompt && plan->log_once;
    folder_cache_stop(app);
    app->slots = s;
    app->launch_requested = app->startup_due = false;
    return true;
}
void slots_request_launch(App *app)
{
    LaunchPlan *p = &app->launch;
    app->launch_requested = true;
    if ((p->route == LAUNCH_BOOTSTRAP || p->route == LAUNCH_DSIWARE) && p->options.ask_slot &&
        (*p->save || *p->private_save) && !app->recovery_mode &&
        !slots_open(app, p->target, true)) {
        app->launch_requested = false;
        app_panel(app, PANEL_MESSAGE);
    }
}
static bool persist(App *app, GameOptions *options)
{
    SaveManager *s = app->slots;
    if (!game_options_write(app->root, s->title, options)) {
        status(s, "Settings write failed. Check SD.");
        return false;
    }
    s->options = *options;
    app_reset_preview(app);
    return true;
}
static void finish_copy(SaveManager *s, const char *message)
{
    release_copy(s, true);
    status(s, message);
    s->mode = SLOT_PICK;
    s->next = 0;
    memset(s->info, 0, sizeof s->info);
    date(s);
}
static bool absent(const char *path)
{
    struct stat st;
    return stat(path, &st) != 0 && errno == ENOENT;
}
static bool prepare_copy(SaveManager *s)
{
    SlotCopy *c = s->copy = calloc(1, sizeof *c);
    if (!c)
        return false;
    c->fd = -1;
    if (!unchanged(s, s->source))
        return false;
    for (int i = 0; i < 2; i++)
        if (s->sizes[i]) {
            Part *p = &c->parts[c->count++];
            p->bytes = s->sizes[i];
            path_copy(p->from, i ? s->scratch.private_save : s->scratch.save, PATH_CAP);
        }
    if (!unchanged(s, s->selected))
        return false;
    for (unsigned i = 0; i < c->count; i++) {
        Part *p = &c->parts[i];
        path_copy(p->to, (i || !s->sizes[0]) ? s->scratch.private_save : s->scratch.save, PATH_CAP);
        if (!strcmp(p->from, p->to) ||
            snprintf(p->temp, PATH_CAP, "%s.gloam-tmp", p->to) >= PATH_CAP || !absent(p->temp))
            return false;
        char dir[PATH_CAP];
        path_copy(dir, p->to, PATH_CAP);
        char *slash = strrchr(dir, '/');
        if (!slash)
            return false;
        *slash = 0;
        struct stat st;
        if (stat(dir, &st)) {
            if (errno != ENOENT || mkdir(dir, 0777))
                return false;
        } else if (!S_ISDIR(st.st_mode))
            return false;
    }
    // Never rotate an earlier backup away. Paired volumes share the suffix.
    if (s->info[s->selected].state == SLOT_USED) {
        for (int n = 1; n <= 99; n++) {
            bool free_name = true;
            for (unsigned i = 0; i < c->count; i++) {
                Part *p = &c->parts[i];
                if (snprintf(p->backup, PATH_CAP, "%s.bak%d", p->to, n) >= PATH_CAP)
                    return false;
                if (!absent(p->backup))
                    free_name = false;
            }
            if (free_name)
                break;
            if (n == 99)
                return false;
        }
    }
    s->done = 0;
    s->total = 2 * s->info[s->source].bytes;
    s->mode = SLOT_COPY;
    return true;
}
static void publish(SaveManager *s)
{
    SlotCopy *c = s->copy;
    if (!unchanged(s, s->source) || !unchanged(s, s->selected)) {
        finish_copy(s, "Save changed. Copy stopped.");
        return;
    }
    for (unsigned i = 0; i < c->count; i++) {
        Part *p = &c->parts[i];
        if (*p->backup) {
            if (!absent(p->backup) || rename(p->to, p->backup))
                goto undo;
            p->moved = true;
        }
        if (!absent(p->to) || rename(p->temp, p->to))
            goto undo;
        p->published = true;
        p->owned = false;
    }
    bool backup = c->parts[0].moved;
    finish_copy(s, backup ? "Copied. Backup beside old save." : "Copy complete.");
    return;
undo:;
    bool restored = true;
    for (unsigned i = 0; i < c->count; i++) {
        Part *p = &c->parts[i];
        if (p->published && remove(p->to))
            restored = false;
        if (p->moved && (!absent(p->to) || rename(p->backup, p->to)))
            restored = false;
    }
    finish_copy(s, restored ? "Copy failed. Check SD." : "Restore .bak files before play!");
}
static void copy_tick(SaveManager *s)
{
    SlotCopy *c = s->copy;
    if (c->index == c->count) {
        publish(s);
        return;
    }
    Part *p = &c->parts[c->index];
    if (!c->src) {
        c->src = fopen(p->from, "rb");
        if (!c->src)
            goto failed;
        c->fd = open(p->temp, c->verify ? O_RDONLY : O_CREAT | O_EXCL | O_WRONLY, 0666);
        if (c->fd < 0)
            goto failed;
        p->owned = true;
    }
    unsigned n = p->bytes - c->offset;
    if (n > sizeof c->buffer)
        n = sizeof c->buffer;
    if (fread(c->buffer, 1, n, c->src) != n)
        goto failed;
    if (c->verify) {
        if (read(c->fd, c->check, n) != (ssize_t)n || memcmp(c->buffer, c->check, n))
            goto failed;
    } else if (write(c->fd, c->buffer, n) != (ssize_t)n)
        goto failed;
    s->done += n;
    c->offset += n;
    if (c->offset == p->bytes) {
        bool bad = ferror(c->src);
        if (fclose(c->src))
            bad = true;
        c->src = NULL;
        if (close(c->fd))
            bad = true;
        c->fd = -1;
        if (bad)
            goto failed;
        c->offset = 0;
        if (c->verify)
            c->index++;
        c->verify = !c->verify;
    }
    return;
failed:
    finish_copy(s, "Copy failed. Check SD space.");
}
void slots_tick(App *app)
{
    SaveManager *s = app->slots;
    if (!s)
        return;
    if (app->storage_lost || !app->storage_ready) {
        slots_close(app);
        return;
    }
    if (s->copy) {
        copy_tick(s);
        return;
    }
    if (s->next >= 10)
        return;
    int i = s->next++;
    if (!resolve(s, i, &s->info[i]))
        s->info[i].state = SLOT_BLOCKED;
    if (i == s->selected)
        date(s);
}

static void choose(App *app)
{
    SaveManager *s = app->slots;
    if (!unchanged(s, s->selected)) {
        status(s, "Save changed. Reopen slots.");
        return;
    }
    GameOptions options = s->options;
    if (s->selected != s->active) {
        options.values[GAME_SLOT] = s->selected;
        if (!persist(app, &options))
            return;
        s->active = s->selected;
    }
    if (s->prompt) {
        if (!inspection_bootstrap_plan(app, s->title, &app->launch, app->message)) {
            slots_close(app);
            app_panel(app, PANEL_MESSAGE);
            return;
        }
        app->launch.log_once = s->logged;
        app->launch_requested = true;
    }
    slots_close(app);
}
void slots_input(App *app, SlotKey key)
{
    SaveManager *s = app->slots;
    if (!s || app->storage_lost || !app->storage_ready)
        return;
    if (key == SLOT_B) {
        if (s->mode == SLOT_COPY)
            finish_copy(s, "Copy cancelled.");
        else if (s->mode == SLOT_PICK)
            slots_close(app);
        else {
            if (s->mode == SLOT_TARGET || s->mode == SLOT_CONFIRM)
                s->selected = s->source;
            s->mode = SLOT_PICK;
            s->status[0] = 0;
            date(s);
        }
        return;
    }
    if (s->mode == SLOT_COPY)
        return;
    if (s->mode == SLOT_CONFIRM) {
        if (key == SLOT_A && !prepare_copy(s))
            finish_copy(s, "Cannot copy. Check SD and files.");
        return;
    }
    GameOptions options = s->options;
    if (s->mode == SLOT_NAME) {
        size_t n = strlen(s->edit);
        s->status[0] = 0;
        if (key <= SLOT_RIGHT) {
            move_key(s, key);
            return;
        }
        if (key == SLOT_A) {
            switch (s->cursor) {
            case NAME_CANCEL:
                slots_input(app, SLOT_B);
                return;
            case NAME_ERASE:
                key = SLOT_Y;
                break;
            case NAME_SAVE:
                key = SLOT_START;
                break;
            case NAME_SHIFT:
                key = SLOT_X;
                break;
            default: {
                if (n == sizeof s->edit - 1) {
                    status(s, "Name full. Y erases a letter.");
                    return;
                }
                char ch = slots_letter(s->cursor, s->shift);
                memmove(s->edit + s->caret + 1, s->edit + s->caret, n - s->caret + 1);
                s->edit[s->caret++] = ch;
                s->shift = ch == ' ';
                return;
            }
            }
        }
        if (key == SLOT_L && s->caret)
            s->caret--;
        if (key == SLOT_R && s->caret < n)
            s->caret++;
        if (key == SLOT_X)
            s->shift = !s->shift;
        if (key == SLOT_Y && s->caret) {
            memmove(s->edit + s->caret - 1, s->edit + s->caret, n - s->caret + 1);
            s->caret--;
            s->shift = !s->caret || s->edit[s->caret - 1] == ' ';
        }
        if (key == SLOT_START) {
            while (n && s->edit[n - 1] == ' ')
                n--;
            memset(options.slot_names[s->selected], 0, sizeof options.slot_names[0]);
            memcpy(options.slot_names[s->selected], s->edit, n);
            if (persist(app, &options)) {
                s->mode = SLOT_PICK;
                status(s, "Name saved.");
            }
        }
        return;
    }
    s->status[0] = 0;
    int delta = key == SLOT_UP      ? -1
                : key == SLOT_DOWN  ? 1
                : key == SLOT_LEFT  ? -5
                : key == SLOT_RIGHT ? 5
                                    : 0;
    if (delta) {
        s->selected = (s->selected + delta + 10) % 10;
        date(s);
        return;
    }
    if (s->mode == SLOT_PICK && !s->prompt) {
        if (key == SLOT_R) {
            options.ask_slot = !options.ask_slot;
            if (persist(app, &options))
                status(s,
                       options.ask_slot ? "Ask before launching." : "Use active slot on launch.");
            return;
        }
        if (key == SLOT_X) {
            s->mode = SLOT_NAME;
            strcpy(s->edit, s->options.slot_names[s->selected]);
            s->cursor = 10; // Q
            s->caret = strlen(s->edit);
            s->shift = !s->caret;
            return;
        }
    }
    SlotState state = s->info[s->selected].state;
    if (state == SLOT_PENDING || state == SLOT_BLOCKED)
        return;
    if (s->mode == SLOT_TARGET) {
        if (key == SLOT_A && s->selected != s->source)
            s->mode = SLOT_CONFIRM;
        return;
    }
    if (!s->prompt && key == SLOT_Y) {
        if (state != SLOT_USED) {
            status(s, "Select a used slot to copy.");
            return;
        }
        s->source = s->selected;
        s->mode = SLOT_TARGET;
        for (int i = 0; i < 10; i++)
            if (s->info[i].state == SLOT_EMPTY) {
                s->selected = i;
                break;
            }
        date(s);
    } else if (key == SLOT_A)
        choose(app);
}
void slots_touch(App *app, int x, int y)
{
    SaveManager *s = app->slots;
    if (!s || x < 0 || x >= 256 || y < 0 || y >= 192)
        return;
    if (s->mode == SLOT_NAME) {
        if (y >= 24 && y < 52) {
            int pen = 8;
            s->caret = 0;
            while (s->edit[s->caret]) {
                int width = font_advance(font_current(), (unsigned char)s->edit[s->caret]);
                if (x < pen + width / 2)
                    break;
                pen += width;
                s->caret++;
            }
            return;
        }
        for (unsigned i = 0; i < NAME_KEYS; i++) {
            NameKeyBox box = slots_key_box(i);
            if (x >= box.x && x < box.x + box.width && y >= box.y && y < box.y + box.height) {
                s->cursor = i;
                slots_input(app, SLOT_A);
                return;
            }
        }
    } else if (s->mode == SLOT_PICK || s->mode == SLOT_TARGET) {
        if (y >= 26 && y < 166) {
            int selected = (y - 26) / 14;
            if (selected == s->selected)
                slots_input(app, SLOT_A);
            else {
                s->selected = selected;
                s->status[0] = 0;
                date(s);
            }
        }
    }
}
