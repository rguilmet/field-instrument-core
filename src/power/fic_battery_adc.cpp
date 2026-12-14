#include "fic_battery_adc.h"

#include <string.h>

#ifdef ARDUINO
#include <Arduino.h>
#endif

void fic_battery_adc_default_cfg(FicBatteryAdcCfg_t *cfg, int adc_pin, float divider_ratio)
{
    if (!cfg) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->adc_pin       = adc_pin;
    cfg->divider_ratio = (divider_ratio > 0.1f) ? divider_ratio : 3.0f;
    cfg->cal_factor    = 1.0f;
    cfg->ema_alpha     = 0.15f;
    cfg->usb_likely_v  = 4.22f;
    cfg->low_warn_v    = 3.55f;
    cfg->crit_warn_v   = 3.40f;
    cfg->hyst_v        = 0.05f;
    cfg->load_ma       = 140.0f;
    cfg->capacity_mah  = 3000U;
}

void fic_battery_adc_state_reset(FicBatteryAdcState_t *st)
{
    if (st) {
        memset(st, 0, sizeof(*st));
    }
}

uint8_t fic_battery_adc_voltage_to_pct(float voltage_v)
{
    static const float kV[11] = {
        3.27f, 3.61f, 3.69f, 3.73f, 3.77f, 3.80f, 3.84f, 3.87f, 3.95f, 4.02f, 4.18f
    };
    static const uint8_t kP[11] = {
        0U, 5U, 10U, 20U, 30U, 40U, 50U, 60U, 75U, 88U, 100U
    };
    if (voltage_v <= kV[0]) {
        return 0U;
    }
    if (voltage_v >= kV[10]) {
        return 100U;
    }
    for (int i = 0; i < 10; i++) {
        if (voltage_v <= kV[i + 1]) {
            const float frac = (voltage_v - kV[i]) / (kV[i + 1] - kV[i]);
            float pct = (float)kP[i] + frac * (float)(kP[i + 1] - kP[i]);
            if (pct < 0.0f) pct = 0.0f;
            if (pct > 100.0f) pct = 100.0f;
            return (uint8_t)(pct + 0.5f);
        }
    }
    return 100U;
}

int32_t fic_battery_adc_median9_mv(const int32_t samples_mv[9])
{
    if (!samples_mv) {
        return 0;
    }
    int32_t sorted[9];
    memcpy(sorted, samples_mv, sizeof(sorted));
    for (int i = 1; i < 9; i++) {
        const int32_t key = sorted[i];
        int j = i - 1;
        while (j >= 0 && sorted[j] > key) {
            sorted[j + 1] = sorted[j];
            j--;
        }
        sorted[j + 1] = key;
    }
    return sorted[4];
}

void fic_battery_adc_update_from_mv(FicBatteryAdcState_t *st,
                                    const FicBatteryAdcCfg_t *cfg,
                                    const int32_t samples_mv[9],
                                    FicBatteryAdcReading_t *out)
{
    if (!st || !cfg || !samples_mv || !out) {
        return;
    }
    memset(out, 0, sizeof(*out));

    float cal = cfg->cal_factor;
    if (cal < 0.70f || cal > 1.30f) {
        cal = 1.0f;
    }
    const float div   = (cfg->divider_ratio > 0.1f) ? cfg->divider_ratio : 3.0f;
    float alpha       = cfg->ema_alpha;
    if (alpha <= 0.0f || alpha > 1.0f) {
        alpha = 0.15f;
    }
    const float usb_v  = (cfg->usb_likely_v > 0.5f) ? cfg->usb_likely_v : 4.22f;
    const float low_v  = (cfg->low_warn_v > 0.5f)   ? cfg->low_warn_v   : 3.55f;
    const float crit_v = (cfg->crit_warn_v > 0.5f)  ? cfg->crit_warn_v  : 3.40f;
    const float hyst_v = (cfg->hyst_v >= 0.0f)      ? cfg->hyst_v       : 0.05f;

    const int32_t med_mv = fic_battery_adc_median9_mv(samples_mv);
    const float v_raw    = ((float)med_mv * div / 1000.0f) / cal;
    if (!st->initialized) {
        st->ema_v       = v_raw;
        st->initialized = true;
    } else {
        st->ema_v = st->ema_v * (1.0f - alpha) + v_raw * alpha;
    }

    const float v = st->ema_v;
    if (v <= 1.5f) {
        st->usb_likely = false;
        st->low_warn   = false;
        st->crit_warn  = false;
    } else {
        if (!st->usb_likely) {
            if (v >= usb_v) st->usb_likely = true;
        } else {
            if (v < (usb_v - hyst_v)) st->usb_likely = false;
        }

        if (st->usb_likely) {
            st->low_warn  = false;
            st->crit_warn = false;
        } else {
            if (!st->low_warn) {
                if (v <= low_v) st->low_warn = true;
            } else {
                if (v >= (low_v + hyst_v)) st->low_warn = false;
            }
            if (!st->crit_warn) {
                if (v <= crit_v) st->crit_warn = true;
            } else {
                if (v >= (crit_v + hyst_v)) st->crit_warn = false;
            }
        }
    }

    const uint8_t pct = fic_battery_adc_voltage_to_pct(v);
    const float cap_mah = (float)(cfg->capacity_mah ? cfg->capacity_mah : 3000U) * 0.90f;
    const float load_ma = (cfg->load_ma > 1.0f) ? cfg->load_ma : 140.0f;

    out->voltage_v  = v;
    out->raw_v      = v_raw;
    out->median_mv  = med_mv;
    out->pct        = pct;
    out->est_hours  = cap_mah * ((float)pct / 100.0f) / load_ma;
    out->usb_likely = st->usb_likely;
    out->low_warn   = st->low_warn;
    out->crit_warn  = st->crit_warn;
}

void fic_battery_adc_sample(FicBatteryAdcState_t *st,
                            const FicBatteryAdcCfg_t *cfg,
                            FicBatteryAdcReading_t *out)
{
    int32_t samples_mv[9] = {0};
#ifdef ARDUINO
    if (cfg && cfg->adc_pin >= 0) {
        for (int i = 0; i < 9; i++) {
            samples_mv[i] = (int32_t)analogReadMilliVolts(cfg->adc_pin);
        }
    }
#else
    (void)cfg;
#endif
    fic_battery_adc_update_from_mv(st, cfg, samples_mv, out);
}
