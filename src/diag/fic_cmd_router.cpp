#include "fic_cmd_router.h"
#include "fic_device_life.h"
#include "fic_log_ctrl.h"
#include "fic_log_format.h"
#include "fic_ui_sim.h"
#include "../Field_Instrument_Core.h"
#include "../bus/fic_i2c_bsp.h"
#include "../storage/fic_fs_manager.h"

#include <Arduino.h>
#include <FS.h>
#include <ctype.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include <freertos/task.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>

static FicCmdHooks_t      s_hooks        = {};
static const FicCmdDef_t *s_ext_cmds     = NULL;
static size_t             s_ext_count    = 0U;
static uint32_t           s_cid_counter  = 0U;
static portMUX_TYPE       s_cid_spin     = portMUX_INITIALIZER_UNLOCKED;
static volatile bool      s_reboot_armed = false;
static uint32_t           s_reboot_at_ms = 0U;

static char               s_ser_buf[256] = {0};
static size_t             s_ser_len      = 0U;

static uint32_t next_cid(void)
{
    portENTER_CRITICAL(&s_cid_spin);
    uint32_t c = ++s_cid_counter;
    portEXIT_CRITICAL(&s_cid_spin);
    return c;
}

static const char *skip_ws(const char *s)
{
    while (s && (*s == ' ' || *s == '\t')) {
        s++;
    }
    return s;
}

static void format_iso_utc(char *out, size_t out_sz)
{
    struct timeval tv = {};
    gettimeofday(&tv, NULL);
    if (tv.tv_sec >= 1735689600L) {
        time_t sec = (time_t)tv.tv_sec;
        struct tm u = {};
        gmtime_r(&sec, &u);
        snprintf(out, out_sz, "%04d-%02d-%02dT%02d:%02d:%02dZ",
                 u.tm_year + 1900, u.tm_mon + 1, u.tm_mday,
                 u.tm_hour, u.tm_min, u.tm_sec);
    } else {
        snprintf(out, out_sz, "BOOT+%lus", (unsigned long)(millis() / 1000U));
    }
}

static bool ci_contains(const char *hay, const char *needle)
{
    if (!hay || !needle || needle[0] == '\0') {
        return false;
    }
    const size_t hlen = strlen(hay);
    const size_t nlen = strlen(needle);
    if (hlen < nlen) {
        return false;
    }
    for (size_t i = 0U; i + nlen <= hlen; i++) {
        bool eq = true;
        for (size_t j = 0U; j < nlen; j++) {
            if (tolower((unsigned char)hay[i + j]) != tolower((unsigned char)needle[j])) {
                eq = false;
                break;
            }
        }
        if (eq) {
            return true;
        }
    }
    return false;
}

static void redact_cmd_for_log(const char *in, char *out, size_t out_sz)
{
    char san[192];
    fic_log_sanitize_str(in ? in : "", san, sizeof(san), true);
    // Redact if string looks like sensitive token/password command argument
    if (ci_contains(san, "pass") || ci_contains(san, "token") || ci_contains(san, "secret")) {
        const char *sp = strchr(san, ' ');
        if (sp != NULL) {
            size_t verb_len = (size_t)(sp - san);
            if (verb_len + 5U < out_sz) {
                memcpy(out, san, verb_len);
                snprintf(out + verb_len, out_sz - verb_len, " ***");
                return;
            }
        }
    }
    snprintf(out, out_sz, "%s", san);
}

static bool cmd_ping(const char *args, char *out, size_t out_sz)
{
    (void)args;
    snprintf(out, out_sz, "PONG up_ms=%lu", (unsigned long)millis());
    return true;
}

static bool cmd_ver(const char *args, char *out, size_t out_sz)
{
    (void)args;
    const FicBootForensics_t *bf = fic_device_life_get_forensics();
    snprintf(out, out_sz,
             "{\"app\":\"%s\",\"fw\":\"%s\",\"fic\":\"%s\",\"dev\":\"%s\","
             "\"reset\":\"%s\",\"utc_off\":%d,\"utc_off_valid\":%s,\"tz\":\"%s\"}",
             fic_log_ctrl_get_app_id(),
             fic_log_ctrl_get_fw_ver(),
             FIC_CORE_VERSION_STR,
             fic_device_life_get_device_id(),
             fic_reset_reason_str((esp_reset_reason_t)bf->reset_reason),
             (int)fic_log_ctrl_get_utc_offset_min(),
             fic_log_ctrl_is_utc_offset_valid() ? "true" : "false",
             fic_log_ctrl_get_tz_label());
    return true;
}

extern "C" size_t fic_cmd_format_health_json(char *out, size_t out_sz)
{
    if (!out || out_sz == 0U) {
        return 0U;
    }
    char utc_str[32];
    format_iso_utc(utc_str, sizeof(utc_str));

    FicLogStats_t ls = {};
    fic_log_ctrl_get_stats(&ls);
    const FicDeviceLife_t *life = fic_device_life_get();

    const uint32_t dram_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const uint32_t dram_lg   = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const uint32_t psram_fr  = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    const uint32_t i2c0_err  = fic_i2c_get_bus_err_count(0U);
    const uint32_t i2c1_err  = fic_i2c_get_bus_err_count(1U);
    const int tile_idx       = s_hooks.get_active_tile_cb ? s_hooks.get_active_tile_cb() : -1;

    char ext_json[768] = "{}";
    if (s_hooks.get_health_ext_json_cb != NULL) {
        ext_json[0] = '\0';
        size_t en = s_hooks.get_health_ext_json_cb(ext_json, sizeof(ext_json));
        if (en == 0U || ext_json[0] != '{') {
            snprintf(ext_json, sizeof(ext_json), "{}");
        }
    }

    char tasks_buf[256] = "";
    if (s_hooks.get_tasks_hwm_cb != NULL) {
        (void)s_hooks.get_tasks_hwm_cb(tasks_buf, sizeof(tasks_buf));
    }

    int n = snprintf(
        out, out_sz,
        "{\"app\":\"%s\",\"fw\":\"%s\",\"fic\":\"%s\",\"dev\":\"%s\","
        "\"utc\":\"%s\",\"utc_off\":%d,\"tz\":\"%s\",\"up_ms\":%lu,"
        "\"dram_free\":%lu,\"dram_largest\":%lu,\"psram_free\":%lu,"
        "\"i2c0_err\":%lu,\"i2c1_err\":%lu,\"tile\":%d,"
        "\"boot_n\":%lu,\"abn_n\":%lu,\"log_seq\":%lu,\"drop_dbg\":%lu,"
        "\"drop_evt\":%lu,\"ring_hwm\":%lu,\"sd_log\":%s,\"ser_lvl\":\"%s\","
        "\"tasks\":\"%s\",\"ext\":%s}",
        fic_log_ctrl_get_app_id(),
        fic_log_ctrl_get_fw_ver(),
        FIC_CORE_VERSION_STR,
        fic_device_life_get_device_id(),
        utc_str,
        (int)ls.utc_off_min,
        ls.tz_label,
        (unsigned long)millis(),
        (unsigned long)dram_free,
        (unsigned long)dram_lg,
        (unsigned long)psram_fr,
        (unsigned long)i2c0_err,
        (unsigned long)i2c1_err,
        tile_idx,
        (unsigned long)life->boot_count,
        (unsigned long)life->abnormal_reset_count,
        (unsigned long)ls.seq,
        (unsigned long)ls.dropped_dbg,
        (unsigned long)ls.dropped_evt,
        (unsigned long)ls.ring_hwm,
        ls.sd_active ? "true" : "false",
        fic_log_level_str(ls.serial_level),
        tasks_buf,
        ext_json);
    if (n < 0) {
        out[0] = '\0';
        return 0U;
    }
    return ((size_t)n < out_sz) ? (size_t)n : (out_sz - 1U);
}

static bool cmd_health(const char *args, char *out, size_t out_sz)
{
    (void)args;
    return fic_cmd_format_health_json(out, out_sz) > 0U;
}

static bool cmd_life(const char *args, char *out, size_t out_sz)
{
    (void)args;
    return fic_device_life_format_json(out, out_sz) > 0U;
}

static bool cmd_stack(const char *args, char *out, size_t out_sz)
{
    (void)args;
    if (s_hooks.get_tasks_hwm_cb != NULL) {
        size_t n = s_hooks.get_tasks_hwm_cb(out, out_sz);
        if (n > 0U) {
            return true;
        }
    }
    snprintf(out, out_sz, "loop_hwm=%lu", (unsigned long)uxTaskGetStackHighWaterMark(NULL));
    return true;
}

static bool cmd_i2c(const char *args, char *out, size_t out_sz)
{
    const char *a = skip_ws(args);
    if (a && strncasecmp(a, "RECOVER", 7) == 0) {
        fic_i2c_recover_bus();
        snprintf(out, out_sz, "I2C0 recovery executed (i2c0_err=%lu)",
                 (unsigned long)fic_i2c_get_bus_err_count(0U));
        return true;
    }
    if (a && strncasecmp(a, "SCAN", 4) == 0) {
        if (s_hooks.i2c_scan_cb != NULL) {
            (void)s_hooks.i2c_scan_cb(out, out_sz);
            return true;
        }
        size_t w = (size_t)snprintf(out, out_sz, "I2C0:");
        for (uint8_t addr = 0x08U; addr <= 0x77U && (w + 8U) < out_sz; addr++) {
            if (fic_i2c_probe_optional_addr(addr)) {
                w += (size_t)snprintf(out + w, out_sz - w, " 0x%02X", (unsigned)addr);
            }
        }
        return true;
    }
    snprintf(out, out_sz, "i2c0_err=%lu i2c1_err=%lu",
             (unsigned long)fic_i2c_get_bus_err_count(0U),
             (unsigned long)fic_i2c_get_bus_err_count(1U));
    return true;
}

static bool cmd_logcfg(const char *args, char *out, size_t out_sz)
{
    const char *a = skip_ws(args);
    if (!a || a[0] == '\0' || strcasecmp(a, "SHOW") == 0) {
        fic_log_ctrl_format_cfg(out, out_sz);
        return true;
    }

    FicLogStats_t st = {};
    fic_log_ctrl_get_stats(&st);

    if (strncasecmp(a, "LEVEL ", 6) == 0) {
        char lvl_tok[16] = {0};
        char dst_tok[16] = {0};
        uint32_t ttl_s = 0U;
        sscanf(a + 6, "%15s %15s %lu", lvl_tok, dst_tok, (unsigned long *)&ttl_s);
        FicLogLevel_t lvl = FIC_LVL_INFO;
        if (!fic_log_parse_level(lvl_tok, &lvl)) {
            snprintf(out, out_sz, "invalid level '%s'", lvl_tok);
            return false;
        }
        const bool is_sd = (strcasecmp(dst_tok, "SD") == 0);
        if (is_sd) {
            fic_log_ctrl_set_filter(false, lvl, st.sd_mask, ttl_s);
        } else {
            if (isdigit((unsigned char)dst_tok[0])) {
                ttl_s = (uint32_t)strtoul(dst_tok, NULL, 10);
            }
            fic_log_ctrl_set_filter(true, lvl, st.serial_mask, ttl_s);
        }
        fic_log_ctrl_format_cfg(out, out_sz);
        return true;
    }

    if (strncasecmp(a, "MASK ", 5) == 0) {
        char m_tok[24] = {0};
        char dst_tok[16] = {0};
        sscanf(a + 5, "%23s %15s", m_tok, dst_tok);
        const bool is_sd = (strcasecmp(dst_tok, "SD") == 0);
        uint16_t mask = is_sd ? st.sd_mask : st.serial_mask;
        if (m_tok[0] == '+' || m_tok[0] == '-') {
            uint16_t bit = 0U;
            if (!fic_log_parse_cat(m_tok + 1, &bit)) {
                snprintf(out, out_sz, "unknown category '%s'", m_tok + 1);
                return false;
            }
            if (m_tok[0] == '+') {
                mask |= bit;
            } else {
                mask &= (uint16_t)(~bit);
            }
        } else {
            mask = (uint16_t)strtoul(m_tok, NULL, 0);
        }
        fic_log_ctrl_set_filter(!is_sd, is_sd ? st.sd_level : st.serial_level, mask, st.ttl_remaining_s);
        fic_log_ctrl_format_cfg(out, out_sz);
        return true;
    }

    if (strncasecmp(a, "SD ", 3) == 0) {
        const char *op = skip_ws(a + 3);
        if (strcasecmp(op, "ON") == 0) {
            bool ok = fic_log_ctrl_activate_sd(NULL);
            snprintf(out, out_sz, ok ? "SD log started" : "SD log unavailable (no SD card or low space)");
            return ok;
        }
        if (strcasecmp(op, "OFF") == 0) {
            fic_log_ctrl_deactivate_sd();
            snprintf(out, out_sz, "SD log stopped");
            return true;
        }
    }

    snprintf(out, out_sz, "Usage: LOGCFG [show | level <OFF|ERR|WARN|INFO|DBG|TRACE> [sd] [ttl_s] | mask <0xHEX|+CAT|-CAT> [sd] | sd <on|off>]");
    return false;
}

static bool cmd_logdump(const char *args, char *out, size_t out_sz)
{
    const char *a = skip_ws(args);
    size_t lines = (a && isdigit((unsigned char)a[0])) ? (size_t)strtoul(a, NULL, 10) : 40U;
    if (lines > 200U) {
        lines = 200U;
    }
    size_t n = fic_log_ctrl_dump_history(lines, out, out_sz);
    if (n == 0U) {
        snprintf(out, out_sz, "(empty ring)");
    }
    return true;
}

static bool cmd_ui(const char *args, char *out, size_t out_sz)
{
    const char *a = skip_ws(args);
    if (!a || a[0] == '\0' || strcasecmp(a, "LIST") == 0) {
        (void)fic_ui_sim_list_actions(out, out_sz);
        return true;
    }
    if (strncasecmp(a, "TILE ", 5) == 0) {
        const char *arg = skip_ws(a + 5);
        int idx = isdigit((unsigned char)arg[0]) ? atoi(arg) : -1;
        if (s_hooks.select_tile_cb != NULL && s_hooks.select_tile_cb(idx, arg)) {
            snprintf(out, out_sz, "tile=%s", arg);
            return true;
        }
        snprintf(out, out_sz, "tile switch failed (%s)", arg);
        return false;
    }
    if (strncasecmp(a, "ACT ", 4) == 0) {
        char act[32] = {0};
        const char *p = skip_ws(a + 4);
        size_t i = 0U;
        while (*p != '\0' && *p != ' ' && *p != '\t' && i + 1U < sizeof(act)) {
            act[i++] = *p++;
        }
        act[i] = '\0';
        const char *act_arg = skip_ws(p);
        return fic_ui_sim_exec_action(act, act_arg, out, out_sz);
    }
    if (strncasecmp(a, "TAP ", 4) == 0) {
        int x = -1, y = -1;
        unsigned hold = 80U;
        if (sscanf(a + 4, "%d %d %u", &x, &y, &hold) >= 2 &&
            fic_ui_sim_inject_tap((int16_t)x, (int16_t)y, (uint32_t)hold, millis())) {
            snprintf(out, out_sz, "tap queued x=%d y=%d hold_ms=%u", x, y, hold);
            return true;
        }
        snprintf(out, out_sz, "Usage: UI TAP <x> <y> [hold_ms]");
        return false;
    }
    if (strncasecmp(a, "SWIPE ", 6) == 0) {
        int x1 = -1, y1 = -1, x2 = -1, y2 = -1;
        unsigned ms = 240U;
        if (sscanf(a + 6, "%d %d %d %d %u", &x1, &y1, &x2, &y2, &ms) >= 4 &&
            fic_ui_sim_inject_swipe((int16_t)x1, (int16_t)y1, (int16_t)x2, (int16_t)y2, (uint32_t)ms, millis())) {
            snprintf(out, out_sz, "swipe queued %d,%d->%d,%d ms=%u", x1, y1, x2, y2, ms);
            return true;
        }
        snprintf(out, out_sz, "Usage: UI SWIPE <x1> <y1> <x2> <y2> [ms]");
        return false;
    }
    snprintf(out, out_sz, "Usage: UI <LIST | TILE <idx> | ACT <name> [arg] | TAP <x> <y> [ms] | SWIPE <x1> <y1> <x2> <y2> [ms]>");
    return false;
}

static bool cmd_shot(const char *args, char *out, size_t out_sz)
{
    (void)args;
    if (s_hooks.request_shot_cb == NULL) {
        snprintf(out, out_sz, "screenshot hook not configured");
        return false;
    }
    char path[96] = {0};
    uint32_t bytes = 0U;
    uint32_t ms = 0U;
    bool ok = s_hooks.request_shot_cb(path, sizeof(path), &bytes, &ms);
    if (ok) {
        fic_device_life_note_shot();
        snprintf(out, out_sz, "path=%s bytes=%lu ms=%lu", path, (unsigned long)bytes, (unsigned long)ms);
    } else {
        snprintf(out, out_sz, "screenshot failed");
    }
    return ok;
}

static bool cmd_ls(const char *args, char *out, size_t out_sz)
{
    const char *dir_p = skip_ws(args);
    if (!dir_p || dir_p[0] == '\0') {
        dir_p = "/";
    }
    if (s_hooks.list_dir_cb != NULL) {
        (void)s_hooks.list_dir_cb(dir_p, out, out_sz);
        return true;
    }
    fs::FS *fs = fic_fs_get_active();
    if (fs == NULL) {
        snprintf(out, out_sz, "no filesystem mounted");
        return false;
    }
    if (!fic_fs_lock(500U)) {
        snprintf(out, out_sz, "fs mutex busy");
        return false;
    }
    File d = fs->open(dir_p);
    if (!d || !d.isDirectory()) {
        if (d) d.close();
        fic_fs_unlock();
        snprintf(out, out_sz, "missing dir %s", dir_p);
        return false;
    }
    size_t w = (size_t)snprintf(out, out_sz, "LS %s:\n", dir_p);
    File f = d.openNextFile();
    while (f && (w + 64U) < out_sz) {
        w += (size_t)snprintf(out + w, out_sz - w, "  %s%s (%lu B)\n",
                              f.name(), f.isDirectory() ? "/" : "", (unsigned long)f.size());
        f.close();
        f = d.openNextFile();
    }
    if (f) f.close();
    d.close();
    fic_fs_unlock();
    return true;
}

static bool cmd_reboot(const char *args, char *out, size_t out_sz)
{
    (void)args;
    if (s_hooks.on_pre_reboot_cb != NULL) {
        s_hooks.on_pre_reboot_cb();
    }
    (void)fic_device_life_commit_nvs();
    fic_log_ctrl_flush();
    s_reboot_at_ms = millis() + 150U;
    s_reboot_armed = true;
    snprintf(out, out_sz, "REBOOT_SCHEDULED ms=150");
    return true;
}

static bool cmd_help(const char *args, char *out, size_t out_sz);

static const FicCmdDef_t kCoreCmds[] = {
    { "HELP",    "HELP", cmd_help },
    { "PING",    "PING", cmd_ping },
    { "VER",     "VER", cmd_ver },
    { "HEALTH",  "HEALTH", cmd_health },
    { "LIFE",    "LIFE", cmd_life },
    { "STACK",   "STACK", cmd_stack },
    { "I2C",     "I2C [SCAN|RECOVER]", cmd_i2c },
    { "LOGCFG",  "LOGCFG [show|level <L> [sd] [ttl]|mask <M> [sd]|sd <on|off>]", cmd_logcfg },
    { "LOGDUMP", "LOGDUMP [lines]", cmd_logdump },
    { "UI",      "UI <LIST|TILE <idx>|ACT <name>|TAP <x> <y>|SWIPE ...>", cmd_ui },
    { "SHOT",    "SHOT", cmd_shot },
    { "LS",      "LS [dir]", cmd_ls },
    { "REBOOT",  "REBOOT", cmd_reboot },
};

static bool cmd_help(const char *args, char *out, size_t out_sz)
{
    (void)args;
    size_t w = (size_t)snprintf(out, out_sz, "Core:");
    for (size_t i = 0U; i < sizeof(kCoreCmds) / sizeof(kCoreCmds[0]) && (w + 16U) < out_sz; i++) {
        w += (size_t)snprintf(out + w, out_sz - w, " %s", kCoreCmds[i].verb);
    }
    if (s_ext_cmds != NULL && s_ext_count > 0U && (w + 16U) < out_sz) {
        w += (size_t)snprintf(out + w, out_sz - w, " | Ext:");
        for (size_t i = 0U; i < s_ext_count && (w + 16U) < out_sz; i++) {
            if (s_ext_cmds[i].verb) {
                w += (size_t)snprintf(out + w, out_sz - w, " %s", s_ext_cmds[i].verb);
            }
        }
    }
    return true;
}

extern "C" void fic_cmd_init(const FicCmdHooks_t *hooks)
{
    if (hooks != NULL) {
        s_hooks = *hooks;
    } else {
        memset(&s_hooks, 0, sizeof(s_hooks));
    }
}

extern "C" void fic_cmd_register_ext(const FicCmdDef_t *ext_cmds, size_t ext_count)
{
    s_ext_cmds  = ext_cmds;
    s_ext_count = ext_cmds ? ext_count : 0U;
}

extern "C" bool fic_cmd_execute(const char *line, const char *src, char *out, size_t out_sz)
{
    if (!out || out_sz < 16U) {
        return false;
    }
    out[0] = '\0';
    const char *p = skip_ws(line);
    if (!p || p[0] == '\0') {
        snprintf(out, out_sz, "ERR cid=0 empty command\n");
        return false;
    }

    char verb[24] = {0};
    size_t vi = 0U;
    while (p[vi] != '\0' && p[vi] != ' ' && p[vi] != '\t' && p[vi] != '\r' && p[vi] != '\n') {
        if (vi + 1U < sizeof(verb)) {
            verb[vi] = p[vi];
        }
        vi++;
    }
    verb[(vi < sizeof(verb)) ? vi : (sizeof(verb) - 1U)] = '\0';
    const char *args = skip_ws(p + vi);

    const uint32_t cid = next_cid();
    const char *src_tag = (src && src[0]) ? src : "SER";
    if (s_hooks.on_remote_cmd_rx_cb != NULL && strcmp(src_tag, "SER") != 0) {
        s_hooks.on_remote_cmd_rx_cb(src_tag);
    }

    const FicCmdDef_t *match = NULL;
    for (size_t i = 0U; i < sizeof(kCoreCmds) / sizeof(kCoreCmds[0]); i++) {
        if (strcasecmp(verb, kCoreCmds[i].verb) == 0) {
            match = &kCoreCmds[i];
            break;
        }
    }
    if (match == NULL && s_ext_cmds != NULL) {
        for (size_t i = 0U; i < s_ext_count; i++) {
            if (s_ext_cmds[i].verb && strcasecmp(verb, s_ext_cmds[i].verb) == 0) {
                match = &s_ext_cmds[i];
                break;
            }
        }
    }

    if (match == NULL || match->handler == NULL) {
        char red_cmd[128];
        redact_cmd_for_log(p, red_cmd, sizeof(red_cmd));
        FIC_LOG_CMD("cid=%lu;src=%s;cmd=%s;res=ERR_UNKNOWN", (unsigned long)cid, src_tag, red_cmd);
        snprintf(out, out_sz, "ERR cid=%lu unknown command '%s' (type HELP)\n", (unsigned long)cid, verb);
        return false;
    }

    // Reserve 36 bytes at tail so deterministic "OK/ERR cid=<n>" status always fits
    const size_t body_cap = (out_sz > 48U) ? (out_sz - 36U) : out_sz;
    const bool ok = match->handler(args, out, body_cap);
    size_t blen = strlen(out);
    if (blen > 0U && out[blen - 1U] != '\n' && (blen + 1U) < out_sz) {
        out[blen++] = '\n';
        out[blen]   = '\0';
    }
    snprintf(out + blen, out_sz - blen, "%s cid=%lu\n", ok ? "OK" : "ERR", (unsigned long)cid);

    char red_cmd[128];
    redact_cmd_for_log(p, red_cmd, sizeof(red_cmd));
    FIC_LOG_CMD("cid=%lu;src=%s;cmd=%s;res=%s", (unsigned long)cid, src_tag, red_cmd, ok ? "OK" : "ERR");
    return ok;
}

extern "C" void fic_cmd_tick(void)
{
    fic_log_ctrl_tick();
    if (s_reboot_armed && (int32_t)(millis() - s_reboot_at_ms) >= 0) {
        s_reboot_armed = false;
        fic_log_ctrl_flush();
        esp_restart();
    }
}

void fic_cmd_poll_serial(Stream *s)
{
    if (s == NULL) {
        return;
    }
    while (s->available() > 0) {
        int c = s->read();
        if (c == '\r' || c == '\n') {
            if (s_ser_len > 0U) {
                s_ser_buf[s_ser_len] = '\0';
                char *rsp = (char *)heap_caps_malloc(4096U, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (rsp == NULL) {
                    char fallback[512];
                    (void)fic_cmd_execute(s_ser_buf, "SER", fallback, sizeof(fallback));
                    s->print(fallback);
                } else {
                    (void)fic_cmd_execute(s_ser_buf, "SER", rsp, 4096U);
                    s->print(rsp);
                    free(rsp);
                }
                s_ser_len = 0U;
            }
        } else if (c >= 32 && c < 127 && s_ser_len + 1U < sizeof(s_ser_buf)) {
            s_ser_buf[s_ser_len++] = (char)c;
        }
    }
}
