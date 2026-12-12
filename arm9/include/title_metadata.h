#ifndef FRONTEND_TITLE_METADATA_H
#define FRONTEND_TITLE_METADATA_H
#include "types.h"
#include <stdio.h>
bool title_metadata_read_banner(FILE *file, uint32_t bytes, uint32_t offset, int language,
                                char title[128]);
bool title_metadata_read(const char *path, int language, char title[128]);
bool title_metadata_tick(App *app);
#endif
