#include "fic_web_portal_internal.h"
#include "../diag/fic_log_ctrl.h"
#include "../storage/fic_fs_manager.h"

#include <algorithm>
#include <ctype.h>
#include <dirent.h>
#include <esp_heap_caps.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

SemaphoreHandle_t fic_web_portal_active_fs_mux(const FicWebPortalCfg_t *cfg)
{
    return (cfg != nullptr && cfg->fs_mux != NULL) ? cfg->fs_mux : fic_fs_get_mutex();
}

fs::FS *fic_web_portal_get_target_fs(const FicWebPortalCfg_t *cfg, const String &fs_param)
{
    if (cfg != nullptr) {
        if (fs_param == "sd" && cfg->primary_fs != nullptr) {
            return cfg->primary_fs;
        }
        if (cfg->fallback_fs != nullptr) {
            return cfg->fallback_fs;
        }
        if (cfg->primary_fs != nullptr) {
            return cfg->primary_fs;
        }
    }
    return fic_fs_get_active();
}

bool fic_web_portal_is_path_safe(const String &p)
{
    if (p.length() == 0U) return false;
    if (p.indexOf("..") >= 0) return false;
    if (p.indexOf('\\') >= 0) return false;
    for (size_t i = 0U; i < p.length(); i++) {
        uint8_t c = (uint8_t)p[i];
        if (c < 0x20U || c >= 0x7FU) {
            return false;
        }
    }
    return true;
}

bool fic_web_portal_is_active_log(const String &fs_param, const String &norm_path)
{
    if (fs_param != "sd") {
        return false;
    }
    FicLogStats_t st = {};
    fic_log_ctrl_get_stats(&st);
    return st.sd_active && (st.active_file[0] != '\0') &&
           (strcasecmp(norm_path.c_str(), st.active_file) == 0);
}

size_t fic_web_portal_json_escape(const char *src, char *dst, size_t dst_sz)
{
    if (!dst || dst_sz == 0U) {
        return 0U;
    }
    if (!src) {
        dst[0] = '\0';
        return 0U;
    }
    size_t w = 0U;
    for (const unsigned char *p = (const unsigned char *)src; *p != '\0' && (w + 1U) < dst_sz; p++) {
        const char *esc = nullptr;
        switch (*p) {
            case '"':  esc = "\\\""; break;
            case '\\': esc = "\\\\"; break;
            case '\b': esc = "\\b";  break;
            case '\f': esc = "\\f";  break;
            case '\n': esc = "\\n";  break;
            case '\r': esc = "\\r";  break;
            case '\t': esc = "\\t";  break;
            default: break;
        }
        if (esc != nullptr) {
            if ((w + 2U) >= dst_sz) break;
            dst[w++] = esc[0];
            dst[w++] = esc[1];
        } else if (*p < 0x20U) {
            if ((w + 6U) >= dst_sz) break;
            w += (size_t)snprintf(dst + w, dst_sz - w, "\\u%04X", (unsigned)*p);
        } else {
            dst[w++] = (char)*p;
        }
    }
    dst[w] = '\0';
    return w;
}

namespace {

static const size_t kMaxApiFiles    = 512U;
static const size_t kMaxBatchDelete = 128U;
static const int    kMaxRecurDepth  = 6;

struct ApiFileEntry {
    char   path[128];
    char   name[64];
    char   dt[24];
    size_t size;
    time_t mtime;
    bool   is_bmp;
    bool   is_protected;
    bool   is_critical;
};

struct DeleteIssue {
    char path[128];
    char reason[32];
};

struct JsonBuf {
    char  *buf;
    size_t cap;
    size_t len;

    void append_str(const char *s)
    {
        if (!buf || !s || len + 1U >= cap) return;
        size_t slen = strlen(s);
        size_t rem  = cap - len - 1U;
        if (slen > rem) slen = rem;
        memcpy(buf + len, s, slen);
        len += slen;
        buf[len] = '\0';
    }

    void append_fmt(const char *fmt, ...)
    {
        if (!buf || len + 1U >= cap) return;
        va_list args;
        va_start(args, fmt);
        int n = vsnprintf(buf + len, cap - len, fmt, args);
        va_end(args);
        if (n > 0) {
            size_t add = (size_t)n;
            if (len + add >= cap) {
                len = cap - 1U;
                buf[len] = '\0';
            } else {
                len += add;
            }
        }
    }

    void append_escaped(const char *s)
    {
        if (!buf || len + 1U >= cap) return;
        len += fic_web_portal_json_escape(s, buf + len, cap - len);
    }
};

void *psram_alloc(size_t sz)
{
    void *p = heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(sz);
}

bool ends_with_ci(const char *str, const char *suffix)
{
    if (!str || !suffix) return false;
    size_t sl = strlen(str);
    size_t xl = strlen(suffix);
    return (sl >= xl) && (strcasecmp(str + sl - xl, suffix) == 0);
}

bool is_critical_filename(const char *name, const FicWebPortalCfg_t *cfg)
{
    if (!name || name[0] == '\0') return false;
    if (strcasecmp(name, "settings.json") == 0) return true;
    if (cfg && cfg->mirror_filename && cfg->mirror_filename[0] != '\0' &&
        strcasecmp(name, cfg->mirror_filename) == 0) {
        return true;
    }
    return false;
}

bool read_digits(const char *p, size_t count, int *out_val)
{
    int v = 0;
    for (size_t i = 0U; i < count; i++) {
        if (!isdigit((unsigned char)p[i])) return false;
        v = v * 10 + (p[i] - '0');
    }
    *out_val = v;
    return true;
}

bool build_tm_result(int y, int m, int d, int h, int mn, int s, time_t *out_t, char *out_dt, size_t out_sz)
{
    if (y < 2020 || m < 1 || m > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mn < 0 || mn > 59 || s < 0 || s > 59) {
        return false;
    }
    struct tm tm_buf = {};
    tm_buf.tm_year = y - 1900;
    tm_buf.tm_mon  = m - 1;
    tm_buf.tm_mday = d;
    tm_buf.tm_hour = h;
    tm_buf.tm_min  = mn;
    tm_buf.tm_sec  = s;
    *out_t = mktime(&tm_buf);
    snprintf(out_dt, out_sz, "%04d-%02d-%02d %02d:%02d:%02d", y, m, d, h, mn, s);
    return true;
}

bool parse_filename_dt(const char *name, time_t *out_t, char *out_dt, size_t out_sz)
{
    if (!name) return false;
    const size_t len = strlen(name);
    for (size_t i = 0U; i < len; i++) {
        int y = 0, m = 0, d = 0, h = 0, mn = 0, s = 0;
        if (i + 19U <= len && name[i + 4] == '-' && name[i + 7] == '-' &&
            name[i + 10] == '_' && name[i + 13] == '-' && name[i + 16] == '-' &&
            read_digits(name + i, 4U, &y) && read_digits(name + i + 5, 2U, &m) &&
            read_digits(name + i + 8, 2U, &d) && read_digits(name + i + 11, 2U, &h) &&
            read_digits(name + i + 14, 2U, &mn) && read_digits(name + i + 17, 2U, &s)) {
            if (build_tm_result(y, m, d, h, mn, s, out_t, out_dt, out_sz)) return true;
        }
        if (i + 15U <= len && name[i + 8] == '_' &&
            read_digits(name + i, 4U, &y) && read_digits(name + i + 4, 2U, &m) &&
            read_digits(name + i + 6, 2U, &d) && read_digits(name + i + 9, 2U, &h) &&
            read_digits(name + i + 11, 2U, &mn) && read_digits(name + i + 13, 2U, &s)) {
            if (build_tm_result(y, m, d, h, mn, s, out_t, out_dt, out_sz)) return true;
        }
    }
    return false;
}

bool resolve_strict_fs(const FicWebPortalCfg_t *cfg,
                       const String &fs_param,
                       fs::FS **fs_out,
                       const char **vfs_out,
                       const char **label_out)
{
    if (fs_param == "sd") {
        *fs_out    = cfg ? cfg->primary_fs : nullptr;
        *vfs_out   = (cfg && cfg->primary_vfs_path) ? cfg->primary_vfs_path : "/sdcard";
        *label_out = (cfg && cfg->primary_label)    ? cfg->primary_label    : "Primary Storage";
        return true;
    }
    if (fs_param == "ffat") {
        *fs_out    = cfg ? cfg->fallback_fs : nullptr;
        *vfs_out   = (cfg && cfg->fallback_vfs_path) ? cfg->fallback_vfs_path : "/ffat";
        *label_out = (cfg && cfg->fallback_label)    ? cfg->fallback_label    : "Internal Flash (FFat)";
        return true;
    }
    return false;
}

void collect_api_files(ApiFileEntry *entries,
                       size_t *count,
                       size_t max_entries,
                       const char *vfs_base,
                       const char *rel_sub,
                       int depth,
                       const String &fs_param,
                       const FicWebPortalCfg_t *cfg)
{
    if (!vfs_base || vfs_base[0] == '\0' || depth > kMaxRecurDepth || *count >= max_entries) {
        return;
    }
    char full_dir[160];
    snprintf(full_dir, sizeof(full_dir), "%s%s", vfs_base, rel_sub);
    DIR *dir = opendir(full_dir);
    if (!dir) {
        return;
    }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL && *count < max_entries) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        char item_vfs[256];
        char item_rel[160];
        snprintf(item_vfs, sizeof(item_vfs), "%s/%s", full_dir, ent->d_name);
        if (rel_sub[0] == '\0') {
            snprintf(item_rel, sizeof(item_rel), "/%s", ent->d_name);
        } else {
            snprintf(item_rel, sizeof(item_rel), "%s/%s", rel_sub, ent->d_name);
        }

        struct stat st;
        if (stat(item_vfs, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                collect_api_files(entries, count, max_entries, vfs_base, item_rel, depth + 1, fs_param, cfg);
            } else if (S_ISREG(st.st_mode)) {
                ApiFileEntry &e = entries[*count];
                memset(&e, 0, sizeof(e));
                snprintf(e.path, sizeof(e.path), "%s", item_rel);
                snprintf(e.name, sizeof(e.name), "%s", ent->d_name);
                e.size         = (size_t)st.st_size;
                e.is_bmp       = ends_with_ci(ent->d_name, ".bmp");
                e.is_critical  = is_critical_filename(ent->d_name, cfg);
                e.is_protected = fic_web_portal_is_active_log(fs_param, String(e.path));
                if (!parse_filename_dt(ent->d_name, &e.mtime, e.dt, sizeof(e.dt))) {
                    if (st.st_mtime > 946684800) {
                        e.mtime = st.st_mtime;
                        struct tm tm_buf = {};
                        localtime_r(&st.st_mtime, &tm_buf);
                        strftime(e.dt, sizeof(e.dt), "%Y-%m-%d %H:%M:%S", &tm_buf);
                    } else {
                        e.mtime = 0;
                        snprintf(e.dt, sizeof(e.dt), "-");
                    }
                }
                (*count)++;
            }
        }
    }
    closedir(dir);
}

const char *skip_ws(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
        p++;
    }
    return p;
}

bool parse_json_string(const char *p, const char *end, char *out, size_t out_sz, const char **next_p)
{
    if (p >= end || *p != '"') return false;
    p++;
    size_t w = 0U;
    while (p < end && *p != '"') {
        char c = *p++;
        if (c == '\\' && p < end) {
            char esc = *p++;
            switch (esc) {
                case '"':  c = '"';  break;
                case '\\': c = '\\'; break;
                case '/':  c = '/';  break;
                case 't':  c = '\t'; break;
                case 'r':  c = '\r'; break;
                case 'n':  c = '\n'; break;
                default:   c = esc;  break;
            }
        }
        if (out && (w + 1U) < out_sz) {
            out[w++] = c;
        }
    }
    if (out && out_sz > 0U) {
        out[w] = '\0';
    }
    if (p >= end || *p != '"') return false;
    *next_p = p + 1;
    return true;
}

bool parse_json_array(const char *p,
                      const char *end,
                      char (*paths)[128],
                      size_t max_paths,
                      size_t *count_out,
                      bool *too_many_out)
{
    p = skip_ws(p, end);
    if (p >= end || *p != '[') return false;
    p++;
    while (p < end) {
        p = skip_ws(p, end);
        if (p >= end) return false;
        if (*p == ']') return true;
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p != '"') return false;
        char item[128] = {0};
        if (!parse_json_string(p, end, item, sizeof(item), &p)) return false;
        if (item[0] != '\0') {
            if (*count_out >= max_paths) {
                *too_many_out = true;
                return true;
            }
            snprintf(paths[*count_out], 128U, "%s", item);
            (*count_out)++;
        }
    }
    return false;
}

bool parse_delete_payload(WebServer *server,
                          String &fs_out,
                          char (*paths)[128],
                          size_t max_paths,
                          size_t *count_out,
                          bool *too_many_out)
{
    *count_out    = 0U;
    *too_many_out = false;
    String body;
    if (server->hasArg("plain")) {
        body = server->arg("plain");
    } else if (server->hasArg("files")) {
        body = server->arg("files");
    } else if (server->hasArg("paths")) {
        body = server->arg("paths");
    }
    body.trim();
    if (body.length() == 0U) {
        return true;
    }

    const char *p   = body.c_str();
    const char *end = p + body.length();
    if (*p == '[') {
        return parse_json_array(p, end, paths, max_paths, count_out, too_many_out);
    }
    if (*p == '{') {
        p++;
        while (p < end) {
            p = skip_ws(p, end);
            if (p >= end || *p == '}') break;
            if (*p == ',') { p++; continue; }
            if (*p != '"') return false;
            char key[24] = {0};
            if (!parse_json_string(p, end, key, sizeof(key), &p)) return false;
            p = skip_ws(p, end);
            if (p >= end || *p != ':') return false;
            p = skip_ws(p + 1, end);
            if (strcmp(key, "fs") == 0 && *p == '"') {
                char fs_val[16] = {0};
                if (!parse_json_string(p, end, fs_val, sizeof(fs_val), &p)) return false;
                if (fs_val[0] != '\0') fs_out = String(fs_val);
            } else if ((strcmp(key, "files") == 0 || strcmp(key, "paths") == 0) && *p == '[') {
                if (!parse_json_array(p, end, paths, max_paths, count_out, too_many_out)) return false;
                const char *rb = strchr(p, ']');
                p = rb ? (rb + 1) : end;
            } else if (*p == '"') {
                if (!parse_json_string(p, end, nullptr, 0U, &p)) return false;
            } else {
                while (p < end && *p != ',' && *p != '}') p++;
            }
        }
        return true;
    }

    while (p < end) {
        while (p < end && (*p == '\r' || *p == '\n' || *p == ' ' || *p == '\t')) p++;
        if (p >= end) break;
        const char *eol = p;
        while (eol < end && *eol != '\r' && *eol != '\n') eol++;
        size_t len = (size_t)(eol - p);
        while (len > 0U && (p[len - 1U] == ' ' || p[len - 1U] == '\t')) len--;
        if (len > 0U) {
            if (*count_out >= max_paths) {
                *too_many_out = true;
                return true;
            }
            size_t copy_len = (len < 127U) ? len : 127U;
            memcpy(paths[*count_out], p, copy_len);
            paths[*count_out][copy_len] = '\0';
            (*count_out)++;
        }
        p = eol;
    }
    return true;
}

void send_json_psram(WebServer *server, int code, const char *buf, size_t len)
{
    server->send_P(code, "application/json; charset=utf-8", buf, len);
}

void handle_api_files(WebServer *server, const FicWebPortalCfg_t *cfg)
{
    String fs_param = server->hasArg("fs") ? server->arg("fs") : String((cfg && cfg->primary_fs) ? "sd" : "ffat");
    fs::FS *target_fs = nullptr;
    const char *vfs_path = "";
    const char *label = "";
    if (!resolve_strict_fs(cfg, fs_param, &target_fs, &vfs_path, &label)) {
        server->send(400, "application/json; charset=utf-8", "{\"error\":\"Invalid fs parameter\"}");
        return;
    }

    FicLogStats_t log_st = {};
    fic_log_ctrl_get_stats(&log_st);
    const char *active_log = (fs_param == "sd" && log_st.sd_active) ? log_st.active_file : "";

    if (!target_fs) {
        char buf[384];
        JsonBuf jb{buf, sizeof(buf), 0U};
        jb.append_str("{\"fs\":\"");
        jb.append_escaped(fs_param.c_str());
        jb.append_str("\",\"label\":\"");
        jb.append_escaped(label);
        jb.append_str("\",\"vfs\":\"");
        jb.append_escaped(vfs_path);
        jb.append_str("\",\"mounted\":false,\"total_bytes\":0,\"free_bytes\":0,\"active_log\":\"\",\"count\":0,\"files\":[]}");
        server->send_P(200, "application/json; charset=utf-8", jb.buf, jb.len);
        return;
    }

    size_t max_entries = kMaxApiFiles;
    ApiFileEntry *entries = (ApiFileEntry *)heap_caps_malloc(max_entries * sizeof(ApiFileEntry),
                                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!entries) {
        max_entries = 64U;
        entries = (ApiFileEntry *)malloc(max_entries * sizeof(ApiFileEntry));
    }
    if (!entries) {
        server->send(503, "application/json; charset=utf-8", "{\"error\":\"Out of memory\"}");
        return;
    }

    SemaphoreHandle_t mux = fic_web_portal_active_fs_mux(cfg);
    if (mux && xSemaphoreTake(mux, pdMS_TO_TICKS(500)) != pdTRUE) {
        free(entries);
        server->send(503, "application/json; charset=utf-8", "{\"error\":\"Storage busy\"}");
        return;
    }

    uint64_t total_bytes = 0ULL;
    uint64_t free_bytes  = 0ULL;
    (void)fic_fs_get_space_bytes(vfs_path, &total_bytes, &free_bytes);

    size_t count = 0U;
    collect_api_files(entries, &count, max_entries, vfs_path, "", 0, fs_param, cfg);
    if (mux) xSemaphoreGive(mux);

    std::sort(entries, entries + count, [](const ApiFileEntry &a, const ApiFileEntry &b) {
        if (a.mtime != b.mtime) return a.mtime > b.mtime;
        return strcmp(a.path, b.path) > 0;
    });

    size_t json_cap = 512U + count * 320U;
    if (json_cap < 4096U) json_cap = 4096U;
    if (json_cap > 131072U) json_cap = 131072U;
    char *json_buf = (char *)psram_alloc(json_cap);
    if (!json_buf) {
        free(entries);
        server->send(503, "application/json; charset=utf-8", "{\"error\":\"Out of memory\"}");
        return;
    }

    JsonBuf jb{json_buf, json_cap, 0U};
    jb.append_str("{\"fs\":\"");
    jb.append_escaped(fs_param.c_str());
    jb.append_str("\",\"label\":\"");
    jb.append_escaped(label);
    jb.append_str("\",\"vfs\":\"");
    jb.append_escaped(vfs_path);
    jb.append_fmt("\",\"mounted\":true,\"total_bytes\":%llu,\"free_bytes\":%llu,\"active_log\":\"",
                  (unsigned long long)total_bytes, (unsigned long long)free_bytes);
    jb.append_escaped(active_log);
    jb.append_fmt("\",\"count\":%u,\"files\":[", (unsigned)count);

    for (size_t i = 0U; i < count; i++) {
        const ApiFileEntry &e = entries[i];
        if (jb.len + 320U >= jb.cap) break;
        if (i > 0U) jb.append_str(",");
        jb.append_str("{\"path\":\"");
        jb.append_escaped(e.path);
        jb.append_str("\",\"name\":\"");
        jb.append_escaped(e.name);
        jb.append_fmt("\",\"size\":%u,\"mtime\":%lu,\"dt\":\"",
                      (unsigned)e.size, (unsigned long)e.mtime);
        jb.append_escaped(e.dt);
        jb.append_fmt("\",\"is_bmp\":%s,\"protected\":%s,\"critical\":%s}",
                      e.is_bmp ? "true" : "false",
                      e.is_protected ? "true" : "false",
                      e.is_critical ? "true" : "false");
    }
    jb.append_str("]}");

    send_json_psram(server, 200, jb.buf, jb.len);
    free(json_buf);
    free(entries);
}

void handle_api_files_delete(WebServer *server, const FicWebPortalCfg_t *cfg)
{
    char lock_reason[96] = {0};
    if (cfg && cfg->is_write_locked_cb != nullptr && cfg->is_write_locked_cb(lock_reason, sizeof(lock_reason))) {
        fic_web_portal_log("[WIFI] Blocked batch delete (%s)\n", lock_reason);
        char buf[192];
        JsonBuf jb{buf, sizeof(buf), 0U};
        jb.append_str("{\"error\":\"Storage locked\",\"reason\":\"");
        jb.append_escaped(lock_reason[0] ? lock_reason : "active field operation");
        jb.append_str("\"}");
        send_json_psram(server, 423, jb.buf, jb.len);
        return;
    }

    char (*req_paths)[128] = (char (*)[128])psram_alloc(kMaxBatchDelete * 128U);
    char (*deleted)[128]   = (char (*)[128])psram_alloc(kMaxBatchDelete * 128U);
    DeleteIssue *skipped   = (DeleteIssue *)psram_alloc(kMaxBatchDelete * sizeof(DeleteIssue));
    DeleteIssue *errors    = (DeleteIssue *)psram_alloc(kMaxBatchDelete * sizeof(DeleteIssue));
    if (!req_paths || !deleted || !skipped || !errors) {
        free(req_paths); free(deleted); free(skipped); free(errors);
        server->send(503, "application/json; charset=utf-8", "{\"error\":\"Out of memory\"}");
        return;
    }

    String fs_param = server->hasArg("fs") ? server->arg("fs") : String((cfg && cfg->primary_fs) ? "sd" : "ffat");
    size_t req_count = 0U;
    bool too_many = false;
    if (!parse_delete_payload(server, fs_param, req_paths, kMaxBatchDelete, &req_count, &too_many)) {
        free(req_paths); free(deleted); free(skipped); free(errors);
        server->send(400, "application/json; charset=utf-8", "{\"error\":\"Malformed delete payload\"}");
        return;
    }
    if (too_many) {
        free(req_paths); free(deleted); free(skipped); free(errors);
        server->send(400, "application/json; charset=utf-8", "{\"error\":\"Too many files in batch (max 128)\"}");
        return;
    }
    if (req_count == 0U) {
        free(req_paths); free(deleted); free(skipped); free(errors);
        server->send(400, "application/json; charset=utf-8", "{\"error\":\"No files specified\"}");
        return;
    }

    fs::FS *target_fs = nullptr;
    const char *vfs_path = "";
    const char *label = "";
    if (!resolve_strict_fs(cfg, fs_param, &target_fs, &vfs_path, &label)) {
        free(req_paths); free(deleted); free(skipped); free(errors);
        server->send(400, "application/json; charset=utf-8", "{\"error\":\"Invalid fs parameter\"}");
        return;
    }
    if (!target_fs) {
        free(req_paths); free(deleted); free(skipped); free(errors);
        server->send(503, "application/json; charset=utf-8", "{\"error\":\"Storage not mounted\"}");
        return;
    }

    size_t del_cnt = 0U, skip_cnt = 0U, err_cnt = 0U;
    SemaphoreHandle_t mux = fic_web_portal_active_fs_mux(cfg);

    for (size_t i = 0U; i < req_count; i++) {
        String p(req_paths[i]);
        p.trim();
        if (!fic_web_portal_is_path_safe(p)) {
            snprintf(errors[err_cnt].path, sizeof(errors[err_cnt].path), "%s", req_paths[i]);
            snprintf(errors[err_cnt].reason, sizeof(errors[err_cnt].reason), "invalid_path");
            err_cnt++;
            continue;
        }
        if (!p.startsWith("/")) p = "/" + p;
        if (p == "/") {
            snprintf(errors[err_cnt].path, sizeof(errors[err_cnt].path), "%s", p.c_str());
            snprintf(errors[err_cnt].reason, sizeof(errors[err_cnt].reason), "invalid_path");
            err_cnt++;
            continue;
        }
        if (fic_web_portal_is_active_log(fs_param, p)) {
            snprintf(skipped[skip_cnt].path, sizeof(skipped[skip_cnt].path), "%s", p.c_str());
            snprintf(skipped[skip_cnt].reason, sizeof(skipped[skip_cnt].reason), "protected_active_log");
            skip_cnt++;
            continue;
        }
        if (mux && xSemaphoreTake(mux, pdMS_TO_TICKS(500)) != pdTRUE) {
            snprintf(errors[err_cnt].path, sizeof(errors[err_cnt].path), "%s", p.c_str());
            snprintf(errors[err_cnt].reason, sizeof(errors[err_cnt].reason), "fs_busy");
            err_cnt++;
            continue;
        }
        const bool exists = target_fs->exists(p);
        const bool ok     = exists ? target_fs->remove(p) : false;
        if (mux) xSemaphoreGive(mux);

        if (!exists) {
            snprintf(errors[err_cnt].path, sizeof(errors[err_cnt].path), "%s", p.c_str());
            snprintf(errors[err_cnt].reason, sizeof(errors[err_cnt].reason), "not_found");
            err_cnt++;
        } else if (ok) {
            snprintf(deleted[del_cnt], 128U, "%s", p.c_str());
            del_cnt++;
        } else {
            snprintf(errors[err_cnt].path, sizeof(errors[err_cnt].path), "%s", p.c_str());
            snprintf(errors[err_cnt].reason, sizeof(errors[err_cnt].reason), "remove_failed");
            err_cnt++;
        }
        if ((i & 3U) == 3U) {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }

    size_t rsp_cap = 512U + req_count * 220U;
    if (rsp_cap < 4096U) rsp_cap = 4096U;
    char *rsp_buf = (char *)psram_alloc(rsp_cap);
    if (rsp_buf) {
        JsonBuf jb{rsp_buf, rsp_cap, 0U};
        jb.append_str("{\"fs\":\"");
        jb.append_escaped(fs_param.c_str());
        jb.append_fmt("\",\"deleted_count\":%u,\"skipped_count\":%u,\"error_count\":%u,\"deleted\":[",
                      (unsigned)del_cnt, (unsigned)skip_cnt, (unsigned)err_cnt);
        for (size_t i = 0U; i < del_cnt; i++) {
            if (i > 0U) jb.append_str(",");
            jb.append_str("\"");
            jb.append_escaped(deleted[i]);
            jb.append_str("\"");
        }
        jb.append_str("],\"skipped\":[");
        for (size_t i = 0U; i < skip_cnt; i++) {
            if (i > 0U) jb.append_str(",");
            jb.append_str("{\"path\":\"");
            jb.append_escaped(skipped[i].path);
            jb.append_str("\",\"reason\":\"");
            jb.append_escaped(skipped[i].reason);
            jb.append_str("\"}");
        }
        jb.append_str("],\"errors\":[");
        for (size_t i = 0U; i < err_cnt; i++) {
            if (i > 0U) jb.append_str(",");
            jb.append_str("{\"path\":\"");
            jb.append_escaped(errors[i].path);
            jb.append_str("\",\"reason\":\"");
            jb.append_escaped(errors[i].reason);
            jb.append_str("\"}");
        }
        jb.append_str("]}");
        send_json_psram(server, 200, jb.buf, jb.len);
        free(rsp_buf);
    } else {
        server->send(503, "application/json; charset=utf-8", "{\"error\":\"Out of memory\"}");
    }

    free(req_paths);
    free(deleted);
    free(skipped);
    free(errors);
}

} // namespace

void fic_web_portal_files_register(WebServer *server, const FicWebPortalCfg_t *cfg)
{
    if (!server || !cfg) {
        return;
    }
    server->on("/api/files", HTTP_GET, [server, cfg]() {
        handle_api_files(server, cfg);
    });
    server->on("/api/files/delete", HTTP_POST, [server, cfg]() {
        handle_api_files_delete(server, cfg);
    });
}
