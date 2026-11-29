// SDSPI diagnostic that mirrors the *verified working* stage of Espressif
// issue IDFGH-18612 (ESP32-P4 rev3.2): SPI2 on the very same pins that SDMMC
// slot 0 uses, via IDF's esp_vfs_fat_sdspi_mount (NOT Arduino's SD library).
//
// Pins (Waveshare ESP32-P4-NANO / WIFI6 family):
//   SCK 43 (SD_CLK), MISO 39 (SD_D0), MOSI 44 (SD_CMD), CS 42 (SD_D3)
//   GPIO45 = SD_VDD_EN, LOW turns the card's P-FET on
//   LDO VO4 / channel 4 @ 3300 mV powers the card's IO domain + pull-ups
//
// Flash ONLY the app bin at 0x10000; restore release/nano_386.ino.bin after.

#include <Arduino.h>
#include <dirent.h>
#include <driver/gpio.h>
#include <driver/sdmmc_host.h>
#include <driver/sdspi_host.h>
#include <driver/spi_common.h>
#include <esp_heap_caps.h>
#include <esp_ldo_regulator.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>

#define SD_SCK  43
#define SD_MISO 39
#define SD_MOSI 44
#define SD_CS   42
#define SD_PWR  45

static void card_power_on() {
  pinMode(SD_PWR, OUTPUT);
  digitalWrite(SD_PWR, HIGH);   // off first
  delay(200);
  digitalWrite(SD_PWR, LOW);    // LOW = card powered (Waveshare docs)
  delay(500);                   // let VDD rise
}

static void list_dir(const char *path) {
  DIR *d = opendir(path);
  if (!d) { Serial.printf("  opendir %s failed\n", path); return; }
  int n = 0;
  struct dirent *e;
  while ((e = readdir(d)) && n < 30) { Serial.printf("  %s\n", e->d_name); ++n; }
  closedir(d);
  Serial.printf("  (%d entries)\n", n);
}

static bool try_sdspi(int khz, spi_host_device_t host_id) {
  Serial.printf("\n=== SDSPI host=%d @ %d kHz (SCK43/MISO39/MOSI44/CS42) ===\n",
                (int)host_id, khz);
  card_power_on();

  spi_bus_config_t bus = {};
  bus.mosi_io_num = SD_MOSI;
  bus.miso_io_num = SD_MISO;
  bus.sclk_io_num = SD_SCK;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = 4096;
  esp_err_t e = spi_bus_initialize(host_id, &bus, SPI_DMA_CH_AUTO);
  Serial.printf("  spi_bus_initialize: %s (0x%x)\n", esp_err_to_name(e), (int)e);
  if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return false;

  sdmmc_host_t host = SDSPI_HOST_DEFAULT();
  host.slot = host_id;
  host.max_freq_khz = khz;

  sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
  dev.host_id = host_id;
  dev.gpio_cs = (gpio_num_t)SD_CS;
  dev.gpio_cd = SDSPI_SLOT_NO_CD;
  dev.gpio_wp = SDSPI_SLOT_NO_WP;
  dev.gpio_int = GPIO_NUM_NC;

  esp_vfs_fat_mount_config_t mc = VFS_FAT_MOUNT_DEFAULT_CONFIG();

  sdmmc_card_t *card = nullptr;
  e = esp_vfs_fat_sdspi_mount("/sdcard", &host, &dev, &mc, &card);
  Serial.printf("  esp_vfs_fat_sdspi_mount: %s (0x%x)\n", esp_err_to_name(e), (int)e);
  bool ok = (e == ESP_OK);
  if (ok && card) {
    uint64_t bytes = (uint64_t)card->csd.capacity * card->csd.sector_size;
    Serial.printf("  card: %llu MB\n", (unsigned long long)(bytes >> 20));
    uint8_t *buf = (uint8_t *)heap_caps_aligned_alloc(64, 512, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (buf) {
      esp_err_t r = sdmmc_read_sectors(card, buf, 0, 1);
      Serial.printf("  read sector0: %s (0x%x), sig=%02x%02x, part0=0x%02x\n",
                    esp_err_to_name(r), (int)r, buf[510], buf[511], buf[446 + 4]);
      free(buf);
    }
    list_dir("/sdcard");
    FILE *f = fopen("/sdcard/tiny386.ini", "rb");
    Serial.printf("  tiny386.ini: %s\n", f ? "PRESENT" : "absent");
    if (f) fclose(f);
    esp_vfs_fat_sdcard_unmount("/sdcard", card);
  }
  spi_bus_free(host_id);
  return ok;
}

void setup() {
  Serial.begin(115200);
  delay(1200);
  Serial.println("\n[nano] IDF SDSPI diagnostic (P4 rev3.2)");

  esp_ldo_channel_config_t c = {};
  c.chan_id = 4;
  c.voltage_mv = 3300;
  esp_ldo_channel_handle_t h = nullptr;
  esp_err_t e = esp_ldo_acquire_channel(&c, &h);
  Serial.printf("[ldo] VO4 @3300mV: %s (0x%x)\n", esp_err_to_name(e), (int)e);

  struct Cfg { int khz; spi_host_device_t host; };
  static const Cfg cfgs[] = {
    {10000, SPI2_HOST},   // 1 MHz? no: 10 MHz -- the verified issue config
    {400,   SPI2_HOST},   // probing speed
    {10000, SPI3_HOST},   // try the other SPI host
    {20000, SPI2_HOST},
  };
  for (const Cfg &cfg : cfgs) {
    if (try_sdspi(cfg.khz, cfg.host)) {
      Serial.println("\n>>> WORKING SDSPI CONFIG FOUND (above)");
      break;
    }
    delay(400);
  }
  Serial.println("\n[nano] SDSPI diagnostic done");
}

void loop() { delay(1000); }
