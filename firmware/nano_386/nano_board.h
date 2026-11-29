/* nano_board.h -- Waveshare ESP32-P4-NANO board definitions for the PC port.
 *
 * Route A keeps the tab5-pc Arduino application almost untouched. The one
 * hardware fact that differs structurally is the panel: Tab5 has a 720x1280
 * portrait panel shown as 1280x720 landscape, the Nano has 800x1280 portrait.
 * We keep the emulator's 1280x720 logical desktop and all the LVGL side-panel
 * layout exactly as upstream, and centre the 720-tall picture in the 800-tall
 * physical framebuffer (40 rows of black top and bottom: PANEL_PAD).
 *
 * All values below were extracted from the verified Nano ESP-IDF project at
 * D:\hardware\esp32\esp32p4\esp32p4nano (BSP 2.0.1 / IDF 6.1.1), not guessed.
 */
#pragma once

#include <Arduino.h>
#include <soc/soc_caps.h>

// ---- MIPI DSI panel (JD9366, 10.1", 800 x 1280) -----------------------------
#define NANO_PANEL_W        800
#define NANO_PANEL_H        1280
#define NANO_PANEL_LANES    2
#define NANO_DPI_FREQ_MHZ   76
// DPI timing from JD9366_800_1280_PANEL_60HZ_DPI_CONFIG (verified factory values)
#define NANO_HSYNC_BACK     28
#define NANO_HSYNC_PULSE    8
#define NANO_HSYNC_FRONT    40
#define NANO_VSYNC_BACK     20
#define NANO_VSYNC_PULSE    8
#define NANO_VSYNC_FRONT    140

// Software backlight: on-chip LDO, I2C address 0x45, register 0x96.
#define NANO_BACKLIGHT_ADDR 0x45
#define NANO_BACKLIGHT_REG  0x96
#define NANO_I2C_SDA        7
#define NANO_I2C_SCL        8
#define NANO_I2C_FREQ       400000

// Touch controller: JD9366 TDDI at 0x68 (chip ID 0x9032, INT not connected ->
// polled). Some Nano panels ship a GT911 at 0x5D/0x14 instead: the shim probes
// both. Coordinates are reported in the panel's 800x1280 portrait space.
#define NANO_TOUCH_TDDI_ADDR 0x68
#define NANO_TOUCH_GT911_ADDR 0x5D
#define NANO_TOUCH_GT911_ALT  0x14

// ---- SDMMC (Slot 0, 4-bit, high speed) ------------------------------------
#define NANO_SD_CLK         43
#define NANO_SD_CMD         44
#define NANO_SD_D0          39
#define NANO_SD_D1          40
#define NANO_SD_D2          41
#define NANO_SD_D3          42
// Card power is the on-chip LDO channel 4; there is no GPIO power switch and
// no IO expander on the Nano. SD_MMC.begin() on esp32:esp32:esp32p4 uses the
// P4 IO_MUX defaults, which are exactly the pins above -> no re-init needed.

// ---- Audio: ES8311 codec + NS4150B amp ------------------------------------
// I2S pin mapping from the Nano BSP. The codec chip is different from Tab5's
// ES8388, so audio.h is adapted to a Nano speaker shim (see M5Unified.h).
#define NANO_I2S_MCLK       13
#define NANO_I2S_SCLK       12
#define NANO_I2S_LRCK       10
#define NANO_I2S_DOUT       9
#define NANO_I2S_DIN        11
#define NANO_AMP_EN         53
#define NANO_ES8311_ADDR    0x18
#define NANO_AUDIO_RATE     44100

// ---- RJ45 (Ethernet, optional web transport) ------------------------------
#define NANO_ETH_MDC        31
#define NANO_ETH_MDIO       52
#define NANO_ETH_RST        51

// m5stack's HardwareSerial adds setTxTimeoutMs(); the generic esp32 core does
// not. Map it to setTimeout() (used only by the serial screen-dump command).
#ifndef setTxTimeoutMs
#define setTxTimeoutMs(ms) setTimeout(ms)
#endif
