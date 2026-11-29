/* WiFi.h -- network shim for the Nano port (Route A).
 *
 * ESP32-P4 has NO built-in WiFi. The Tab5 reaches WiFi through an ESP32-C6
 * over SDIO (esp-hosted). The Nano has the same C6 footprint but also has an
 * on-board IP101 RJ45 PHY, which is far simpler and already verified in the
 * local Nano ESP-IDF project. This shim keeps the original tab5-pc net.h /
 * web.h / settings_ui.h code 100% unchanged by mapping the Arduino WiFi API
 * onto the Ethernet link:
 *
 *   WiFi.mode()/begin()/setAutoReconnect()  -> start Ethernet + DHCP
 *   WiFi.status()                           -> WL_CONNECTED once an IP is set
 *   WiFi.localIP()                          -> the Ethernet IPv4 address
 *   WiFi.disconnect()/esp_wifi_start/stop() -> brief link down/up (no-op safe)
 *
 * Result: the web file manager works at http://<nano-ip>/ over the cable.
 * Wireless can be added later by dropping in the real esp-hosted WiFi.h;
 * the application code never needs to change.
 */
#pragma once
#include "nano_board.h"
#include <Arduino.h>
#include <esp_netif.h>
#include <esp_eth.h>
#include <esp_eth_phy_ip101.h>   // managed component espressif__ip101
#include <esp_event.h>
#include <esp_idf_version.h>
#include <IPAddress.h>             // Arduino core's IPAddress (do not redefine)
#include "lwip/dns.h"
#include "lwip/ip_addr.h"

enum wl_status_t {
  WL_NO_SHIELD = 255, WL_IDLE_STATUS = 0, WL_NO_SSID_AVAIL = 1,
  WL_SCAN_COMPLETED = 2, WL_CONNECTED = 3, WL_CONNECT_FAILED = 4,
  WL_CONNECTION_LOST = 5, WL_DISCONNECTED = 6, WL_CONNECTING = 7,
};

// Constants used by net.h / settings_ui.h. On the Nano there is no WiFi scan.
#define WIFI_STA          1
#define WIFI_SCAN_FAILED  (-2)
#define WIFI_SCAN_RUNNING (-1)
// WIFI_AUTH_OPEN comes from IDF's wifi_auth_mode_t; redefining it breaks that enum.
// esp_wifi_start/stop are declared by the Arduino core's esp_wifi_remote headers;
// do not redefine them here (the real symbols resolve to no-ops without C6).

class NanoWiFi {
  esp_netif_t* _netif = nullptr;
  bool _started = false;
public:
  // Arduino WiFi API surface used by tab5-pc -------------------------------
  void mode(uint8_t) { /* Ethernet is always station-like; nothing to switch */ }
  void setAutoReconnect(bool) { /* Ethernet reconnects at PHY level */ }
  bool begin(const char*, const char*) { return start(); }
  wl_status_t status(void) {
    if (!_started || !_netif) return WL_DISCONNECTED;
    esp_netif_ip_info_t ip{};
    if (esp_netif_get_ip_info(_netif, &ip) == ESP_OK && ip.ip.addr != 0) return WL_CONNECTED;
    return WL_CONNECTING;
  }
  IPAddress localIP(void) {
    esp_netif_ip_info_t ip{};
    if (_netif && esp_netif_get_ip_info(_netif, &ip) == ESP_OK) return IPAddress(ip.ip.addr);
    return IPAddress((uint32_t)0);
  }
  void setSleep(bool) { /* no modem sleep on Ethernet */ }
  void disconnect(bool = false, bool = false) { /* keep DHCP; see stop() */ }
  // WiFi scan API: Nano is Ethernet-only; report "no APs" so the settings UI
  // degrades gracefully instead of crashing (it just shows a scan-failed hint).
  int16_t scanNetworks(bool = false) { return WIFI_SCAN_FAILED; }
  int scanComplete(void) { return -1; }
  void scanDelete(void) {}
  String SSID(int = 0) { return String(); }
  int8_t RSSI(int = 0) { return -127; }
  int encryptionType(int = 0) { return 0; }   // WIFI_AUTH_OPEN == 0 (Ethernet has no AP auth)
  // DNS helpers used by the serial "dns <host>" debug command.
  int hostByName(const char* name, IPAddress& out) {
    if (!name || !*name) return 0;
    ip_addr_t addr{};
    if (dns_gethostbyname(name, &addr, nullptr, nullptr) == ERR_OK && addr.u_addr.ip4.addr) {
      out = IPAddress((uint32_t)addr.u_addr.ip4.addr);
      return 1;
    }
    return 0;
  }
  IPAddress dnsIP(uint8_t = 0) {
    esp_netif_dns_info_t d{};
    if (_netif && esp_netif_get_dns_info(_netif, ESP_NETIF_DNS_MAIN, &d) == ESP_OK)
      return IPAddress((uint32_t)d.ip.u_addr.ip4.addr);
    return IPAddress((uint32_t)0);
  }
  bool start(void) {
    if (_started) return true;
    esp_netif_config_t cfg = ESP_NETIF_DEFAULT_ETH();
    _netif = esp_netif_new(&cfg);
    if (!_netif) return false;
    // Nano RMII pinout (verified in the Nano IDF project):
    // MDC=31, MDIO=52, PHY RST=51, IP101 at auto address, RMII ref clock input.
    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_esp32_emac_config_t emac_config = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    emac_config.smi_gpio.mdc_num = NANO_ETH_MDC;
    emac_config.smi_gpio.mdio_num = NANO_ETH_MDIO;
    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    phy_config.phy_addr = ESP_ETH_PHY_ADDR_AUTO;
    phy_config.reset_gpio_num = NANO_ETH_RST;
    esp_eth_mac_t* mac = esp_eth_mac_new_esp32(&emac_config, &mac_config);
    esp_eth_phy_t* phy = esp_eth_phy_new_ip101(&phy_config);
    esp_eth_config_t eth_config = ETH_DEFAULT_CONFIG(mac, phy);
    esp_eth_handle_t eth = nullptr;
    if (esp_eth_driver_install(&eth_config, &eth) != ESP_OK) { _started = false; return false; }
    if (esp_netif_attach(_netif, esp_eth_new_netif_glue(eth)) != ESP_OK) { _started = false; return false; }
    esp_netif_dhcpc_start(_netif);
    esp_eth_start(eth);
    _started = true;
    Serial.printf("[nano] Ethernet up (IP101, MDC %d / MDIO %d / RST %d)\n",
                  NANO_ETH_MDC, NANO_ETH_MDIO, NANO_ETH_RST);
    return true;
  }
};

extern NanoWiFi WiFi;

// guest_net.h calls Network.begin() to make sure lwIP is up before the PC's
// NAT bridge starts. The ESP32-P4 has NO WiFi radio, so Arduino never calls
// esp_netif_init()/tcpip_init() at boot (unlike WiFi-enabled chips). Without
// it, guest_net_start()'s tcpip_callback() asserts "Invalid mbox" and the
// board reboot-loops. Initialise the stack here and start the IP101 link.
class NanoNetwork {
public:
  bool begin(void) {
    (void)esp_netif_init();
    (void)esp_event_loop_create_default();
    // Ethernet intentionally skipped: the Type-A USB Host (HS PHY) reserves GPIO50,
    // which the RMII REF_CLK needs (IDF 6.1.1 ETH_ESP32_EMAC_DEFAULT_CONFIG hardcodes
    // clock_gpio=50 on P4). Keyboard/mouse wins. WiFi comes later via the on-board
    // ESP32-C6 (esp-hosted); the panel degrades gracefully ("no network").
    Serial.printf("[nano] Ethernet disabled (GPIO50 shared with USB Host)\n");
    return true;
  }
};
extern NanoNetwork Network;

// ESP-IDF 5.x/6.x compatibility: IPAddress had operator uint32_t changes; net.h
// only calls toString(), so the shim above is sufficient.

// ---- SD card power: on-chip LDO channel 4 (VO4) --------------------------
// DO NOT acquire LDO ch4 here. Arduino-ESP32 3.3.11's SD_MMC.begin() already
// does it internally: its constructor sets _power_channel = BOARD_SDMMC_POWER_CHANNEL
// (= 4 for esp32p4), and begin() calls ldoSdmmcPrepareAcquire(4) to release the
// periman-owned VO4 handle, then sd_pwr_ctrl_new_on_chip_ldo(4) to take it over.
//
// The old hand-written acquire here ran *before* begin() and grabbed ch4 without
// going through that hand-off, so begin()'s own acquire failed with
//   "esp_ldo_acquire_channel: already in use by others or not adjustable"
// and the mount fell through to "SD card: none". Verified against the Waveshare
// BSP (bsp_sdcard_mount(): exactly one sd_pwr_ctrl_new_on_chip_ldo(4) call).
// DSI PHY uses ch3 (2500 mV), SD uses ch4 (3300 mV) -- no real channel conflict.
inline bool nano_sd_power_on(void) {
  return true;  // handled by SD_MMC.begin(); kept as a no-op hook for the call site
}

