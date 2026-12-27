#ifndef FRONTEND_BROWSER_H
#define FRONTEND_BROWSER_H
#include "directory_scan.h"
#include "types.h"
bool browser_record_visible(const App *app, const char *directory, DirectoryRecord record,
                            char path[PATH_CAP]);
void app_scan(App *app);
void browser_navigate(App *app);
void browser_batch(App *app, int direction);
void browser_scan_cancel(App *app);
void browser_scan_begin(App *app);
void browser_scan_step(App *app);
void browser_reflow(App *app);
/* Geometry only: selection changes keep the current folder's artwork cache. */
void browser_ensure_visible(App *app);
void browser_refresh(App *app);
void browser_filters_changed(App *app);
void browser_restore_selection(App *app, const char *path);
/* Explicit search result: locate across bounded folder batches, never launch. */
bool browser_reveal_file(App *app, const char *path);
/* Known file types or registered suffixes; launch availability is checked separately. */
bool browser_recognizes_file(const App *app, const char *path);
bool browser_search_hidden(const App *app, const char *path);
bool browser_shortcut_hidden(const App *app, const char *path, bool folder);
void browser_display_name(const App *app, const Entry *entry, char output[256]);
const Entry *app_selected(const App *app);
const char *entry_type(const Entry *entry);
void browser_add_entry(App *app, const char *name, const char *path, ItemKind kind, int target);
#endif
