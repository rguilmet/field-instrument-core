#include "fic_ui_sim.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
static portMUX_TYPE s_sim_spin = portMUX_INITIALIZER_UNLOCKED;
#define SIM_LOCK()   portENTER_CRITICAL(&s_sim_spin)
#define SIM_UNLOCK() portEXIT_CRITICAL(&s_sim_spin)
#else
#define SIM_LOCK()   do {} while (0)
#define SIM_UNLOCK() do {} while (0)
#endif

typedef enum {
    SIM_STATE_IDLE = 0,
    SIM_STATE_PRESSED = 1,
    SIM_STATE_RELEASE_PENDING = 2
} SimTouchState_t;

typedef struct {
    SimTouchState_t state;
    int16_t         x1;
    int16_t         y1;
    int16_t         x2;
    int16_t         y2;
    uint32_t        start_ms;
    uint32_t        dur_ms;
} SimTouchCtx_t;

static const FicUiActionDef_t *s_actions       = NULL;
static size_t                  s_action_count  = 0U;
static SimTouchCtx_t           s_touch         = { SIM_STATE_IDLE, 0, 0, 0, 0, 0U, 0U };

static int ci_cmp(const char *a, const char *b)
{
    if (!a || !b) {
        return -1;
    }
    while (*a != '\0' && *b != '\0') {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) {
            return ca - cb;
        }
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

extern "C" void fic_ui_sim_register_actions(const FicUiActionDef_t *actions, size_t count)
{
    s_actions      = actions;
    s_action_count = actions ? count : 0U;
}

extern "C" bool fic_ui_sim_exec_action(const char *name, const char *arg, char *resp, size_t resp_sz)
{
    if (!name || name[0] == '\0') {
        if (resp && resp_sz > 0U) {
            snprintf(resp, resp_sz, "missing action name");
        }
        return false;
    }
    for (size_t i = 0U; i < s_action_count; i++) {
        if (s_actions[i].name && ci_cmp(s_actions[i].name, name) == 0) {
            if (s_actions[i].handler == NULL) {
                if (resp && resp_sz > 0U) {
                    snprintf(resp, resp_sz, "action %s has no handler", name);
                }
                return false;
            }
            return s_actions[i].handler(arg ? arg : "", resp, resp_sz);
        }
    }
    if (resp && resp_sz > 0U) {
        snprintf(resp, resp_sz, "unknown action '%s'", name);
    }
    return false;
}

extern "C" size_t fic_ui_sim_list_actions(char *out, size_t out_sz)
{
    if (!out || out_sz == 0U) {
        return 0U;
    }
    size_t w = 0U;
    w += (size_t)snprintf(out + w, out_sz - w, "{\"count\":%u,\"actions\":[", (unsigned)s_action_count);
    for (size_t i = 0U; i < s_action_count && (w + 1U) < out_sz; i++) {
        const char *nm = s_actions[i].name ? s_actions[i].name : "";
        const char *ds = s_actions[i].desc ? s_actions[i].desc : "";
        int n = snprintf(out + w, out_sz - w, "%s{\"name\":\"%s\",\"desc\":\"%s\"}",
                         (i > 0U) ? "," : "", nm, ds);
        if (n < 0 || (size_t)n >= (out_sz - w)) {
            w = out_sz - 1U;
            break;
        }
        w += (size_t)n;
    }
    if (w + 2U < out_sz) {
        out[w++] = ']';
        out[w++] = '}';
        out[w]   = '\0';
    } else {
        out[out_sz - 1U] = '\0';
    }
    return w;
}

extern "C" bool fic_ui_sim_inject_tap(int16_t x, int16_t y, uint32_t hold_ms, uint32_t now_ms)
{
    if (x < 0 || y < 0) {
        return false;
    }
    if (hold_ms < 20U) {
        hold_ms = 80U;
    }
    if (hold_ms > 5000U) {
        hold_ms = 5000U;
    }
    SIM_LOCK();
    s_touch.x1       = x;
    s_touch.y1       = y;
    s_touch.x2       = x;
    s_touch.y2       = y;
    s_touch.start_ms = now_ms;
    s_touch.dur_ms   = hold_ms;
    s_touch.state    = SIM_STATE_PRESSED;
    SIM_UNLOCK();
    return true;
}

extern "C" bool fic_ui_sim_inject_swipe(int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint32_t dur_ms, uint32_t now_ms)
{
    if (x1 < 0 || y1 < 0 || x2 < 0 || y2 < 0) {
        return false;
    }
    if (dur_ms < 40U) {
        dur_ms = 240U;
    }
    if (dur_ms > 5000U) {
        dur_ms = 5000U;
    }
    SIM_LOCK();
    s_touch.x1       = x1;
    s_touch.y1       = y1;
    s_touch.x2       = x2;
    s_touch.y2       = y2;
    s_touch.start_ms = now_ms;
    s_touch.dur_ms   = dur_ms;
    s_touch.state    = SIM_STATE_PRESSED;
    SIM_UNLOCK();
    return true;
}

extern "C" bool fic_ui_sim_poll_touch(uint32_t now_ms, int16_t *x_out, int16_t *y_out, bool *pressed_out)
{
    bool handled = false;
    int16_t x = 0;
    int16_t y = 0;
    bool pressed = false;

    SIM_LOCK();
    if (s_touch.state == SIM_STATE_PRESSED) {
        handled = true;
        uint32_t elapsed = now_ms - s_touch.start_ms;
        if (elapsed >= s_touch.dur_ms) {
            x = s_touch.x2;
            y = s_touch.y2;
            pressed = true;
            s_touch.state = SIM_STATE_RELEASE_PENDING;
        } else {
            const int32_t dx = (int32_t)s_touch.x2 - (int32_t)s_touch.x1;
            const int32_t dy = (int32_t)s_touch.y2 - (int32_t)s_touch.y1;
            x = (int16_t)((int32_t)s_touch.x1 + (dx * (int32_t)elapsed) / (int32_t)s_touch.dur_ms);
            y = (int16_t)((int32_t)s_touch.y1 + (dy * (int32_t)elapsed) / (int32_t)s_touch.dur_ms);
            pressed = true;
        }
    } else if (s_touch.state == SIM_STATE_RELEASE_PENDING) {
        handled = true;
        x = s_touch.x2;
        y = s_touch.y2;
        pressed = false;
        s_touch.state = SIM_STATE_IDLE;
    }
    SIM_UNLOCK();

    if (handled) {
        if (x_out)       *x_out       = x;
        if (y_out)       *y_out       = y;
        if (pressed_out) *pressed_out = pressed;
    }
    return handled;
}

extern "C" bool fic_ui_sim_is_touch_active(void)
{
    SIM_LOCK();
    bool active = (s_touch.state != SIM_STATE_IDLE);
    SIM_UNLOCK();
    return active;
}
