/* targets/p4wifi6kit.h -- Waveshare ESP32-P4-WIFI6-DEV-KIT board profile.
 *
 * STATUS: SKELETON, NOT VERIFIED YET. The pin map below is the Nano's and is
 * only a placeholder -- the DEV-KIT's own schematic must be checked first
 * (its onboard ESP32-C6 SDIO wiring and audio codec pins are the main
 * unknowns). This header deliberately fails to compile (#error) so nobody
 * can flash a wrong pin map by accident. Fill in the real values, delete
 * the #error, then build with -DESP386_TARGET=p4wifi6kit.
 *
 * Likely shared with nano386: the JD9366-family 800x1280 DSI panel family,
 * the C6-over-SDIO WiFi (esp_hosted), USB host stack, the emulator core.
 * See docs/PORTING.md.
 */
#error "p4wifi6kit target: pin map not filled in from the DEV-KIT schematic yet (see targets/p4wifi6kit.h)"

#pragma once

#include <Arduino.h>
#include <soc/soc_caps.h>

// ---- TODO: verify every value below against the DEV-KIT schematic ----------
#define BOARD_PANEL_W        800
#define BOARD_PANEL_H        1280
#define BOARD_PANEL_LANES    2
#define BOARD_DPI_FREQ_MHZ   76
#define BOARD_HSYNC_BACK     28
#define BOARD_HSYNC_PULSE    8
#define BOARD_HSYNC_FRONT    40
#define BOARD_VSYNC_BACK     20
#define BOARD_VSYNC_PULSE    8
#define BOARD_VSYNC_FRONT    140

#define BOARD_BACKLIGHT_ADDR 0x45
#define BOARD_BACKLIGHT_REG  0x96
#define BOARD_I2C_SDA        7
#define BOARD_I2C_SCL        8
#define BOARD_I2C_FREQ      400000

#define BOARD_TOUCH_TDDI_ADDR 0x68
#define BOARD_TOUCH_GT911_ADDR 0x5D
#define BOARD_TOUCH_GT911_ALT  0x14

#define BOARD_SD_CLK         43
#define BOARD_SD_CMD         44
#define BOARD_SD_D0          39
#define BOARD_SD_D1          40
#define BOARD_SD_D2          41
#define BOARD_SD_D3          42

#define BOARD_I2S_MCLK       13
#define BOARD_I2S_SCLK       12
#define BOARD_I2S_LRCK       10
#define BOARD_I2S_DOUT       9
#define BOARD_I2S_DIN        11
#define BOARD_AMP_EN         53
#define BOARD_ES8311_ADDR    0x18
#define BOARD_AUDIO_RATE     44100

#define BOARD_ETH_MDC        31
#define BOARD_ETH_MDIO       52
#define BOARD_ETH_RST        51

#ifndef setTxTimeoutMs
#define setTxTimeoutMs(ms) setTimeout(ms)
#endif
