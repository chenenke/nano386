// Minimal USB Host root-port probe (no display, no SD, no PC emulator).
// Cycles through 4 peripheral_map configurations across software reboots,
// printing the enumerated device address list for each. Index is persisted in
// NVS (Preferences) so it survives an abort()-driven reboot too.
//
// Board: Waveshare ESP32-P4-NANO(-WIFI6-DB). Per official hardware reference:
//   "USB 2.0 高速 OTG, Type-A 接口, 接 ESP32-P4 内置 USB PHY, 专用 DM/DP 引脚"
//   -- no on-board USB hub chip, no VBUS-enable GPIO in the GPIO table.
//
// IMPORTANT: intentionally NO usb_host_lib_set_root_port_power() calls here.
// A power cycle injects a spurious disconnect/reconnect race that makes hub.c
// assert; the verified BSP never does it either.
#include <Arduino.h>
#include <usb/usb_host.h>
#include <Preferences.h>
#include "esp_system.h"

static const unsigned kMaps[4]  = {0, BIT(0), BIT(1), BIT(0) | BIT(1)};
static const char*    kNames[4] = {"0 (default HS)", "BIT(0) HS", "BIT(1) FS", "BIT0|BIT1 (BSP)"};

static usb_host_client_handle_t g_cli = nullptr;
static int g_idx = 0;

static void client_cb(const usb_host_client_event_msg_t* m, void*) {
  if (m->event == USB_HOST_CLIENT_EVENT_NEW_DEV)
    Serial.printf("[probe] NEW_DEV addr=%u\n", (unsigned)m->new_dev.address);
  else if (m->event == USB_HOST_CLIENT_EVENT_DEV_GONE)
    Serial.println("[probe] DEV_GONE");
}

static void lib_task(void*) {
  for (;;) {
    uint32_t flags = 0;
    usb_host_lib_handle_events(portMAX_DELAY, &flags);
    if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
  }
}

static void poll_devs(int tag) {
  uint8_t addrs[16] = {};
  int n = 0;
  esp_err_t e = usb_host_device_addr_list_fill(16, addrs, &n);
  Serial.printf("[probe] t=%d bus devices=%d (err=%d) [", tag, n, (int)e);
  for (int i = 0; i < n; ++i) Serial.printf("%u ", addrs[i]);
  Serial.println("]");
}

void setup() {
  Serial.begin(115200);
  delay(400);

  // Persist BEFORE touching USB: if this config aborts, we still advance.
  Preferences prefs;
  prefs.begin("usbprobe", false);
  g_idx = prefs.getInt("idx", 0);
  if (g_idx < 0 || g_idx > 3) g_idx = 0;
  prefs.putInt("idx", (g_idx + 1) % 4);   // next config
  prefs.end();

  Serial.printf("\n\n========== USB PROBE cfg %d : peripheral_map=%s (0x%x) ==========\n",
               g_idx, kNames[g_idx], kMaps[g_idx]);

  usb_host_config_t hc = {};
  hc.skip_phy_setup = false;
  hc.intr_flags = ESP_INTR_FLAG_LEVEL1;
  hc.peripheral_map = kMaps[g_idx];
  esp_err_t e = usb_host_install(&hc);
  Serial.printf("[probe] usb_host_install = %d\n", (int)e);

  if (e == ESP_OK) {
    xTaskCreatePinnedToCore(lib_task, "usb_lib", 4096, nullptr, 10, nullptr, 0);
    usb_host_client_config_t cc = {};
    cc.is_synchronous = false;
    cc.max_num_event_msg = 8;
    cc.async.client_event_callback = client_cb;
    esp_err_t c = usb_host_client_register(&cc, &g_cli);
    Serial.printf("[probe] client_register = %d\n", (int)c);

    for (int t = 0; t < 10; ++t) {
      if (g_cli) usb_host_client_handle_events(g_cli, pdMS_TO_TICKS(100));
      poll_devs(t);
      delay(500);
    }
  }

  if (g_idx < 3) {
    Serial.printf("[probe] >>> reboot into cfg %d\n", g_idx + 1);
    delay(300);
    esp_restart();
  } else {
    Serial.println("[probe] ===== ALL 4 CONFIGS DONE =====");
  }
}

void loop() { delay(1000); }
