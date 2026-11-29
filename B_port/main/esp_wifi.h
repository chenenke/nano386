/* Local esp_wifi.h shim for the Nano port (Route B / ESP-IDF 6.1.1).
 *
 * ESP32-P4 has NO on-chip WiFi radio. tab5-pc's net.h calls
 * esp_wifi_start()/esp_wifi_stop() to toggle the Tab5's C6 radio, and
 * settings_ui.h compares encryptionType() against WIFI_AUTH_OPEN.
 * On the Nano the network is the IP101 RMII Ethernet link (see WiFi.h),
 * so both calls are compile-time no-ops. Keeping the original header name
 * lets the application sources stay 100% unchanged.
 *
 * Deliberately minimal: no wifi_auth_mode_t typedef (IDF's esp_wifi_types
 * owns that name) and no esp_wifi_* API surface beyond the two calls used.
 */
#pragma once
#include "esp_err.h"

#ifndef WIFI_AUTH_OPEN
#define WIFI_AUTH_OPEN 0
#endif

static inline esp_err_t esp_wifi_start(void) { return ESP_OK; }
static inline esp_err_t esp_wifi_stop(void)  { return ESP_OK; }
