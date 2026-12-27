#ifndef FRONTEND_LIBRARY_SEARCH_H
#define FRONTEND_LIBRARY_SEARCH_H
#include "types.h"
#define SEARCH_PAGE_CAP 16
#define SEARCH_QUERY_CAP 64
#define SEARCH_FILTER_BYTES 256
#define SEARCH_BLOCK_SIZE 276
#define SEARCH_PAGE_BOOKMARKS 8
#define SEARCH_KEY_HEIGHT 23
enum { SEARCH_SPACE = 40, SEARCH_ERASE, SEARCH_SUBMIT, SEARCH_KEYS };
typedef struct {
    int x, y, width;
} SearchKeyBox;
SearchKeyBox library_search_key_box(unsigned index);
char library_search_key_letter(unsigned index);
typedef enum { SEARCH_TAB, SEARCH_ALL, SEARCH_DIRECTORY } SearchScope;
typedef struct LibrarySearch {
    void *file;
    char query[SEARCH_QUERY_CAP], scope[PATH_CAP], status[160], built[24];
    char results[SEARCH_PAGE_CAP][PATH_CAP];
    uint32_t records, visited, bytes, signature, skip;
    struct {
        unsigned page;
        uint32_t offset, record;
    } bookmarks[SEARCH_PAGE_BOOKMARKS];
    uint32_t record_start, record_end, position, blocks, block_end, remaining, decoded;
    unsigned char required[SEARCH_FILTER_BYTES];
    bool blocked;
    unsigned page, count, selected, scroll, cursor, idle;
    SearchScope mode;
    bool editing, pending, more, available;
    Panel parent;
    int parent_selection, parent_scroll;
} LibrarySearch;
bool library_search_open(App *app);
void library_search_close(App *app);
void library_search_back(App *app);
void library_search_start(App *app);
void library_search_step(App *app);
void library_search_move(App *app, int dx, int dy);
void library_search_activate(App *app);
void library_search_locate(App *app);
void library_search_edit(App *app);
void library_search_erase(App *app);
void library_search_scope(App *app);
void library_search_page(App *app, int direction);
void library_search_touch(App *app, int x, int y);
void library_search_render(const App *app, uint16_t *top, uint16_t *bottom);
#endif
