#ifndef FIC_BATTERY_ADC_H
#define FIC_BATTERY_ADC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int      adc_pin;
    float    divider_ratio;
    float    cal_factor;
    float    ema_alpha;
    float    usb_likely_v;
    float    low_warn_v;
    float    crit_warn_v;
    float    hyst_v;
    float    load_ma;
    uint16_t capacity_mah;
} FicBatteryAdcCfg_t;

typedef struct {
    float ema_v;
    bool  initialized;
    bool  usb_likely;
    bool  low_warn;
    bool  crit_warn;
} FicBatteryAdcState_t;

typedef struct {
    float   voltage_v;
    float   raw_v;
    int32_t median_mv;
    uint8_t pct;
    float   est_hours;
    bool    usb_likely;
    bool    low_warn;
    bool    crit_warn;
} FicBatteryAdcReading_t;

void fic_battery_adc_default_cfg(FicBatteryAdcCfg_t *cfg, int adc_pin, float divider_ratio);
void fic_battery_adc_state_reset(FicBatteryAdcState_t *st);
uint8_t fic_battery_adc_voltage_to_pct(float voltage_v);
int32_t fic_battery_adc_median9_mv(const int32_t samples_mv[9]);
void fic_battery_adc_update_from_mv(FicBatteryAdcState_t *st,
                                    const FicBatteryAdcCfg_t *cfg,
                                    const int32_t samples_mv[9],
                                    FicBatteryAdcReading_t *out);
void fic_battery_adc_sample(FicBatteryAdcState_t *st,
                            const FicBatteryAdcCfg_t *cfg,
                            FicBatteryAdcReading_t *out);

#ifdef __cplusplus
}
#endif

#endif // FIC_BATTERY_ADC_H
