#ifndef FIC_LOG_FORMAT_H
#define FIC_LOG_FORMAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FIC_LOG_SCHEMA_VER_STR "L1"

typedef enum {
    FIC_REC_HDR  = 0,
    FIC_REC_LIFE = 1,
    FIC_REC_FLT  = 2,
    FIC_REC_EVT  = 3,
    FIC_REC_AGG  = 4,
    FIC_REC_CMD  = 5,
    FIC_REC_DBG  = 6,
    FIC_REC_RAW  = 7,
    FIC_REC_COUNT
} FicLogRecType_t;

typedef enum {
    FIC_LVL_OFF   = 0,
    FIC_LVL_ERR   = 1,
    FIC_LVL_WARN  = 2,
    FIC_LVL_INFO  = 3,
    FIC_LVL_DBG   = 4,
    FIC_LVL_TRACE = 5
} FicLogLevel_t;

typedef enum {
    FIC_CAT_SYS   = 0,
    FIC_CAT_I2C   = 1,
    FIC_CAT_DISP  = 2,
    FIC_CAT_TOUCH = 3,
    FIC_CAT_UI    = 4,
    FIC_CAT_SENS  = 5,
    FIC_CAT_STOR  = 6,
    FIC_CAT_NET   = 7,
    FIC_CAT_BLE   = 8,
    FIC_CAT_CMD   = 9,
    FIC_CAT_APP0  = 10,
    FIC_CAT_APP1  = 11,
    FIC_CAT_APP2  = 12,
    FIC_CAT_APP3  = 13,
    FIC_CAT_APP4  = 14,
    FIC_CAT_APP5  = 15
} FicLogCat_t;

#define FIC_CAT_MASK(c)          ((uint16_t)(1U << (uint16_t)(c)))
#define FIC_CAT_MASK_ALL         ((uint16_t)0xFFFFU)
#define FIC_CAT_MASK_CORE        ((uint16_t)0x03FFU)

typedef struct {
    uint32_t        seq;
    const char     *ts_utc;         // ISO-8601 UTC ("2026-12-08T13:20:02.012Z") or "BOOT+00000.412s"
    bool            utc_off_valid;  // false -> prints "UNK"
    int16_t         utc_off_min;    // minutesOffsetToUTC, e.g. -300
    const char     *app;            // "DPM", "RTK", "MFS", "FIC"
    const char     *fw;             // e.g. "0.2.0"
    FicLogRecType_t rec_type;
    FicLogLevel_t   level;
    FicLogCat_t     cat;
    const char     *cat_override;   // optional instrument label for APP0..APP5 (may be NULL)
} FicLogRecordMeta_t;

const char *fic_log_rec_type_str(FicLogRecType_t t);
const char *fic_log_level_str(FicLogLevel_t lvl);
const char *fic_log_cat_str(FicLogCat_t cat);

bool fic_log_parse_level(const char *s, FicLogLevel_t *out);
bool fic_log_parse_cat(const char *s, uint16_t *bit_out);

/**
 * Sanitize string to pure 7-bit ASCII without delimiters that could corrupt FICLOG L1:
 *  - '|' -> '/'
 *  - '\r', '\n', '\t' -> ' '
 *  - ';' -> ',' if replace_semicolon is true
 *  - non-printable or >126 -> '?'
 */
size_t fic_log_sanitize_str(const char *in, char *out, size_t out_sz, bool replace_semicolon);

/**
 * Redact sensitive k=v values in a semicolon-delimited payload (password/pass/pwd/token/secret/key -> ***).
 * Preserves harmless identifiers such as hotkey or key_id.
 */
size_t fic_log_redact_kv_payload(const char *in, char *out, size_t out_sz);

/**
 * Format a complete 10-field newline-terminated FICLOG L1 record:
 * L1|<seq>|<ts_utc>|<utcOff>|<app>|<fw>|<rec_type>|<lvl>|<cat>|<payload>\n
 */
size_t fic_log_format_l1(char *out, size_t out_sz, const FicLogRecordMeta_t *meta, const char *payload);

#ifdef __cplusplus
}
#endif

#endif // FIC_LOG_FORMAT_H
