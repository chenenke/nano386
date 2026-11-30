/* targets/osptek_c5.h -- OSPTEK ESP32-P4C5-Module dev board profile.
 *
 * STATUS: SKELETON, NOT VERIFIED YET. Confirmed so far (from the vendor's
 * repo): the audio chain is the SAME as the Nano's (ES8311 codec + NS4150
 * amp), and the onboard ESP32-C5 ships with ESP-Hosted-MCU v2.12.9 SDIO
 * slave firmware -- a drop-in match for our esp_hosted 2.12.x host. The
 * carrier's schematic (docs/ESP32-P4C5-Module_Schematic_V1.5.pdf in the
 * vendor repo) must be checked for the exact GPIO map; the YDP1010BT006-V1
 * (JD9366) touch panel wiring also needs its vendor notes. This header
 * deliberately fails to compile (#error) until then. See docs/PORTING.md.
 */
#error "osptek_c5 target: pin map not filled in from the carrier schematic yet (see targets/osptek_c5.h)"

#pragma once

#include <Arduino.h>
#include <soc/soc_caps.h>

// ---- TODO: verify every value below against the schematic -----------------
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
