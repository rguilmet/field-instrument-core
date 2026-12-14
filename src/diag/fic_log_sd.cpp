#include "fic_log_internal.h"
#include "fic_device_life.h"
#include "../net/fic_web_portal.h"
#include "../storage/fic_fs_manager.h"

#include <Arduino.h>
#include <FS.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#define FIC_SD_MAX_SESSION_BYTES (2UL * 1024UL * 1024UL)
#define FIC_SD_MAX_SESSION_FILES 20U
#define FIC_SD_MIN_FREE_MB       64ULL

static File s_session_file;
static bool s_sd_dirty_unflushed = false;

static void build_child_path(const char *dir_path, const char *entry_name, char *out, size_t out_sz)
{
    if (!entry_name) {
        out[0] = '\0';
        return;
    }
    if (entry_name[0] == '/') {
        snprintf(out, out_sz, "%s", entry_name);
    } else {
        snprintf(out, out_sz, "%s/%s", dir_path, entry_name);
    }
}

static void enforce_session_retention_locked(fs::FS *fs, const char *dir_path)
{
    File dir = fs->open(dir_path);
    if (!dir || !dir.isDirectory()) {
        if (dir) dir.close();
        return;
    }

    uint32_t sess_count = 0U;
    char oldest[80] = {0};
    File f = dir.openNextFile();
    while (f) {
        if (!f.isDirectory()) {
            const char *nm = f.name();
            const char *base = nm ? strrchr(nm, '/') : NULL;
            base = base ? (base + 1) : nm;
            if (base && strncmp(base, "session_", 8) == 0) {
                sess_count++;
                char full[80];
                build_child_path(dir_path, nm, full, sizeof(full));
                if (oldest[0] == '\0' || strcmp(full, oldest) < 0) {
                    snprintf(oldest, sizeof(oldest), "%s", full);
                }
            }
        }
        f.close();
        f = dir.openNextFile();
    }
    dir.close();

    if (sess_count >= FIC_SD_MAX_SESSION_FILES && oldest[0] != '\0') {
        (void)fs->remove(oldest);
    }
}

static bool check_sd_space_ok(void)
{
    if (g_fic_log_shared.sd_free_cb == NULL) {
        return true;
    }
    uint64_t free_mb = 0ULL;
    if (g_fic_log_shared.sd_free_cb(&free_mb) && free_mb < FIC_SD_MIN_FREE_MB) {
        return false;
    }
    return true;
}

static bool open_next_session_file_locked(fs::FS *fs)
{
    if (!check_sd_space_ok()) {
        g_fic_log_shared.sd_paused_space = true;
        return false;
    }
    if (!fs->exists(g_fic_log_shared.logs_dir)) {
        fs->mkdir(g_fic_log_shared.logs_dir);
    }
    enforce_session_retention_locked(fs, g_fic_log_shared.logs_dir);

    char ts_tag[32];
    struct timeval tv = {};
    gettimeofday(&tv, NULL);
    if (tv.tv_sec >= 1735689600L) {
        time_t sec = (time_t)tv.tv_sec;
        struct tm u = {};
        gmtime_r(&sec, &u);
        snprintf(ts_tag, sizeof(ts_tag), "%04d%02d%02d_%02d%02d%02d",
                 u.tm_year + 1900, u.tm_mon + 1, u.tm_mday, u.tm_hour, u.tm_min, u.tm_sec);
    } else {
        const FicDeviceLife_t *life = fic_device_life_get();
        snprintf(ts_tag, sizeof(ts_tag), "b%05lu_%lu",
                 (unsigned long)life->boot_count, (unsigned long)millis());
    }

    if (s_session_file) {
        s_session_file.flush();
        s_session_file.close();
    }
    s_sd_dirty_unflushed = false;
    snprintf(g_fic_log_shared.active_file, sizeof(g_fic_log_shared.active_file),
             "%s/session_%s.txt", g_fic_log_shared.logs_dir, ts_tag);
    s_session_file = fs->open(g_fic_log_shared.active_file, FILE_WRITE);
    if (!s_session_file) {
        g_fic_log_shared.active_file[0] = '\0';
        return false;
    }
    g_fic_log_shared.bytes_logged = 0U;
    return true;
}

static void append_lifecycle_records_locked(fs::FS *fs)
{
    if (g_fic_log_shared.life_mem == NULL || fic_ring_buf_is_empty(&g_fic_log_shared.life_ring)) {
        return;
    }
    char path[48];
    snprintf(path, sizeof(path), "%s/lifecycle.txt", g_fic_log_shared.logs_dir);
    g_fic_log_shared.io_owner_task = xTaskGetCurrentTaskHandle();
    File lf = fs->open(path, FILE_APPEND);
    if (lf) {
        uint8_t buf[512];
        for (;;) {
            size_t n = 0U;
            if (g_fic_log_shared.log_mux &&
                xSemaphoreTakeRecursive(g_fic_log_shared.log_mux, pdMS_TO_TICKS(15)) == pdTRUE) {
                n = fic_ring_buf_pop(&g_fic_log_shared.life_ring, buf, sizeof(buf));
                xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
            } else {
                break;
            }
            if (n == 0U) {
                break;
            }
            lf.write(buf, n);
        }
        lf.flush();
        lf.close();
    }
    g_fic_log_shared.io_owner_task = NULL;
}

static void drain_sd_ring_locked(fs::FS *fs, bool force_sync)
{
    if (!s_session_file || g_fic_log_shared.sd_mem == NULL) {
        return;
    }
    const uint32_t t0 = millis();
    uint8_t chunk[1024];

    for (;;) {
        size_t n = 0U;
        if (g_fic_log_shared.log_mux &&
            xSemaphoreTakeRecursive(g_fic_log_shared.log_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
            n = fic_ring_buf_pop(&g_fic_log_shared.sd_ring, chunk, sizeof(chunk));
            xSemaphoreGiveRecursive(g_fic_log_shared.log_mux);
        } else {
            break;
        }
        if (n == 0U) {
            break;
        }
        g_fic_log_shared.io_owner_task = xTaskGetCurrentTaskHandle();
        s_session_file.write(chunk, n);
        g_fic_log_shared.io_owner_task = NULL;
        g_fic_log_shared.bytes_logged += (uint32_t)n;
        s_sd_dirty_unflushed = true;

        if (g_fic_log_shared.bytes_logged >= FIC_SD_MAX_SESSION_BYTES) {
            g_fic_log_shared.io_owner_task = xTaskGetCurrentTaskHandle();
            g_fic_log_shared.file_rotations++;
            (void)open_next_session_file_locked(fs);
            g_fic_log_shared.io_owner_task = NULL;
            if (!s_session_file) {
                g_fic_log_shared.sd_active = false;
                break;
            }
        }
    }

    const uint32_t now = millis();
    if (force_sync || (s_sd_dirty_unflushed && (now - g_fic_log_shared.last_sd_flush_ms) >= g_fic_log_shared.flush_ms)) {
        g_fic_log_shared.last_sd_flush_ms = now;
        if (s_session_file) {
            g_fic_log_shared.io_owner_task = xTaskGetCurrentTaskHandle();
            s_session_file.flush();
            g_fic_log_shared.io_owner_task = NULL;
        }
        s_sd_dirty_unflushed = false;
    }

    append_lifecycle_records_locked(fs);

    const uint32_t elapsed = millis() - t0;
    if (elapsed > g_fic_log_shared.sd_flush_max_ms) {
        g_fic_log_shared.sd_flush_max_ms = elapsed;
    }
}

extern "C" bool fic_log_ctrl_activate_sd(const char *logs_dir)
{
    if (!g_fic_log_shared.inited) {
        return false;
    }
    if (logs_dir && logs_dir[0] == '/') {
        snprintf(g_fic_log_shared.logs_dir, sizeof(g_fic_log_shared.logs_dir), "%s", logs_dir);
    }

    // Strict protection: continuous logs NEVER write to internal SPI Flash (FFat)
    const FicStorageHandle_t *pri = fic_fs_get_primary();
    if (pri == NULL || pri->fs == NULL || !pri->is_sd) {
        FIC_LOG_EVT(FIC_CAT_STOR, "sd_log=SKIP;reason=NO_SD_PRIMARY");
        return false;
    }

    if (g_fic_log_shared.file_mux) xSemaphoreTake(g_fic_log_shared.file_mux, portMAX_DELAY);
    if (g_fic_log_shared.sd_active) {
        if (g_fic_log_shared.file_mux) xSemaphoreGive(g_fic_log_shared.file_mux);
        return true;
    }

    (void)fic_fs_lock(0U);
    g_fic_log_shared.io_owner_task = xTaskGetCurrentTaskHandle();
    bool opened = open_next_session_file_locked(pri->fs);
    g_fic_log_shared.io_owner_task = NULL;

    if (!opened) {
        fic_fs_unlock();
        if (g_fic_log_shared.file_mux) xSemaphoreGive(g_fic_log_shared.file_mux);
        FIC_LOG_FLT(FIC_LVL_WARN, FIC_CAT_STOR, "action=SD_LOG_PAUSE;reason=OPEN_OR_LOW_SPACE");
        return false;
    }

    g_fic_log_shared.sd_active         = true;
    g_fic_log_shared.sd_paused_space   = false;
    s_sd_dirty_unflushed               = false;
    g_fic_log_shared.last_sd_flush_ms  = millis();
    g_fic_log_shared.last_space_chk_ms = g_fic_log_shared.last_sd_flush_ms;
    drain_sd_ring_locked(pri->fs, true);
    fic_fs_unlock();
    if (g_fic_log_shared.file_mux) xSemaphoreGive(g_fic_log_shared.file_mux);

    FIC_LOG_EVT(FIC_CAT_STOR, "sd_log=ACTIVE;file=%s", g_fic_log_shared.active_file);
    return true;
}

extern "C" void fic_log_ctrl_deactivate_sd(void)
{
    if (!g_fic_log_shared.sd_active || g_fic_log_shared.file_mux == NULL) {
        return;
    }
    xSemaphoreTake(g_fic_log_shared.file_mux, portMAX_DELAY);
    if (g_fic_log_shared.sd_active) {
        const FicStorageHandle_t *pri = fic_fs_get_primary();
        (void)fic_fs_lock(0U);
        if (pri && pri->fs) {
            drain_sd_ring_locked(pri->fs, true);
        }
        g_fic_log_shared.io_owner_task = xTaskGetCurrentTaskHandle();
        if (s_session_file) {
            s_session_file.flush();
            s_session_file.close();
        }
        g_fic_log_shared.io_owner_task = NULL;
        g_fic_log_shared.sd_active = false;
        s_sd_dirty_unflushed = false;
        fic_fs_unlock();
    }
    xSemaphoreGive(g_fic_log_shared.file_mux);
}

extern "C" void fic_log_ctrl_flush(void)
{
    if (fic_web_portal_is_ota_active()) {
        return;
    }
    if (!g_fic_log_shared.inited || !g_fic_log_shared.sd_active || g_fic_log_shared.sd_mem == NULL) {
        return;
    }
    const uint32_t now = millis();
    const bool has_data = !fic_ring_buf_is_empty(&g_fic_log_shared.sd_ring) ||
                          (g_fic_log_shared.life_mem && !fic_ring_buf_is_empty(&g_fic_log_shared.life_ring));
    const bool needs_sync = s_sd_dirty_unflushed &&
                            ((now - g_fic_log_shared.last_sd_flush_ms) >= g_fic_log_shared.flush_ms);
    const bool needs_space_chk = ((now - g_fic_log_shared.last_space_chk_ms) >= 15000U);
    if (!has_data && !needs_sync && !needs_space_chk) {
        return;
    }

    const FicStorageHandle_t *pri = fic_fs_get_primary();
    if (pri == NULL || pri->fs == NULL || !pri->is_sd) {
        return;
    }
    if (g_fic_log_shared.file_mux == NULL ||
        xSemaphoreTake(g_fic_log_shared.file_mux, pdMS_TO_TICKS(10)) != pdTRUE) {
        return;
    }
    if (!fic_fs_lock(15U)) {
        xSemaphoreGive(g_fic_log_shared.file_mux);
        return;
    }

    bool low_space = false;
    if (needs_space_chk) {
        g_fic_log_shared.last_space_chk_ms = now;
        if (!check_sd_space_ok()) {
            low_space = true;
            if (g_fic_log_shared.sd_active) {
                drain_sd_ring_locked(pri->fs, true);
                g_fic_log_shared.io_owner_task = xTaskGetCurrentTaskHandle();
                if (s_session_file) {
                    s_session_file.flush();
                    s_session_file.close();
                }
                g_fic_log_shared.io_owner_task = NULL;
                g_fic_log_shared.sd_active = false;
            }
            g_fic_log_shared.sd_paused_space = true;
            s_sd_dirty_unflushed = false;
        }
    }

    if (!low_space && g_fic_log_shared.sd_active && (has_data || needs_sync)) {
        drain_sd_ring_locked(pri->fs, false);
    }
    fic_fs_unlock();
    xSemaphoreGive(g_fic_log_shared.file_mux);

    if (low_space) {
        FIC_LOG_FLT(FIC_LVL_ERR, FIC_CAT_STOR,
                    "action=SD_LOG_PAUSE;reason=LOW_SPACE;min_mb=%llu",
                    (unsigned long long)FIC_SD_MIN_FREE_MB);
    }
}
