#ifndef FIC_UI_WIDGETS_H
#define FIC_UI_WIDGETS_H

#if defined(__has_include)
#if __has_include(<lvgl.h>)
#include <lvgl.h>
#define FIC_HAS_LVGL_WIDGETS 1
#endif
#endif

#ifdef FIC_HAS_LVGL_WIDGETS
#ifdef __cplusplus
extern "C" {
#endif

/**
 * Attach purely visual, non-clickable left (<) and right (>) scroll-affordance
 * chevrons along the horizontal edges of a scrollable LV_DIR_HOR container.
 * Highlights the directional chevron whenever off-screen items exist in that
 * direction and dims when scrolled to the edge.
 */
void fic_ui_attach_scroll_indicators(lv_obj_t *scroll_row, lv_color_t active_col, lv_color_t dim_col);

#ifdef __cplusplus
}
#endif
#endif // FIC_HAS_LVGL_WIDGETS

#endif // FIC_UI_WIDGETS_H
