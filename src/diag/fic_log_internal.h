#ifndef FIC_LOG_INTERNAL_H
#define FIC_LOG_INTERNAL_H

#include "fic_log_ctrl.h"
#include "../storage/fic_ring_buf.h"

#include <FS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

typedef struct {
    SemaphoreHandle_t       log_mux;
    SemaphoreHandle_t       file_mux;
    volatile TaskHandle_t   io_owner_task;
    uint8_t                *sd_mem;
    FicByteRing_t           sd_ring;
    uint8_t                *life_mem;
    FicByteRing_t           life_ring;
    uint32_t                flush_ms;
    uint32_t                last_sd_flush_ms;
    char                    logs_dir[32];
    uint32_t                sd_flush_max_ms;
    uint32_t                bytes_logged;
    uint32_t                file_rotations;
    bool                    sd_active;
    bool                    sd_paused_space;
    uint32_t                last_space_chk_ms;
    char                    active_file[80];
    fic_log_sd_free_mb_cb_t sd_free_cb;
    bool                    inited;
} FicLogShared_t;

extern FicLogShared_t g_fic_log_shared;

#endif // FIC_LOG_INTERNAL_H
