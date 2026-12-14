#include "fic_web_portal_internal.h"
#include "fic_ota_tag.h"
#include "../diag/fic_device_life.h"
#include "../diag/fic_log_ctrl.h"

#include <Arduino.h>
#include <Update.h>
#include <stdio.h>
#include <string.h>

namespace {

static volatile bool     s_ota_in_progress    = false;
static volatile bool     s_ota_reboot_pending = false;
static uint32_t          s_ota_reboot_at_ms   = 0U;

static bool              s_saw_upload         = false;
static bool              s_rejected           = false;
static bool              s_ok                 = false;
static bool              s_update_started     = false;
static bool              s_header_checked     = false;
static int               s_http_code          = 400;
static char              s_err_msg[160]       = {0};
static uint32_t          s_bytes_written      = 0U;
static uint32_t          s_chunk_count        = 0U;
static uint8_t           s_header_buf[36]     = {0};
static size_t            s_header_len         = 0U;
static FicOtaTagScanner_t s_scanner           = {};

static void reset_upload_state(void)
{
    s_saw_upload     = false;
    s_rejected       = false;
    s_ok             = false;
    s_update_started = false;
    s_header_checked = false;
    s_http_code      = 400;
    s_err_msg[0]     = '\0';
    s_bytes_written  = 0U;
    s_chunk_count    = 0U;
    s_header_len     = 0U;
    memset(s_header_buf, 0, sizeof(s_header_buf));
    memset(&s_scanner, 0, sizeof(s_scanner));
}

static void reject_ota(int code, const char *msg)
{
    s_rejected  = true;
    s_http_code = code;
    snprintf(s_err_msg, sizeof(s_err_msg), "%s", msg ? msg : "OTA failed");
}

static bool check_ota_preflight(WebServer *server, const FicWebPortalCfg_t *cfg)
{
    if (!cfg || !cfg->ota_enabled ||
        !cfg->app_id || cfg->app_id[0] == '\0' ||
        !cfg->board_id || cfg->board_id[0] == '\0') {
        reject_ota(403, "OTA not enabled or app/board unconfigured");
        return false;
    }
    if (!fic_web_portal_check_remote_token(server, cfg)) {
        reject_ota(401, "Unauthorized: invalid X-FIC-Token");
        return false;
    }
    char lock_reason[96] = {0};
    if (cfg->is_write_locked_cb != nullptr && cfg->is_write_locked_cb(lock_reason, sizeof(lock_reason))) {
        snprintf(s_err_msg, sizeof(s_err_msg), "Storage locked: %s",
                 lock_reason[0] ? lock_reason : "active field operation");
        s_rejected  = true;
        s_http_code = 423;
        return false;
    }
    return true;
}

static bool validate_esp_header_magic(const uint8_t hdr[36])
{
    if (hdr[0] != 0xE9U) {
        return false;
    }
    const uint32_t app_magic = ((uint32_t)hdr[0x20]) |
                               ((uint32_t)hdr[0x21] << 8U) |
                               ((uint32_t)hdr[0x22] << 16U) |
                               ((uint32_t)hdr[0x23] << 24U);
    return (app_magic == 0xABCD5432UL);
}

static void send_ota_json_error(WebServer *server, int code, const char *err_msg)
{
    char buf[288];
    char esc[200];
    (void)fic_web_portal_json_escape(err_msg ? err_msg : "OTA error", esc, sizeof(esc));
    int n = snprintf(buf, sizeof(buf), "{\"ok\":false,\"error\":\"%s\"}", esc);
    if (n < 0) n = 0;
    size_t len = ((size_t)n < sizeof(buf)) ? (size_t)n : (sizeof(buf) - 1U);
    server->send_P(code, "application/json; charset=utf-8", buf, len);
}

static void handle_ota_upload(WebServer *server, const FicWebPortalCfg_t *cfg)
{
    HTTPUpload &upload = server->upload();
    if (upload.status == UPLOAD_FILE_START) {
        reset_upload_state();
        s_saw_upload = true;
        if (!check_ota_preflight(server, cfg)) {
            fic_web_portal_log("[OTA] Pre-flight rejected (%d): %s\n", s_http_code, s_err_msg);
            return;
        }
        s_ota_in_progress = true;
        fic_ota_tag_scanner_init(&s_scanner, cfg->app_id, cfg->board_id);
        fic_web_portal_log("[OTA] Receiving '%s' (expect APP=%s;BOARD=%s)...\n",
                           upload.filename.c_str(), cfg->app_id, cfg->board_id);
    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (s_rejected) {
            return;
        }
        const uint8_t *ptr = upload.buf;
        size_t rem = upload.currentSize;
        if (s_header_len < sizeof(s_header_buf)) {
            size_t need = sizeof(s_header_buf) - s_header_len;
            size_t take = (rem < need) ? rem : need;
            memcpy(s_header_buf + s_header_len, ptr, take);
            s_header_len += take;
            ptr += take;
            rem -= take;
        }
        if (s_header_len == sizeof(s_header_buf) && !s_header_checked) {
            if (!validate_esp_header_magic(s_header_buf)) {
                reject_ota(400, "Invalid ESP32 firmware header magic");
                s_ota_in_progress = false;
                fic_web_portal_log("[OTA] Rejected: invalid ESP32 image header magic\n");
                return;
            }
            if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
                reject_ota(500, Update.errorString());
                s_ota_in_progress = false;
                fic_web_portal_log("[OTA] Update.begin failed: %s\n", s_err_msg);
                return;
            }
            s_update_started = true;
            s_header_checked = true;
            fic_ota_tag_scanner_feed(&s_scanner, s_header_buf, sizeof(s_header_buf));
            if (Update.write(s_header_buf, sizeof(s_header_buf)) != sizeof(s_header_buf)) {
                reject_ota(500, Update.errorString());
                Update.abort();
                s_update_started  = false;
                s_ota_in_progress = false;
                return;
            }
            s_bytes_written += (uint32_t)sizeof(s_header_buf);
        }
        if (s_header_checked && rem > 0U) {
            fic_ota_tag_scanner_feed(&s_scanner, ptr, rem);
            if (Update.write((uint8_t *)ptr, rem) != rem) {
                reject_ota(500, Update.errorString());
                Update.abort();
                s_update_started  = false;
                s_ota_in_progress = false;
                return;
            }
            s_bytes_written += (uint32_t)rem;
        }
        if ((++s_chunk_count & 3U) == 0U) {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    } else if (upload.status == UPLOAD_FILE_END) {
        if (s_rejected) {
            if (s_update_started) {
                Update.abort();
                s_update_started = false;
            }
            s_ota_in_progress = false;
            return;
        }
        if (!s_update_started) {
            reject_ota(400, "Firmware image too small");
            s_ota_in_progress = false;
            return;
        }
        if (Update.hasError()) {
            reject_ota(500, Update.errorString());
            Update.abort();
            s_update_started  = false;
            s_ota_in_progress = false;
            return;
        }
        if (!fic_ota_tag_scanner_matched(&s_scanner)) {
            Update.abort();
            s_update_started  = false;
            s_ota_in_progress = false;
            const char *found = fic_ota_tag_scanner_found_tag(&s_scanner);
            const char *got   = (found && found[0] != '\0') ? found : "none";
            snprintf(s_err_msg, sizeof(s_err_msg),
                     "Tag mismatch: expected APP=%.20s;BOARD=%.20s, got %.72s",
                     cfg->app_id, cfg->board_id, got);
            s_rejected  = true;
            s_http_code = 400;
            fic_web_portal_log("[OTA] %s\n", s_err_msg);
            return;
        }
        if (!Update.end(true)) {
            reject_ota(500, Update.errorString());
            s_update_started  = false;
            s_ota_in_progress = false;
            fic_web_portal_log("[OTA] Update.end failed: %s\n", s_err_msg);
            return;
        }
        s_update_started  = false;
        s_ota_in_progress = false;
        s_ok              = true;
        FIC_LOG_EVT(FIC_CAT_SYS, "ota_ok=1;bytes=%lu", (unsigned long)s_bytes_written);
        fic_log_ctrl_flush();
        (void)fic_device_life_commit_nvs();
        s_ota_reboot_at_ms   = millis() + 500U;
        s_ota_reboot_pending = true;
        fic_web_portal_log("[OTA] Verified & flashed %lu bytes (%s); rebooting in 500 ms\n",
                           (unsigned long)s_bytes_written, fic_ota_tag_scanner_found_tag(&s_scanner));
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        if (s_update_started) {
            Update.abort();
            s_update_started = false;
        }
        s_ota_in_progress = false;
        reject_ota(400, "Upload aborted");
        fic_web_portal_log("[OTA] Upload aborted by client\n");
    }
}

static void handle_ota_complete(WebServer *server, const FicWebPortalCfg_t *cfg)
{
    if (!s_saw_upload) {
        reset_upload_state();
        if (!check_ota_preflight(server, cfg)) {
            send_ota_json_error(server, s_http_code, s_err_msg);
        } else {
            send_ota_json_error(server, 400, "Missing multipart firmware file");
        }
        return;
    }
    if (s_ok) {
        char buf[288];
        char tag_esc[128];
        (void)fic_web_portal_json_escape(fic_ota_tag_scanner_found_tag(&s_scanner), tag_esc, sizeof(tag_esc));
        int n = snprintf(buf, sizeof(buf),
                         "{\"ok\":true,\"bytes\":%lu,\"reboot_ms\":500,\"tag\":\"%s\"}",
                         (unsigned long)s_bytes_written, tag_esc);
        if (n < 0) n = 0;
        size_t len = ((size_t)n < sizeof(buf)) ? (size_t)n : (sizeof(buf) - 1U);
        server->send_P(200, "application/json; charset=utf-8", buf, len);
    } else {
        send_ota_json_error(server, s_http_code, s_err_msg);
    }
    s_saw_upload = false;
    s_ok         = false;
}

} // namespace

extern "C" bool fic_web_portal_is_ota_active(void)
{
    return s_ota_in_progress;
}

void fic_web_portal_ota_register(WebServer *server, const FicWebPortalCfg_t *cfg)
{
    if (!server || !cfg) {
        return;
    }
    server->on("/api/ota", HTTP_POST,
               [server, cfg]() { handle_ota_complete(server, cfg); },
               [server, cfg]() { handle_ota_upload(server, cfg); });
}

void fic_web_portal_ota_tick(void)
{
    if (s_ota_reboot_pending && (int32_t)(millis() - s_ota_reboot_at_ms) >= 0) {
        s_ota_reboot_pending = false;
        fic_log_ctrl_flush();
        (void)fic_device_life_commit_nvs();
        ESP.restart();
    }
}
