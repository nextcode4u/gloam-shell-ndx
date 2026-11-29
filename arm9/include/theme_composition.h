#ifndef FRONTEND_THEME_COMPOSITION_H
#define FRONTEND_THEME_COMPOSITION_H
#include "font_pack.h"
#include "types.h"

enum {
    TOP_SIDEBAR,
    TOP_SIDEBAR_LEFT,
    TOP_POSTER,
    TOP_SCENE,
    TOP_SPOTLIGHT,
    TOP_GALLERY,
    TOP_JOURNAL,
    TOP_PANORAMA,
    TOP_DOSSIER,
    TOP_PORTRAIT,
    TOP_LAYOUT_COUNT
};
typedef struct {
    int x, y, width, height;
} ThemeBox;
typedef struct {
    ThemeBox title, artwork, information;
    int tabs_y, tabs_height;
} ThemeComposition;

/* Icon tabs omit the facts line. Size its inspector to the actual text rather
 * than retaining an empty second line behind the navigation dock. */
static inline ThemeBox theme_scene_panel(const ThemePackage *theme, const char *title)
{
    const FontPack *heading = theme->custom_heading ? &theme->heading_font : &theme->font;
    int height = theme->tab_style == 1 ? (int)font_height(heading) + 8 : 34;
    int width = 244;
    if (theme->tab_style == 1) {
        width = (int)font_measure(heading, title) + 12;
        if (width > 244)
            width = 244;
        if (width < 24)
            width = 24;
    }
    return (ThemeBox){(256 - width) / 2, (theme->tab_style == 1 ? 140 : 153) - height, width,
                      height};
}

/* Named, bounded compositions. Both title metrics and frame outsets fit here;
 * the bottom browser retains its independently shared drawing/touch geometry. */
static inline ThemeComposition theme_composition(const ThemePackage *theme)
{
    bool above =
        theme->tabs_position == 1 || (!theme->tabs_position && theme->top_layout == TOP_GALLERY);
    int tabs_height = theme->tab_style == 1 ? 32 : 20;
    int tabs_y = above ? 26 : 176 - tabs_height;
    int top = above ? tabs_y + tabs_height + 6 : 27;
    int bottom = above ? 173 : tabs_y - 6;
    ThemeComposition result = {
        .title = {12, top, 232, 16}, .tabs_y = tabs_y, .tabs_height = tabs_height};
    int height = bottom - top - 24;
    if (theme->top_layout == TOP_SPOTLIGHT) {
        if (height > 104)
            height = 104;
        result.artwork = (ThemeBox){76, top + 24, 104, height};
    } else if (theme->top_layout == TOP_GALLERY) {
        result.artwork = (ThemeBox){14, top + 24, 92, height};
        result.information = (ThemeBox){120, top + 24, 124, height};
    } else if (theme->top_layout == TOP_PANORAMA) {
        result.artwork = (ThemeBox){48, top + 4, 160, bottom - top - 30};
        result.title = (ThemeBox){12, bottom - 18, 232, 16};
    } else if (theme->top_layout == TOP_DOSSIER) {
        result.artwork = (ThemeBox){154, top + 24, 88, height};
        result.information = (ThemeBox){12, top + 24, 128, height};
    } else if (theme->top_layout == TOP_PORTRAIT) {
        result.artwork = (ThemeBox){14, top + 4, 96, bottom - top - 8};
        result.title = (ThemeBox){124, top + 2, 120, 16};
        result.information = (ThemeBox){124, top + 26, 120, bottom - top - 26};
    } else {
        height = bottom - top - 8;
        if (height > 84)
            height = 84;
        result.artwork = (ThemeBox){14, top + 4, 60, height};
        result.title = (ThemeBox){86, top + 2, 158, 16};
        result.information = (ThemeBox){86, top + 26, 158, bottom - top - 26};
    }
    return result;
}
#endif
