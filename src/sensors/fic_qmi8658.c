#include <stdio.h>
#include <math.h>
#include <esp_err.h>
#include "fic_qmi8658.h"
#include "../bus/fic_i2c_bsp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static fic_log_cb_t s_imu_log_cb     = NULL;
static bool         s_imu_debug_log  = false;
static float        s_tare_pitch_deg = 0.0f;
static float        s_tare_roll_deg  = 0.0f;

#define imu_log(...)                                \
    do {                                            \
        if (s_imu_log_cb != NULL) {                 \
            s_imu_log_cb(__VA_ARGS__);              \
        } else {                                    \
            printf(__VA_ARGS__);                    \
        }                                           \
    } while (0)

void fic_qmi8658_set_log_callback(fic_log_cb_t cb)
{
    s_imu_log_cb = cb;
}

void fic_qmi8658_set_debug_logging(bool enable)
{
    s_imu_debug_log = enable;
}

void fic_qmi8658_init(void)
{
    if (fic_imu_dev == NULL) {
        return;
    }

    uint8_t who_am_i = 0;
    esp_err_t err = fic_i2c_read_buff_ptr_port(0U, &fic_imu_dev, 0x00, &who_am_i, 1);

    // Abort early during runtime recovery if both WHO_AM_I and soft-reset fail so we do not flood a recovering I2C0 bus
    uint8_t ctrl_buf = 0xB0;
    uint8_t rst_err  = fic_i2c_write_buff_ptr_port(0U, &fic_imu_dev, 0x60, &ctrl_buf, 1);
    if (err != 0 && rst_err != 0) {
        imu_log("[IMU] QMI8658 (0x6B) unreachable during init/recovery (err=%d) -- aborting config burst\n", (int)err);
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(5));

    // 2. Poll RST_RESULT (0x4D) until reset completion bit (0x80) is asserted
    uint8_t rst_result = 0;
    for (int retry = 0; retry < 10; retry++) {
        if (fic_i2c_read_buff_ptr_port(0U, &fic_imu_dev, 0x4D, &rst_result, 1) == 0 && (rst_result & 0x80)) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }

    // 3. CTRL7 (0x08): Disable sensors during configuration (required by silicon errata before writing CTRL2/CTRL3)
    ctrl_buf = 0x00;
    fic_i2c_write_buff_ptr_port(0U, &fic_imu_dev, 0x08, &ctrl_buf, 1);

    // 4. CTRL1 (0x02): Enable Address Auto-Increment (Bit 6 = 1 -> 0x40)
    ctrl_buf = 0x40;
    fic_i2c_write_buff_ptr_port(0U, &fic_imu_dev, 0x02, &ctrl_buf, 1);

    // 5. CTRL2 (0x03): Accel Config (4g range = 0x10, 62.5Hz ODR = 0x07 -> 0x17, NO self-test bit 7)
    ctrl_buf = 0x17;
    fic_i2c_write_buff_ptr_port(0U, &fic_imu_dev, 0x03, &ctrl_buf, 1);

    // 6. CTRL3 (0x04): Gyro Config (512dps range = 0x50, 62.5Hz ODR = 0x07 -> 0x57, NO self-test bit 7)
    ctrl_buf = 0x57;
    fic_i2c_write_buff_ptr_port(0U, &fic_imu_dev, 0x04, &ctrl_buf, 1);

    // 7. CTRL5 (0x06): Low-Pass Filter (LPF_MODE_0 = 0x00, enable filters for accel & gyro = 0x11)
    ctrl_buf = 0x11;
    fic_i2c_write_buff_ptr_port(0U, &fic_imu_dev, 0x06, &ctrl_buf, 1);

    // 8. CTRL6 (0x07): Disable AttitudeEngine Motion On Demand
    ctrl_buf = 0x00;
    fic_i2c_write_buff_ptr_port(0U, &fic_imu_dev, 0x07, &ctrl_buf, 1);

    // 9. CTRL8 (0x09): Handshake configuration
    ctrl_buf = 0x80;
    fic_i2c_write_buff_ptr_port(0U, &fic_imu_dev, 0x09, &ctrl_buf, 1);

    // 10. CTRL7 (0x08): Enable internal high-speed clock (0x40) + Gyro (0x02) + Accel (0x01) -> 0x43
    ctrl_buf = 0x43;
    fic_i2c_write_buff_ptr_port(0U, &fic_imu_dev, 0x08, &ctrl_buf, 1);
    vTaskDelay(pdMS_TO_TICKS(15));

    if (err == 0 && who_am_i == 0x05) {
        imu_log("[IMU] QMI8658 (0x6B) ONLINE -- WHO_AM_I: 0x%02X (4g/512dps @ 62.5Hz)\n", who_am_i);
    } else {
        imu_log("[IMU] QMI8658 (0x6B) WARN -- WHO_AM_I: 0x%02X (err=%d)\n", who_am_i, (int)err);
    }
}

static bool imu_raw_is_corrupt(const uint8_t *raw)
{
    if (fic_i2c_has_sentinel_run(raw, 12U, 2U)) {
        return true;
    }
    // Reject mixed-word 0x60/0x61/0x70/0x71 corruption glitches (>=2 axes >=3g or >=384 dps simultaneously)
    uint8_t sentinel_hi_axes = 0;
    for (int axis = 0; axis < 6; axis++) {
        uint8_t hi = raw[axis * 2 + 1];
        if (hi == 0x60U || hi == 0x61U || hi == 0x70U || hi == 0x71U) {
            sentinel_hi_axes++;
        }
    }
    return (sentinel_hi_axes >= 2U);
}

void fic_qmi8658_read(float *acc, float *gyr, int16_t *temp)
{
    static float last_acc[3] = {0.0f, 0.0f, 1.0f};
    static float last_gyr[3] = {0.0f, 0.0f, 0.0f};
    static uint8_t fail_count = 0;
    static uint32_t last_log_ms = 0;

    // Direct read 12 bytes from QMI8658_AX_L (0x35).
    // Address auto-increment reads AX_L, AX_H, AY_L, AY_H, AZ_L, AZ_H, GX_L, GX_H, GY_L, GY_H, GZ_L, GZ_H in one I2C transaction.
    uint8_t raw[12] = {0};
    uint8_t err = fic_i2c_read_buff_ptr_port(0U, &fic_imu_dev, 0x35, raw, 12);
    if (err == 0 && !imu_raw_is_corrupt(raw)) {
        int16_t ax = (int16_t)(((uint16_t)raw[1] << 8) | raw[0]);
        int16_t ay = (int16_t)(((uint16_t)raw[3] << 8) | raw[2]);
        int16_t az = (int16_t)(((uint16_t)raw[5] << 8) | raw[4]);
        int16_t gx = (int16_t)(((uint16_t)raw[7] << 8) | raw[6]);
        int16_t gy = (int16_t)(((uint16_t)raw[9] << 8) | raw[8]);
        int16_t gz = (int16_t)(((uint16_t)raw[11] << 8) | raw[10]);

        // Validate non-zero reading
        if (ax != 0 || ay != 0 || az != 0 || gx != 0 || gy != 0 || gz != 0) {
            // 4g range -> 1g = 8192 LSB
            last_acc[0] = (float)ax / 8192.0f;
            last_acc[1] = (float)ay / 8192.0f;
            last_acc[2] = (float)az / 8192.0f;
            // 512 dps range -> 1 dps = 64 LSB
            last_gyr[0] = (float)gx / 64.0f;
            last_gyr[1] = (float)gy / 64.0f;
            last_gyr[2] = (float)gz / 64.0f;
            fail_count = 0;
        } else {
            fail_count++;
        }
    } else {
        fail_count++;
    }

    uint32_t now_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    if (s_imu_debug_log && (now_ms - last_log_ms >= 1000)) {
        last_log_ms = now_ms;
        imu_log("[IMU] err=%d | Acc(g): %+.2f %+.2f %+.2f | Gyr(dps): %+.1f %+.1f %+.1f | fails=%u\n",
                (int)err,
                last_acc[0], last_acc[1], last_acc[2],
                last_gyr[0], last_gyr[1], last_gyr[2],
                (unsigned int)fail_count);
    }

    // Auto-recovery: only reinitialize if 50 consecutive polls fail (5 continuous seconds of silence)
    if (fail_count >= 50) {
        imu_log("[IMU] 50 consecutive failed reads -> attempting auto-recovery\n");
        fail_count = 0;
        fic_qmi8658_init();
    }

    if (acc) {
        acc[0] = last_acc[0];
        acc[1] = last_acc[1];
        acc[2] = last_acc[2];
    }
    if (gyr) {
        gyr[0] = last_gyr[0];
        gyr[1] = last_gyr[1];
        gyr[2] = last_gyr[2];
    }
    if (temp) {
        *temp = 0;
    }
}

void fic_qmi8658_compute_pose_and_bubble(const float *acc,
                                         float tare_pitch_deg,
                                         float tare_roll_deg,
                                         float *pitch_deg_out,
                                         float *roll_deg_out,
                                         float *bubble_x_deg_out,
                                         float *bubble_y_deg_out,
                                         FicDisplayPose_t *pose_out)
{
    static float    ema_pitch = 0.0f;
    static float    ema_roll  = 0.0f;
    static bool     first_run = true;
    static uint32_t last_ms   = 0;

    if (!acc) {
        return;
    }
    float ax = acc[0];
    float ay = acc[1];
    float az = acc[2];
    float norm = sqrtf(ax * ax + ay * ay + az * az);
    if (norm < 0.1f) {
        return;
    }

    // Compute enclosure Pitch (tilt from flat horizontal) and Roll in degrees.
    // On Waveshare ESP32-S3-Touch-LCD-3.5B, gravity points along -Z (-1.0g) when LCD is face-up flat.
    // Using -az ensures resting flat orientation produces Pitch = 0 deg and Roll = 0 deg.
    // Physical QMI8658 orientation in Portrait mode:
    // - Sensor Y axis aligns with Screen Horizontal (Left/Right Roll / Bubble X)
    // - Sensor X axis aligns with Screen Vertical (Up/Down Pitch / Bubble Y)
    // Tipping left (ay < 0) -> raw_roll < 0 -> bubble moves Left
    // Tipping right (ay > 0) -> raw_roll > 0 -> bubble moves Right
    // Tipping up (ax < 0) -> raw_pitch < 0 -> bubble moves Up
    // Tipping down (ax > 0) -> raw_pitch > 0 -> bubble moves Down
    float raw_roll  = atan2f(ay, -az) * (180.0f / (float)M_PI);
    float raw_pitch = atan2f(ax, sqrtf(ay * ay + az * az)) * (180.0f / (float)M_PI);

    uint32_t now_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    if (first_run) {
        ema_pitch = raw_pitch;
        ema_roll  = raw_roll;
        first_run = false;
        last_ms   = now_ms;
    } else {
        float dt_s = (now_ms >= last_ms) ? ((float)(now_ms - last_ms) / 1000.0f) : 0.10f;
        if (dt_s < 0.02f) dt_s = 0.02f;
        if (dt_s > 1.0f)  dt_s = 1.0f;
        last_ms = now_ms;

        float alpha = 1.0f - expf(-dt_s / 0.60f);
        if (alpha < 0.10f) alpha = 0.10f;
        if (alpha > 0.65f) alpha = 0.65f;
        ema_pitch = (1.0f - alpha) * ema_pitch + alpha * raw_pitch;
        ema_roll  = (1.0f - alpha) * ema_roll  + alpha * raw_roll;
    }

    if (pitch_deg_out) *pitch_deg_out = ema_pitch;
    if (roll_deg_out)  *roll_deg_out  = ema_roll;

    // Subtract user-tared bracket angles so the bubble level works whether clipped vertically or held flat
    if (bubble_x_deg_out) *bubble_x_deg_out = ema_roll  - tare_roll_deg;
    if (bubble_y_deg_out) *bubble_y_deg_out = ema_pitch - tare_pitch_deg;

    if (pose_out) {
        float abs_p = fabsf(ema_pitch);
        if (abs_p < 30.0f) {
            *pose_out = FIC_DISPLAY_POSE_FLAT;
        } else if (abs_p < 70.0f) {
            *pose_out = FIC_DISPLAY_POSE_ANGLED;
        } else {
            *pose_out = FIC_DISPLAY_POSE_VERTICAL;
        }
    }
}

void fic_qmi8658_tare_pose(float tare_pitch_deg, float tare_roll_deg)
{
    s_tare_pitch_deg = tare_pitch_deg;
    s_tare_roll_deg  = tare_roll_deg;
}

void fic_qmi8658_clear_tare(void)
{
    s_tare_pitch_deg = 0.0f;
    s_tare_roll_deg  = 0.0f;
}

void fic_qmi8658_read_tilt(FicQmi8658Data_t *out)
{
    if (!out) {
        return;
    }
    fic_qmi8658_read(out->acc_g, out->gyro_dps, &out->temp_raw);
    fic_qmi8658_compute_pose_and_bubble(out->acc_g,
                                        s_tare_pitch_deg,
                                        s_tare_roll_deg,
                                        &out->pitch_deg,
                                        &out->roll_deg,
                                        &out->bubble_x_deg,
                                        &out->bubble_y_deg,
                                        &out->pose);
}
