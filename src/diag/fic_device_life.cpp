#include "fic_device_life.h"
#include "fic_log_ctrl.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_attr.h>
#include <esp_efuse.h>
#include <esp_mac.h>
#include <stdio.h>
#include <string.h>

#define FIC_LIFE_SCHEMA_VER  1U
#define FIC_BC_MAGIC         0x46494342UL // "FICB"
#define FIC_NVS_NS           "fic_life"
#define FIC_NVS_KEY          "life_v1"

typedef struct {
    uint32_t magic;
    uint32_t boot_count;
    uint32_t session_uptime_s;
    uint32_t min_dram_free;
    uint8_t  last_tile;
    uint8_t  reserved[3];
    char     last_phase[16];
    uint32_t crc32;
} FicCrashBreadcrumb_t;

RTC_NOINIT_ATTR static FicCrashBreadcrumb_t s_bc;

static FicDeviceLife_t    s_life      = {};
static FicBootForensics_t s_forensics = {};
static char               s_app_id[12] = "FIC";
static char               s_fw_ver[16] = "0.0.0";
static bool               s_inited     = false;
static bool               s_defer_nvs  = false;
static bool               s_dirty      = false;
static uint32_t           s_last_rolled_uptime_s = 0U;

static uint32_t calc_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0U; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1UL) ? ((crc >> 1) ^ 0xEDB88320UL) : (crc >> 1);
        }
    }
    return crc ^ 0xFFFFFFFFUL;
}

static void bc_update_crc(void)
{
    s_bc.magic = FIC_BC_MAGIC;
    s_bc.crc32 = calc_crc32((const uint8_t *)&s_bc, sizeof(s_bc) - sizeof(s_bc.crc32));
}

static bool bc_is_valid(void)
{
    if (s_bc.magic != FIC_BC_MAGIC) {
        return false;
    }
    uint32_t expected = calc_crc32((const uint8_t *)&s_bc, sizeof(s_bc) - sizeof(s_bc.crc32));
    return (s_bc.crc32 == expected);
}

static bool is_abnormal_reset(esp_reset_reason_t r)
{
    return (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT ||
            r == ESP_RST_TASK_WDT || r == ESP_RST_WDT ||
            r == ESP_RST_BROWNOUT);
}

static void read_factory_device_id(char *out, size_t out_sz)
{
    uint8_t mac[6] = {0};
    // Strictly read-only read of Espressif factory-programmed eFuse base MAC
    if (esp_efuse_mac_get_default(mac) != ESP_OK) {
        memset(mac, 0, sizeof(mac));
    }
    snprintf(out, out_sz, "%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

static bool save_nvs_now(void)
{
    Preferences prefs;
    if (!prefs.begin(FIC_NVS_NS, false)) {
        return false;
    }
    size_t written = prefs.putBytes(FIC_NVS_KEY, &s_life, sizeof(s_life));
    prefs.end();
    if (written == sizeof(s_life)) {
        s_dirty = false;
        return true;
    }
    return false;
}

extern "C" const char *fic_reset_reason_str(esp_reset_reason_t r)
{
    switch (r) {
        case ESP_RST_POWERON:   return "POWERON";
        case ESP_RST_SW:        return "SW";
        case ESP_RST_PANIC:     return "PANIC";
        case ESP_RST_INT_WDT:   return "INT_WDT";
        case ESP_RST_TASK_WDT:  return "TASK_WDT";
        case ESP_RST_WDT:       return "RTC_WDT";
        case ESP_RST_BROWNOUT:  return "BROWNOUT";
        case ESP_RST_SDIO:      return "SDIO";
        case ESP_RST_USB:       return "USB";
        case ESP_RST_JTAG:      return "JTAG";
        default:                return "OTHER";
    }
}

extern "C" void fic_device_life_init(const char *app_id, const char *fw_ver)
{
    if (app_id && app_id[0] != '\0') {
        snprintf(s_app_id, sizeof(s_app_id), "%s", app_id);
    }
    if (fw_ver && fw_ver[0] != '\0') {
        snprintf(s_fw_ver, sizeof(s_fw_ver), "%s", fw_ver);
    }

    memset(&s_life, 0, sizeof(s_life));
    memset(&s_forensics, 0, sizeof(s_forensics));

    Preferences prefs;
    if (prefs.begin(FIC_NVS_NS, true)) {
        size_t sz = prefs.getBytesLength(FIC_NVS_KEY);
        if (sz == sizeof(s_life)) {
            prefs.getBytes(FIC_NVS_KEY, &s_life, sizeof(s_life));
        }
        prefs.end();
    }

    if (s_life.schema_ver != FIC_LIFE_SCHEMA_VER) {
        memset(&s_life, 0, sizeof(s_life));
        s_life.schema_ver = FIC_LIFE_SCHEMA_VER;
    }

    read_factory_device_id(s_life.device_id, sizeof(s_life.device_id));

    const bool bc_ok = bc_is_valid();
    if (bc_ok && s_bc.session_uptime_s > 0U && s_bc.session_uptime_s < (30UL * 86400UL)) {
        s_life.total_uptime_min += (s_bc.session_uptime_s + 30U) / 60U;
    }

    esp_reset_reason_t rst = esp_reset_reason();
    s_forensics.reset_reason = (uint8_t)rst;
    if (is_abnormal_reset(rst)) {
        s_life.abnormal_reset_count++;
        s_forensics.has_prev_crash = true;
        if (bc_ok) {
            s_forensics.prev_last_tile = s_bc.last_tile;
            s_forensics.prev_uptime_s  = s_bc.session_uptime_s;
            s_forensics.prev_min_dram  = s_bc.min_dram_free;
            snprintf(s_forensics.prev_phase, sizeof(s_forensics.prev_phase), "%s", s_bc.last_phase);
        } else {
            snprintf(s_forensics.prev_phase, sizeof(s_forensics.prev_phase), "NO_BC");
        }
    }

    if (s_life.last_fw_ver[0] != '\0' && strcmp(s_life.last_fw_ver, s_fw_ver) != 0) {
        s_forensics.fw_changed = true;
        snprintf(s_forensics.prev_fw_ver, sizeof(s_forensics.prev_fw_ver), "%s", s_life.last_fw_ver);
        s_life.fw_update_count++;
    } else if (s_life.last_fw_ver[0] == '\0') {
        s_forensics.fw_changed = true;
        snprintf(s_forensics.prev_fw_ver, sizeof(s_forensics.prev_fw_ver), "NONE");
    }
    snprintf(s_life.last_fw_ver, sizeof(s_life.last_fw_ver), "%s", s_fw_ver);

    s_life.boot_count++;
    s_last_rolled_uptime_s = 0U;
    s_inited = true;
    (void)save_nvs_now();

    // Reset breadcrumb cleanly in RTC_NOINIT_ATTR for the new boot session
    memset(&s_bc, 0, sizeof(s_bc));
    s_bc.boot_count    = s_life.boot_count;
    s_bc.min_dram_free = 0xFFFFFFFFUL;
    snprintf(s_bc.last_phase, sizeof(s_bc.last_phase), "BOOT");
    bc_update_crc();
}

extern "C" void fic_device_life_emit_boot_records(void)
{
    if (!s_inited) {
        return;
    }
    FIC_LOG_LIFE(FIC_CAT_SYS,
                 "ev=BOOT;dev=%s;boot_n=%lu;abn_n=%lu;up_min=%lu;reset=%s",
                 s_life.device_id,
                 (unsigned long)s_life.boot_count,
                 (unsigned long)s_life.abnormal_reset_count,
                 (unsigned long)s_life.total_uptime_min,
                 fic_reset_reason_str((esp_reset_reason_t)s_forensics.reset_reason));

    if (s_forensics.fw_changed) {
        FIC_LOG_LIFE(FIC_CAT_SYS,
                     "ev=FW_UPG;dev=%s;prev_fw=%s;new_fw=%s;fw_upg_n=%lu",
                     s_life.device_id,
                     s_forensics.prev_fw_ver,
                     s_fw_ver,
                     (unsigned long)s_life.fw_update_count);
    }

    if (s_forensics.has_prev_crash) {
        FIC_LOG_FLT(FIC_LVL_ERR, FIC_CAT_SYS,
                    "reason=%s;last_tile=%u;last_phase=%s;prev_up_s=%lu;min_dram=%lu;abn_n=%lu",
                    fic_reset_reason_str((esp_reset_reason_t)s_forensics.reset_reason),
                    (unsigned)s_forensics.prev_last_tile,
                    s_forensics.prev_phase[0] ? s_forensics.prev_phase : "UNK",
                    (unsigned long)s_forensics.prev_uptime_s,
                    (unsigned long)s_forensics.prev_min_dram,
                    (unsigned long)s_life.abnormal_reset_count);
    }
}

extern "C" void fic_device_life_set_defer_nvs(bool defer)
{
    s_defer_nvs = defer;
}

extern "C" void fic_device_life_tick_runtime(uint32_t uptime_s, uint32_t dram_free_bytes)
{
    if (!s_inited) {
        return;
    }
    if (uptime_s > s_last_rolled_uptime_s) {
        s_bc.session_uptime_s = uptime_s;
    }
    if (dram_free_bytes > 0U && dram_free_bytes < s_bc.min_dram_free) {
        s_bc.min_dram_free = dram_free_bytes;
    }
    bc_update_crc();
}

extern "C" void fic_device_life_note_tile(uint8_t tile_idx)
{
    if (!s_inited) {
        return;
    }
    s_bc.last_tile = tile_idx;
    bc_update_crc();
}

extern "C" void fic_device_life_note_phase(const char *tag)
{
    if (!s_inited || !tag) {
        return;
    }
    snprintf(s_bc.last_phase, sizeof(s_bc.last_phase), "%s", tag);
    bc_update_crc();
}

extern "C" void fic_device_life_note_utc_valid(uint32_t utc_epoch)
{
    if (!s_inited || utc_epoch < 1735689600UL) {
        return;
    }
    if (s_life.first_boot_utc == 0U) {
        s_life.first_boot_utc = utc_epoch;
        s_dirty = true;
        FIC_LOG_LIFE(FIC_CAT_SYS, "ev=BIRTH;dev=%s;utc=%lu",
                     s_life.device_id, (unsigned long)utc_epoch);
        if (!s_defer_nvs) {
            (void)fic_device_life_commit_nvs();
        }
    }
}

extern "C" void fic_device_life_note_calibration(uint32_t utc_epoch, const char *cal_kind)
{
    if (!s_inited) {
        return;
    }
    s_life.cal_count++;
    if (utc_epoch >= 1735689600UL) {
        s_life.last_cal_utc = utc_epoch;
    }
    s_dirty = true;
    FIC_LOG_LIFE(FIC_CAT_SENS, "ev=CAL;kind=%s;cal_n=%lu;utc=%lu",
                 cal_kind ? cal_kind : "CAL",
                 (unsigned long)s_life.cal_count,
                 (unsigned long)s_life.last_cal_utc);
    if (!s_defer_nvs) {
        (void)fic_device_life_commit_nvs();
    }
}

extern "C" void fic_device_life_note_i2c_mask(uint32_t mask)
{
    if (!s_inited) {
        return;
    }
    if (mask != s_life.i2c_present_mask) {
        uint32_t old_mask = s_life.i2c_present_mask;
        s_life.i2c_present_mask = mask;
        s_dirty = true;
        FIC_LOG_LIFE(FIC_CAT_I2C, "ev=HW_CHG;i2c_old=0x%lX;i2c_new=0x%lX",
                     (unsigned long)old_mask, (unsigned long)mask);
        if (!s_defer_nvs) {
            (void)fic_device_life_commit_nvs();
        }
    }
}

extern "C" void fic_device_life_note_fault(void)
{
    if (!s_inited) {
        return;
    }
    s_life.total_faults++;
    s_dirty = true;
}

extern "C" void fic_device_life_note_shot(void)
{
    if (!s_inited) {
        return;
    }
    s_life.total_shots++;
    s_dirty = true;
}

extern "C" void fic_device_life_note_rec(void)
{
    if (!s_inited) {
        return;
    }
    s_life.total_recs++;
    s_dirty = true;
}

extern "C" bool fic_device_life_commit_nvs(void)
{
    if (!s_inited) {
        return false;
    }
    if (s_bc.session_uptime_s > s_last_rolled_uptime_s) {
        uint32_t delta_s = s_bc.session_uptime_s - s_last_rolled_uptime_s;
        if (delta_s >= 60U) {
            uint32_t add_min = delta_s / 60U;
            s_life.total_uptime_min += add_min;
            s_last_rolled_uptime_s += add_min * 60U;
            s_dirty = true;
        }
    }
    if (!s_dirty) {
        return true;
    }
    return save_nvs_now();
}

extern "C" const FicDeviceLife_t *fic_device_life_get(void)
{
    return &s_life;
}

extern "C" const FicBootForensics_t *fic_device_life_get_forensics(void)
{
    return &s_forensics;
}

extern "C" const char *fic_device_life_get_device_id(void)
{
    return s_life.device_id[0] ? s_life.device_id : "000000000000";
}

extern "C" size_t fic_device_life_format_json(char *out, size_t out_sz)
{
    if (!out || out_sz == 0U) {
        return 0U;
    }
    int n = snprintf(
        out, out_sz,
        "{\"app\":\"%s\",\"fw\":\"%s\",\"dev\":\"%s\",\"first_boot_utc\":%lu,"
        "\"boot_n\":%lu,\"abn_n\":%lu,\"up_min\":%lu,\"fw_upg_n\":%lu,"
        "\"cal_n\":%lu,\"last_cal_utc\":%lu,\"i2c_mask\":\"0x%lX\","
        "\"faults\":%lu,\"shots\":%lu,\"recs\":%lu,\"dirty\":%s}",
        s_app_id,
        s_fw_ver,
        fic_device_life_get_device_id(),
        (unsigned long)s_life.first_boot_utc,
        (unsigned long)s_life.boot_count,
        (unsigned long)s_life.abnormal_reset_count,
        (unsigned long)s_life.total_uptime_min,
        (unsigned long)s_life.fw_update_count,
        (unsigned long)s_life.cal_count,
        (unsigned long)s_life.last_cal_utc,
        (unsigned long)s_life.i2c_present_mask,
        (unsigned long)s_life.total_faults,
        (unsigned long)s_life.total_shots,
        (unsigned long)s_life.total_recs,
        s_dirty ? "true" : "false");
    return (n > 0) ? (((size_t)n < out_sz) ? (size_t)n : (out_sz - 1U)) : 0U;
}
