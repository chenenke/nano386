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

## 9. 第二轮交付（2026-11-30 晚）：图标、无触摸屏的面板操作、以太网停用

用户实测三问题 → 根因与修复（全部实机验证通过）：

1. **SETUP 页按钮图标变方框**：B 的 `src/px_fonts.c` fallback 曾被改为 `NULL`（A 为 `montserrat_20/28`，LV_SYMBOL_* 符号靠 fallback 字体渲染）。恢复 fallback 即修。已实测恢复。
2. **键鼠"无反应"真相**：串口抓取 75 秒收到 116 个键盘报文 + 404 个鼠标报文（`serial3.log`）——**USB 键鼠链路完全正常**。真正原因是 NANO 屏无触摸 + 键盘无 Scroll Lock，而 tab5 设计上：面板开着时键盘只进面板文本框、鼠标报文被丢弃。
3. **虚拟鼠标（新功能）**：面板打开时把 USB 鼠标的相对位移累加成 LVGL 1280x720 绝对坐标（`usb_hid.h: vmouse_move()`），`settings_ui.h: ui_touch()` 作为 pointer indev 上报，`lv_layer_top()` 上的 14x14 青色方框光标跟随。实测可点 SETUP 页所有按钮。两个关键修复：光标对象必须去掉 `LV_OBJ_FLAG_CLICKABLE`（否则顶层层对象拦截一切点击）；鼠标按键按住期间冻结光标（防手抖变拖动，点击稳如钉）。
4. **面板切换键**：新增 `Ctrl+Alt+P`（开关面板）与 `Esc`（面板打开时关闭），与 Scroll Lock 并存（`usb_kbd_poll()` 的 tog 条件）。Mini 键盘可用。
5. **以太网正式停用**：`WiFi.h: NanoNetwork::begin()` 跳过 IP101 初始化（GPIO50 与 USB HS PHY 硬冲突），消除启动报错。原理图确认板上有 **ESP32-C6-MINI-1**（U1），WiFi 可后续走 esp-hosted 移植。
6. 面板关闭后 PC 屏打字实测有效（SeaBIOS/DOS 响应）；PC 屏鼠标注入 PS/2 在 DOS 需 CTMOUSE 驱动（Tab5 原设计即如此），侧边 Power 等按钮暂不可用（side_ui 走触摸路径）。
7. 遗留：面板上鼠标移动流畅度一般（无线接收器本身分辨率低）；键盘 Tab 在面板无导航（LVGL group 未接）；WiFi(C6) 未移植。

| 新交付物 | 说明 |
| --- | --- |
| `A/release/nano386_idf_vmouse.bin` | 本轮稳定版（图标+虚拟鼠标+面板键+以太网停用），只烧 `0x10000` |
| `A/release/serial_idf_vmouse_panel.log` | 面板交互实测日志（含 116 键盘/404 鼠标报文证据） |

## 10. 第三轮交付（2026-11-30）：C6 WiFi 全通 + GitHub 推送 + 标题改名

**GitHub 推送**：`github.com/chenenke/nano386`（2026-12-01 由 espos 更名；main + 全部 tag；SSH 公钥未登记，走 HTTPS 凭据管理器）。

**C6 WiFi 移植完成，实机全链路验证通过**：扫描 ✓ → 连接（自动重连，`wifi: up, http://172.16.10.24/`）✓ → Web 管理页 ✓ → **大文件上传不重启 ✓**。

关键事实与修复：
1. 组件线（微雪 factory 同款）：`espressif/esp_wifi_remote >=1.6,<2.0` + `espressif/esp_hosted >=2.12,<3.0`，IDF 6.1.1 内建 esp_wifi remote Kconfig。板级零引脚修改：SDMMC slot 1（CLK18/CMD19/D0-3=14-17）+ C6 复位 GPIO54，与 esp_hosted P4 EV 板默认一致。
2. `main/WiFi.h` 全重写：Arduino WiFi API → 真 esp_wifi_remote（事件驱动状态机、异步扫描、断线自动重连）；删除 `esp_wifi.h` no-op 垫片。
3. **SD 卡与 C6 抢 slot 1**（P4 的 `SDMMC_HOST_DEFAULT()` 就是 slot 1！）：SD_MMC shim 显式 `host.slot = SDMMC_HOST_SLOT_0`（引脚 43/44/39-42 不变，与微雪 BSP 一致）。
4. **上传崩溃根因**：C6 旧固件不报缓冲数 → host SDIO RX 缓冲动态分配 → 内部堆耗尽 → `assert sdio_drv.c:1326`。修复：`CONFIG_ESP_HOSTED_MEMPOOL_PREFER_SPIRAM=y`（P4 GDMA 直通 PSRAM，RX 缓冲优先 PSRAM）+ SDIO 队列 20→6。
5. Tab5 时代 130KB DMA 预检查移除（esp_hosted 2.x 启动即付缓冲，事前检查无意义）；WIFI_NEEDS=0。
6. 标题 `TAB5 PC SETUP` → `NANO386 PC SETUP`。
7. **已知风险**：C6 出厂固件版本未上报（host 2.13 vs coproc 0.0.0，日志提示升级 co-proc 避免 RPC 超时）。目前功能正常；若日后遇到 RPC 超时，需按微雪 P4_C6_HOSTED_WIFI 指南重刷配套 C6 slave 固件。

| 新交付物 | 说明 |
| --- | --- |
| `A/release/nano386_idf_wifi_c6.bin` | C6 WiFi 版稳定固件（含全部前序修复） |
| `A/release/serial_idf_wifi_c6_up.log` | 上传大文件验证日志（零崩溃） |
| `B/serial11.log` | C6 枚举 + 自动重连完整日志 |
