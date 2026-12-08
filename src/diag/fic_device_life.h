#ifndef FIC_DEVICE_LIFE_H
#define FIC_DEVICE_LIFE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <esp_system.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Persistent Birth & Life Record (NVS "fic_life", ~96 B) +
 * RGB-safe RTC_NOINIT_ATTR crash breadcrumb (zero live Flash writes).
 */
typedef struct {
    uint16_t schema_ver;
    char     device_id[13];         // Read-only ESP32-S3 factory eFuse MAC (12 uppercase hex)
    uint32_t first_boot_utc;        // Latched once on first valid UTC clock sync
    uint32_t boot_count;
    uint32_t abnormal_reset_count;
    uint32_t total_uptime_min;
    uint32_t fw_update_count;
    char     last_fw_ver[16];
    uint32_t cal_count;
    uint32_t last_cal_utc;
    uint32_t i2c_present_mask;      // Recorded hardware genealogy bitmask
    uint32_t total_faults;
    uint32_t total_shots;
    uint32_t total_recs;
} FicDeviceLife_t;

typedef struct {
    bool     has_prev_crash;
    uint8_t  reset_reason;
    uint8_t  prev_last_tile;
    uint32_t prev_uptime_s;
    uint32_t prev_min_dram;
    char     prev_phase[16];
    bool     fw_changed;
    char     prev_fw_ver[16];
} FicBootForensics_t;

const char *fic_reset_reason_str(esp_reset_reason_t r);

/**
 * Initialize life ledger BEFORE RGB/SPI Flash-sensitive display starts.
 * Reads factory MAC (read-only), rolls RTC_NOINIT uptime into NVS, detects
 * firmware changes and abnormal resets, saves boot state to NVS, and resets
 * the RTC_NOINIT session breadcrumb.
 */
void fic_device_life_init(const char *app_id, const char *fw_ver);

/**
 * Call once right after fic_log_ctrl_early_init() to emit LIFE / FLT boot records.
 */
void fic_device_life_emit_boot_records(void);

/**
 * When defer=true (e.g. while 2.8B RGB LCD scan is active), runtime counters
 * stay strictly in RAM / RTC_NOINIT_ATTR with zero NVS Flash writes until
 * explicit commit_nvs() or clean REBOOT.
 */
void fic_device_life_set_defer_nvs(bool defer);

void fic_device_life_tick_runtime(uint32_t uptime_s, uint32_t dram_free_bytes);
void fic_device_life_note_tile(uint8_t tile_idx);
void fic_device_life_note_phase(const char *tag);

void fic_device_life_note_utc_valid(uint32_t utc_epoch);
void fic_device_life_note_calibration(uint32_t utc_epoch, const char *cal_kind);
void fic_device_life_note_i2c_mask(uint32_t mask);
void fic_device_life_note_fault(void);
void fic_device_life_note_shot(void);
void fic_device_life_note_rec(void);

bool fic_device_life_commit_nvs(void);

const FicDeviceLife_t *fic_device_life_get(void);
const FicBootForensics_t *fic_device_life_get_forensics(void);
const char *fic_device_life_get_device_id(void);
size_t fic_device_life_format_json(char *out, size_t out_sz);

#ifdef __cplusplus
}
#endif

#endif // FIC_DEVICE_LIFE_H
