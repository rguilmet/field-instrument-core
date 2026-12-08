#include "fic_ui_widgets.h"

#ifdef FIC_HAS_LVGL_WIDGETS

typedef struct {
    lv_obj_t   *row;
    lv_obj_t   *lbl_left;
    lv_obj_t   *lbl_right;
    lv_color_t  active_col;
    lv_color_t  dim_col;
} FicScrollIndCtx_t;

static void update_scroll_indicators(const FicScrollIndCtx_t *ctx)
{
    if (!ctx || !ctx->row || !ctx->lbl_left || !ctx->lbl_right) {
        return;
    }
    const int32_t rem_l = lv_obj_get_scroll_left(ctx->row);
    const int32_t rem_r = lv_obj_get_scroll_right(ctx->row);
    const bool has_overflow = (rem_l > 2) || (rem_r > 2);

    if (!has_overflow) {
        lv_obj_set_hidden(ctx->lbl_left, true);
        lv_obj_set_hidden(ctx->lbl_right, true);
        return;
    }

    lv_obj_set_hidden(ctx->lbl_left, false);
    lv_obj_set_hidden(ctx->lbl_right, false);

    const bool can_l = (rem_l > 2);
    const bool can_r = (rem_r > 2);

    lv_obj_set_style_text_color(ctx->lbl_left, can_l ? ctx->active_col : ctx->dim_col, 0);
    lv_obj_set_style_text_opa(ctx->lbl_left, can_l ? LV_OPA_COVER : LV_OPA_40, 0);
    lv_obj_set_style_text_color(ctx->lbl_right, can_r ? ctx->active_col : ctx->dim_col, 0);
    lv_obj_set_style_text_opa(ctx->lbl_right, can_r ? LV_OPA_COVER : LV_OPA_40, 0);
}

static void scroll_ind_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    FicScrollIndCtx_t *ctx = (FicScrollIndCtx_t *)lv_event_get_user_data(e);
    if (!ctx) {
        return;
    }
    if (code == LV_EVENT_DELETE) {
        lv_free(ctx);
        return;
    }
    if (code == LV_EVENT_SIZE_CHANGED || code == LV_EVENT_LAYOUT_CHANGED) {
        lv_obj_align_to(ctx->lbl_left, ctx->row, LV_ALIGN_LEFT_MID, 1, 0);
        lv_obj_align_to(ctx->lbl_right, ctx->row, LV_ALIGN_RIGHT_MID, -1, 0);
    }
    if (code == LV_EVENT_SCROLL || code == LV_EVENT_SCROLL_END ||
        code == LV_EVENT_LAYOUT_CHANGED || code == LV_EVENT_SIZE_CHANGED) {
        update_scroll_indicators(ctx);
    }
}

static lv_obj_t *make_chevron_badge(lv_obj_t *parent, const char *sym, lv_color_t dim_col)
{
    lv_obj_t *badge = lv_label_create(parent);
    lv_label_set_text(badge, sym);
    lv_obj_set_style_text_font(badge, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(badge, dim_col, 0);
    lv_obj_set_style_bg_color(badge, lv_color_hex(0x0B0E14), 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_80, 0);
    lv_obj_set_style_radius(badge, 4, 0);
    lv_obj_set_style_pad_hor(badge, 3, 0);
    lv_obj_set_style_pad_ver(badge, 4, 0);
    lv_obj_set_floating(badge, true);
    lv_obj_set_clickable(badge, false);
    lv_obj_set_scrollable(badge, false);
    return badge;
}

extern "C" void fic_ui_attach_scroll_indicators(lv_obj_t *scroll_row, lv_color_t active_col, lv_color_t dim_col)
{
    if (!scroll_row) {
        return;
    }
    lv_obj_t *parent = lv_obj_get_parent(scroll_row);
    if (!parent) {
        return;
    }

    FicScrollIndCtx_t *ctx = (FicScrollIndCtx_t *)lv_malloc(sizeof(FicScrollIndCtx_t));
    if (!ctx) {
        return;
    }
    ctx->row        = scroll_row;
    ctx->active_col = active_col;
    ctx->dim_col    = dim_col;
    ctx->lbl_left   = make_chevron_badge(parent, LV_SYMBOL_LEFT, dim_col);
    ctx->lbl_right  = make_chevron_badge(parent, LV_SYMBOL_RIGHT, dim_col);

    lv_obj_update_layout(parent);
    lv_obj_align_to(ctx->lbl_left, scroll_row, LV_ALIGN_LEFT_MID, 1, 0);
    lv_obj_align_to(ctx->lbl_right, scroll_row, LV_ALIGN_RIGHT_MID, -1, 0);

    lv_obj_add_event_cb(scroll_row, scroll_ind_event_cb, LV_EVENT_SCROLL, ctx);
    lv_obj_add_event_cb(scroll_row, scroll_ind_event_cb, LV_EVENT_SCROLL_END, ctx);
    lv_obj_add_event_cb(scroll_row, scroll_ind_event_cb, LV_EVENT_LAYOUT_CHANGED, ctx);
    lv_obj_add_event_cb(scroll_row, scroll_ind_event_cb, LV_EVENT_SIZE_CHANGED, ctx);
    lv_obj_add_event_cb(scroll_row, scroll_ind_event_cb, LV_EVENT_DELETE, ctx);

    update_scroll_indicators(ctx);
}

#endif // FIC_HAS_LVGL_WIDGETS
