#ifndef FRONTEND_INSPECTION_H
#define FRONTEND_INSPECTION_H
#include "types.h"
bool inspection_available(const App *app);
void inspection_prepare(App *app, const char *path);
/* Reuses the actual read-only launch plan. Only retail/SD DSiWare are supported. */
bool inspection_bootstrap_plan(const App *app, const char *path, LaunchPlan *plan, char error[160]);
bool inspection_launch_summary(App *app, const char *path);
void inspection_summary_render(const App *app, uint16_t *top, uint16_t *bottom);
void inspection_close(App *app);
void inspection_render(const App *app, uint16_t *top, uint16_t *bottom);
#endif
