# The Arduino sketch, compiled as a normal IDF C++ component.
# nano_386.ino.cpp is arduino-cli's preprocessed output (auto-generated
# forward declarations included), so no .ino preprocessing is needed here.
file(GLOB NANO_SRC_C "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c")

idf_component_register(
  SRCS "main.cpp"
       "m5_shim.cpp"
       "lvgl_memory.cpp"
       "nano_386.ino.cpp"
       ${NANO_SRC_C}
  INCLUDE_DIRS "."
               "src"
               "hid_host"
               "${CMAKE_CURRENT_SOURCE_DIR}/../vendor/tiny386"
  REQUIRES arduino_compat
           M5GFX
           espressif__usb
           espressif__usb_host_hid
           lvgl__lvgl
           esp_wifi
           espressif__esp_wifi_remote
           espressif__esp_hosted
           esp_driver_ppa
           esp_mm
           esp_lcd
           esp_driver_i2s
           esp_driver_gpio
           esp_driver_sdmmc
           sdmmc
           fatfs
           esp_netif
           esp_eth
           esp_http_server
           esp_timer
           esp_psram
           nvs_flash
           esp_hw_support
           esp_rom
           esp_event
           lwip
           esp_http_client
           mbedtls
           heap
           soc
           vfs
           espressif__ip101
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error -Wno-unused-function -Wno-unused-variable)
