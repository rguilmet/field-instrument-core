#ifndef FIELD_INSTRUMENT_CORE_H
#define FIELD_INSTRUMENT_CORE_H

#define FIC_CORE_VERSION_MAJOR 1
#define FIC_CORE_VERSION_MINOR 4
#define FIC_CORE_VERSION_PATCH 0
#define FIC_CORE_VERSION_STR   "1.4.0"

#include "boards/fic_board_types.h"
#include "bus/fic_i2c_bsp.h"
#include "io/esp_io_expander.h"
#include "io/esp_io_expander_tca9554.h"
#include "math/fic_matrix_math.h"
#include "fusion/fic_ahrs_9dof.h"
#include "sensors/fic_qmi8658.h"
#include "sensors/fic_sen0696.h"
#include "sensors/fic_mmc5983ma.h"
#include "rtc/fic_pcf85063.h"
#include "power/fic_axp2101.h"
#include "power/fic_battery_adc.h"
#include "display/fic_axs15231b.h"
#include "display/fic_lvgl_port.h"
#include "display/fic_screenshot.h"
#include "display/fic_ui_widgets.h"
#include "audio/codec_board/codec_board.h"
#include "audio/codec_board/codec_init.h"
#include "audio/fic_audio_beeper.h"
#include "storage/fic_ring_buf.h"
#include "storage/fic_fs_manager.h"
#include "storage/fic_ring_logger.h"
#include "storage/fic_core_log.h"
#include "storage/fic_settings_json.h"
#include "diag/fic_stat_agg.h"
#include "diag/fic_log_format.h"
#include "diag/fic_ui_sim.h"
#include "diag/fic_device_life.h"
#include "diag/fic_log_ctrl.h"
#include "diag/fic_cmd_router.h"
#include "ble/fic_ble_companion.h"
#include "net/fic_ota_tag.h"
#include "net/fic_web_portal.h"

#endif // FIELD_INSTRUMENT_CORE_H
