/* M5Unified.h -- Nano compatibility shim for tab5-pc (Route A).
 *
 * This file shadows the Arduino-library M5Unified.h on purpose: Arduino's
 * sketch-local includes win over library includes. It exposes the exact subset
 * of the M5Unified API that tab5-pc uses, backed by Waveshare ESP32-P4-NANO
 * hardware. Nothing in the tiny386 core, LVGL UI, web server or installer is
 * changed: those only ever talk to M5.*, so they keep working verbatim.
 *
 * Real M5GFX/lgfx is used for the display (fonts, sprites, lvgl glue all stay
 * identical). Only the panel is swapped from Tab5's ST7123 to our JD9366.
 *
 * Implemented:  Display, Touch, In_I2C, Ex_I2C, Power, Rtc, Speaker, update()
 * Stubbed/no-op: IMU, Mic, battery measurement (Nano has no fuel gauge)
 */
#pragma once

#define M5UNIFIED_SHIM 1
#include "board.h"
#include <M5GFX.h>              // real lgfx: LGFX_Device, fonts::Font4, TFT_*, lvgl glue
// The DSI panel subclass is board-specific: round XC boards use JD9365.
#if defined(ESP386_TARGET_XC_34C)
  #include "Panel_JD9365_800.h"
#elif defined(ESP386_TARGET_XC_4C)
  #include "Panel_JD9365_720.h"
#elif defined(ESP386_TARGET_NANO_W700) || defined(ESP386_TARGET_PICO_W700)
  #include "Panel_JD9165_1024x600.h"
#else
  #include "Panel_JD9366.h"
#endif
#include <Wire.h>
#include <Preferences.h>
#include <esp_lcd_panel_ops.h>
#include <driver/i2s_std.h>
#ifdef BOARD_BACKLIGHT_GPIO
#include <driver/ledc.h>
#endif
#include <sys/time.h>
#include <time.h>

// ===========================================================================
// m5:: namespace types that tab5-pc references by name
// ===========================================================================
namespace m5 {
  struct rtc_date_t { uint16_t year; uint8_t month, date; };
  struct rtc_time_t { uint8_t hours, minutes, seconds; };
  struct __attribute__((packed)) rtc_datetime_t {
    rtc_date_t date; rtc_time_t time;
    rtc_datetime_t() = default;
    rtc_datetime_t(const rtc_date_t& d, const rtc_time_t& t) : date{d}, time{t} {}
    rtc_datetime_t(const tm& t)
      : date{(uint16_t)(t.tm_year + 1900), (uint8_t)(t.tm_mon + 1), (uint8_t)t.tm_mday},
        time{(uint8_t)t.tm_hour, (uint8_t)t.tm_min, (uint8_t)t.tm_sec} {}
    void set_tm(tm& t) const {
      t.tm_year = date.year - 1900; t.tm_mon = date.month - 1; t.tm_mday = date.date;
      t.tm_hour = time.hours; t.tm_min = time.minutes; t.tm_sec = time.seconds;
    }
    tm get_tm(void) const { tm t{}; set_tm(t); return t; }
  };
  enum ext_port_mask_t : uint32_t {
    ext_none = 0, ext_PA = 1, ext_PB1 = 2, ext_PB2 = 4, ext_PC1 = 8,
    ext_USB = 16, ext_EXT = 32, ext_MAIN = 64,
  };
}

// ===========================================================================
// I2C helper: bit/register access compatible with M5.In_I2C / M5.Ex_I2C
// ===========================================================================
class NanoI2C {
  uint8_t _sda = BOARD_I2C_SDA, _scl = BOARD_I2C_SCL;
  uint32_t _freq = BOARD_I2C_FREQ;
public:
  void begin(int sda = -1, int scl = -1) {
    if (sda >= 0 && (sda != _sda || scl != _scl)) {
      Wire.end(); _sda = sda; _scl = scl;
    }
    Wire.begin(_sda, _scl, _freq);
  }
  // M5Unified's Ex_I2C.begin(i2c_port_t, sda, scl) overload used by keyboard.h
  void begin(int /*i2c_port_t*/ port, int sda, int scl) { begin(sda, scl); }
  bool writeRegister8(uint8_t addr, uint8_t reg, uint8_t val, uint32_t freq = 0) {
    if (freq) Wire.setClock(freq);
    Wire.beginTransmission(addr); Wire.write(reg); Wire.write(val);
    bool ok = Wire.endTransmission() == 0;
    if (freq) Wire.setClock(_freq);
    return ok;
  }
  uint8_t readRegister8(uint8_t addr, uint8_t reg, uint32_t freq = 0) {
    uint8_t v = 0; readRegister(addr, reg, &v, 1, freq); return v;
  }
  bool readRegister(uint8_t addr, uint8_t reg, uint8_t* buf, size_t len, uint32_t freq = 0) {
    if (freq) Wire.setClock(freq);
    Wire.beginTransmission(addr); Wire.write(reg);
    bool ok = Wire.endTransmission(false) == 0;
    size_t got = 0;
    if (ok) {
      got = Wire.requestFrom((int)addr, (int)len, (int)true);
      ok = got == len;   // a short read is no answer: don't report zeros as a register's value
      for (size_t i = 0; i < len; ++i) buf[i] = got > i ? Wire.read() : 0;
    } else if (len) memset(buf, 0, len);
    if (freq) Wire.setClock(_freq);
    return ok;
  }
  bool bitOn(uint8_t addr, uint8_t reg, uint8_t bits, uint32_t freq = 0) {
    uint8_t v = readRegister8(addr, reg, freq); return writeRegister8(addr, reg, v | bits, freq);
  }
  bool bitOff(uint8_t addr, uint8_t reg, uint8_t bits, uint32_t freq = 0) {
    uint8_t v = readRegister8(addr, reg, freq); return writeRegister8(addr, reg, v & ~bits, freq);
  }
  bool scanID(uint8_t addr, uint32_t /*freq*/ = 0) {
    Wire.beginTransmission(addr); return Wire.endTransmission() == 0;
  }
};

// ===========================================================================
// Display: real lgfx device with a JD9366 DSI panel.
// Panel-native framebuffer is 800 x 1280 portrait. tab5-pc's PPA writes into
// this buffer directly (config_detail().buffer), so the panel config below must
// match BOARD_PANEL_W/H and the verified DPI timing.
// ===========================================================================
class NanoDisplay : public lgfx::LGFX_Device {
  lgfx::Bus_DSI _bus;
#if defined(ESP386_TARGET_XC_34C)
  lgfx::Panel_JD9365_800 _panel;
#elif defined(ESP386_TARGET_XC_4C)
  lgfx::Panel_JD9365_720 _panel;
#elif defined(ESP386_TARGET_NANO_W700) || defined(ESP386_TARGET_PICO_W700)
  lgfx::Panel_JD9165_1024x600 _panel;
#else
  lgfx::Panel_JD9366 _panel;
#endif
public:
  NanoDisplay(void) {
    auto bcfg = _bus.config();
    bcfg.lane_num = BOARD_PANEL_LANES;   // 2
#ifdef BOARD_DSI_LANE_MBPS
    bcfg.lane_mbps = BOARD_DSI_LANE_MBPS;   // XC round panels: 1500 Mbps/lane (official DisplayConfig).
#else
    bcfg.lane_mbps = 1050;             // Waveshare BSP JD9366_PANEL_BUS_DSI_2CH_CONFIG(1050 Mbps/lane).
#endif
    bcfg.ldo_chan_id = 3;               // MIPI-DSI PHY LDO (SD card uses on-chip LDO ch4)
    bcfg.ldo_voltage_mv = 2500;
    _bus.config(bcfg);

    auto pcfg = _panel.config();
#ifdef BOARD_PANEL_RST
    pcfg.pin_rst = BOARD_PANEL_RST;   // XC round boards wire LCD reset to GPIO27
#else
    pcfg.pin_rst = -1;            // Nano board: LCD reset is not connected
#endif
    pcfg.pin_cs = -1;             // DSI panels have no DC pin
    pcfg.panel_width  = BOARD_PANEL_W;
    pcfg.panel_height = BOARD_PANEL_H;
    pcfg.offset_x = 0; pcfg.offset_y = 0;
    pcfg.readable = false;
#ifdef BOARD_PANEL_RGB_ORDER
    pcfg.rgb_order = BOARD_PANEL_RGB_ORDER ? true : false;   // JD9165 vendor example uses RGB
#else
    pcfg.rgb_order = false;       // BGR, matches the JD9366 IDF driver's madctl_val=0
#endif
    _panel.config(pcfg);

    auto dcfg = _panel.config_detail();
    dcfg.buffer = nullptr;        // lgfx allocates the single DPI framebuffer
    dcfg.dpi_freq_mhz = BOARD_DPI_FREQ_MHZ;
    dcfg.hsync_back_porch = BOARD_HSYNC_BACK;
    dcfg.hsync_pulse_width = BOARD_HSYNC_PULSE;
    dcfg.hsync_front_porch = BOARD_HSYNC_FRONT;
    dcfg.vsync_back_porch = BOARD_VSYNC_BACK;
    dcfg.vsync_pulse_width = BOARD_VSYNC_PULSE;
    dcfg.vsync_front_porch = BOARD_VSYNC_FRONT;
    _panel.config_detail(dcfg);

    _panel.setBus(&_bus);         // Panel_Device::setBus() (not LGFX_Device)
    setPanel(&_panel);
  }

  // M5GFX's setBrightness() goes through M5Unified's power callbacks. Two kinds of backlight:
  //  - I2C LDO (Nano): an on-chip LDO at 0x45/0x96 that answers only at 100 kHz (the BSP adds
  //    its device with that clock); at 400 kHz it NACKs -- brightness never worked before this.
  //  - PWM boost (OSPTek etc., BOARD_BACKLIGHT_GPIO): a SY7200 constant-current boost whose
  //    EN pin is a plain GPIO driven by LEDC; leaving it floating makes the whole panel flicker.
  void setBrightness(uint8_t brightness) {
#ifdef BOARD_BACKLIGHT_NONE
    // ESP32-P4-Pico + W700 FFC adapter: the LED boost powers up on its own,
    // there is no 0x45 I2C LDO on this schematic (writing it would NACK).
    (void)brightness;
#elif defined(BOARD_BACKLIGHT_GPIO)
    static bool _pwm = false;
    if (!_pwm) {   // once: the channel up, boost's EN kept from floating
#ifdef BOARD_BACKLIGHT_EN_GPIO
      pinMode(BOARD_BACKLIGHT_EN_GPIO, OUTPUT);   // XC boards: separate LDO enable
      digitalWrite(BOARD_BACKLIGHT_EN_GPIO, HIGH);
#endif
#ifdef BOARD_BACKLIGHT_INVERT
      const int invert = 1;   // XC boards: PWM is active LOW
#else
      const int invert = 0;
#endif
      const ledc_channel_config_t ch = {
        .gpio_num = BOARD_BACKLIGHT_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
        .flags = { .output_invert = (uint32_t)invert },
      };
      ledc_timer_config_t tim = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_8_BIT,
        .freq_hz = 20000,
        .clk_cfg = LEDC_AUTO_CLK,
      };
      ledc_timer_config(&tim);
      ledc_channel_config(&ch);
      _pwm = true;
    }
    uint32_t d = (uint32_t)brightness * 255u / 255u;   // 0..255 duty in 8-bit resolution
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, d ? (d < 8 ? 8 : d) : 0);  // never deep-dim into flicker
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
#else
    uint8_t v = (uint8_t)(255u * (unsigned)brightness / 255u);
    Wire.setClock(100000);
    Wire.beginTransmission(BOARD_BACKLIGHT_ADDR);
    Wire.write(BOARD_BACKLIGHT_REG); Wire.write(v);
    Wire.endTransmission();
    Wire.setClock(BOARD_I2C_FREQ);
#endif
  }
  void brightness(uint8_t b) { setBrightness(b); }
};

// ===========================================================================
// Touch: poll only (Nano's touch INT is NC). Supports JD9366 TDDI @0x68 and
// GT911 @0x5D/0x14. Exposes M5.Touch's getCount()/getDetail() subset.
// Coordinates are converted into the 1280x720 logical landscape desktop:
//   panel portrait (px,py)  ->  logical (py, BOARD_PANEL_W - px)
// with the same 40-pixel centring pad the PPA output uses.
// ===========================================================================
class NanoTouch {
public:
  struct Point { int16_t x, y; };
private:
  enum Chip { NONE, TDDI, GT911, TDDI_DIRECT } _chip = NONE;
  NanoI2C* _i2c;
  Point _points[5]; size_t _n = 0;
  // Must match PANEL_PAD in board.h: (FB_W - 720*scale)/2 = 40 on portrait boards,
  // larger on the square round panels. Panel->logical divides out the desktop scale.
  static constexpr int PAD = PANEL_PAD;
  static constexpr float TSCALE = BOARD_DESKTOP_SCALE;
#ifdef BOARD_PANEL_LANDSCAPE
  // Native landscape panel: logical (x,y) -> panel (x*scale, y*scale + PAD_Y).
  static int lx(int px, int /*py*/) { return (int)((px - PANEL_PAD_X) / TSCALE); }
  static int ly(int /*px*/, int py) { return (int)((py - PANEL_PAD_Y) / TSCALE); }
#else
  // Rotated portrait/square panel: logical (x,y) -> panel (W-1-y, x).
  static int lx(int px, int py) { return (int)(py / TSCALE); }   // panel Y -> logical X
  static int ly(int px, int /*py*/) { return (int)((BOARD_PANEL_W - px - 1 - PAD) / TSCALE); }
#endif
#ifdef BOARD_TOUCH_GT911_ENABLE
  uint8_t _gt_addr = BOARD_TOUCH_GT911_ADDR;
  bool _gt_watch = false;
#endif

#ifdef BOARD_TOUCH_TDDI_DIRECT
  // The OSPTek-style JD9366 TDDI (0x68): the vendor's esp_lcd_touch_jd9366 talks to
  // it with plain 32-bit register reads after a two-write "backdoor" unlock -- no
  // magic preamble per read (the Nano's panel is the one that wedges the bus).
  bool tddiReg32Read(uint32_t reg, uint8_t* buf, size_t len) {
    Wire.beginTransmission(BOARD_TOUCH_TDDI_ADDR);
    Wire.write((uint8_t)(reg >> 24)); Wire.write((uint8_t)(reg >> 16));
    Wire.write((uint8_t)(reg >> 8));  Wire.write((uint8_t)reg);
    if (Wire.endTransmission(false) != 0) return false;
    if ((size_t)Wire.requestFrom((int)BOARD_TOUCH_TDDI_ADDR, (int)len, (int)true) != len) return false;
    for (size_t i = 0; i < len; ++i) buf[i] = Wire.read();
    return true;
  }
  bool tddiReg32Write(uint32_t reg, uint8_t val) {
    Wire.beginTransmission(BOARD_TOUCH_TDDI_ADDR);
    Wire.write((uint8_t)(reg >> 24)); Wire.write((uint8_t)(reg >> 16));
    Wire.write((uint8_t)(reg >> 8));  Wire.write((uint8_t)reg);
    Wire.write(val);
    return Wire.endTransmission() == 0;
  }
  bool probeTDDIDirect() {
    uint8_t id[2] = {0};
    if (!tddiReg32Read(0x40008076, id, 2)) {                      // the chip's ID register
      // Boot may inherit a wedged bus from the previous session (SDA held low
      // mid-byte): clock it out once, then retry before giving up.
      Wire.recover();
      if (!tddiReg32Read(0x40008076, id, 2)) return false;
    }
    if (((id[1] << 8) | id[0]) != 0x9032) return false;           // JD9366T_ID
    // NOTE: do NOT write the vendor por-init pair here
    // (0x40008004=0xA5 + 0x40008081=0x00). On this panel it reflashes the TP
    // firmware and the controller stops ACKing until a full power cycle
    // (verified 2026-12-01: probe then returns "no controller found").
    Serial.printf("[nano] touch: JD9366 TDDI direct (id %04x)\n", (id[1] << 8) | id[0]);
    return true;
  }
  void tddiRevive() {
    // A wedged bus (address NACK everywhere) is usually a slave stuck
    // mid-byte: clock it out with the classic 9-pulse recovery.
    Wire.recover();
  }
  void readTDDIDirect() {
    // Vendor driver v2.5's real path: the report packet is a PLAIN 32-bit
    // register read of 0x20021120 (same transaction as the chip-ID read), no
    // backdoor F2/F3 frame. Verified on hardware 2026-12-01: the framed reads
    // from the panel txt ACK but return all-zero; only this naked read yields
    // report bytes (b0=count, then 5 bytes/point {x_area,x,y_area,y,fix}).
    // NOTE the panel txt's 0x20011120 is wrong -- vendor uses 0x20021120.
    uint8_t b[80] = {0};
    static uint32_t dbg_ticks = 0, dbg_acks = 0, dbg_reports = 0;
    if (!tddiReg32Read(0x20021120, b, 80)) {
      if (dbg_ticks++ % 50 == 0) {
        Wire.recover();                                          // 9-SCL unstick + STOP
        Wire.begin(BOARD_I2C_SDA, BOARD_I2C_SCL, BOARD_I2C_FREQ);
        uint8_t idck[2] = {0};
        const bool id_ok = tddiReg32Read(0x40008076, idck, 2);   // is the TP alive?
        Serial.printf("[nano] touch dbg: report-read NACK (ticks=%u id=%s)\n", dbg_ticks, id_ok ? "alive" : "DEAD");
        // Never send the por-init pair here -- it bricks the TP until power cycle.
      }
      _n = 0; return;
    }
    dbg_ticks++; dbg_acks++;
    if (b[0] == 0x00) { _n = 0; return; }   // no touch
    if (++dbg_reports <= 5 || dbg_reports % 100 == 0)
      Serial.printf("[nano] touch dbg: REPORT b0=%02x p0xa=%02x p0x=%02x p0ya=%02x p0y=%02x (acks=%u)\n",
                    b[0], b[3], b[4], b[5], b[6], dbg_acks);
    _n = 0;
    for (int i = 0; i < 5; ++i) {
      const uint8_t xa = b[3 + i * 5], xo = b[4 + i * 5];
      const uint8_t ya = b[5 + i * 5], yo = b[6 + i * 5];
      if (xa > 100 || ya > 100) continue;   // the vendor's dirty-data filter
      // Raw coords are region-encoded (vendor esp_lcd_touch_jd9366 v2.5): X
      // spans 3 regions of 255, Y spans 5 -- scale to panel space instead of
      // using the raw sum (which skews X ~5%: 3*255=765 vs 800).
      const int px = (int)(((int64_t)(xa * 255 + xo)) * BOARD_PANEL_W / 765);
      const int py = (int)(((int64_t)(ya * 255 + yo)) * BOARD_PANEL_H / 1275);
      if (px >= BOARD_PANEL_W || py >= BOARD_PANEL_H) continue;
      const int lx = NanoTouch::lx(px, py), ly = NanoTouch::ly(px, py);
      if (i == 0 && (dbg_reports <= 5 || dbg_reports % 100 == 0))
        Serial.printf("[nano] touch dbg: XY panel=(%d,%d) PAD=%d logical=(%d,%d)\n",
                      px, py, PAD, lx, ly);
      _points[_n++] = {(int16_t)(lx), (int16_t)(ly)};
      if (_n >= 5) break;
    }
  }
#endif

  bool probe() {
    // NOTHING is probed on the NANO. Its panel is a TDDI (the JD9366's own touch at 0x68, and it
    // ACKs 0x5D/0x14 as well): its registers are reached only through the vendor's backdoor
    // command (F2 AA 55 0F F0 68 first -- the touch notes), and any plain register read or address
    // probe of it leaves the bus wedged: EVERYTHING on it (the ES8311 codec, the backlight LDO)
    // then stopped answering -- the codec's "no answer on I2C", runtime brightness, and touch
    // itself, all dead since ever, were this. Until the backdoor protocol is implemented, the
    // panel's touch stays off (the USB mouse works the panel) and the bus stays healthy.
#ifdef BOARD_TOUCH_TDDI_DIRECT
    if (probeTDDIDirect()) { _chip = TDDI_DIRECT; return true; }
#endif
#if defined(BOARD_TOUCH_GT911_ENABLE) && defined(BOARD_TOUCH_GT911_ADDR)
    // A real GT911 answers plain I2C probes safely. The original Nano's TDDI
    // does not, which is why this path is opt-in per target.
#ifdef BOARD_TOUCH_GT911_ALT
    if (_i2c->scanID(BOARD_TOUCH_GT911_ADDR)) {
      _gt_addr = BOARD_TOUCH_GT911_ADDR;
      _chip = GT911;
      gtReset();
      Serial.printf("[nano] touch: GT911 at 0x%02X\n", _gt_addr);
      return true;
    }
    if (_i2c->scanID(BOARD_TOUCH_GT911_ALT)) {
      _gt_addr = BOARD_TOUCH_GT911_ALT;
      _chip = GT911;
      gtReset();
      Serial.printf("[nano] touch: GT911 at backup 0x%02X\n", _gt_addr);
      return true;
    }
#else
    if (_i2c->scanID(BOARD_TOUCH_GT911_ADDR)) {
      _gt_addr = BOARD_TOUCH_GT911_ADDR;
      _chip = GT911;
      gtReset();
      return true;
    }
#endif
#endif
    (void)_i2c;
    return false;
  }
#ifdef BOARD_TOUCH_TDDI_ADDR
  void readTDDI() {
    // JD9366 TDDI: report in a 6-byte packet, touch count at reg 0x02.
    uint8_t b[32] = {0};
    if (!_i2c->readRegister(BOARD_TOUCH_TDDI_ADDR, 0x00, b, 6)) { _n = 0; return; }
    int n = b[2] & 0x0F; if (n > 5) n = 5; _n = 0;
    for (int i = 0; i < n; ++i) {
      uint8_t p[4] = {0};
      _i2c->readRegister(BOARD_TOUCH_TDDI_ADDR, (uint8_t)(0x03 + i * 4), p, 4);
      int px = ((p[0] & 0x0F) << 8) | p[1];
      int py = ((p[2] & 0x0F) << 8) | p[3];
      if (px >= BOARD_PANEL_W || py >= BOARD_PANEL_H) continue;
      _points[_n++] = {(int16_t)lx(px, py), (int16_t)ly(px, py)};
    }
  }
#endif
#ifdef BOARD_TOUCH_GT911_ENABLE
  // GT911 (and every GT9xx) uses a 16-bit register address. The old code read
  // only one byte (0x4E/0x01), i.e. the wrong registers, which is why the chip
  // answered I2C probes but never produced points.
  // The GT911 shares GPIO7/8 with the ES8311 codec and the SD card's on-chip LDO.
  // Those other users (different I2C drivers) leave the Wire peripheral wedged after
  // boot: the probe's ID read works, but every later transaction NACKs. Recover by
  // re-initialising Wire, but only when a transaction actually fails, so normal
  // polling does not fight the other drivers for the pins on every call.
  bool _gt_raw_write(uint16_t reg, uint8_t val) {
    Wire.beginTransmission(_gt_addr);
    Wire.write((uint8_t)(reg >> 8)); Wire.write((uint8_t)reg);
    Wire.write(val);
    return Wire.endTransmission() == 0;
  }
  bool _gt_raw_read(uint16_t reg, uint8_t* buf, size_t len) {
    Wire.beginTransmission(_gt_addr);
    Wire.write((uint8_t)(reg >> 8)); Wire.write((uint8_t)reg);
    if (Wire.endTransmission(true) != 0) return false;
    const size_t got = Wire.requestFrom((int)_gt_addr, (int)len, (int)true);
    if (got != len) return false;
    for (size_t i = 0; i < len; ++i) buf[i] = Wire.read();
    return true;
  }
  void _gt_retake(void) {
    Wire.end();
    Wire.begin(BOARD_I2C_SDA, BOARD_I2C_SCL, BOARD_I2C_FREQ);
  }
  bool gtWrite(uint16_t reg, uint8_t val) {
    if (_gt_raw_write(reg, val)) return true;
    _gt_retake();
    return _gt_raw_write(reg, val);
  }
  bool gtRead(uint16_t reg, uint8_t* buf, size_t len) {
    if (_gt_raw_read(reg, buf, len)) return true;
    memset(buf, 0, len);
    _gt_retake();                       // bus was stolen by the codec/LDO: re-take it
    if (_gt_raw_read(reg, buf, len)) return true;
    memset(buf, 0, len);
    return false;
  }
  void gtReset() {
    uint8_t id[4] = {0};
    if (gtRead(0x8140, id, 4)) {
      id[3] = 0;
      Serial.printf("[nano] touch: GT911 id %.4s at 0x%02X\n", (char*)id, _gt_addr);
    }
    // Vendor STM32/GT9xx init: soft reset (0x02) then normal operation (0x00).
    // 0x8040 reads 0xFF without this (controller not scanning, 0x814E stays 0).
    gtWrite(0x8040, 0x02); delay(10); gtWrite(0x8040, 0x00); delay(100);
  }
#endif
  void readGT911() {
#ifdef BOARD_TOUCH_GT911_ENABLE
    uint8_t hdr[1] = {0};
    if (!gtRead(0x814E, hdr, 1)) {
      static uint32_t ferr = 0;
      if (++ferr <= 4 || ferr % 500 == 0) Serial.println("[nano] touch GT911: status read FAILED");
      _n = 0; return;
    }
    if (_gt_watch) {
      static uint32_t w = 0;
      if (++w % 10 == 1) Serial.printf("[nano] GT911 814E=0x%02X\n", hdr[0]);
    }
    int n = hdr[0] & 0x0F;
    if (!(hdr[0] & 0x80) || n == 0 || n > 5) {
      if (hdr[0] & 0x80) gtWrite(0x814E, 0x00);   // stale data: clear it
      _n = 0; return;
    }
    // Vendor/esp_lcd_touch_gt911 format: status at 0x814E, then points from 0x814F,
    // 8 bytes each: track_id, XL, XH, YL, YH, sizeL, sizeH, reserved. Crucially the
    // status flag is cleared AFTER reading the coordinates (clearing first resets the
    // controller's report buffer and the following reads come back empty).
    uint8_t b[40] = {0};
    bool ok = gtRead(0x814F, b, (size_t)(n * 8));
    gtWrite(0x814E, 0x00);                        // clear only after reading
    if (!ok) { _n = 0; return; }
    _n = 0;
    for (int i = 0; i < n; ++i) {
      const int off = i * 8;
      int px = ((int)b[off + 2] << 8) | b[off + 1];
      int py = ((int)b[off + 4] << 8) | b[off + 3];
      if (px >= BOARD_PANEL_W || py >= BOARD_PANEL_H) continue;
      const int lxx = lx(px, py), lyy = ly(px, py);
      static uint32_t dbg = 0;
      if (++dbg <= 8 || dbg % 200 == 0)
        Serial.printf("[nano] touch GT911 p%d raw=(%d,%d) logical=(%d,%d)\n", i, px, py, lxx, lyy);
      _points[_n++] = {(int16_t)lxx, (int16_t)lyy};
    }
#else
    _n = 0;
#endif
  }
public:
  // Serial diagnostics: raw GT911 register dump + status watch (no touch needed to probe).
  void gtDump(uint16_t reg, uint8_t len = 16) {
#ifdef BOARD_TOUCH_GT911_ENABLE
    uint8_t b[32] = {0};
    if (len > sizeof(b)) len = sizeof(b);
    bool ok = gtRead(reg, b, len);
    Serial.printf("[nano] GT911 reg 0x%04X len=%u %s:", reg, len, ok ? "ok" : "FAIL");
    for (uint8_t i = 0; i < len; ++i) Serial.printf(" %02X", b[i]);
    Serial.println();
#else
    (void)reg; (void)len; Serial.println("[nano] GT911 not enabled on this target");
#endif
  }
  void gtWatch(bool on) { _gt_watch = on; }
public:
  NanoTouch(NanoI2C* i2c) : _i2c(i2c) {}
  void begin() { if (!probe()) Serial.println("[nano] touch: no controller found"); }
  void update() {
    if (_chip == NONE) { if (!probe()) { _n = 0; return; } }
#ifdef BOARD_TOUCH_TDDI_DIRECT
    if (_chip == TDDI_DIRECT) { readTDDIDirect(); return; }
#endif
#ifdef BOARD_TOUCH_TDDI_ADDR
    if (_chip == TDDI) readTDDI();
#endif
#ifdef BOARD_TOUCH_GT911_ADDR   // boards whose panel is TDDI-only skip the GT911 path entirely
    else readGT911();
#endif
  }
  size_t getCount() const { return _n; }
  const Point& getDetail(size_t i) const { static const Point zero{0,0}; return i < _n ? _points[i] : zero; }
};

// ===========================================================================
// Power: Nano has fixed USB power, no PMIC / fuel gauge. setExtOutput (the
// Tab5 USB-A 5V switch) becomes a no-op; powerOff() is a soft reset.
// ===========================================================================
class NanoPower {
public:
  bool setExtOutput(bool, m5::ext_port_mask_t = (m5::ext_port_mask_t)0xFF) { return true; }
  void setExtPower(bool e, m5::ext_port_mask_t m = (m5::ext_port_mask_t)0xFF) { setExtOutput(e, m); }
  void powerOff(void) { Serial.println("[nano] powerOff: soft restart"); ESP.restart(); }
  float getBatteryVoltage(void) { return 0; }   // no gauge on Nano
  float getBatteryCurrent(void) { return 0; }
  bool isCharging(void) { return false; }
};

// ===========================================================================
// RTC: Nano has an optional battery-backed RTC socket, usually unpopulated.
// Use the system clock (set by SNTP/web) and persist it in NVS across reboots.
// ===========================================================================
class NanoRtc {
  Preferences _p;
public:
  bool isEnabled(void) { return true; }   // system clock is always available
  void begin(void) { _p.begin("nano_rtc", false); }
  time_t stored(void) { return (time_t)_p.getULong("utc", 0); }
  void save(void) { _p.putULong("utc", (unsigned long)time(nullptr)); }
  void setSystemTimeFromRtc(void) {
    time_t t = stored();
    if (t >= 1704067200) { struct timeval tv{(time_t)t, 0}; settimeofday(&tv, nullptr); }
  }
  m5::rtc_datetime_t getDateTime(void) {
    time_t t = time(nullptr); struct tm u; gmtime_r(&t, &u); return m5::rtc_datetime_t(u);
  }
  void setDateTime(const m5::rtc_datetime_t& dt) {
    struct tm t = dt.get_tm(); time_t utc = mktime(&t);
    struct timeval tv{utc, 0}; settimeofday(&tv, nullptr); save();
  }
  void setDateTime(const tm* t) {
    if (!t) return; struct tm v = *t; time_t utc = mktime(&v);
    struct timeval tv{utc, 0}; settimeofday(&tv, nullptr); save();
  }
};

// ===========================================================================
// Speaker: I2S output via ES8311 on the Nano. The tiny386 mixer produces a
// 44.1 kHz 16-bit stereo stream; playRaw() queues blocks to an I2S task.
// The amp (GPIO53) is enabled while playing. Codec init is issued over I2C.
// ===========================================================================
class NanoSpeaker {
  i2s_chan_handle_t _tx = nullptr;
  Preferences _p;
  uint8_t _vol = 160;
  bool _begun = false;
  static constexpr int QUEUE = 8;

  bool codecWrite(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(BOARD_ES8311_ADDR);
    Wire.write(reg); Wire.write(val);
    return Wire.endTransmission() == 0;   // checked: a NACK means the codec is off the bus
  }
  bool codecSetup() {
    // ES8311 for playback, slave mode, MCLK from the P4 (256 x fs at 44.1 kHz): the register
    // sequence of the BSP's es8311 driver (espressif/esp_codec_dev: es8311_open + es8311_start +
    // I2S 16-bit + volume + unmute), the one the Nano's factory firmware uses. Register 0x32 is
    // the DAC's volume, linear from -95.5 dB (0x00) to +32 dB (0xFF); the sequence this replaced
    // left it at 0x03 -- silence, as good as no speaker at all.
    bool ok = true;
    ok &= codecWrite(0x0D, 0xFA);   // system, power up
    ok &= codecWrite(0x44, 0x08);   // I2C noise immunity (the driver writes it twice on purpose)
    ok &= codecWrite(0x44, 0x08);
    ok &= codecWrite(0x01, 0x30);   // clock manager: clocks on, conservative first
    ok &= codecWrite(0x02, 0x00);
    ok &= codecWrite(0x03, 0x10);
    ok &= codecWrite(0x16, 0x24);
    ok &= codecWrite(0x04, 0x10);
    ok &= codecWrite(0x05, 0x00);
    ok &= codecWrite(0x0B, 0x00);
    ok &= codecWrite(0x0C, 0x00);
    ok &= codecWrite(0x10, 0x1F);
    ok &= codecWrite(0x11, 0x7F);
    ok &= codecWrite(0x00, 0x80);   // reset released, slave mode
    ok &= codecWrite(0x01, 0x3F);   // MCLK taken from outside the chip
    ok &= codecWrite(0x13, 0x10);
    ok &= codecWrite(0x1B, 0x0A);
    ok &= codecWrite(0x1C, 0x6A);
    ok &= codecWrite(0x44, 0x58);   // the internal reference (ADCL + DACR)
    // the DAC's path on (es8311_start, output mode):
    ok &= codecWrite(0x0E, 0x02);
    ok &= codecWrite(0x12, 0x00);   // the DAC enabled
    ok &= codecWrite(0x14, 0x1A);
    ok &= codecWrite(0x0D, 0x01);
    ok &= codecWrite(0x15, 0x40);
    ok &= codecWrite(0x37, 0x08);   // its ramp rate
    ok &= codecWrite(0x45, 0x00);
    ok &= codecWrite(0x09, 0x0C);   // the DAC's serial port: I2S format, 16-bit, on
    ok &= codecWrite(0x0A, 0x0C);   // the ADC's too (idle, but matches the I2S stream)
    ok &= codecWrite(0x31, 0x00);   // not muted
    ok &= codecVol(_vol);           // the volume, at the codec (reg 0x32)
    return ok;
  }
  bool codecVol(uint8_t v) {   // the DAC's volume register, linear -95.5 dB (0) .. +32 dB (0xFF)
    return codecWrite(0x32, v);
  }
public:
  struct config_t { uint32_t sample_rate = 44100; bool stereo = true; int task_pinned_core = 0; int task_priority = 5; };
  config_t config(void) { return _cfg; }
  void config(const config_t& c) { _cfg = c; }
private:
  config_t _cfg;
public:
  bool begin(void) {
    if (_begun) return true;
    _p.begin("nano_spk", false); _vol = _p.getUChar("vol", 160);
    pinMode(BOARD_AMP_EN, OUTPUT); digitalWrite(BOARD_AMP_EN, LOW);
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_desc_num = QUEUE; cc.dma_frame_num = 256;
    if (i2s_new_channel(&cc, &_tx, nullptr) != ESP_OK) return false;
    i2s_std_config_t sc = {0};
    sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(_cfg.sample_rate);
    sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                   _cfg.stereo ? I2S_SLOT_MODE_STEREO : I2S_SLOT_MODE_MONO);
    sc.gpio_cfg = { .mclk = (gpio_num_t)BOARD_I2S_MCLK, .bclk = (gpio_num_t)BOARD_I2S_SCLK,
                    .ws = (gpio_num_t)BOARD_I2S_LRCK, .dout = (gpio_num_t)BOARD_I2S_DOUT,
                    .din = (gpio_num_t)BOARD_I2S_DIN };
    if (i2s_channel_init_std_mode(_tx, &sc) != ESP_OK) { i2s_del_channel(_tx); _tx = nullptr; return false; }
    codecSetup();
    i2s_channel_enable(_tx);
    _begun = true; return true;
  }
  size_t playRaw(const void* data, size_t len, uint32_t rate, bool /*suspend*/, int /*gain*/, uint8_t /*ch*/) {
    // len counts 16-bit SAMPLES (M5Unified's playRaw semantics, as audio.h passes it: a stereo block
    // of 1024 frames is 2048 samples); the channel takes bytes -- len * 4 read past every block.
    if (!_begun || !_tx) return 0;
    digitalWrite(BOARD_AMP_EN, HIGH);
    size_t written = 0;
    i2s_channel_write(_tx, data, len * 2, &written, pdMS_TO_TICKS(200));
    return len;
  }
  int isPlaying(uint8_t) { return 0; }    // blocking writes: never more than one block queued
  void setVolume(uint8_t v) { _vol = v; codecVol(v); _p.putUChar("vol", v); }   // applied at the codec's DAC
  uint8_t getVolume(void) { return _vol; }
  void amp(bool on) { digitalWrite(BOARD_AMP_EN, on ? HIGH : LOW); }   // the NS4150's enable (GPIO53)
  bool restart() {   // the register sequence again (the I2S clocks running), as serial "spk restart"
    if (!_begun) return false;
    return codecSetup();
  }
  void tone(uint32_t freq, uint32_t duration, uint8_t ch = 0) {   // a test tone, stereo as the stream is
    const int n = 512;   // frames per call
    int16_t buf[n * 2];
    for (int i = 0; i < n; ++i) {
      const int16_t s = (int16_t)(sinf(2.0f * PI * freq * i / _cfg.sample_rate) * 12000);
      buf[2 * i] = s; buf[2 * i + 1] = s;
    }
    const uint32_t ms = (uint32_t)((uint64_t)n * 1000 / _cfg.sample_rate);   // one call's worth
    for (uint32_t t = 0; t < (duration + ms - 1) / ms; ++t) playRaw(buf, n * 2, _cfg.sample_rate, true, 1, ch);
  }
};

// ===========================================================================
// The global M5 object: only the members tab5-pc actually touches.
// ===========================================================================
class M5UnifiedShim {
  NanoI2C _i2c;
public:
  NanoDisplay Display;
  NanoTouch Touch{&_i2c};
  NanoSpeaker Speaker;
  NanoPower Power;
  NanoRtc Rtc;
  NanoI2C& In_I2C = _i2c;
  NanoI2C& Ex_I2C = _i2c;

  struct config_t {
    bool output_power, internal_imu, internal_mic,
         internal_spk, internal_rtc, internal_led;
    uint8_t led_brightness;
    int serial_baud;
    config_t()
      : output_power(true), internal_imu(true), internal_mic(true),
        internal_spk(true), internal_rtc(true), internal_led(true),
        led_brightness(0), serial_baud(115200) {}
  };
  config_t config(void) { return _cfg; }
  void config(const config_t& c) { _cfg = c; }

  void begin(const config_t& cfg = config_t{}) {
    _cfg = cfg;
    Wire.begin(BOARD_I2C_SDA, BOARD_I2C_SCL, BOARD_I2C_FREQ);
    Display.init();
    Display.setRotation(1);           // logical landscape; PPA writes 800x1280 portrait fb
    Rtc.begin();
    Rtc.setSystemTimeFromRtc();
    Touch.begin();
    Speaker.begin();
    pinMode(BOARD_AMP_EN, OUTPUT); digitalWrite(BOARD_AMP_EN, LOW);
    Serial.printf("[nano] M5 shim ready: panel %dx%d, DSI %d-lane, I2C %d/%d\n",
                  BOARD_PANEL_W, BOARD_PANEL_H, BOARD_PANEL_LANES, BOARD_I2C_SDA, BOARD_I2C_SCL);
  }
  void update(void) { Touch.update(); }
private:
  config_t _cfg;
};

extern M5UnifiedShim M5;
