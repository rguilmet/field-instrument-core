#ifndef FIC_AXP2101_H
#define FIC_AXP2101_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../boards/fic_board_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool    online;
    float   battery_voltage_v;
    uint8_t battery_percent;
    bool    is_charging;
    bool    vbus_good;
    float   vbus_voltage_v;
} FicAxp2101Status_t;

static inline uint8_t fic_axp2101_encode_icc_ma(uint16_t ma, uint16_t *actual_ma_out)
{
    if (ma < 100U) {
        ma = 100U;
    } else if (ma > 1000U) {
        ma = 1000U;
    }

    uint8_t code = 0x04U;
    uint16_t actual = 100U;
    if (ma <= 200U) {
        code   = (uint8_t)(ma / 25U);
        actual = (uint16_t)(code * 25U);
    } else if (ma < 300U) {
        code   = 0x08U;
        actual = 200U;
    } else {
        uint16_t steps = (uint16_t)((ma - 200U) / 100U);
        code   = (uint8_t)(8U + steps);
        actual = (uint16_t)(200U + 100U * steps);
    }

    if (actual_ma_out != NULL) {
        *actual_ma_out = actual;
    }
    return code;
}

void fic_axp2101_set_log_callback(fic_log_cb_t cb);
void fic_axp2101_init(void);
void fic_axp2101_init_cfg(uint16_t charge_current_ma);
bool fic_axp2101_set_charge_current_ma(uint16_t ma, uint16_t *actual_ma_out);
void fic_axp2101_read(FicAxp2101Status_t *status);
void fic_axp2101_power_off(void);

#ifdef __cplusplus
}
#endif

#endif // FIC_AXP2101_H
