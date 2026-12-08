#include "fic_log_format.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int ci_cmp(const char *a, const char *b)
{
    if (!a || !b) {
        return -1;
    }
    while (*a != '\0' && *b != '\0') {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) {
            return ca - cb;
        }
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static bool ci_contains_n(const char *hay, size_t hay_len, const char *needle)
{
    if (!hay || !needle || needle[0] == '\0') {
        return false;
    }
    const size_t nlen = strlen(needle);
    if (hay_len < nlen) {
        return false;
    }
    for (size_t i = 0U; i + nlen <= hay_len; i++) {
        bool match = true;
        for (size_t j = 0U; j < nlen; j++) {
            if (tolower((unsigned char)hay[i + j]) != tolower((unsigned char)needle[j])) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

static bool key_is_sensitive(const char *key, size_t key_len)
{
    if (!key || key_len == 0U) {
        return false;
    }
    if (ci_contains_n(key, key_len, "hotkey") ||
        ci_contains_n(key, key_len, "key_id") ||
        ci_contains_n(key, key_len, "fs_key")) {
        return false;
    }
    return ci_contains_n(key, key_len, "pass") ||
           ci_contains_n(key, key_len, "pwd") ||
           ci_contains_n(key, key_len, "token") ||
           ci_contains_n(key, key_len, "secret") ||
           ci_contains_n(key, key_len, "key");
}

extern "C" const char *fic_log_rec_type_str(FicLogRecType_t t)
{
    switch (t) {
        case FIC_REC_HDR:  return "HDR";
        case FIC_REC_LIFE: return "LIFE";
        case FIC_REC_FLT:  return "FLT";
        case FIC_REC_EVT:  return "EVT";
        case FIC_REC_AGG:  return "AGG";
        case FIC_REC_CMD:  return "CMD";
        case FIC_REC_DBG:  return "DBG";
        case FIC_REC_RAW:  return "RAW";
        default:           return "RAW";
    }
}

extern "C" const char *fic_log_level_str(FicLogLevel_t lvl)
{
    switch (lvl) {
        case FIC_LVL_OFF:   return "OFF";
        case FIC_LVL_ERR:   return "ERR";
        case FIC_LVL_WARN:  return "WARN";
        case FIC_LVL_INFO:  return "INFO";
        case FIC_LVL_DBG:   return "DBG";
        case FIC_LVL_TRACE: return "TRACE";
        default:            return "INFO";
    }
}

extern "C" const char *fic_log_cat_str(FicLogCat_t cat)
{
    switch (cat) {
        case FIC_CAT_SYS:   return "SYS";
        case FIC_CAT_I2C:   return "I2C";
        case FIC_CAT_DISP:  return "DISP";
        case FIC_CAT_TOUCH: return "TOUCH";
        case FIC_CAT_UI:    return "UI";
        case FIC_CAT_SENS:  return "SENS";
        case FIC_CAT_STOR:  return "STOR";
        case FIC_CAT_NET:   return "NET";
        case FIC_CAT_BLE:   return "BLE";
        case FIC_CAT_CMD:   return "CMD";
        case FIC_CAT_APP0:  return "APP0";
        case FIC_CAT_APP1:  return "APP1";
        case FIC_CAT_APP2:  return "APP2";
        case FIC_CAT_APP3:  return "APP3";
        case FIC_CAT_APP4:  return "APP4";
        case FIC_CAT_APP5:  return "APP5";
        default:            return "SYS";
    }
}

extern "C" bool fic_log_parse_level(const char *s, FicLogLevel_t *out)
{
    if (!s || !out) {
        return false;
    }
    if (ci_cmp(s, "OFF") == 0)   { *out = FIC_LVL_OFF;   return true; }
    if (ci_cmp(s, "ERR") == 0)   { *out = FIC_LVL_ERR;   return true; }
    if (ci_cmp(s, "ERROR") == 0) { *out = FIC_LVL_ERR;   return true; }
    if (ci_cmp(s, "WARN") == 0)  { *out = FIC_LVL_WARN;  return true; }
    if (ci_cmp(s, "INFO") == 0)  { *out = FIC_LVL_INFO;  return true; }
    if (ci_cmp(s, "DBG") == 0)   { *out = FIC_LVL_DBG;   return true; }
    if (ci_cmp(s, "DEBUG") == 0) { *out = FIC_LVL_DBG;   return true; }
    if (ci_cmp(s, "TRACE") == 0) { *out = FIC_LVL_TRACE; return true; }
    return false;
}

extern "C" bool fic_log_parse_cat(const char *s, uint16_t *bit_out)
{
    if (!s || !bit_out) {
        return false;
    }
    for (uint16_t i = 0U; i < 16U; i++) {
        if (ci_cmp(s, fic_log_cat_str((FicLogCat_t)i)) == 0) {
            *bit_out = (uint16_t)(1U << i);
            return true;
        }
    }
    return false;
}

static inline char sanitize_ascii_char(unsigned char c, bool replace_semicolon)
{
    if (c == '|') {
        return '/';
    }
    if (replace_semicolon && c == ';') {
        return ',';
    }
    if (c == '\r' || c == '\n' || c == '\t') {
        return ' ';
    }
    if (c >= 32U && c <= 126U) {
        return (char)c;
    }
    return '?';
}

static size_t append_sanitized_redacted_payload(const char *in, char *dst, size_t max_chars)
{
    if (!dst || max_chars == 0U || !in || in[0] == '\0') {
        return 0U;
    }

    size_t w = 0U;
    const char *p = in;
    while (*p != '\0' && w < max_chars) {
        const char *semi = strchr(p, ';');
        const size_t seg_len = semi ? (size_t)(semi - p) : strlen(p);
        const char *eq = (const char *)memchr(p, '=', seg_len);

        if (w > 0U && w < max_chars) {
            dst[w++] = ';';
        }

        if (eq != NULL && key_is_sensitive(p, (size_t)(eq - p))) {
            const size_t klen = (size_t)(eq - p) + 1U;
            for (size_t i = 0U; i < klen && w < max_chars; i++) {
                dst[w++] = sanitize_ascii_char((unsigned char)p[i], false);
            }
            const char *stars = "***";
            for (size_t s = 0U; stars[s] != '\0' && w < max_chars; s++) {
                dst[w++] = stars[s];
            }
        } else {
            for (size_t i = 0U; i < seg_len && w < max_chars; i++) {
                dst[w++] = sanitize_ascii_char((unsigned char)p[i], false);
            }
        }

        if (!semi) {
            break;
        }
        p = semi + 1;
    }
    return w;
}

extern "C" size_t fic_log_sanitize_str(const char *in, char *out, size_t out_sz, bool replace_semicolon)
{
    if (!out || out_sz == 0U) {
        return 0U;
    }
    if (!in) {
        out[0] = '\0';
        return 0U;
    }

    size_t w = 0U;
    for (size_t i = 0U; in[i] != '\0' && (w + 1U) < out_sz; i++) {
        out[w++] = sanitize_ascii_char((unsigned char)in[i], replace_semicolon);
    }
    out[w] = '\0';
    return w;
}

extern "C" size_t fic_log_redact_kv_payload(const char *in, char *out, size_t out_sz)
{
    if (!out || out_sz == 0U) {
        return 0U;
    }
    if (!in || in[0] == '\0') {
        out[0] = '\0';
        return 0U;
    }

    size_t w = 0U;
    const char *p = in;
    while (*p != '\0' && (w + 1U) < out_sz) {
        const char *semi = strchr(p, ';');
        const size_t seg_len = semi ? (size_t)(semi - p) : strlen(p);
        const char *eq = (const char *)memchr(p, '=', seg_len);

        if (w > 0U && (w + 1U) < out_sz) {
            out[w++] = ';';
        }

        if (eq != NULL && key_is_sensitive(p, (size_t)(eq - p))) {
            const size_t klen = (size_t)(eq - p) + 1U;
            size_t copy_k = (klen < (out_sz - 1U - w)) ? klen : (out_sz - 1U - w);
            memcpy(out + w, p, copy_k);
            w += copy_k;
            const char *stars = "***";
            for (size_t s = 0U; stars[s] != '\0' && (w + 1U) < out_sz; s++) {
                out[w++] = stars[s];
            }
        } else {
            size_t copy_n = (seg_len < (out_sz - 1U - w)) ? seg_len : (out_sz - 1U - w);
            memcpy(out + w, p, copy_n);
            w += copy_n;
        }

        if (!semi) {
            break;
        }
        p = semi + 1;
    }
    out[w] = '\0';
    return w;
}

extern "C" size_t fic_log_format_l1(char *out, size_t out_sz, const FicLogRecordMeta_t *meta, const char *payload)
{
    if (!out || out_sz < 32U || !meta) {
        return 0U;
    }

    char ts_clean[40];
    char app_clean[16];
    char fw_clean[24];
    char cat_clean[16];

    fic_log_sanitize_str(meta->ts_utc ? meta->ts_utc : "BOOT+00000.000s", ts_clean, sizeof(ts_clean), true);
    fic_log_sanitize_str(meta->app ? meta->app : "FIC", app_clean, sizeof(app_clean), true);
    fic_log_sanitize_str(meta->fw ? meta->fw : "0.0.0", fw_clean, sizeof(fw_clean), true);

    const char *cat_raw = (meta->cat_override && meta->cat_override[0] != '\0')
                              ? meta->cat_override
                              : fic_log_cat_str(meta->cat);
    fic_log_sanitize_str(cat_raw, cat_clean, sizeof(cat_clean), true);

    char off_str[12];
    if (meta->utc_off_valid) {
        snprintf(off_str, sizeof(off_str), "%d", (int)meta->utc_off_min);
    } else {
        snprintf(off_str, sizeof(off_str), "UNK");
    }

    int hdr_len = snprintf(out, out_sz, "%s|%lu|%s|%s|%s|%s|%s|%s|%s|",
                           FIC_LOG_SCHEMA_VER_STR,
                           (unsigned long)meta->seq,
                           ts_clean,
                           off_str,
                           app_clean,
                           fw_clean,
                           fic_log_rec_type_str(meta->rec_type),
                           fic_log_level_str(meta->level),
                           cat_clean);
    if (hdr_len < 0) {
        out[0] = '\0';
        return 0U;
    }
    size_t pos = (size_t)hdr_len;
    if (pos + 2U >= out_sz) {
        out[out_sz - 2U] = '\n';
        out[out_sz - 1U] = '\0';
        return out_sz - 1U;
    }

    // Stream payload directly into out while preserving ';' and redacting sensitive k=v values
    const size_t avail_pay = out_sz - pos - 2U;
    pos += append_sanitized_redacted_payload(payload ? payload : "", out + pos, avail_pay);
    out[pos++] = '\n';
    out[pos] = '\0';
    return pos;
}
