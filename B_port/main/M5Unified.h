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
#include "nano_board.h"
#include <M5GFX.h>              // real lgfx: LGFX_Device, fonts::Font4, TFT_*, lvgl glue
#include "Panel_JD9366.h"      // JD9366 DSI panel subclass (needs lgfx from M5GFX.h above)
#include <Wire.h>
#include <Preferences.h>
#include <esp_lcd_panel_ops.h>
#include <driver/i2s_std.h>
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
  uint8_t _sda = NANO_I2C_SDA, _scl = NANO_I2C_SCL;
  uint32_t _freq = NANO_I2C_FREQ;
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
    if (ok) {
      size_t got = Wire.requestFrom((int)addr, (int)len, (int)true);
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
// match NANO_PANEL_W/H and the verified DPI timing.
// ===========================================================================
class NanoDisplay : public lgfx::LGFX_Device {
  lgfx::Bus_DSI _bus;
  lgfx::Panel_JD9366 _panel;
public:
  NanoDisplay(void) {
    auto bcfg = _bus.config();
    bcfg.lane_num = NANO_PANEL_LANES;   // 2
    bcfg.lane_mbps = 1050;             // Waveshare BSP JD9366_PANEL_BUS_DSI_2CH_CONFIG(1050 Mbps/lane).
    bcfg.ldo_chan_id = 3;               // MIPI-DSI PHY LDO (SD card uses on-chip LDO ch4)
    bcfg.ldo_voltage_mv = 2500;
    _bus.config(bcfg);

    auto pcfg = _panel.config();
    pcfg.pin_rst = -1;            // Nano board: LCD reset is not connected
    pcfg.pin_cs = -1;             // DSI panels have no DC pin
    pcfg.panel_width  = NANO_PANEL_W;
    pcfg.panel_height = NANO_PANEL_H;
    pcfg.offset_x = 0; pcfg.offset_y = 0;
    pcfg.readable = false;
    pcfg.rgb_order = false;       // BGR, matches the IDF driver's madctl_val=0
    _panel.config(pcfg);

    auto dcfg = _panel.config_detail();
    dcfg.buffer = nullptr;        // lgfx allocates the single DPI framebuffer
    dcfg.dpi_freq_mhz = NANO_DPI_FREQ_MHZ;
    dcfg.hsync_back_porch = NANO_HSYNC_BACK;
    dcfg.hsync_pulse_width = NANO_HSYNC_PULSE;
    dcfg.hsync_front_porch = NANO_HSYNC_FRONT;
    dcfg.vsync_back_porch = NANO_VSYNC_BACK;
    dcfg.vsync_pulse_width = NANO_VSYNC_PULSE;
    dcfg.vsync_front_porch = NANO_VSYNC_FRONT;
    _panel.config_detail(dcfg);

    _panel.setBus(&_bus);         // Panel_Device::setBus() (not LGFX_Device)
    setPanel(&_panel);
  }

  // M5GFX's setBrightness() goes through M5Unified's power callbacks; on the
  // Nano the backlight is an on-chip LDO at I2C 0x45/0x96. Override it.
  void setBrightness(uint8_t brightness) {
    uint8_t v = (uint8_t)(255u * (unsigned)brightness / 255u);
    Wire.beginTransmission(NANO_BACKLIGHT_ADDR);
    Wire.write(NANO_BACKLIGHT_REG); Wire.write(v);
    Wire.endTransmission();
  }
  void brightness(uint8_t b) { setBrightness(b); }
};

// ===========================================================================
// Touch: poll only (Nano's touch INT is NC). Supports JD9366 TDDI @0x68 and
// GT911 @0x5D/0x14. Exposes M5.Touch's getCount()/getDetail() subset.
// Coordinates are converted into the 1280x720 logical landscape desktop:
//   panel portrait (px,py)  ->  logical (py, NANO_PANEL_W - px)
// with the same 40-pixel centring pad the PPA output uses.
// ===========================================================================
class NanoTouch {
public:
  struct Point { int16_t x, y; };
private:
  enum Chip { NONE, TDDI, GT911 } _chip = NONE;
  NanoI2C* _i2c;
  Point _points[5]; size_t _n = 0;
  static constexpr int PAD = (NANO_PANEL_H - 720) / 2;   // 40

  bool probe() {
    if (_i2c->scanID(NANO_TOUCH_TDDI_ADDR)) { _chip = TDDI; return true; }
    if (_i2c->scanID(NANO_TOUCH_GT911_ADDR)) { _chip = GT911; return true; }
    if (_i2c->scanID(NANO_TOUCH_GT911_ALT))  { _chip = GT911; return true; }
    return false;
  }
  void readTDDI() {
    // JD9366 TDDI: report in a 6-byte packet, touch count at reg 0x02.
    uint8_t b[32] = {0};
    if (!_i2c->readRegister(NANO_TOUCH_TDDI_ADDR, 0x00, b, 6)) { _n = 0; return; }
    int n = b[2] & 0x0F; if (n > 5) n = 5; _n = 0;
    for (int i = 0; i < n; ++i) {
      uint8_t p[4] = {0};
      _i2c->readRegister(NANO_TOUCH_TDDI_ADDR, (uint8_t)(0x03 + i * 4), p, 4);
      int px = ((p[0] & 0x0F) << 8) | p[1];
      int py = ((p[2] & 0x0F) << 8) | p[3];
      if (px >= NANO_PANEL_W || py >= NANO_PANEL_H) continue;
      _points[_n++] = {(int16_t)(py), (int16_t)(NANO_PANEL_W - px - 1 - PAD)};
    }
  }
  void readGT911() {
    uint8_t hdr[1] = {0};
    _i2c->readRegister(NANO_TOUCH_GT911_ADDR, 0x4E, hdr, 1);
    int n = (hdr[0] & 0x0F) > 5 ? 5 : (hdr[0] & 0x0F);
    if (!n) { _n = 0; return; }
    // Points start at reg 0x03, 6 bytes each: XH,XL,YH,YL,size,reserved.
    // Read from 0x01 so b[2+i*6]=XH, b[3+i*6]=XL, b[4+i*6]=YH, b[5+i*6]=YL.
    uint8_t b[40] = {0};
    _i2c->readRegister(NANO_TOUCH_GT911_ADDR, 0x01, b, (size_t)(n * 6 + 1));
    _n = 0;
    for (int i = 0; i < n; ++i) {
      int px = ((b[2 + i * 6] & 0x0F) << 8) | b[3 + i * 6];
      int py = ((b[4 + i * 6] & 0x0F) << 8) | b[5 + i * 6];
      if (px >= NANO_PANEL_W || py >= NANO_PANEL_H) continue;
      _points[_n++] = {(int16_t)(py), (int16_t)(NANO_PANEL_W - px - 1 - PAD)};
    }
  }
public:
  NanoTouch(NanoI2C* i2c) : _i2c(i2c) {}
  void begin() { if (!probe()) Serial.println("[nano] touch: no controller found"); }
  void update() {
    if (_chip == NONE) { if (!probe()) { _n = 0; return; } }
    if (_chip == TDDI) readTDDI(); else readGT911();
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

  void codecWrite(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(NANO_ES8311_ADDR);
    Wire.write(reg); Wire.write(val); Wire.endTransmission();
  }
  bool codecSetup() {
    // ES8311 minimal playback init: reset, slave mode, 16-bit, 44.1k from MCLK.
    // Register map matches the Nano BSP's ES8311 configuration.
    codecWrite(0x00, 0x80); delay(2); codecWrite(0x00, 0x00);   // reset
    codecWrite(0x01, 0x2F); codecWrite(0x02, 0x2F);
    codecWrite(0x03, 0x10); codecWrite(0x04, 0x00);
    codecWrite(0x05, 0x00); codecWrite(0x06, 0x0A);
    codecWrite(0x07, 0x0A); codecWrite(0x08, 0x00);
    codecWrite(0x09, 0x00); codecWrite(0x0A, 0x0A);
    codecWrite(0x0B, 0x0A); codecWrite(0x0D, 0x01);
    codecWrite(0x10, 0x10); codecWrite(0x11, 0x02);
    codecWrite(0x12, 0x00); codecWrite(0x13, 0x10);
    codecWrite(0x14, 0x00); codecWrite(0x15, 0x00);
    codecWrite(0x16, 0x03); codecWrite(0x17, 0x00);
    codecWrite(0x18, 0x03); codecWrite(0x19, 0x00);
    codecWrite(0x1A, 0x00); codecWrite(0x1B, 0x00);
    codecWrite(0x1C, 0x00); codecWrite(0x1D, 0x00);
    codecWrite(0x1E, 0x00); codecWrite(0x1F, 0x00);
    codecWrite(0x20, 0x00); codecWrite(0x21, 0x07);
    codecWrite(0x22, 0x03); codecWrite(0x23, 0x00);
    codecWrite(0x25, 0x00); codecWrite(0x26, 0x00);
    codecWrite(0x27, 0x00); codecWrite(0x28, 0x00);
    codecWrite(0x29, 0x00); codecWrite(0x2A, 0x08);
    codecWrite(0x2B, 0x00); codecWrite(0x2C, 0x00);
    codecWrite(0x2D, 0x00); codecWrite(0x30, 0x10);
    codecWrite(0x31, 0x00); codecWrite(0x32, 0x03);
    codecWrite(0x33, 0x00); codecWrite(0x34, 0x00);
    codecWrite(0x35, 0x00); codecWrite(0x36, 0x00);
    codecWrite(0x37, 0x00); codecWrite(0x3A, 0x00);
    codecWrite(0x3C, 0x00); codecWrite(0x3D, 0x00);
    codecWrite(0x3E, 0x00); codecWrite(0x3F, 0x00);
    codecWrite(0x40, 0x00); codecWrite(0x41, 0x00);
    return true;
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
    pinMode(NANO_AMP_EN, OUTPUT); digitalWrite(NANO_AMP_EN, LOW);
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_desc_num = QUEUE; cc.dma_frame_num = 256;
    if (i2s_new_channel(&cc, &_tx, nullptr) != ESP_OK) return false;
    i2s_std_config_t sc = {0};
    sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(_cfg.sample_rate);
    sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                   _cfg.stereo ? I2S_SLOT_MODE_STEREO : I2S_SLOT_MODE_MONO);
    sc.gpio_cfg = { .mclk = (gpio_num_t)NANO_I2S_MCLK, .bclk = (gpio_num_t)NANO_I2S_SCLK,
                    .ws = (gpio_num_t)NANO_I2S_LRCK, .dout = (gpio_num_t)NANO_I2S_DOUT,
                    .din = (gpio_num_t)NANO_I2S_DIN };
    if (i2s_channel_init_std_mode(_tx, &sc) != ESP_OK) { i2s_del_channel(_tx); _tx = nullptr; return false; }
    codecSetup();
    i2s_channel_enable(_tx);
    _begun = true; return true;
  }
  size_t playRaw(const void* data, size_t len, uint32_t rate, bool /*suspend*/, int /*gain*/, uint8_t /*ch*/) {
    if (!_begun || !_tx) return 0;
    digitalWrite(NANO_AMP_EN, HIGH);
    size_t written = 0;
    i2s_channel_write(_tx, data, len * 4, &written, pdMS_TO_TICKS(200));
    return len;
  }
  int isPlaying(uint8_t) { return 0; }    // blocking writes: never more than one block queued
  void setVolume(uint8_t v) { _vol = v; _p.putUChar("vol", v); }
  uint8_t getVolume(void) { return _vol; }
  void tone(uint32_t freq, uint32_t duration, uint8_t ch = 0) {
    const int n = 1024; int16_t buf[n];
    for (int i = 0; i < n; ++i) buf[i] = (int16_t)(sinf(2.0f * PI * freq * i / _cfg.sample_rate) * 8000);
    for (uint32_t t = 0; t < duration / 23; ++t) playRaw(buf, n / 2, _cfg.sample_rate, true, 1, ch);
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
    Wire.begin(NANO_I2C_SDA, NANO_I2C_SCL, NANO_I2C_FREQ);
    Display.init();
    Display.setRotation(1);           // logical landscape; PPA writes 800x1280 portrait fb
    Rtc.begin();
    Rtc.setSystemTimeFromRtc();
    Touch.begin();
    Speaker.begin();
    pinMode(NANO_AMP_EN, OUTPUT); digitalWrite(NANO_AMP_EN, LOW);
    Serial.printf("[nano] M5 shim ready: panel %dx%d, DSI %d-lane, I2C %d/%d\n",
                  NANO_PANEL_W, NANO_PANEL_H, NANO_PANEL_LANES, NANO_I2C_SDA, NANO_I2C_SCL);
  }
  void update(void) { Touch.update(); }
private:
  config_t _cfg;
};

extern M5UnifiedShim M5;
