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
#include <esp_netif.h>      // IDF-builtin: needed to start the lwIP/tcpip thread
#include <esp_event.h>
#ifdef BOARD_HAS_ETHERNET
#include "ethernet_init.h"  // example_eth_init(): IP101 PHY driver (ethernet_init component)
#include <esp_eth_netif_glue.h>
#endif

enum wl_status_t {
  WL_NO_SHIELD = 255, WL_IDLE_STATUS = 0, WL_NO_SSID_AVAIL = 1,
  WL_SCAN_COMPLETED = 2, WL_CONNECTED = 3, WL_CONNECT_FAILED = 4,
  WL_CONNECTION_LOST = 5, WL_DISCONNECTED = 6, WL_CONNECTING = 7,
};
#define WIFI_SCAN_RUNNING (-1)
#define WIFI_SCAN_FAILED  (-2)
#define WIFI_STA 1
// settings_ui.h compares encryptionType() against this; our shim always
// returns 0 ("open") since there are no networks on a board without a radio.
#define WIFI_AUTH_OPEN 0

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

// guest_net.h calls Network.begin() to bring up the lwIP/tcpip thread before
// it uses tcpip_callback() for the PC's NAT bridge. Even with no WiFi radio,
// the IDF lwIP stack must be initialised or tcpip_callback asserts "Invalid
// mbox".
//
// ESP32-P4-ETH: this board has NO C6 but DOES have an on-board IP101GRI Fast
// Ethernet PHY (RMII, MDC=GPIO31, MDIO=GPIO52, RST=GPIO51, auto PHY addr).
// Start it here so it becomes netif_default; guest_net.h then NATs the emulated
// PC's 192.168.77.0/24 through the Ethernet link (sdkconfig.defaults already
// enables LWIP_IP_FORWARD / IPV4_NAPT / PORTMAP). IP is via DHCP, so it works
// on any network; with no cable the driver just stays link-down, harmless.
class NanoNetwork {
public:
  bool begin(void) {
    (void)esp_netif_init();
    (void)esp_event_loop_create_default();
#ifdef BOARD_HAS_ETHERNET
    static bool eth_started = false;
    if (!eth_started) {
      eth_started = true;   // once, even on failure (do not spin during boot)
      uint8_t cnt = 0;
      esp_eth_handle_t* handles = nullptr;
      esp_err_t e = example_eth_init(&handles, &cnt);
      if (e == ESP_OK && cnt > 0) {
        esp_netif_config_t cfg = ESP_NETIF_DEFAULT_ETH();
        esp_netif_t* eth = esp_netif_new(&cfg);
        esp_netif_attach(eth, esp_eth_new_netif_glue(handles[0]));
        esp_netif_dhcpc_start(eth);   // DHCP: becomes the PC's uplink
        esp_eth_start(handles[0]);
        Serial.printf("[nano] eth: IP101 link up (%u port), DHCP started\n", cnt);
      } else {
        Serial.printf("[nano] eth: init failed: %s\n", esp_err_to_name(e));
      }
    }
#endif
    return true;
  }
};
extern NanoNetwork Network;

// ---- SD card power: on-chip LDO channel 4 (VO4) -----------------------------
// Handled inside SD_MMC.begin() of the arduino_compat shim.
inline bool nano_sd_power_on(void) { return true; }
