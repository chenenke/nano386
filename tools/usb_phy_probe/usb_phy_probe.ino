// Arduino-side USB PHY probe for ESP32-P4-NANO.
//
// IDF 6.1.1 enumerates the keyboard/mouse fine with peripheral_map=BIT0|BIT1,
// Arduino-ESP32 3.3.11 does not. This probe answers ONE question: is the old
// Arduino libusb.a failing at the PHY layer (because the HS / UTMI PHY is not
// set up, or is already claimed by TinyUSB), or deeper in the host stack?
//
// It manually configures the internal UTMI HS PHY (pin 49/50 = USB_DM/USB_DP,
// per Espressif usb_phy docs and the Waveshare NANO schematic), then installs
// the host library with skip_phy_setup=true so the old library cannot undo it.
#include <Arduino.h>
#include <usb/usb_host.h>
#include "esp_private/usb_phy.h"

static usb_phy_handle_t g_phy = nullptr;
static usb_host_client_handle_t g_cli = nullptr;

static void client_cb(const usb_host_client_event_msg_t *m, void *) {
  if (m->event == USB_HOST_CLIENT_EVENT_NEW_DEV)
    Serial.printf("[probe] NEW_DEV addr=%u\n", (unsigned)m->new_dev.address);
  else if (m->event == USB_HOST_CLIENT_EVENT_DEV_GONE)
    Serial.println("[probe] DEV_GONE");
}

static void lib_task(void *) {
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
  delay(600);
  Serial.println("\n\n===== ARDUINO USB PHY PROBE (ESP32-P4-NANO) =====");

  usb_phy_status_t st;
  esp_err_t e = usb_phy_get_phy_status(USB_PHY_TARGET_UTMI, &st);
  Serial.printf("[phy] UTMI status err=%d val=%d (0=FREE 1=IN_USE)\n", (int)e, (int)st);
  e = usb_phy_get_phy_status(USB_PHY_TARGET_INT, &st);
  Serial.printf("[phy] INT  status err=%d val=%d\n", (int)e, (int)st);

  usb_phy_config_t pc = {};
  pc.controller = USB_PHY_CTRL_OTG;
  pc.target = USB_PHY_TARGET_UTMI;
  pc.otg_mode = USB_OTG_MODE_HOST;
  pc.otg_speed = USB_PHY_SPEED_UNDEFINED;
  pc.ext_io_conf = nullptr;
  pc.otg_io_conf = nullptr;
  esp_err_t p = usb_new_phy(&pc, &g_phy);
  Serial.printf("[phy] usb_new_phy(UTMI, HOST) = %d\n", (int)p);

  // IDF 5.5.5's usb_host_install() only issues HOST_ALLOW_CONN itself when
  // skip_phy_setup == false. With skip_phy_setup=true the UTMI HS PHY never
  // gets its D+/D- 15k pulldowns enabled, so no connect is ever detected.
  // IDF 6.1.1 folded this into usb_new_phy()/otg mode setup instead.
  esp_err_t a = usb_phy_action(g_phy, USB_PHY_ACTION_HOST_ALLOW_CONN);
  Serial.printf("[phy] usb_phy_action(HOST_ALLOW_CONN) = %d\n", (int)a);

  usb_host_config_t hc = {};
  hc.skip_phy_setup = (p == ESP_OK);     // true: keep our UTMI PHY, don't let the old lib reconfigure
  hc.intr_flags = ESP_INTR_FLAG_LEVEL1;
  hc.peripheral_map = BIT(0);           // HS controller only (Type-A -> HS_PHY)
  esp_err_t h = usb_host_install(&hc);
  Serial.printf("[host] usb_host_install = %d skip_phy=%d map=0x%x\n",
                (int)h, (int)hc.skip_phy_setup, hc.peripheral_map);
  if (h != ESP_OK) { Serial.println("[probe] STOP: install failed"); return; }

  xTaskCreatePinnedToCore(lib_task, "usb_lib", 4096, nullptr, 10, nullptr, 0);

  usb_host_client_config_t cc = {};
  cc.is_synchronous = false;
  cc.max_num_event_msg = 8;
  cc.async.client_event_callback = client_cb;
  esp_err_t c = usb_host_client_register(&cc, &g_cli);
  Serial.printf("[host] client_register = %d\n", (int)c);

  for (int t = 0; t < 25; ++t) {
    if (g_cli) usb_host_client_handle_events(g_cli, pdMS_TO_TICKS(100));
    poll_devs(t);
    delay(1000);
  }
  Serial.println("[probe] ===== DONE (no reboot) =====");
}

void loop() { delay(1000); }
