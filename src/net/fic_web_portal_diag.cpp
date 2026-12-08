#include "fic_web_portal.h"
#include "../diag/fic_cmd_router.h"

#include <WebServer.h>
#include <esp_heap_caps.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool check_remote_token(WebServer *srv, const FicWebPortalCfg_t *cfg)
{
    if (!cfg || cfg->get_remote_cmd_token_cb == nullptr) {
        return true;
    }
    char expected[48] = {0};
    if (!cfg->get_remote_cmd_token_cb(expected, sizeof(expected)) || expected[0] == '\0') {
        return true;
    }
    String got = srv->header("X-FIC-Token");
    return (got.length() > 0 && strcmp(got.c_str(), expected) == 0);
}

void fic_web_portal_diag_register(WebServer *server, const FicWebPortalCfg_t *cfg)
{
    if (!server || !cfg) {
        return;
    }
    static const char *kHdrs[] = {"X-FIC-Token"};
    server->collectHeaders(kHdrs, 1);

    server->on("/api/health", HTTP_GET, [server, cfg]() {
        if (!check_remote_token(server, cfg)) {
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

    server->on("/api/cmd", HTTP_POST, [server, cfg]() {
        const bool armed = (cfg->is_remote_cmd_enabled_cb != nullptr) && cfg->is_remote_cmd_enabled_cb();
        if (!armed) {
            server->send(403, "text/plain", "Forbidden: remote_cmd_enabled is false in settings.json");
            return;
        }
        if (!check_remote_token(server, cfg)) {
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
