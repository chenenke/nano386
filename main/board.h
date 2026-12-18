/* board.h -- target board selection.
 *
 * The whole firmware builds for several ESP32-P4 boards. Every board keeps
 * its pin map and hardware facts in main/targets/<board>.h; this header just
 * picks one at build time via the ESP386_TARGET_* macro, set from the
 * top-level CMakeLists.txt:
 *
 *     idf.py build                    # the default (nano386)
 *     idf.py -DESP386_TARGET=p4wifi6kit build
 *
 * Every target header must define the full BOARD_* macro set (see
 * targets/nano386.h for the reference list and docs/PORTING.md for a
 * step-by-step guide). The required macros below are checked so a half-written
 * target fails to compile instead of frying a backlight.
 */
#pragma once

#if defined(ESP386_TARGET_NANO386)
  #include "targets/nano386.h"
#elif defined(ESP386_TARGET_P4WIFI6KIT)
  #include "targets/p4wifi6kit.h"
#elif defined(ESP386_TARGET_OSPTEK_C5)
  #include "targets/osptek_c5.h"
#elif defined(ESP386_TARGET_XC_34C)
  #include "targets/xc_34c.h"
#elif defined(ESP386_TARGET_XC_4C)
  #include "targets/xc_4c.h"
#elif defined(ESP386_TARGET_NANO_W700)
  #include "targets/nano_w700.h"
#elif defined(ESP386_TARGET_PICO_W700)
  #include "targets/pico_w700.h"
#else
  #error "No ESP386_TARGET_* board macro defined. Build with -DESP386_TARGET=<board> (top-level CMakeLists.txt, ESP386_TARGET)."
#endif

// ---- framebuffer geometry (derived from the panel) -------------------------
// The emulated desktop is always 1280x720 landscape. It is rotated 90deg into
// the panel's portrait/square framebuffer. A portrait panel is at least 1280
// tall so the rotation is 1:1 (scale 1); a SQUARE round panel is shorter, so
// the desktop must be scaled down to fit. nano/osptek/devkit keep scale 1 and
// behave exactly as before; the round XC boards set it from their panel size.
#define BOARD_FB_W BOARD_PANEL_W
#define BOARD_FB_H BOARD_PANEL_H
#ifndef BOARD_DESKTOP_SCALE
  #define BOARD_DESKTOP_SCALE ((float)BOARD_FB_H / 1280.0f)
#endif
// Pad that centres the scaled 720-row logical height in the panel's width.
#define PANEL_PAD ((BOARD_FB_W - (int)(720 * BOARD_DESKTOP_SCALE)) / 2)
// A native landscape panel (W700 1024x600) does not rotate the desktop: the
// 1280x720 desktop is scaled to 960x540 (exactly 12/16 in PPA) and centred
// VERTICALLY instead.
#ifdef BOARD_PANEL_LANDSCAPE
  #define PANEL_PAD_X ((BOARD_FB_W - (int)(1280 * BOARD_DESKTOP_SCALE)) / 2)
  #define PANEL_PAD_Y ((BOARD_FB_H - (int)(720 * BOARD_DESKTOP_SCALE)) / 2)
#else
  #define PANEL_PAD_X 0
  #define PANEL_PAD_Y 0
#endif

// ---- the contract every target header must fulfil --------------------------
#ifndef BOARD_PANEL_W
  #error "target header: BOARD_PANEL_W missing"
#elif !defined(BOARD_PANEL_H)
  #error "target header: BOARD_PANEL_H missing"
#elif !defined(BOARD_I2C_SDA) || !defined(BOARD_I2C_SCL)
  #error "target header: BOARD_I2C_* missing"
#elif !defined(BOARD_ES8311_ADDR) || !defined(BOARD_AMP_EN)
  #error "target header: audio pins missing (BOARD_ES8311_ADDR / BOARD_AMP_EN)"
#elif !defined(BOARD_SD_CLK)
  #error "target header: BOARD_SD_* missing"
#elif !defined(BOARD_BACKLIGHT_ADDR) && !defined(BOARD_BACKLIGHT_GPIO) && !defined(BOARD_BACKLIGHT_NONE)
  #error "target header: backlight missing (BOARD_BACKLIGHT_ADDR+REG for an I2C LDO, BOARD_BACKLIGHT_GPIO for a PWM boost, or BOARD_BACKLIGHT_NONE when the panel self-powers)"
#endif
