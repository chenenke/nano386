/* WiFi.h -- no-op network shim for the ESP32-P4-Pico (BOARD_NO_WIFI).
 *
 * The Pico has NO on-board ESP32-C6 and no Ethernet PHY (Waveshare lists
 * "no on-board network"; WiFi/Ethernet examples are marked unsupported).
 * The esp_hosted component auto-initialises via a C constructor and aborts at
 * boot when no C6 answers, so it and esp_wifi_remote are removed from
 * idf_component.yml. This shim keeps the exact Arduino WiFi API surface used
 * by net.h / web.h / settings_ui.h / guest_net.h so those files compile
 * unchanged; every call is a harmless no-op that reports "no shield".
 *
 * On a board WITH the C6 (nano_w700 etc.), the real implementation in the
 * original project is used instead -- this file is only for the Pico build.
 */
#pragma once
#include <Arduino.h>
#include <IPAddress.h>

enum wl_status_t {
  WL_NO_SHIELD = 255, WL_IDLE_STATUS = 0, WL_NO_SSID_AVAIL = 1,
  WL_SCAN_COMPLETED = 2, WL_CONNECTED = 3, WL_CONNECT_FAILED = 4,
  WL_CONNECTION_LOST = 5, WL_DISCONNECTED = 6, WL_CONNECTING = 7,
};
#define WIFI_SCAN_RUNNING (-1)
#define WIFI_SCAN_FAILED  (-2)
#define WIFI_STA 1

class NanoWiFi {
public:
  void mode(uint8_t) {}
  void setAutoReconnect(bool) {}
  bool begin(const char*, const char*) { return false; }
  wl_status_t status(void) const { return WL_NO_SHIELD; }
  IPAddress localIP(void) const { return IPAddress((uint32_t)0); }
  void setSleep(bool) {}
  void disconnect(bool = false, bool = false) {}
  bool isStackUp(void) const { return false; }
  int16_t scanNetworks(bool = false) { return WIFI_SCAN_FAILED; }
  int scanComplete(void) { return WIFI_SCAN_FAILED; }
  void scanDelete(void) {}
  String SSID(int) { return String(); }
  int8_t RSSI(int) const { return -127; }
  int encryptionType(int) const { return 0; }
  int8_t RSSI(void) const { return -127; }
  int hostByName(const char*, IPAddress&) { return 0; }
  IPAddress dnsIP(uint8_t = 0) const { return IPAddress((uint32_t)0); }
};

extern NanoWiFi WiFi;

// guest_net.h calls Network.begin() to make sure lwIP is up before the PC's NAT
// bridge starts. With no WiFi driver there is nothing to seed; stay idempotent.
class NanoNetwork {
public:
  bool begin(void) { return true; }
};
extern NanoNetwork Network;

// ---- SD card power: on-chip LDO channel 4 (VO4) -----------------------------
// Handled inside SD_MMC.begin() of the arduino_compat shim.
inline bool nano_sd_power_on(void) { return true; }
