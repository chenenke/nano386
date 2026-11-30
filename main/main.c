/* P4 Desktop: LVGL UI + USB keyboard/mouse + photo album
 * Board: Waveshare ESP32-P4-Module-DEV-KIT + 10.1" DSI screen (JD9365, no touch)
 * IDF:   v6.1.1   BSP: waveshare/esp32_p4_platform 2.0.1
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "lvgl.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "esp_netif.h"
#include "esp_eth.h"
#include "esp_event.h"
#include "lwip/sockets.h"
#include "ethernet_init.h"

#include "usb_input.h"
#include "ui.h"
#include "plc.h"

static const char *TAG = "main";

void app_main(void)
{
    /* verbose USB host/hub logging to diagnose device enumeration */
    esp_log_level_set("USB HOST", ESP_LOG_VERBOSE);
    esp_log_level_set("HUB", ESP_LOG_VERBOSE);
    esp_log_level_set("HCD DWC", ESP_LOG_VERBOSE);
    esp_log_level_set("EXT_HUB", ESP_LOG_VERBOSE);
    esp_log_level_set("EXT_PORT", ESP_LOG_VERBOSE);

    ESP_LOGI(TAG, "P4 desktop starting");

    /* Display: keep panel-native portrait 800x1280 (same as factory firmware;
     * ROTATE_90 + triple-partial flickers on this adapter/IDF combination) */
    bsp_display_cfg_t cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = ESP_LV_ADAPTER_ROTATE_0,
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_TRIPLE_PARTIAL,
        .touch_flags = {
            .swap_xy = 0,
            .mirror_x = 0,
            .mirror_y = 0,
        },
    };
    /* mirror the factory firmware's LVGL task setup */
    cfg.lv_adapter_cfg.task_stack_size = 16 * 1024;
    cfg.lv_adapter_cfg.task_priority = 10;
    cfg.lv_adapter_cfg.task_core_id = 1;
    cfg.lv_adapter_cfg.stack_in_psram = true;
    lv_display_t *disp = bsp_display_start_with_config(&cfg);
    if (!disp) {
        ESP_LOGE(TAG, "display init failed");
        return;
    }
    bsp_display_backlight_on();
    ESP_LOGI(TAG, "Display up (800x1280 portrait)");

    /* USB host: BSP installs the usb_host library (hub-capable) and
     * switches power to the Type-A connector group */
    esp_err_t err = bsp_usb_host_start(BSP_USB_HOST_POWER_MODE_USB_DEV, false);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "bsp_usb_host_start: %s", esp_err_to_name(err));
    } else {
        ESP_ERROR_CHECK(usb_input_start());
    }

    /* SD card for the photo album (optional) */
    if (bsp_sdcard_mount() == ESP_OK) {
        ESP_LOGI(TAG, "SD card mounted at /sdcard");
    } else {
        ESP_LOGW(TAG, "No SD card; photo album will be empty");
    }

    /* Ethernet: static IP, direct cable to the S7-200 SMART */
    {
        uint8_t eth_port_cnt = 0;
        esp_eth_handle_t *eth_handles = NULL;
        esp_err_t err = example_eth_init(&eth_handles, &eth_port_cnt);
        if (err == ESP_OK && eth_port_cnt > 0) {
            ESP_ERROR_CHECK(esp_netif_init());
            ESP_ERROR_CHECK(esp_event_loop_create_default());
            esp_netif_config_t cfg = ESP_NETIF_DEFAULT_ETH();
            esp_netif_t *eth_netif = esp_netif_new(&cfg);
            esp_eth_netif_glue_handle_t glue = esp_eth_new_netif_glue(eth_handles[0]);
            ESP_ERROR_CHECK(esp_netif_attach(eth_netif, glue));

            ESP_ERROR_CHECK(esp_netif_dhcpc_stop(eth_netif));
            esp_netif_ip_info_t ip_info = { 0 };
            inet_aton("192.168.2.10", &ip_info.ip);
            inet_aton("255.255.255.0", &ip_info.netmask);
            inet_aton("192.168.2.1", &ip_info.gw);
            ESP_ERROR_CHECK(esp_netif_set_ip_info(eth_netif, &ip_info));

            ESP_ERROR_CHECK(esp_eth_start(eth_handles[0]));
            ESP_LOGI(TAG, "Ethernet up, static IP 192.168.2.10 -> PLC 192.168.2.1");
        } else {
            ESP_LOGE(TAG, "ethernet init failed: %s", esp_err_to_name(err));
        }
    }

    /* PLC communication task (S7 client, poll + commands) */
    plc_start();

    /* UI + input devices on the LVGL context.
     * NANO build: input is the DSI touch panel (BSP registers the touch
     * indev automatically). USB keyboard/mouse stay compiled in but no
     * receiver is attached on this board. */
    bsp_display_lock(0);
    ui_init();
    bsp_display_unlock();

    ESP_LOGI(TAG, "UI ready");

    /* periodically surface input status */
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        int32_t mx, my;
        bool btn;
        usb_input_mouse_get(&mx, &my, &btn);
        ESP_LOGI(TAG, "kb=%d mouse=%d cursor=%d,%d btn=%d",
                 usb_input_keyboard_connected(), usb_input_mouse_connected(),
                 (int)mx, (int)my, (int)btn);
    }
}
