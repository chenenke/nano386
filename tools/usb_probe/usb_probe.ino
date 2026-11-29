// Single-configuration USB Host root-port probe (no display, no SD, no emulator).
// ONE boot, ONE config, NO reboot, NO power cycle -> unambiguous result.
//
// Why this config: Arduino-ESP32 3.3.11 hal/esp32p4/include/hal/usb_dwc_ll.h
//   #define USB_DWC_LL_GET_HW(num) (((num)==1) ? &USB_DWC_FS : &USB_DWC_HS)
// Waveshare hardware reference for ESP32-P4-NANO(-WIFI6-DB):
//   "USB 2.0 高速 OTG, Type-A 接口, 接 ESP32-P4 内置 USB PHY, 专用 DM/DP 引脚"
// i.e. the Type-A port uses the INTERNAL PHY (FS controller, num==1 -> BIT(1)).
// peripheral_map=0 selects the HS peripheral, which needs an EXTERNAL UTMI PHY
// that this board does not have -> that root port can never see a device.
#include <Arduino.h>
#include <usb/usb_host.h>
#include "esp_system.h"

#ifndef PROBE_MAP
#define PROBE_MAP BIT(1)          // FS controller / internal PHY (Type-A)
#endif

static usb_host_client_handle_t g_cli = nullptr;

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
  delay(500);
  Serial.printf("\n\n===== USB PROBE (single cfg) peripheral_map=0x%x =====\n", PROBE_MAP);

  // NO esp_log_level_set(): the prebuilt libusb.a has CONFIG_LOG_MAXIMUM_LEVEL=1.
  usb_host_config_t hc = {};
  hc.skip_phy_setup = false;
  hc.intr_flags = ESP_INTR_FLAG_LEVEL1;
  hc.peripheral_map = PROBE_MAP;
  esp_err_t e = usb_host_install(&hc);
  Serial.printf("[probe] usb_host_install = %d\n", (int)e);
  if (e != ESP_OK) { Serial.println("[probe] FAILED, stopping"); return; }

  xTaskCreatePinnedToCore(lib_task, "usb_lib", 4096, nullptr, 10, nullptr, 0);
  usb_host_client_config_t cc = {};
  cc.is_synchronous = false;
  cc.max_num_event_msg = 8;
  cc.async.client_event_callback = client_cb;
  esp_err_t c = usb_host_client_register(&cc, &g_cli);
  Serial.printf("[probe] client_register = %d\n", (int)c);

  // Deliberately NO usb_host_lib_set_root_port_power(): a power cycle injects a
  // disconnect/reconnect race that makes hub.c assert (see earlier probe logs).

  for (int t = 0; t < 16; ++t) {
    if (g_cli) usb_host_client_handle_events(g_cli, pdMS_TO_TICKS(100));
    poll_devs(t);
    delay(500);
  }
  Serial.println("[probe] ===== DONE (no reboot) =====");
}

void loop() { delay(1000); }
