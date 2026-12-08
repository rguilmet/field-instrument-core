#ifndef FIC_UI_SIM_H
#define FIC_UI_SIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef bool (*fic_ui_action_handler_t)(const char *arg, char *resp, size_t resp_sz);

typedef struct {
    const char             *name;
    const char             *desc;
    fic_ui_action_handler_t handler;
} FicUiActionDef_t;

void fic_ui_sim_register_actions(const FicUiActionDef_t *actions, size_t count);
bool fic_ui_sim_exec_action(const char *name, const char *arg, char *resp, size_t resp_sz);
size_t fic_ui_sim_list_actions(char *out, size_t out_sz);

/**
 * Queue a synthetic single touch tap (press for hold_ms, then 1 release poll).
 */
bool fic_ui_sim_inject_tap(int16_t x, int16_t y, uint32_t hold_ms, uint32_t now_ms);

/**
 * Queue a synthetic touch swipe/drag linearly interpolated over dur_ms, then 1 release poll.
 */
bool fic_ui_sim_inject_swipe(int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint32_t dur_ms, uint32_t now_ms);

/**
 * Poll virtual touch state from the LVGL lv_indev read callback.
 * Returns true if a synthetic gesture (including its final RELEASED edge) owns the pointer.
 */
bool fic_ui_sim_poll_touch(uint32_t now_ms, int16_t *x_out, int16_t *y_out, bool *pressed_out);

bool fic_ui_sim_is_touch_active(void);

#ifdef __cplusplus
}
#endif

#endif // FIC_UI_SIM_H
