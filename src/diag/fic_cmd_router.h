#ifndef FIC_CMD_ROUTER_H
#define FIC_CMD_ROUTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#include <Stream.h>
void fic_cmd_poll_serial(Stream *s);
extern "C" {
#endif

typedef bool (*fic_cmd_handler_t)(const char *args, char *out, size_t out_sz);

typedef struct {
    const char       *verb;
    const char       *usage;
    fic_cmd_handler_t handler;
} FicCmdDef_t;

typedef struct {
    const char *app_id;
    const char *fw_ver;
    size_t (*get_health_ext_json_cb)(char *out, size_t out_sz); // Must write valid JSON object "{...}"
    size_t (*get_tasks_hwm_cb)(char *out, size_t out_sz);
    bool   (*select_tile_cb)(int tile_idx, const char *tile_name);
    int    (*get_active_tile_cb)(void);
    bool   (*request_shot_cb)(char *path_out, size_t path_sz, uint32_t *bytes_out, uint32_t *ms_out);
    size_t (*i2c_scan_cb)(char *out, size_t out_sz);
    size_t (*list_dir_cb)(const char *dir_path, char *out, size_t out_sz);
    void   (*on_pre_reboot_cb)(void);
    void   (*on_remote_cmd_rx_cb)(const char *src);
} FicCmdHooks_t;

void fic_cmd_init(const FicCmdHooks_t *hooks);
void fic_cmd_register_ext(const FicCmdDef_t *ext_cmds, size_t ext_count);

/**
 * Execute a single command line across any transport ("SER", "HTTP", "BLE", "TEST").
 * Assigns an incrementing cid, logs FIC_LOG_CMD (with secret redaction),
 * and formats deterministic OK/ERR response text.
 * Returns true on OK, false on ERR.
 */
bool fic_cmd_execute(const char *line, const char *src, char *out, size_t out_sz);

/**
 * Poll deferred actions such as safe delayed REBOOT and log TTL expiry. Call from loop().
 */
void fic_cmd_tick(void);

/**
 * Format compact single-line JSON health payload (shared by HEALTH cmd and HTTP /api/health).
 */
size_t fic_cmd_format_health_json(char *out, size_t out_sz);

#ifdef __cplusplus
}
#endif

#endif // FIC_CMD_ROUTER_H
