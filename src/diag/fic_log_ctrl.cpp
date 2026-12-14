#include "fic_log_internal.h"
#include "fic_device_life.h"
#include "../Field_Instrument_Core.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#define FIC_DEFAULT_TTL_S    300U
#define FIC_SER_RING_BYTES   4096U
#define FIC_SER_DRAIN_CHUNK  512U

#if defined(__GNUC__)
#define FIC_LOG_NOINLINE __attribute__((noinline))
#else
#define FIC_LOG_NOINLINE
#endif

typedef struct {
    char raw_buf[320];
    char clean_buf[340];
    char payload_buf[384];
    char line_buf[512];
} FicLogScratch_t;

FicLogShared_t g_fic_log_shared = {
    NULL, NULL, NULL,
    NULL, {}, NULL, {},
    500U, 0U, "/logs",
    0U, 0U, 0U, false, false, 0U, {0}, NULL, false
};

static Stream                   *s_console          = &::Serial;
static SemaphoreHandle_t         s_console_mux      = NULL;
static uint8_t                  *s_ser_mem          = NULL;
static FicByteRing_t             s_ser_ring         = {};
static char                     *s_tx_drain_buf     = NULL;
static uint8_t                  *s_hist_mem         = NULL;
static FicByteRing_t             s_hist_ring        = {};
static size_t                    s_hist_cap         = 32768U;
static size_t                    s_sd_cap           = 32768U;
static FicLogScratch_t          *s_scratch          = NULL;
static bool                      s_scratch_busy     = false;

static char                      s_app_id[12]       = "FIC";
static char                      s_fw_ver[16]       = "0.0.0";
static char                      s_board[24]        = "esp32s3";
static char                      s_ts_src[12]       = "BOOT";
static char                      s_tz_label[16]     = "UTC";
static char                      s_cat_names[6][12] = {""};

static bool                      s_utc_off_valid    = false;
static int16_t                   s_utc_off_min      = 0;
static FicLogLevel_t             s_serial_level     = FIC_LVL_INFO;
static uint16_t                  s_serial_mask      = FIC_CAT_MASK_ALL;
static FicLogLevel_t             s_sd_level         = FIC_LVL_INFO;
static uint16_t                  s_sd_mask          = FIC_CAT_MASK_ALL;
static uint32_t                  s_dbg_expiry_ms    = 0U;
static int64_t                   s_last_sync_epoch  = 0;

static uint32_t                  s_seq              = 0U;
static uint32_t                  s_dropped_dbg      = 0U;
static uint32_t                  s_dropped_evt      = 0U;
static uint32_t                  s_ring_hwm         = 0U;

static uint8_t *alloc_psram_or_heap(size_t bytes)
{
    uint8_t *p = (uint8_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = (uint8_t *)malloc(bytes);
    }
    return p;
}

static void ensure_rings(void)
{
    if (s_hist_mem == NULL) {
        s_hist_mem = alloc_psram_or_heap(s_hist_cap);
        if (s_hist_mem != NULL) {
            fic_ring_buf_init(&s_hist_ring, s_hist_mem, s_hist_cap);
        }
    }
    if (g_fic_log_shared.sd_mem == NULL) {
        g_fic_log_shared.sd_mem = alloc_psram_or_heap(s_sd_cap);
        if (g_fic_log_shared.sd_mem != NULL) {
            fic_ring_buf_init(&g_fic_log_shared.sd_ring, g_fic_log_shared.sd_mem, s_sd_cap);
        }
    }
    if (g_fic_log_shared.life_mem == NULL) {
        g_fic_log_shared.life_mem = alloc_psram_or_heap(4096U);
        if (g_fic_log_shared.life_mem != NULL) {
            fic_ring_buf_init(&g_fic_log_shared.life_ring, g_fic_log_shared.life_mem, 4096U);
        }
    }
    if (s_scratch == NULL) {
        s_scratch = (FicLogScratch_t *)alloc_psram_or_heap(sizeof(FicLogScratch_t));
    }
    if (s_ser_mem == NULL) {
        s_ser_mem = alloc_psram_or_heap(FIC_SER_RING_BYTES);
        if (s_ser_mem != NULL) {
            fic_ring_buf_init(&s_ser_ring, s_ser_mem, FIC_SER_RING_BYTES);
        }
    }
    if (s_tx_drain_buf == NULL) {
        s_tx_drain_buf = (char *)alloc_psram_or_heap(FIC_SER_DRAIN_CHUNK);
    }
}

static void format_utc_ts(char *out, size_t out_sz)
{
    struct timeval tv = {};
    gettimeofday(&tv, NULL);
    if (tv.tv_sec >= 1735689600L) {
        time_t sec = (time_t)tv.tv_sec;
        struct tm utc_tm = {};
        gmtime_r(&sec, &utc_tm);
        int ms = (int)(tv.tv_usec / 1000L);
        snprintf(out, out_sz, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",
                 utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
                 utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec, ms);
        return;
    }
    int64_t us = esp_timer_get_time();
    if (us < 0) {
        us = 0;
    }
    uint32_t ms_tot = (uint32_t)(us / 1000LL);
    snprintf(out, out_sz, "BOOT+%05lu.%03lus",
             (unsigned long)(ms_tot / 1000U), (unsigned long)(ms_tot % 1000U));
}

static const char *resolve_cat_name(FicLogCat_t cat)
{
    if (cat >= FIC_CAT_APP0 && cat <= FIC_CAT_APP5) {
        size_t idx = (size_t)(cat - FIC_CAT_APP0);
        if (s_cat_names[idx][0] != '\0') {
            return s_cat_names[idx];
        }
    }
    return NULL;
}

static void write_console(const char *line, size_t len)
{
    if (s_console != NULL && line != NULL && len > 0U) {
        s_console->write((const uint8_t *)line, len);
    }
}

static void drain_console_ring(void)
{
    if (s_console == NULL || s_console_mux == NULL || s_ser_mem == NULL || s_tx_drain_buf == NULL) {
        return;
    }
    if (xSemaphoreTake(s_console_mux, pdMS_TO_TICKS(10)) != pdTRUE) {
        return;
    }
    for (int iter = 0; iter < 16; iter++) {
        size_t n = 0U;
        if (g_fic_log_shared.log_mux &&
            xSemaphoreTakeRecursive(g_fic_log_shared.log_mux, pdMS_TO_TICKS(10)) == pdTRUE) {
            n = fic_ring_buf_pop(&s_ser_ring, (uint8_t *)s_tx_drain_buf, FIC_SER_DRAIN_CHUNK);
            xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
        }
        if (n == 0U) {
            break;
        }
        write_console(s_tx_drain_buf, n);
    }
    xSemaphoreGive(s_console_mux);
}

static void check_ttl_expiry_locked(uint32_t now_ms)
{
    if (s_dbg_expiry_ms != 0U && (int32_t)(now_ms - s_dbg_expiry_ms) >= 0) {
        s_dbg_expiry_ms = 0U;
        if (s_serial_level > FIC_LVL_INFO) {
            s_serial_level = FIC_LVL_INFO;
        }
        if (s_sd_level > FIC_LVL_INFO) {
            s_sd_level = FIC_LVL_INFO;
        }
    }
}

static bool is_priority_protected(FicLogRecType_t rec_type, FicLogLevel_t lvl)
{
    return (rec_type == FIC_REC_LIFE || rec_type == FIC_REC_FLT ||
            rec_type == FIC_REC_CMD || rec_type == FIC_REC_HDR ||
            lvl <= FIC_LVL_WARN);
}

static FIC_LOG_NOINLINE int fallback_console_str(const char *s)
{
    if (s_console != NULL && s != NULL) {
        s_console->println(s);
        return (int)strlen(s);
    }
    return 0;
}

static FIC_LOG_NOINLINE int fallback_console_vfmt(const char *fmt, va_list args)
{
    char buf[160];
    int n = vsnprintf(buf, sizeof(buf), fmt ? fmt : "", args);
    if (n > 0 && s_console != NULL) {
        s_console->print(buf);
    }
    return (n > 0) ? n : 0;
}

static bool is_bypass_to_console(void)
{
    if (!g_fic_log_shared.inited) {
        return true;
    }
    TaskHandle_t owner = g_fic_log_shared.io_owner_task;
    return (owner != NULL && owner == xTaskGetCurrentTaskHandle());
}

static bool prepare_emit_locked(FicLogRecType_t rec_type,
                                FicLogLevel_t lvl,
                                FicLogCat_t cat,
                                bool *want_serial_out,
                                bool *want_sd_out)
{
    ensure_rings();
    check_ttl_expiry_locked(millis());

    const uint16_t bit = FIC_CAT_MASK(cat);
    const bool prot = is_priority_protected(rec_type, lvl);
    const bool want_serial = prot || ((lvl <= s_serial_level) && ((s_serial_mask & bit) != 0U));
    const bool want_sd     = prot || ((lvl <= s_sd_level)     && ((s_sd_mask & bit) != 0U));
    if (want_serial_out) *want_serial_out = want_serial;
    if (want_sd_out)     *want_sd_out = want_sd;
    return (want_serial || want_sd);
}

static int emit_formatted_locked(FicLogRecType_t rec_type,
                                 FicLogLevel_t lvl,
                                 FicLogCat_t cat,
                                 const char *payload,
                                 bool want_serial,
                                 bool want_sd)
{
    if (s_scratch == NULL || (!want_serial && !want_sd)) {
        return 0;
    }

    const bool prot = is_priority_protected(rec_type, lvl);
    char ts_buf[36];
    format_utc_ts(ts_buf, sizeof(ts_buf));

    s_seq++;
    FicLogRecordMeta_t meta = {};
    meta.seq           = s_seq;
    meta.ts_utc        = ts_buf;
    meta.utc_off_valid = s_utc_off_valid;
    meta.utc_off_min   = s_utc_off_min;
    meta.app           = s_app_id;
    meta.fw            = s_fw_ver;
    meta.rec_type      = rec_type;
    meta.level         = lvl;
    meta.cat           = cat;
    meta.cat_override  = resolve_cat_name(cat);

    size_t line_len = fic_log_format_l1(s_scratch->line_buf, sizeof(s_scratch->line_buf), &meta, payload);
    if (line_len > 0U) {
        if (want_serial) {
            if (s_ser_mem != NULL) {
                (void)fic_ring_buf_push(&s_ser_ring, (const uint8_t *)s_scratch->line_buf, line_len, true);
            } else {
                write_console(s_scratch->line_buf, line_len);
            }
        }
        if (s_hist_mem != NULL) {
            (void)fic_ring_buf_push(&s_hist_ring, (const uint8_t *)s_scratch->line_buf, line_len, true);
        }
        if (want_sd && g_fic_log_shared.sd_mem != NULL) {
            const size_t avail  = fic_ring_buf_available(&g_fic_log_shared.sd_ring);
            const size_t free_b = fic_ring_buf_free(&g_fic_log_shared.sd_ring);
            const uint32_t pct  = (uint32_t)((avail * 100U) / g_fic_log_shared.sd_ring.cap);

            if (!prot && pct >= 75U) {
                s_dropped_dbg++;
            } else if (free_b < line_len) {
                if (prot) {
                    (void)fic_ring_buf_push(&g_fic_log_shared.sd_ring,
                                            (const uint8_t *)s_scratch->line_buf, line_len, true);
                } else {
                    s_dropped_evt++;
                }
            } else {
                (void)fic_ring_buf_push(&g_fic_log_shared.sd_ring,
                                        (const uint8_t *)s_scratch->line_buf, line_len, false);
            }

            const uint32_t after = (uint32_t)fic_ring_buf_available(&g_fic_log_shared.sd_ring);
            if (after > s_ring_hwm) {
                s_ring_hwm = after;
            }
        }
        if (g_fic_log_shared.life_mem != NULL &&
            (rec_type == FIC_REC_LIFE || (rec_type == FIC_REC_FLT && lvl == FIC_LVL_ERR))) {
            (void)fic_ring_buf_push(&g_fic_log_shared.life_ring,
                                    (const uint8_t *)s_scratch->line_buf, line_len, true);
        }
    }
    return (int)line_len;
}

static int emit_raw_from_buf_locked(const char *raw_line)
{
    bool want_serial = false;
    bool want_sd = false;
    if (!prepare_emit_locked(FIC_REC_RAW, FIC_LVL_INFO, FIC_CAT_SYS, &want_serial, &want_sd) ||
        s_scratch == NULL) {
        return 0;
    }
    size_t len = fic_log_sanitize_str(raw_line, s_scratch->clean_buf, sizeof(s_scratch->clean_buf), true);
    while (len > 0U && s_scratch->clean_buf[len - 1U] == ' ') {
        s_scratch->clean_buf[--len] = '\0';
    }
    if (len == 0U) {
        return 0;
    }
    snprintf(s_scratch->payload_buf, sizeof(s_scratch->payload_buf), "msg=%s", s_scratch->clean_buf);
    return emit_formatted_locked(FIC_REC_RAW, FIC_LVL_INFO, FIC_CAT_SYS,
                                 s_scratch->payload_buf, want_serial, want_sd);
}

static int esp_log_vprintf_hook(const char *fmt, va_list args)
{
    if (xPortInIsrContext()) {
        return 0;
    }
    return fic_log_ctrl_vwrite_raw(fmt, args);
}

void fic_log_ctrl_attach_stream(Stream *console_stream)
{
    s_console = console_stream;
}

extern "C" void fic_log_ctrl_early_init(const FicLogCtrlCfg_t *cfg)
{
    if (g_fic_log_shared.log_mux == NULL) {
        g_fic_log_shared.log_mux = xSemaphoreCreateRecursiveMutex();
    }
    if (g_fic_log_shared.file_mux == NULL) {
        g_fic_log_shared.file_mux = xSemaphoreCreateMutex();
    }
    if (s_console_mux == NULL) {
        s_console_mux = xSemaphoreCreateMutex();
    }
    if (cfg != NULL) {
        if (cfg->app_id && cfg->app_id[0]) {
            snprintf(s_app_id, sizeof(s_app_id), "%s", cfg->app_id);
        }
        if (cfg->fw_ver && cfg->fw_ver[0]) {
            snprintf(s_fw_ver, sizeof(s_fw_ver), "%s", cfg->fw_ver);
        }
        if (cfg->board_name && cfg->board_name[0]) {
            snprintf(s_board, sizeof(s_board), "%s", cfg->board_name);
        }
        if (cfg->logs_dir && cfg->logs_dir[0] == '/') {
            snprintf(g_fic_log_shared.logs_dir, sizeof(g_fic_log_shared.logs_dir), "%s", cfg->logs_dir);
        }
        if (cfg->hist_ring_bytes >= 2048U) {
            s_hist_cap = cfg->hist_ring_bytes;
        }
        if (cfg->sd_ring_bytes >= 2048U) {
            s_sd_cap = cfg->sd_ring_bytes;
        }
        if (cfg->flush_interval_ms > 0U) {
            g_fic_log_shared.flush_ms = cfg->flush_interval_ms;
        }
        s_serial_level = (cfg->serial_level != FIC_LVL_OFF) ? cfg->serial_level : FIC_LVL_INFO;
        s_serial_mask  = (cfg->serial_mask != 0U) ? cfg->serial_mask : FIC_CAT_MASK_ALL;
        s_sd_level     = (cfg->sd_level != FIC_LVL_OFF) ? cfg->sd_level : FIC_LVL_INFO;
        s_sd_mask      = (cfg->sd_mask != 0U) ? cfg->sd_mask : FIC_CAT_MASK_ALL;
        g_fic_log_shared.sd_free_cb = cfg->sd_free_mb_cb;
    }

    ensure_rings();
    g_fic_log_shared.inited = true;

    if (cfg == NULL || cfg->capture_esp_log) {
        esp_log_set_vprintf(esp_log_vprintf_hook);
    }

    struct timeval tv = {};
    gettimeofday(&tv, NULL);
    s_last_sync_epoch = (int64_t)tv.tv_sec;
}

extern "C" void fic_log_ctrl_set_sd_space_cb(fic_log_sd_free_mb_cb_t cb)
{
    g_fic_log_shared.sd_free_cb = cb;
}

extern "C" void fic_log_ctrl_set_cat_name(FicLogCat_t cat, const char *name)
{
    if (cat >= FIC_CAT_APP0 && cat <= FIC_CAT_APP5 && name != NULL) {
        size_t idx = (size_t)(cat - FIC_CAT_APP0);
        snprintf(s_cat_names[idx], sizeof(s_cat_names[idx]), "%s", name);
    }
}

extern "C" void fic_log_ctrl_set_tz(int16_t minutes_offset_to_utc, const char *tz_label)
{
    bool changed = (!s_utc_off_valid || s_utc_off_min != minutes_offset_to_utc);
    s_utc_off_min   = minutes_offset_to_utc;
    s_utc_off_valid = true;
    if (tz_label && tz_label[0] != '\0') {
        if (strcmp(s_tz_label, tz_label) != 0) {
            changed = true;
        }
        snprintf(s_tz_label, sizeof(s_tz_label), "%s", tz_label);
    }
    if (changed && strcmp(s_ts_src, "BOOT") != 0) {
        (void)fic_log_ctrl_emit(FIC_REC_HDR, FIC_LVL_INFO, FIC_CAT_SYS,
                                "phase=TZ_SET;utc_off=%d;tz=%s",
                                (int)s_utc_off_min, s_tz_label);
    }
}

extern "C" void fic_log_ctrl_note_clock_sync(const char *ts_src)
{
    const char *src = (ts_src && ts_src[0]) ? ts_src : "RTC";
    struct timeval tv = {};
    gettimeofday(&tv, NULL);
    const bool from_boot = (strcmp(s_ts_src, "BOOT") == 0);
    const int64_t step_s = (int64_t)tv.tv_sec - s_last_sync_epoch;
    snprintf(s_ts_src, sizeof(s_ts_src), "%s", src);
    s_last_sync_epoch = (int64_t)tv.tv_sec;

    if (from_boot) {
        const char *dev = fic_device_life_get_device_id();
        const char *rst = fic_reset_reason_str(esp_reset_reason());
        (void)fic_log_ctrl_emit(FIC_REC_HDR, FIC_LVL_INFO, FIC_CAT_SYS,
                                "phase=BOOT_SYNC;ts_src=%s;up_ms=%lu;fic=%s;tz=%s;board=%s;dev=%s;reset=%s",
                                s_ts_src, (unsigned long)millis(),
                                FIC_CORE_VERSION_STR, s_tz_label, s_board, dev, rst);
    } else if (step_s > 2 || step_s < -2) {
        (void)fic_log_ctrl_emit(FIC_REC_HDR, FIC_LVL_INFO, FIC_CAT_SYS,
                                "phase=CLK_STEP;ts_src=%s;up_ms=%lu;step_s=%ld;tz=%s",
                                s_ts_src, (unsigned long)millis(), (long)step_s, s_tz_label);
    }
}

extern "C" int fic_log_ctrl_emit(FicLogRecType_t rec_type, FicLogLevel_t lvl, FicLogCat_t cat, const char *fmt, ...)
{
    if (is_bypass_to_console()) {
        va_list args;
        va_start(args, fmt);
        int n = fallback_console_vfmt(fmt, args);
        va_end(args);
        return n;
    }
    if (rec_type == FIC_REC_FLT && lvl == FIC_LVL_ERR) {
        fic_device_life_note_fault();
    }
    if (g_fic_log_shared.log_mux == NULL ||
        xSemaphoreTakeRecursive(g_fic_log_shared.log_mux, pdMS_TO_TICKS(50)) != pdTRUE) {
        return 0;
    }
    ensure_rings();
    if (s_scratch == NULL || s_scratch_busy) {
        xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
        return 0;
    }
    s_scratch_busy = true;
    int out_len = 0;
    bool want_serial = false;
    bool want_sd = false;
    if (prepare_emit_locked(rec_type, lvl, cat, &want_serial, &want_sd)) {
        va_list args;
        va_start(args, fmt);
        int n = vsnprintf(s_scratch->payload_buf, sizeof(s_scratch->payload_buf), fmt ? fmt : "", args);
        va_end(args);
        if (n >= 0) {
            out_len = emit_formatted_locked(rec_type, lvl, cat,
                                            s_scratch->payload_buf, want_serial, want_sd);
        }
    }
    s_scratch_busy = false;
    xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
    drain_console_ring();
    return out_len;
}

extern "C" int fic_log_ctrl_emit_rl(uint32_t min_interval_ms,
                                    uint32_t *state_last_ms,
                                    uint16_t *state_suppressed,
                                    FicLogRecType_t rec_type,
                                    FicLogLevel_t lvl,
                                    FicLogCat_t cat,
                                    const char *fmt, ...)
{
    const uint32_t now = millis();
    if (state_last_ms != NULL && state_suppressed != NULL) {
        if (*state_last_ms != 0U && (now - *state_last_ms) < min_interval_ms) {
            if (*state_suppressed < 65535U) {
                (*state_suppressed)++;
            }
            return 0;
        }
        *state_last_ms = now;
    }

    if (is_bypass_to_console()) {
        va_list args;
        va_start(args, fmt);
        int n = fallback_console_vfmt(fmt, args);
        va_end(args);
        return n;
    }
    if (rec_type == FIC_REC_FLT && lvl == FIC_LVL_ERR) {
        fic_device_life_note_fault();
    }
    if (g_fic_log_shared.log_mux == NULL ||
        xSemaphoreTakeRecursive(g_fic_log_shared.log_mux, pdMS_TO_TICKS(50)) != pdTRUE) {
        return 0;
    }
    ensure_rings();
    if (s_scratch == NULL || s_scratch_busy) {
        xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
        return 0;
    }
    s_scratch_busy = true;
    int out_len = 0;
    bool want_serial = false;
    bool want_sd = false;
    if (prepare_emit_locked(rec_type, lvl, cat, &want_serial, &want_sd)) {
        va_list args;
        va_start(args, fmt);
        int n = vsnprintf(s_scratch->payload_buf, sizeof(s_scratch->payload_buf), fmt ? fmt : "", args);
        va_end(args);
        if (n >= 0) {
            if (state_suppressed != NULL && *state_suppressed > 0U) {
                size_t cur = strlen(s_scratch->payload_buf);
                if (cur + 24U < sizeof(s_scratch->payload_buf)) {
                    snprintf(s_scratch->payload_buf + cur,
                             sizeof(s_scratch->payload_buf) - cur,
                             ";suppressed=%u", (unsigned)*state_suppressed);
                }
                *state_suppressed = 0U;
            }
            out_len = emit_formatted_locked(rec_type, lvl, cat,
                                            s_scratch->payload_buf, want_serial, want_sd);
        }
    }
    s_scratch_busy = false;
    xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
    drain_console_ring();
    return out_len;
}

extern "C" int fic_log_ctrl_write_raw_line(const char *raw_line)
{
    if (!raw_line) {
        return 0;
    }
    if (is_bypass_to_console()) {
        return fallback_console_str(raw_line);
    }
    if (g_fic_log_shared.log_mux == NULL ||
        xSemaphoreTakeRecursive(g_fic_log_shared.log_mux, pdMS_TO_TICKS(50)) != pdTRUE) {
        return 0;
    }
    ensure_rings();
    if (s_scratch == NULL || s_scratch_busy) {
        xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
        return 0;
    }
    s_scratch_busy = true;
    int out_len = emit_raw_from_buf_locked(raw_line);
    s_scratch_busy = false;
    xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
    drain_console_ring();
    return out_len;
}

extern "C" int fic_log_ctrl_vwrite_raw(const char *fmt, va_list args)
{
    if (is_bypass_to_console()) {
        return fallback_console_vfmt(fmt, args);
    }
    if (g_fic_log_shared.log_mux == NULL ||
        xSemaphoreTakeRecursive(g_fic_log_shared.log_mux, pdMS_TO_TICKS(50)) != pdTRUE) {
        return 0;
    }
    ensure_rings();
    if (s_scratch == NULL || s_scratch_busy) {
        xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
        return 0;
    }
    s_scratch_busy = true;
    int n = vsnprintf(s_scratch->raw_buf, sizeof(s_scratch->raw_buf), fmt ? fmt : "", args);
    if (n > 0) {
        (void)emit_raw_from_buf_locked(s_scratch->raw_buf);
    }
    s_scratch_busy = false;
    xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
    drain_console_ring();
    return (n > 0) ? n : 0;
}

extern "C" void fic_log_ctrl_set_filter(bool set_serial, FicLogLevel_t lvl, uint16_t mask, uint32_t ttl_s)
{
    if (g_fic_log_shared.log_mux &&
        xSemaphoreTakeRecursive(g_fic_log_shared.log_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (set_serial) {
            s_serial_level = lvl;
            s_serial_mask  = mask;
        } else {
            s_sd_level = lvl;
            s_sd_mask  = mask;
        }
        if (s_serial_level > FIC_LVL_INFO || s_sd_level > FIC_LVL_INFO) {
            uint32_t eff_ttl = (ttl_s > 0U) ? ttl_s : FIC_DEFAULT_TTL_S;
            s_dbg_expiry_ms = millis() + eff_ttl * 1000U;
            if (s_dbg_expiry_ms == 0U) {
                s_dbg_expiry_ms = 1U;
            }
        } else {
            s_dbg_expiry_ms = 0U;
        }
        xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
    }
}

extern "C" void fic_log_ctrl_tick(void)
{
    if (!g_fic_log_shared.inited || g_fic_log_shared.log_mux == NULL) {
        return;
    }
    if (xSemaphoreTakeRecursive(g_fic_log_shared.log_mux, pdMS_TO_TICKS(5)) == pdTRUE) {
        check_ttl_expiry_locked(millis());
        xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
    }
    drain_console_ring();
}

extern "C" size_t fic_log_ctrl_dump_history(size_t max_lines, char *out, size_t out_sz)
{
    if (!out || out_sz == 0U) {
        return 0U;
    }
    out[0] = '\0';
    if (!g_fic_log_shared.inited || s_hist_mem == NULL || g_fic_log_shared.log_mux == NULL) {
        return 0U;
    }
    if (max_lines == 0U) {
        max_lines = 50U;
    }

    size_t out_len = 0U;
    if (xSemaphoreTakeRecursive(g_fic_log_shared.log_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        const size_t avail = fic_ring_buf_available(&s_hist_ring);
        if (avail > 0U) {
            const size_t cap = s_hist_ring.cap;
            const size_t t = s_hist_ring.tail;
            size_t lines_found = 0U;
            size_t back = 1U;
            while (back < avail && (avail - back) > 0U) {
                size_t idx = (t + avail - 1U - back) % cap;
                if (s_hist_ring.buf[idx] == (uint8_t)'\n') {
                    lines_found++;
                    if (lines_found >= max_lines) {
                        back--;
                        break;
                    }
                }
                back++;
            }
            size_t start_off = (avail > back) ? (avail - 1U - back) : 0U;
            if (start_off > 0U && s_hist_ring.buf[(t + start_off - 1U) % cap] != (uint8_t)'\n') {
                while (start_off < avail && s_hist_ring.buf[(t + start_off) % cap] != (uint8_t)'\n') {
                    start_off++;
                }
                if (start_off < avail) {
                    start_off++;
                }
            }
            if ((avail - start_off) >= out_sz) {
                start_off = avail - (out_sz - 1U);
                while (start_off < avail && s_hist_ring.buf[(t + start_off) % cap] != (uint8_t)'\n') {
                    start_off++;
                }
                if (start_off < avail) {
                    start_off++;
                }
            }
            for (size_t i = start_off; i < avail && (out_len + 1U) < out_sz; i++) {
                out[out_len++] = (char)s_hist_ring.buf[(t + i) % cap];
            }
            out[out_len] = '\0';
        }
        xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
    }
    return out_len;
}

extern "C" void fic_log_ctrl_get_stats(FicLogStats_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->seq                 = s_seq;
    out->dropped_dbg         = s_dropped_dbg;
    out->dropped_evt         = s_dropped_evt;
    out->ring_hwm            = s_ring_hwm;
    out->sd_flush_max_ms     = g_fic_log_shared.sd_flush_max_ms;
    out->bytes_logged        = g_fic_log_shared.bytes_logged;
    out->file_rotations      = g_fic_log_shared.file_rotations;
    out->sd_active           = g_fic_log_shared.sd_active;
    out->sd_low_space_paused = g_fic_log_shared.sd_paused_space;
    out->serial_level        = s_serial_level;
    out->serial_mask         = s_serial_mask;
    out->sd_level            = s_sd_level;
    out->sd_mask             = s_sd_mask;
    out->utc_off_min         = s_utc_off_min;
    out->utc_off_valid       = s_utc_off_valid;
    snprintf(out->tz_label, sizeof(out->tz_label), "%s", s_tz_label);
    snprintf(out->ts_src, sizeof(out->ts_src), "%s", s_ts_src);
    snprintf(out->active_file, sizeof(out->active_file), "%s", g_fic_log_shared.active_file);
    if (s_dbg_expiry_ms != 0U) {
        int32_t rem = (int32_t)(s_dbg_expiry_ms - millis());
        out->ttl_remaining_s = (rem > 0) ? (uint32_t)(rem / 1000) : 0U;
    }
}

extern "C" void fic_log_ctrl_format_cfg(char *out, size_t out_sz)
{
    FicLogStats_t st;
    fic_log_ctrl_get_stats(&st);
    snprintf(out, out_sz,
             "{\"ser_lvl\":\"%s\",\"ser_mask\":\"0x%04X\",\"sd_lvl\":\"%s\",\"sd_mask\":\"0x%04X\","
             "\"ttl_rem_s\":%lu,\"sd_active\":%s,\"file\":\"%s\",\"seq\":%lu,"
             "\"drop_dbg\":%lu,\"drop_evt\":%lu,\"ring_hwm\":%lu,\"flush_max_ms\":%lu}",
             fic_log_level_str(st.serial_level), (unsigned)st.serial_mask,
             fic_log_level_str(st.sd_level), (unsigned)st.sd_mask,
             (unsigned long)st.ttl_remaining_s,
             st.sd_active ? "true" : "false",
             st.active_file,
             (unsigned long)st.seq,
             (unsigned long)st.dropped_dbg,
             (unsigned long)st.dropped_evt,
             (unsigned long)st.ring_hwm,
             (unsigned long)st.sd_flush_max_ms);
}

extern "C" int16_t fic_log_ctrl_get_utc_offset_min(void)   { return s_utc_off_min; }
extern "C" bool fic_log_ctrl_is_utc_offset_valid(void)     { return s_utc_off_valid; }
extern "C" const char *fic_log_ctrl_get_tz_label(void)     { return s_tz_label; }
extern "C" const char *fic_log_ctrl_get_app_id(void)       { return s_app_id; }
extern "C" const char *fic_log_ctrl_get_fw_ver(void)       { return s_fw_ver; }
