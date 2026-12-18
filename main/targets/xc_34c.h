/* targets/xc_34c.h -- Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C board profile.
 *
 * A 3.4" round 800x800 IPS MIPI-DSI panel soldered to the board. Verified
 * against the official example repo waveshareteam/ESP32-P4-WIFI6-Touch-LCD-XC
 * (examples/arduino/libraries/displays/displays_config.h, SCREEN_3INCH_4_DSI)
 * and the board schematic (P1 connector).
 *
 * KEY DIFFERENCES from nano386 (a separate physical board, NOT a drop-in
 * replacement):
 *   - panel: JD9365, 800x800 ROUND, 2-lane DSI @1500 Mbps/lane, DPI 80MHz
 *   - touch: GT9271 spoken as GT911 over I2C at 0x5D/0x14 on SDA=7/SCL=8,
 *     RST/INT not wired (polled)
 *   - backlight: PWM GPIO26, ACTIVE LOW, with BL_EN GPIO33. There is no
 *     I2C LDO on this board -- BOARD_BACKLIGHT_ADDR is deliberately absent.
 *   - LCD reset GPIO27 (nano leaves it disconnected)
 *   - everything else (ES8311 I2S, SD slot0, C6 over esp_hosted SDIO) is
 *     the same Waveshare P4 reference wiring as the nano.
 *
 * The glass is round but the DRIVER is a normal rectangle: the JD9365 scans
 * a full 800x800 frame buffer, the four corners are simply not visible.
 * UI layout must stay inside the circle -- see docs/PORTING.md.
 *
 * Build: cmake -DESP386_TARGET=xc_34c ... ; ninja
 */
#pragma once

#include <Arduino.h>
#include <soc/soc_caps.h>

// ---- MIPI DSI panel (JD9365, 3.4" round, 800 x 800) -------------------------
#define BOARD_PANEL_W        800
#define BOARD_PANEL_H        800
#define BOARD_PANEL_LANES    2
#define BOARD_PANEL_DRIVER   JD9365          // selects Panel_JD9365 in M5Unified.h
#define BOARD_PANEL_RST      27
#define BOARD_DPI_FREQ_MHZ   80
#define BOARD_DSI_LANE_MBPS  1500
// DPI timing from the official DisplayConfig (hsync 20/20/40, vsync 4/12/24).
#define BOARD_HSYNC_BACK     20
#define BOARD_HSYNC_PULSE    20
#define BOARD_HSYNC_FRONT    40
#define BOARD_VSYNC_BACK     12
#define BOARD_VSYNC_PULSE    4
#define BOARD_VSYNC_FRONT    24

// ---- Backlight: PWM GPIO26, active LOW + LDO enable GPIO33 ------------------
// M5Unified.h inverts the LEDC duty when BOARD_BACKLIGHT_INVERT is defined.
#define BOARD_BACKLIGHT_GPIO     26
#define BOARD_BACKLIGHT_EN_GPIO  33
#define BOARD_BACKLIGHT_INVERT   1
#define BOARD_I2C_SDA        7
#define BOARD_I2C_SCL        8
#define BOARD_I2C_FREQ       100000

// ---- Touch: GT9271 (GT911-compatible), polled, no RST/INT -------------------
#define BOARD_TOUCH_GT911_ADDR  0x5D
#define BOARD_TOUCH_GT911_ALT   0x14

// ---- SDMMC slot 0 (P4 fixed IO_MUX, GPIO39-44), same as nano ---------------
#define BOARD_SD_CLK         43
#define BOARD_SD_CMD         44
#define BOARD_SD_D0          39
#define BOARD_SD_D1          40
#define BOARD_SD_D2          41
#define BOARD_SD_D3          42

// ---- Audio: ES8311 + amp, same reference wiring as nano --------------------
#define BOARD_I2S_MCLK       13
#define BOARD_I2S_SCLK       12
#define BOARD_I2S_LRCK       10
#define BOARD_I2S_DOUT       9
#define BOARD_I2S_DIN        11
#define BOARD_AMP_EN         53
#define BOARD_ES8311_ADDR    0x18
#define BOARD_AUDIO_RATE     44100

// ---- WiFi: onboard ESP32-C6 over esp_hosted default SDIO pins ---------------

#ifndef setTxTimeoutMs
#define setTxTimeoutMs(ms) setTimeout(ms)
#endif
