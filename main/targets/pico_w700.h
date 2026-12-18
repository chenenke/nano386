/* targets/pico_w700.h -- Waveshare ESP32-P4-Pico + WOLCD W700BH018I-30Z.
 *
 * A 7.0" IPS 1024x600 landscape MIPI-DSI panel (JD9165BA TCON, 2 lanes)
 * on a Waveshare ESP32-P4-Pico (ESP32-P4NRW32X, 32MB PSRAM + 32MB flash).
 *
 * The panel, its JD9165 init, the GT911 touch (I2C 0x14 on GPIO7/8), the
 * ES8311 codec (I2C 0x18, same I2S pins) and the SD card (slot 0) are all
 * IDENTICAL to the Nano build -- see targets/nano_w700.h for the details.
 * Official Pico docs confirm the platform defaults used below:
 *   I2C SCL=8 SDA=7 ; SD CMD/CLK/D0-D3=44/43/39/40/41/42 ; ETH 31/52/51.
 *
 * Two things differ from the Nano and are handled here:
 *  - NO on-board ESP32-C6 (Pico has "no on-board network"). The esp_hosted /
 *    esp_wifi_remote components are removed from idf_component.yml and the
 *    WiFi API is a no-op shim (WiFi.h). wifi_enable() reports it unavailable.
 *  - Backlight: the W700 FFC adapter's LED boost powers up and stays on by
 *    itself on this board (verified: panel lights as soon as it is connected).
 *    The Nano's 0x45/0x96 I2C LDO does not exist on the Pico schematic, so
 *    brightness is a no-op and BOARD_BACKLIGHT_NONE is defined for board.h.
 *
 * Build: -DESP386_TARGET=pico_w700
 */
#pragma once

#include <Arduino.h>
#include <soc/soc_caps.h>

// ---- MIPI DSI panel (JD9165BA, 7.0", 1024 x 600 landscape) ------------------
#define BOARD_PANEL_W          1024
#define BOARD_PANEL_H          600
#define BOARD_PANEL_LANDSCAPE  1
#define BOARD_PANEL_LANES      2
#define BOARD_PANEL_DRIVER     JD9165
#define BOARD_PANEL_RST        23
#define BOARD_PANEL_RGB_ORDER  1              // vendor uses RGB, not BGR
// Keep the three W700 timing constants exactly as on the Nano: these were
// measured on real hardware (48 MHz exact-divides on IDF6.1, 400 Mbps is just
// above the 384 Mbps bandwidth floor). Changing them brings back black lines
// or flicker. See docs/W700_屏_ESP32P4_驱动适配手册.md.
#define BOARD_DPI_FREQ_MHZ     48
#define BOARD_DSI_LANE_MBPS    400
#define BOARD_HSYNC_BACK       136
#define BOARD_HSYNC_PULSE      24
#define BOARD_HSYNC_FRONT      160
#define BOARD_VSYNC_BACK       21
#define BOARD_VSYNC_PULSE      2
#define BOARD_VSYNC_FRONT      12
// PPA scales by exactly 12/16 = 0.75 (4 fractional bits; 0.8 truncates to
// 0.75 in hardware and leaves horizontal black seams).
#define BOARD_DESKTOP_SCALE    (12.0f / 16.0f)

// ---- I2C (touch GT911 + ES8311 codec) --------------------------------------
#define BOARD_I2C_SDA        7
#define BOARD_I2C_SCL        8
#define BOARD_I2C_FREQ       400000

// ---- Backlight: adapter boost self-powers, no board-level control ----------
#define BOARD_BACKLIGHT_NONE  1

// ---- Touch: GT911, I2C 0x5D (backup 0x14), polled ---------------------------
#define BOARD_TOUCH_GT911_ENABLE 1
#define BOARD_TOUCH_GT911_ADDR   0x5D
#define BOARD_TOUCH_GT911_ALT    0x14

// ---- SDMMC (Slot 0, 4-bit) -- Pico platform defaults ------------------------
#define BOARD_SD_CLK         43
#define BOARD_SD_CMD         44
#define BOARD_SD_D0          39
#define BOARD_SD_D1          40
#define BOARD_SD_D2          41
#define BOARD_SD_D3          42

// ---- Audio: ES8311 codec + NS4150B amp (same pins as Nano) ------------------
#define BOARD_I2S_MCLK       13
#define BOARD_I2S_SCLK       12
#define BOARD_I2S_LRCK       10
#define BOARD_I2S_DOUT       9
#define BOARD_I2S_DIN        11
#define BOARD_AMP_EN         53
#define BOARD_ES8311_ADDR    0x18
#define BOARD_AUDIO_RATE     44100

// ---- Network: no C6 (no WiFi/BT), but on-board IP101 Ethernet ---------------
#define BOARD_NO_WIFI        1
#define BOARD_HAS_ETHERNET   1     // IP101GRI RMII: MDC=31 MDIO=52 RST=51 (sdkconfig.defaults)
// GPIO50 is the IP101 RMII REF_CLK input on this board. The Tab5 keyboard
// module (GPIO50 INT) is not fitted here -- USB HID provides keyboard/mouse.
#define BOARD_KBD_INT       (-1)

#ifndef setTxTimeoutMs
#define setTxTimeoutMs(ms) setTimeout(ms)
#endif
