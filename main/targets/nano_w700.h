/* targets/nano_w700.h -- Waveshare ESP32-P4-NANO + WOLCD W700BH018I-30Z.
 *
 * A 7.0" IPS 1024x600 landscape MIPI-DSI panel (JD9165BA TCON, 2 lanes)
 * connected through the vendor's 15-pin same-direction FFC adapter with
 * on-board AVDD/VGH/VGL/VCOM and LED boost. Touch is a GT911 on the same
 * I2C bus as the Nano (SDA=7, SCL=8), polled, no RST/INT wires.
 *
 * Copied from targets/nano386.h: SD slot 0, ES8311 + NS4150B audio, on-board
 * ESP32-C6 over esp_hosted SDIO and the optional RJ45 stay exactly the same.
 * Only the panel, the desktop scaling and the touch controller change.
 *
 * The logical desktop is still 1280x720. It is scaled by exactly 0.75 (12/16,
 * the PPA's fractional-step resolution) into 960x540 and centred vertically
 * with a 30-pixel black band above and below; every LVGL side-panel / tiny386
 * coordinate stays in the old 1280x720 space.
 *
 * Build: -DESP386_TARGET=nano_w700
 *
 * Hardware notes / caveats:
 *  - GPIO23 is the LCD reset used by the vendor's verified P4 example. If the
 *    Nano 15P adapter does not route RESET, comment out BOARD_PANEL_RST:
 *    the shim will then leave reset at -1 (power-on reset only).
 *  - Backlight stays on the Nano's I2C LDO at 0x45/0x96. The adapter's boost
 *    is driven from that pin; do NOT add a PWM pin unless you rewire it.
 *  - DPI 51 MHz (vendor txt asks for 51.2 MHz; the lgfx field is an integer).
 *    The vendor's ESP-IDF macro uses 40 MHz (~47 Hz) -- drop to 40 if the
 *    panel flickers at 60 Hz.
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
// IDF 6.1's DPI clock source can only synthesize 48 MHz here (480/10). Asking
// for 50/51 makes expect!=real, which triggers the BRG hfp compensation path in
// mipi_dsi_hal.c: BRG uses compensated hfp while the host uses the original --
// the mismatch shows up as horizontal black lines. 48 MHz keeps expect==real,
// so hfp stays 160 on both sides. Vendor's 50 MHz was IDF 5.5 (no compensation).
#define BOARD_DPI_FREQ_MHZ     48             // ~56 Hz refresh, clean timing on IDF 6.1
#define BOARD_DSI_LANE_MBPS    400            // min 384Mbps (48MHz x 16bpp / 2 lanes); 307 underruns, 600 overspeeds -> horizontal grey-line errors that flicker faster with lane rate
// hfp=160 hbp=136 hsync=24 ; vfp=12 vbp=21 vsync=2 (vendor init txt + spec §9.1)
#define BOARD_HSYNC_BACK       136
#define BOARD_HSYNC_PULSE      24
#define BOARD_HSYNC_FRONT      160
#define BOARD_VSYNC_BACK       21
#define BOARD_VSYNC_PULSE      2
#define BOARD_VSYNC_FRONT      12
// 1280x720 logical desktop -> 960x540, centred vertically in 1024x600.
// ESP32-P4's PPA stores scale as INT.FRAG with only 4 fraction bits, and the
// driver truncates (uint32_t)(scale * 16). Asking for 0.8 therefore becomes
// 12/16 = 0.75 in hardware while the host still computes coordinates at 0.8;
// every LVGL dirty-rectangle edge then leaves a thin black horizontal gap.
// 0.75 is exact in PPA (12/16) so all partial flushes line up.
#define BOARD_DESKTOP_SCALE    (12.0f / 16.0f)

// ---- Backlight: Nano's on-chip I2C LDO -------------------------------------
#define BOARD_BACKLIGHT_ADDR 0x45
#define BOARD_BACKLIGHT_REG  0x96
#define BOARD_I2C_SDA        7
#define BOARD_I2C_SCL        8
#define BOARD_I2C_FREQ       400000

// ---- Touch: GT911, I2C 0x5D (backup 0x14), polled ---------------------------
// Unlike the JD9366 TDDI on the original Nano panel, a GT911 is safe to probe
// with plain I2C transactions. Enable the probe path only for this target.
#define BOARD_TOUCH_GT911_ENABLE 1
#define BOARD_TOUCH_GT911_ADDR   0x5D
#define BOARD_TOUCH_GT911_ALT    0x14

// ---- SDMMC (Slot 0, 4-bit) --------------------------------------------------
#define BOARD_SD_CLK         43
#define BOARD_SD_CMD         44
#define BOARD_SD_D0          39
#define BOARD_SD_D1          40
#define BOARD_SD_D2          41
#define BOARD_SD_D3          42

// ---- Audio: ES8311 codec + NS4150B amp -------------------------------------
#define BOARD_I2S_MCLK       13
#define BOARD_I2S_SCLK       12
#define BOARD_I2S_LRCK       10
#define BOARD_I2S_DOUT       9
#define BOARD_I2S_DIN        11
#define BOARD_AMP_EN         53
#define BOARD_ES8311_ADDR    0x18
#define BOARD_AUDIO_RATE     44100

// ---- WiFi: on-board ESP32-C6 over esp_hosted SDIO (default pins) ------------
// ---- RJ45 (optional) --------------------------------------------------------
#define BOARD_ETH_MDC        31
#define BOARD_ETH_MDIO       52
#define BOARD_ETH_RST        51

#ifndef setTxTimeoutMs
#define setTxTimeoutMs(ms) setTimeout(ms)
#endif
