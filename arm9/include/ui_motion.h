#ifndef FRONTEND_UI_MOTION_H
#define FRONTEND_UI_MOTION_H

enum {
    UI_MOTION_HALF = 4,
    UI_MOTION_QUICK = 5,
    UI_MOTION_HELD = 7,
};

/* Follow the latest target, without a queue. Missed VBlanks shorten the tail
 * instead of stretching the slide; long stalls never trigger a catch-up loop. */
static inline int ui_motion_advance(int current, int target, unsigned elapsed, int gain, int snap)
{
    if (elapsed >= 8)
        return target;
    if (!elapsed)
        elapsed = 1; /* New input still has visible feedback on this paint. */
    for (unsigned i = 0; i < elapsed; i++) {
        int distance = target - current;
        if (distance >= -snap && distance <= snap)
            return target;
        current += distance * gain / 8;
    }
    int remaining = target - current;
    return remaining >= -snap && remaining <= snap ? target : current;
}

#endif
