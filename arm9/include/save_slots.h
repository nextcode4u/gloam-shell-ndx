#ifndef GLOAM_SAVE_SLOTS_H
#define GLOAM_SAVE_SLOTS_H
#include "types.h"
#include <time.h>

typedef enum { SLOT_PENDING, SLOT_EMPTY, SLOT_USED, SLOT_BLOCKED } SlotState;
typedef struct {
    SlotState state;
    uint32_t bytes;
    time_t modified;
} SlotInfo;
typedef enum { SLOT_PICK, SLOT_NAME, SLOT_TARGET, SLOT_CONFIRM, SLOT_COPY } SlotMode;
typedef enum {
    SLOT_UP,
    SLOT_DOWN,
    SLOT_LEFT,
    SLOT_RIGHT,
    SLOT_A,
    SLOT_B,
    SLOT_X,
    SLOT_Y,
    SLOT_L,
    SLOT_R,
    SLOT_START
} SlotKey;

typedef struct SaveManager {
    char title[PATH_CAP], status[96], date[32], edit[16];
    GameOptions options;
    SlotInfo info[10];
    int selected, active, next, source, cursor;
    bool prompt, logged, ware;
    SlotMode mode;
    uint32_t sizes[2], done, total;
    LaunchPlan scratch;
    struct SlotCopy *copy;
} SaveManager;
bool slots_open(App *app, const char *path, bool prompt);
void slots_close(App *app);
void slots_tick(App *app);
void slots_input(App *app, SlotKey key);
void slots_touch(App *app, int x, int y);
void slots_render(const App *app, uint16_t *top, uint16_t *bottom);
void slots_request_launch(App *app);
extern const char slot_keys[];
#endif
