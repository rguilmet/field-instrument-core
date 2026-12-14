#include "fic_web_portal.h"
#include "fic_web_portal_internal.h"
#include "../Field_Instrument_Core.h"
#include "../diag/fic_cmd_router.h"
#include "../diag/fic_log_ctrl.h"

#include <WebServer.h>
#include <esp_heap_caps.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool fic_web_portal_is_token_required(const FicWebPortalCfg_t *cfg)
{
    if (!cfg || cfg->get_remote_cmd_token_cb == nullptr) {
        return false;
    }
    char expected[48] = {0};
    return cfg->get_remote_cmd_token_cb(expected, sizeof(expected)) && (expected[0] != '\0');
}

bool fic_web_portal_check_remote_token(WebServer *srv, const FicWebPortalCfg_t *cfg)
{
    if (!cfg || cfg->get_remote_cmd_token_cb == nullptr) {
        return true;
    }
    char expected[48] = {0};
    if (!cfg->get_remote_cmd_token_cb(expected, sizeof(expected)) || expected[0] == '\0') {
        return true;
    }
    String got = srv ? srv->header("X-FIC-Token") : String();
    return (got.length() > 0 && strcmp(got.c_str(), expected) == 0);
}

static size_t append_json_kv_str(char *dst, size_t cap, size_t len, const char *key, const char *val, bool comma)
{
    if (!dst || len + 1U >= cap) return len;
    int n = snprintf(dst + len, cap - len, "%s\"%s\":\"", comma ? "," : "", key);
    if (n > 0) len += ((size_t)n < (cap - len)) ? (size_t)n : (cap - len - 1U);
    len += fic_web_portal_json_escape(val ? val : "", dst + len, cap - len);
    if (len + 1U < cap) {
        dst[len++] = '"';
        dst[len] = '\0';
    }
    return len;
}

static size_t append_json_kv_bool(char *dst, size_t cap, size_t len, const char *key, bool val, bool comma)
{
    if (!dst || len + 1U >= cap) return len;
    int n = snprintf(dst + len, cap - len, "%s\"%s\":%s", comma ? "," : "", key, val ? "true" : "false");
    if (n > 0) len += ((size_t)n < (cap - len)) ? (size_t)n : (cap - len - 1U);
    return len;
}

void fic_web_portal_diag_register(WebServer *server, const FicWebPortalCfg_t *cfg)
{
    if (!server || !cfg) {
        return;
    }
    static const char *kHdrs[] = {"X-FIC-Token"};
    server->collectHeaders(kHdrs, 1);

    server->on("/api/health", HTTP_GET, [server, cfg]() {
        if (!fic_web_portal_check_remote_token(server, cfg)) {
            server->send(401, "text/plain", "Unauthorized: invalid X-FIC-Token");
            return;
        }
        char *buf = (char *)heap_caps_malloc(2048U, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!buf) {
            char small[512];
            (void)fic_cmd_format_health_json(small, sizeof(small));
            server->send(200, "application/json", small);
            return;
        }
        (void)fic_cmd_format_health_json(buf, 2048U);
        server->send(200, "application/json", buf);
        free(buf);
    });

    server->on("/api/info", HTTP_GET, [server, cfg]() {
        const size_t cap = 1536U;
        char *buf = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        char stack_buf[1024];
        char *out = buf ? buf : stack_buf;
        size_t out_cap = buf ? cap : sizeof(stack_buf);

        char lock_reason[96] = {0};
        const bool locked = (cfg->is_write_locked_cb != nullptr) &&
                            cfg->is_write_locked_cb(lock_reason, sizeof(lock_reason));
        const char *app = (cfg->app_id && cfg->app_id[0]) ? cfg->app_id : fic_log_ctrl_get_app_id();
        const char *brd = (cfg->board_id && cfg->board_id[0]) ? cfg->board_id : "";
        const char *fw  = (cfg->version_str && cfg->version_str[0]) ? cfg->version_str : fic_log_ctrl_get_fw_ver();
        const char *ttl = (cfg->portal_title && cfg->portal_title[0]) ? cfg->portal_title : "Field Instrument Portal";
        const char *mdn = (cfg->mdns_hostname && cfg->mdns_hostname[0]) ? cfg->mdns_hostname : "";
        const char *ip  = fic_web_portal_get_ip();
        const bool ota_ready = cfg->ota_enabled &&
                               (cfg->app_id && cfg->app_id[0] != '\0') &&
                               (cfg->board_id && cfg->board_id[0] != '\0');
        const char *sd_lbl   = (cfg->primary_label && cfg->primary_label[0]) ? cfg->primary_label : "Primary Storage";
        const char *ffat_lbl = (cfg->fallback_label && cfg->fallback_label[0]) ? cfg->fallback_label : "Internal Flash (FFat)";

        size_t len = 0U;
        out[0] = '{';
        out[1] = '\0';
        len = 1U;
        len = append_json_kv_str(out, out_cap, len, "app", app, false);
        len = append_json_kv_str(out, out_cap, len, "board", brd, true);
        len = append_json_kv_str(out, out_cap, len, "fw", fw, true);
        len = append_json_kv_str(out, out_cap, len, "fic", FIC_CORE_VERSION_STR, true);
        len = append_json_kv_str(out, out_cap, len, "title", ttl, true);
        len = append_json_kv_str(out, out_cap, len, "mdns", mdn, true);
        len = append_json_kv_str(out, out_cap, len, "ip", ip, true);
        len = append_json_kv_bool(out, out_cap, len, "softap", fic_web_portal_is_softap(), true);
        len = append_json_kv_bool(out, out_cap, len, "ota_ready", ota_ready, true);
        len = append_json_kv_bool(out, out_cap, len, "remote_cmd_armed", fic_web_portal_is_remote_cmd_armed(), true);
        len = append_json_kv_bool(out, out_cap, len, "token_required", fic_web_portal_is_token_required(cfg), true);
        len = append_json_kv_bool(out, out_cap, len, "write_locked", locked, true);
        len = append_json_kv_str(out, out_cap, len, "lock_reason", locked ? lock_reason : "", true);
        len = append_json_kv_bool(out, out_cap, len, "has_sd", cfg->primary_fs != nullptr, true);
        len = append_json_kv_str(out, out_cap, len, "sd_label", sd_lbl, true);
        len = append_json_kv_bool(out, out_cap, len, "has_ffat", cfg->fallback_fs != nullptr, true);
        len = append_json_kv_str(out, out_cap, len, "ffat_label", ffat_lbl, true);
        if (len + 1U < out_cap) {
            out[len++] = '}';
            out[len] = '\0';
        }
        server->send_P(200, "application/json; charset=utf-8", out, len);
        free(buf);
    });

    server->on("/api/logs", HTTP_GET, [server, cfg]() {
        if (!fic_web_portal_check_remote_token(server, cfg)) {
            server->send(401, "text/plain", "Unauthorized: invalid X-FIC-Token");
            return;
        }
        long req_n = server->hasArg("n") ? server->arg("n").toInt() : 100L;
        if (req_n < 1L) req_n = 1L;
        if (req_n > 250L) req_n = 250L;

        const size_t cap = 32768U;
        char *buf = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!buf) {
            char small[1024];
            size_t len = fic_log_ctrl_dump_history((size_t)req_n, small, sizeof(small));
            server->send_P(200, "text/plain; charset=utf-8", small, len);
            return;
        }
        size_t len = fic_log_ctrl_dump_history((size_t)req_n, buf, cap);
        server->send_P(200, "text/plain; charset=utf-8", buf, len);
        free(buf);
    });

    server->on("/api/cmd", HTTP_POST, [server, cfg]() {
        const bool armed = (cfg->is_remote_cmd_enabled_cb != nullptr) && cfg->is_remote_cmd_enabled_cb();
        if (!armed) {
            server->send(403, "text/plain", "Forbidden: remote_cmd_enabled is false in settings.json");
            return;
        }
        if (!fic_web_portal_check_remote_token(server, cfg)) {
            server->send(401, "text/plain", "Unauthorized: invalid X-FIC-Token");
            return;
        }
        String body = server->hasArg("plain") ? server->arg("plain") : server->arg("cmd");
        body.trim();
        if (body.length() == 0U) {
            server->send(400, "text/plain", "Missing command body");
            return;
        }
        if (cfg->on_remote_cmd_rx_cb != nullptr) {
            cfg->on_remote_cmd_rx_cb();
        }
        char *rsp = (char *)heap_caps_malloc(4096U, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!rsp) {
            char small[512];
            bool ok = fic_cmd_execute(body.c_str(), "HTTP", small, sizeof(small));
            server->send(ok ? 200 : 400, "text/plain", small);
            return;
        }
        bool ok = fic_cmd_execute(body.c_str(), "HTTP", rsp, 4096U);
        server->send(ok ? 200 : 400, "text/plain", rsp);
        free(rsp);
    });
}
