#ifndef FIC_WEB_PORTAL_INTERNAL_H
#define FIC_WEB_PORTAL_INTERNAL_H

#include <Arduino.h>
#include <FS.h>
#include <WebServer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "fic_web_portal.h"

void fic_web_portal_log(const char *fmt, ...);
SemaphoreHandle_t fic_web_portal_active_fs_mux(const FicWebPortalCfg_t *cfg);
fs::FS *fic_web_portal_get_target_fs(const FicWebPortalCfg_t *cfg, const String &fs_param);
bool fic_web_portal_is_path_safe(const String &p);
bool fic_web_portal_is_active_log(const String &fs_param, const String &norm_path);
bool fic_web_portal_is_token_required(const FicWebPortalCfg_t *cfg);
bool fic_web_portal_check_remote_token(WebServer *srv, const FicWebPortalCfg_t *cfg);
size_t fic_web_portal_json_escape(const char *src, char *dst, size_t dst_sz);

void fic_web_portal_diag_register(WebServer *server, const FicWebPortalCfg_t *cfg);
void fic_web_portal_files_register(WebServer *server, const FicWebPortalCfg_t *cfg);
void fic_web_portal_ota_register(WebServer *server, const FicWebPortalCfg_t *cfg);
void fic_web_portal_ota_tick(void);

#endif // FIC_WEB_PORTAL_INTERNAL_H
