#ifndef FIC_WAVESHARE_S3_28B_H
#define FIC_WAVESHARE_S3_28B_H

#include "fic_board_types.h"
#include "hal/spi_types.h"

#ifdef __cplusplus
extern "C" {
#endif

// =========================================================================
// Waveshare ESP32-S3-Touch-LCD-2.8B Carrier Board Constants
// Verified against official Altium netlist (ESP32-S3-LCD-2.8B_Schematic.pdf)
//
// I2C0 (SCL=7, SDA=15, uniform 400 kHz, shared with SH1.0-4P bottom header):
//   Onboard : TCA9554PWR (0x20), PCF85063ATL (0x51), GT911 (0x5D), QMI8658C (0x6B)
//   External: Pluggable sensors (e.g. VEML7700 0x10, SDP810 0x25, AS7341 0x39)
//
// Shared SPI2 <-> SD_MMC 1-bit lines:
//   GPIO 1 (MOSI / SD_CMD) and GPIO 2 (SCLK / SD_CLK).
//   ST7701S 3-wire SPI init MUST finish, raise EXIO3 (LCD_CS) HIGH, and call
//   spi_bus_free(SPI2_HOST) BEFORE calling SD_MMC.setPins() / SD_MMC.begin().
// =========================================================================

// TCA9554PWR (0x20) 0-based bit masks (Waveshare 1-based EXIO_PIN1..8)
#define FIC_WS28B_EXIO_LCD_RST   (1UL << 0)  // Extend_IO1: ST7701S RST (OUT)
#define FIC_WS28B_EXIO_TP_RST    (1UL << 1)  // Extend_IO2: GT911 RST (OUT)
#define FIC_WS28B_EXIO_LCD_CS    (1UL << 2)  // Extend_IO3: ST7701S 3-wire SPI CS (OUT)
#define FIC_WS28B_EXIO_SD_CS     (1UL << 3)  // Extend_IO4: MicroSD D3 / CS (OUT, HIGH for 1-bit SD_MMC)
#define FIC_WS28B_EXIO_IMU_INT1  (1UL << 4)  // Extend_IO5: QMI8658 INT1 (INPUT!)
#define FIC_WS28B_EXIO_IMU_INT2  (1UL << 5)  // Extend_IO6: QMI8658 INT2 (INPUT!)
#define FIC_WS28B_EXIO_RTC_INT   (1UL << 6)  // Extend_IO7: PCF85063 INT (INPUT!)
#define FIC_WS28B_EXIO_BUZZER    (1UL << 7)  // Extend_IO8: Active digital buzzer (OUT, HIGH=ON)

// 3-wire SPI ST7701S init pins (shared with SD_MMC)
#define FIC_WS28B_LCD_SPI_CLK    2
#define FIC_WS28B_LCD_SPI_MOSI   1

// 1-bit SD_MMC pins (shared CLK/CMD with ST7701S init)
#define FIC_WS28B_SD_CLK_PIN     2
#define FIC_WS28B_SD_CMD_PIN     1
#define FIC_WS28B_SD_D0_PIN      42

// GT911 capacitive touch interrupt / I2C address strap (hold LOW on TP_RST rise -> 0x5D)
#define FIC_WS28B_TP_INT_PIN     16

// Backlight PWM, BOOT button, Battery ADC (200K / 100K +/-1% divider = 3.0x, ETA6098 charger)
#define FIC_WS28B_BK_LIGHT_PIN   6
#define FIC_WS28B_BOOT_BTN_PIN   0
#define FIC_WS28B_BAT_ADC_PIN    4
#define FIC_WS28B_BAT_DIV_RATIO  3.0f

// Exposed spare SH1.0-4P UART header
#define FIC_WS28B_UART_TX_PIN    43
#define FIC_WS28B_UART_RX_PIN    44

// 16-bit parallel RGB interface pins (ST7701S 480x640)
#define FIC_WS28B_RGB_HSYNC      38
#define FIC_WS28B_RGB_VSYNC      39
#define FIC_WS28B_RGB_DE         40
#define FIC_WS28B_RGB_PCLK       41
#define FIC_WS28B_RGB_DISP       (-1)
#define FIC_WS28B_RGB_DATA0      5
#define FIC_WS28B_RGB_DATA1      45
#define FIC_WS28B_RGB_DATA2      48
#define FIC_WS28B_RGB_DATA3      47
#define FIC_WS28B_RGB_DATA4      21
#define FIC_WS28B_RGB_DATA5      14
#define FIC_WS28B_RGB_DATA6      13
#define FIC_WS28B_RGB_DATA7      12
#define FIC_WS28B_RGB_DATA8      11
#define FIC_WS28B_RGB_DATA9      10
#define FIC_WS28B_RGB_DATA10     9
#define FIC_WS28B_RGB_DATA11     46
#define FIC_WS28B_RGB_DATA12     3
#define FIC_WS28B_RGB_DATA13     8
#define FIC_WS28B_RGB_DATA14     18
#define FIC_WS28B_RGB_DATA15     17

// RGB timing defaults (Waveshare 2.8B ST7701S panel -- Arduino-ESP32 zero-underrun porches, PLL240M/16 = 15 MHz @ 35.1 Hz)
#define FIC_WS28B_LCD_H_RES      480U
#define FIC_WS28B_LCD_V_RES      640U
#define FIC_WS28B_RGB_HPW        10U
#define FIC_WS28B_RGB_HBP        70U
#define FIC_WS28B_RGB_HFP        60U
#define FIC_WS28B_RGB_VPW        10U
#define FIC_WS28B_RGB_VBP        20U
#define FIC_WS28B_RGB_VFP        20U
#define FIC_WS28B_RGB_PCLK_HZ    (15U * 1000U * 1000U)

/**
 * @brief Hardware board preset for Waveshare ESP32-S3-Touch-LCD-2.8B.
 */
static inline FicBoardProfile_t fic_board_waveshare_s3_28b(void)
{
    FicBoardProfile_t p = {
        .name = "Waveshare ESP32-S3-Touch-LCD-2.8B",
        .i2c0 = {
            .scl_pin                = 7,
            .sda_pin                = 15,
            .speed_hz               = 400000U,
            .scl_wait_us            = 20000U,
            .enable_internal_pullup = true,
            .addr_rtc               = 0x51U,
            .addr_imu               = 0x6BU,
            .addr_touch             = 0x5DU,
            .addr_pmic              = 0x00U,
            .addr_mag               = 0x00U,
        },
        .i2c1 = {
            .enabled                = false,
            .scl_pin                = -1,
            .sda_pin                = -1,
            .speed_hz               = 0U,
            .scl_wait_us            = 0U,
            .enable_internal_pullup = false,
            .addr_touch             = 0x00U,
        },
        .display = {
            .h_res                   = FIC_WS28B_LCD_H_RES,
            .v_res                   = FIC_WS28B_LCD_V_RES,
            .spi_host                = SPI2_HOST,
            .pin_cs                  = -1,
            .pin_pclk                = FIC_WS28B_RGB_PCLK,
            .pin_data0               = -1,
            .pin_data1               = -1,
            .pin_data2               = -1,
            .pin_data3               = -1,
            .pin_te                  = -1,
            .pin_rst                 = -1,
            .pin_bk_light            = FIC_WS28B_BK_LIGHT_PIN,
            .pclk_hz                 = FIC_WS28B_RGB_PCLK_HZ,
            .tca9554_addr            = 0x20U,
            .exio_input_mask         = FIC_WS28B_EXIO_IMU_INT1 | FIC_WS28B_EXIO_IMU_INT2 | FIC_WS28B_EXIO_RTC_INT,
            .exio_output_mask        = FIC_WS28B_EXIO_LCD_RST | FIC_WS28B_EXIO_TP_RST |
                                       FIC_WS28B_EXIO_LCD_CS | FIC_WS28B_EXIO_SD_CS |
                                       FIC_WS28B_EXIO_BUZZER,
            .exio_lcd_rst_mask       = FIC_WS28B_EXIO_LCD_RST,
            .exio_cam_pwdn_mask      = 0UL,
            .exio_bl_en_mask         = 0UL,
            .exio_sys_en_mask        = 0UL,
            .lcd_rst_low_ms          = 20U,
            .touch_swap_xy           = false,
            .touch_invert_y          = false,
            .touch_ignore_event_flag = false,
        },
        .pin_boot_btn     = FIC_WS28B_BOOT_BTN_PIN,
        .pin_bat_adc      = FIC_WS28B_BAT_ADC_PIN,
        .has_pmic_axp2101 = false,
        .has_sd_mmc       = true,
        .has_sd_spi       = false,
    };
    return p;
}

#ifdef __cplusplus
}
#endif

#endif // FIC_WAVESHARE_S3_28B_H
