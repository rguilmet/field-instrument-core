#ifndef FIC_LOG_CTRL_H
#define FIC_LOG_CTRL_H

#include "fic_log_format.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#include <Stream.h>
void fic_log_ctrl_attach_stream(Stream *console_stream);
extern "C" {
#endif

typedef bool (*fic_log_sd_free_mb_cb_t)(uint64_t *free_mb_out);

typedef struct {
    const char             *app_id;           // "DPM", "RTK", "MFS", "FIC"
    const char             *fw_ver;           // e.g. "0.2.0"
    const char             *board_name;
    const char             *logs_dir;         // Default "/logs"
    size_t                  hist_ring_bytes;  // Non-draining PSRAM history ring (default 32768)
    size_t                  sd_ring_bytes;    // PSRAM SD-flush ring (default 32768)
    uint32_t                flush_interval_ms;// Default 500 ms
    bool                    capture_esp_log;
    FicLogLevel_t           serial_level;     // Default FIC_LVL_INFO
    uint16_t                serial_mask;      // Default FIC_CAT_MASK_ALL
    FicLogLevel_t           sd_level;         // Default FIC_LVL_INFO
    uint16_t                sd_mask;          // Default FIC_CAT_MASK_ALL
    fic_log_sd_free_mb_cb_t sd_free_mb_cb;    // Optional callback returning SD free MB
} FicLogCtrlCfg_t;

typedef struct {
    uint32_t seq;
    uint32_t dropped_dbg;
    uint32_t dropped_evt;
    uint32_t ring_hwm;
    uint32_t sd_flush_max_ms;
    uint32_t bytes_logged;
    uint32_t file_rotations;
    bool     sd_active;
    bool     sd_low_space_paused;
    FicLogLevel_t serial_level;
    uint16_t      serial_mask;
    FicLogLevel_t sd_level;
    uint16_t      sd_mask;
    uint32_t      ttl_remaining_s;
    int16_t       utc_off_min;
    bool          utc_off_valid;
    char          tz_label[16];
    char          ts_src[12];
    char          active_file[80];
} FicLogStats_t;

void fic_log_ctrl_early_init(const FicLogCtrlCfg_t *cfg);
void fic_log_ctrl_set_sd_space_cb(fic_log_sd_free_mb_cb_t cb);
void fic_log_ctrl_set_cat_name(FicLogCat_t cat, const char *name);

void fic_log_ctrl_set_tz(int16_t minutes_offset_to_utc, const char *tz_label);
void fic_log_ctrl_note_clock_sync(const char *ts_src);

/**
 * Activate SD session & lifecycle logging ONLY when primary registered FS is MicroSD (is_sd=true).
 * Drains buffered early-boot L1 records cleanly to SD. Never enables continuous logging on FFat.
 */
bool fic_log_ctrl_activate_sd(const char *logs_dir);
void fic_log_ctrl_deactivate_sd(void);
void fic_log_ctrl_flush(void);

int fic_log_ctrl_emit(FicLogRecType_t rec_type, FicLogLevel_t lvl, FicLogCat_t cat, const char *fmt, ...);
int fic_log_ctrl_emit_rl(uint32_t min_interval_ms,
                         uint32_t *state_last_ms,
                         uint16_t *state_suppressed,
                         FicLogRecType_t rec_type,
                         FicLogLevel_t lvl,
                         FicLogCat_t cat,
                         const char *fmt, ...);
int fic_log_ctrl_write_raw_line(const char *raw_line);
int fic_log_ctrl_vwrite_raw(const char *fmt, va_list args);

void fic_log_ctrl_set_filter(bool set_serial, FicLogLevel_t lvl, uint16_t mask, uint32_t ttl_s);
void fic_log_ctrl_tick(void);

size_t fic_log_ctrl_dump_history(size_t max_lines, char *out, size_t out_sz);
void fic_log_ctrl_get_stats(FicLogStats_t *out);
void fic_log_ctrl_format_cfg(char *out, size_t out_sz);
int16_t fic_log_ctrl_get_utc_offset_min(void);
bool fic_log_ctrl_is_utc_offset_valid(void);
const char *fic_log_ctrl_get_tz_label(void);
const char *fic_log_ctrl_get_app_id(void);
const char *fic_log_ctrl_get_fw_ver(void);

// Explicit Semantic Logging API (Intent-Driven Retention Tiers)
#define FIC_LOG_LIFE(cat, ...)      fic_log_ctrl_emit(FIC_REC_LIFE, FIC_LVL_INFO, (cat), __VA_ARGS__)
#define FIC_LOG_FLT(lvl, cat, ...)  fic_log_ctrl_emit(FIC_REC_FLT,  (lvl),        (cat), __VA_ARGS__)
#define FIC_LOG_EVT(cat, ...)       fic_log_ctrl_emit(FIC_REC_EVT,  FIC_LVL_INFO, (cat), __VA_ARGS__)
#define FIC_LOG_AGG(cat, ...)       fic_log_ctrl_emit(FIC_REC_AGG,  FIC_LVL_INFO, (cat), __VA_ARGS__)
#define FIC_LOG_CMD(...)            fic_log_ctrl_emit(FIC_REC_CMD,  FIC_LVL_INFO, FIC_CAT_CMD, __VA_ARGS__)
#define FIC_LOG_DBG(cat, ...)       fic_log_ctrl_emit(FIC_REC_DBG,  FIC_LVL_DBG,  (cat), __VA_ARGS__)

#define FIC_LOG_RL(min_ms, type, lvl, cat, ...)                                \
    do {                                                                       \
        static uint32_t s_fic_rl_last_ms = 0U;                                 \
        static uint16_t s_fic_rl_suppressed = 0U;                              \
        (void)fic_log_ctrl_emit_rl((min_ms), &s_fic_rl_last_ms,                \
                                   &s_fic_rl_suppressed, (type), (lvl),        \
                                   (cat), __VA_ARGS__);                        \
    } while (0)

#ifdef __cplusplus
}
#endif

#endif // FIC_LOG_CTRL_H
