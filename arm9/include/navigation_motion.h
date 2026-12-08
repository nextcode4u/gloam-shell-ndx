#ifndef FRONTEND_NAVIGATION_MOTION_H
#define FRONTEND_NAVIGATION_MOTION_H
#include "types.h"
/* Row coordinates use eight fractional bits. Input and hit targets stay logical. */
void navigation_motion_tick(App *app);
void navigation_motion_tick_elapsed(App *app, unsigned vblanks);
bool navigation_motion_active(const App *app);
int navigation_motion_scroll(const App *app, int scroll);
int navigation_motion_focus(const App *app, int selected);
int navigation_motion_index(const App *app, int scroll, int top, int height, int y);
bool navigation_browser_scrollbar(const App *app, int *offset, int *height);
#endif
