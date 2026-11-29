# B 方案（ESP-IDF 6.1.1）交付与验证结论

日期：2026-11-30　目标板：微雪 ESP32-P4-NANO（COM6，chip rev3.2，16MB Flash / 32MB PSRAM）

## 1. 结论

**USB 键鼠已支持，系统稳定运行。** B 方案固件已烧录并实机验证：USB Host 安装成功、HID 键盘/鼠标枚举成功、SeaBIOS 正常启动且不再重启循环。这是相对 A 方案（Arduino-ESP32 3.3.11，`bus devices=0`）的决定性突破。

以太网停用。原因是 NANO 上 Type-A USB HS PHY 与 RMII REF_CLK 争用 GPIO50（详见 §6），按用户「键鼠怎么也得支持」的优先级取键鼠。

## 2. 交付物

| 路径 | 说明 |
| --- | --- |
| `B/build/nano386_idf.bin` | 当前可烧录 app 镜像（4,008,160 B，app 分区 8MB，余 52%） |
| `B/release/nano386_idf_keyboard_ok.bin` | 稳定版快照（键鼠 OK、无 boot loop），用于回滚 |
| `A/release/nano386_idf_keyboard_ok.bin` | 归档副本 |
| `A/release/serial_idf_keyboard_ok.log` | 实机启动日志（25 秒，完整 boot → SeaBIOS） |
| `B/patches/README.md` + `ffconf.h.orig` | 共享 IDF 安装 patch 的说明与原件 |
| `B_port/` | B 工程源码快照（main / arduino_compat / 配置 / patches） |

## 3. 烧录参数

```bash
esptool --chip esp32p4 -p COM6 -b 460800 \
  --before default-reset --after hard-reset write-flash \
  --flash-mode dio --flash-size 16MB --flash-freq 80m \
  0x2000 bootloader/bootloader.bin \
  0x8000 partition_table/partition-table.bin \
  0x10000 nano386_idf.bin
```

只迭代 app 时可仅烧 `0x10000`（三段均已 `Hash of data verified`）。

## 4. 本轮关键修复：首次烧录后的 boot loop

首次烧录日志（`B/serial1.log`）显示 20 秒内重启 6 次：`Guru Meditation Error: Core 0 panic'ed (Store access fault)`。

用 `riscv32-esp-elf-addr2line` 解析崩溃 PC/栈，定位到 `setup() → disk_raw_setup() → image_runs() → f_open()`（`ff.c:3973` 的 `memset(fp->buf, 0, SS(fs))`）。

根因：IDF 6.1.1 开启 `CONFIG_FATFS_USE_DYN_BUFFERS=y`（`FF_USE_DYN_BUFFER=1`），`FIL.buf` 变为指针，`f_open()` 只在 `fp->buf == NULL` 时才分配缓冲区；而 `disk_access.h::image_runs()` 用 `heap_caps_malloc(sizeof(FIL))` 分配了**未清零**的 `FIL`，`f_open()` 读到垃圾指针并 `memset` 到 `0x53feefdf` → Store access fault。IDF 5.5.5 / Arduino 3.3.11 无动态缓冲区，原写法未暴露问题。

修复（`B/main/disk_access.h`）：

```cpp
FIL* fil = (FIL*)heap_caps_calloc(1, sizeof(FIL), MALLOC_CAP_INTERNAL);
```

重编仅 9 个目标、74 秒；重烧后 `cdc: /sdcard/cda.iso, raw access` 正常，boot loop 消失。

## 5. 实机验证（serial_idf_keyboard_ok.log 摘录）

```
[nano] usb_host_install: 0 (peripheral_map=0x3)
[nano] hid_host_install: 0
[nano] hid: device proto=1 sub=1 addr=1 iface=0
[nano] usb: HID keyboard addr=1 iface=0 connected
[nano] hid: device proto=2 sub=1 addr=1 iface=1
[nano] usb: HID mouse addr=1 iface=1 connected
SD card: 29832 MB
cdc: /sdcard/cda.iso, raw access
[nano] usb: probe client_register=0
[nano] usb: bus devices=1 (err=0) [1 ]
SeaBIOS (version rel-1.17.0-...)  /  PS2 keyboard initialized
No bootable device.  Retrying in 60 seconds.
```

`peripheral_map = BIT(0)|BIT(1)` 双根端口 + `espressif__usb_host_hid`，键盘报告经 `usb_kbd_poll()` diff、鼠标经 `input_put()` 进 PS/2 队列，链路完整。

## 6. 遗留问题：以太网（硬件引脚冲突）

日志：

```
E esp.emac.gpio: GPIO 50 is already reserved
E esp.emac: invalid EMAC RMII clock input GPIO
net: lwIP did not start: the PC has no network
```

IDF 6.1.1 `ETH_ESP32_EMAC_DEFAULT_CONFIG()` 对 ESP32-P4 硬编码 `clock_config.rmii.clock_gpio = 50`、`emac_dataif_gpio.rmii.tx_en_num = 49`；P4 的 RMII REF_CLK 合法 IO_MUX 脚只有 **32 / 44 / 50**，其中 44 被 SD（GPIO39–44 Slot0）占用、50 被 USB HS PHY 占用。原理图网表显示 RMII 数据脚与 IDF 默认一致（CRS_DV=28、RXD0=29、RXD1=30、TXD1=35、MDC=31、MDIO=52），说明 50 是板上真实时钟脚。

这也解释了 A 方案的现象：Arduino 3.3.11 的 USB Host 初始化失败、未占用 GPIO50，所以当时以太网能通；B 方案 USB Host 成功后占用该脚，以太网即失效。二者在 NANO 上是**同一 pad 的取舍**，不能靠 `esp_gpio_revoke()` 硬抢（会破坏键鼠），也不宜盲改到 GPIO32（板上该脚接扩展排针，非 IP101 时钟）。若日后需两者同时使用，可评估让键鼠走 FS 根端口 / 换板或 C 方案那台带触摸屏的 dev kit。

其他非阻塞项：`lcd.dsi: invalid frame buffer number`（PPA framebuffer 请求，不影响显示与运行）；SeaBIOS `No bootable device` 是当前 SD 上 `cda.iso` 镜像内容问题，非移植缺陷。

## 7. 编译期收敛要点（本轮之前完成）

- Arduino 薄壳：`Serial`/`String`/`IPAddress`/`Print`/`Stream`/`Wire`/`Preferences`/`SD_MMC`，`ESP`、`constrain`、`getULong/putULong`、F 宏冲突修复。
- 组件级 `-Wno-error`（arduino_compat / M5GFX / main），避免全量重编。
- `esp_wifi.h`、`mbedtls/sha256.h` 同名垫片；`esp_http_client`、`espressif__ip101` 等 REQUIRES 补齐。
- `sdkconfig` 手工打开 `LV_FONT_MONTSERRAT_14/20/24/28/32/36`、`LWIP_IP_FORWARD/IPV4_NAPT/NAPT_PORTMAP`（defaults 变更不会自动合并进已有 sdkconfig）。
- IDF 共享安装 patch：`components/fatfs/src/ffconf.h` 的 `FF_USE_EXPAND 0 → 1`，否则 `esp_vfs_fat_create_contiguous_file()` 链接期 `undefined reference to f_expand`。重装/升级 IDF 后需重打，见 `B_port/patches/README.md`。
- Windows 下 `riscv32-esp-elf-gcc` 多次 0% CPU 挂死，靠 `--no-ccache` + `ninja -j 1/2/4` + 杀进程链恢复。

## 8. 复现与回滚

- 复现：`cd B/build && ninja -j 2`；按 §3 烧录。
- 回滚到 A 版（无键鼠、以太网可用）：`A/release/nano_386.ino.merged.bin`。
- 回滚到 B 稳定版：`A/release/nano386_idf_keyboard_ok.bin`（只烧 `0x10000`）。
- B 工程完整源码仍在本机 `D:\hardware\esp32p4nano\B`；`B_port/` 为入库快照，`build/`、`managed_components/`、上游 `components/M5GFX/` 等可重建依赖不入库。
