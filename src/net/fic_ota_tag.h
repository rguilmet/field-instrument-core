#ifndef FIC_OTA_TAG_H
#define FIC_OTA_TAG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FIC_OTA_TAG_PREFIX "FIC_APP_TAG:"

#if defined(__GNUC__)
#define FIC_DEFINE_OTA_TAG(app_id, board_id, fw_ver)                                  \
    static const char k_fic_ota_app_tag[] __attribute__((used, aligned(4))) =         \
        "FIC_APP_TAG:APP=" app_id ";BOARD=" board_id ";FW=" fw_ver "\n";              \
    static void __attribute__((constructor, used)) fic_ota_tag_keep_in_rodata_(void)  \
    {                                                                                 \
        __asm__ __volatile__("" : : "r"(k_fic_ota_app_tag));                          \
    }
#else
#define FIC_DEFINE_OTA_TAG(app_id, board_id, fw_ver) \
    static const char k_fic_ota_app_tag[] = "FIC_APP_TAG:APP=" app_id ";BOARD=" board_id ";FW=" fw_ver "\n"
#endif

typedef struct {
    char    expected_app[24];
    char    expected_board[24];
    char    found_tag[96];
    char    body[80];
    uint8_t prefix_idx;
    uint8_t body_len;
    bool    in_body;
    bool    matched;
} FicOtaTagScanner_t;

static inline bool fic_ota_is_tok_char_(char c)
{
    return (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') ||
           c == '.' || c == '_' || c == '+' || c == '-';
}

static inline bool fic_ota_is_body_char_(char c)
{
    return fic_ota_is_tok_char_(c) || c == ';' || c == '=';
}

static inline bool fic_ota_tok_valid_(const char *s, size_t len)
{
    if (len == 0U || len >= 24U) {
        return false;
    }
    for (size_t i = 0U; i < len; i++) {
        if (!fic_ota_is_tok_char_(s[i])) {
            return false;
        }
    }
    return true;
}

static inline void fic_ota_tag_scanner_init(FicOtaTagScanner_t *sc,
                                            const char *expected_app,
                                            const char *expected_board)
{
    if (!sc) {
        return;
    }
    memset(sc, 0, sizeof(*sc));
    if (expected_app) {
        size_t n = strlen(expected_app);
        if (n >= sizeof(sc->expected_app)) n = sizeof(sc->expected_app) - 1U;
        memcpy(sc->expected_app, expected_app, n);
        sc->expected_app[n] = '\0';
    }
    if (expected_board) {
        size_t n = strlen(expected_board);
        if (n >= sizeof(sc->expected_board)) n = sizeof(sc->expected_board) - 1U;
        memcpy(sc->expected_board, expected_board, n);
        sc->expected_board[n] = '\0';
    }
}

static inline void fic_ota_try_commit_candidate_(FicOtaTagScanner_t *sc)
{
    sc->body[sc->body_len] = '\0';
    const char *b_kw = strstr(sc->body, ";BOARD=");
    if (!b_kw) {
        return;
    }
    const size_t app_len = (size_t)(b_kw - sc->body);
    if (!fic_ota_tok_valid_(sc->body, app_len)) {
        return;
    }

    const char *board_start = b_kw + 7U;
    const char *f_kw = strstr(board_start, ";FW=");
    if (!f_kw) {
        return;
    }
    const size_t board_len = (size_t)(f_kw - board_start);
    if (!fic_ota_tok_valid_(board_start, board_len)) {
        return;
    }

    const char *fw_start = f_kw + 4U;
    const size_t fw_len = strlen(fw_start);
    if (!fic_ota_tok_valid_(fw_start, fw_len)) {
        return;
    }

    char app_tok[24];
    char board_tok[24];
    memcpy(app_tok, sc->body, app_len);
    app_tok[app_len] = '\0';
    memcpy(board_tok, board_start, board_len);
    board_tok[board_len] = '\0';

    const bool is_match = (strcmp(app_tok, sc->expected_app) == 0) &&
                          (strcmp(board_tok, sc->expected_board) == 0);
    if (is_match || !sc->matched) {
        static const char kPfx[] = "FIC_APP_TAG:APP=";
        const size_t pfx_len = 16U;
        size_t copy_len = sc->body_len;
        if (pfx_len + copy_len >= sizeof(sc->found_tag)) {
            copy_len = sizeof(sc->found_tag) - pfx_len - 1U;
        }
        memcpy(sc->found_tag, kPfx, pfx_len);
        memcpy(sc->found_tag + pfx_len, sc->body, copy_len);
        sc->found_tag[pfx_len + copy_len] = '\0';
    }
    if (is_match) {
        sc->matched = true;
    }
}

static inline void fic_ota_tag_scanner_feed(FicOtaTagScanner_t *sc, const uint8_t *data, size_t len)
{
    if (!sc || !data || len == 0U) {
        return;
    }
    static const char kStartPfx[] = "FIC_APP_TAG:APP=";
    static const uint8_t kStartPfxLen = 16U;

    for (size_t i = 0U; i < len; i++) {
        const char ch = (char)data[i];
        if (!sc->in_body) {
            if (ch == kStartPfx[sc->prefix_idx]) {
                sc->prefix_idx++;
                if (sc->prefix_idx == kStartPfxLen) {
                    sc->in_body    = true;
                    sc->body_len   = 0U;
                    sc->prefix_idx = 0U;
                }
            } else {
                sc->prefix_idx = (ch == kStartPfx[0]) ? 1U : 0U;
            }
        } else {
            if (ch == '\n') {
                fic_ota_try_commit_candidate_(sc);
                sc->in_body    = false;
                sc->body_len   = 0U;
                sc->prefix_idx = 0U;
            } else if (fic_ota_is_body_char_(ch) && sc->body_len + 1U < sizeof(sc->body)) {
                sc->body[sc->body_len++] = ch;
            } else {
                sc->in_body    = false;
                sc->body_len   = 0U;
                sc->prefix_idx = (ch == kStartPfx[0]) ? 1U : 0U;
            }
        }
    }
}

static inline bool fic_ota_tag_scanner_matched(const FicOtaTagScanner_t *sc)
{
    return (sc != NULL) && sc->matched;
}

static inline const char *fic_ota_tag_scanner_found_tag(const FicOtaTagScanner_t *sc)
{
    return (sc != NULL) ? sc->found_tag : "";
}

#ifdef __cplusplus
}
#endif

#endif // FIC_OTA_TAG_H
