# SD 卡与 USB 键鼠：诊断结论（2026-11-29）

> 方法论（用户纠正后采用）：**以微雪官方技术文档确定硬件参数，再对照本机已编译验证的
> BSP/IDF 工程确定软件实现，两者结合**，不做无依据的参数试探。

## 1. 权威依据

| 来源 | 路径 / 链接 | 作用 |
| --- | --- | --- |
| 微雪官方文档 | `docs.waveshare.net/ESP32-P4-NANO-WIFI6-DB`、`waveshare.net/wiki/ESP32-P4-Nano-StartPage` | 硬件引脚、电源极性、SDMMC 示例 |
| 微雪原理图 | `files.waveshare.com/wiki/ESP32-P4-NANO/ESP32-P4-NANO-schematic.pdf` | MicroSD Card 电路 |
| Espressif 硬件设计指南 | `docs.espressif.com/.../schematic-checklist-esp32p4.html` | Slot0 IO_MUX 固定引脚、上拉要求 |
| **已验证 BSP 工程** | `D:\hardware\esp32\esp32p4\esp32p4nano`（IDF 6.1.1，有完整 `build/`，`.map` 证明编译通过） | `bsp_sdcard_mount()`、`bsp_usb_host_start()`、`main/usb_input.c` |
| 官方 issue | `github.com/espressif/esp-idf/issues/19361`（IDFGH-18612） | ESP32-P4 rev3.2 SDMMC 数据阶段缺陷 |

## 2. 微雪文档确认的硬件参数（推翻此前勘误）

| 项 | 值 | 备注 |
| --- | --- | --- |
| SDMMC | Slot0，4-bit，CLK **43** / CMD **44** / D0 **39** / D1 **40** / D2 **41** / D3 **42** | IO_MUX 固定，不可重映射 |
| SD 卡电源 | **GPIO45 = SD_VDD_EN，低电平打开** | ⚠️ **此前《要点勘误》第 7 条写"Nano 不用 GPIO45"是错的**。Arduino `pins_arduino.h` 也定义了 `BOARD_SDMMC_POWER_PIN=45` / `POWER_ON_LEVEL=LOW` |
| SD IO 域供电 | 片内 LDO **VO4 / ch4 @ 3.3 V** | 上拉电阻电源；国内社区实测"必须把 VO4 设到 3.3V" |
| USB-A | Type-A 口后接**板载 USB Hub** | `usb_input.h`: "Keyboard and mouse behind the on-board USB hub" |
| USB PHY | HS DP/DM 专用 PHY（pin 49/50），非 GPIO | `bsp_usb_host_start()` 用 `peripheral_map = BIT(0)\|BIT(1)` 开两个根口 |

## 3. 已验证 BSP 的实现（应当照抄的部分）

`patched_waveshare_bsp/esp32_p4_platform.c`:

```c
// bsp_sdcard_mount()  —— 注意几个关键点
sdmmc_host_t host = SDMMC_HOST_DEFAULT();
host.slot = SDMMC_HOST_SLOT_0;
host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
sd_pwr_ctrl_ldo_config_t ldo_config = { .ldo_chan_id = 4 };
sd_pwr_ctrl_handle_t pwr_ctrl_handle = NULL;
sd_pwr_ctrl_new_on_chip_ldo(&ldo_config, &pwr_ctrl_handle);
host.pwr_ctrl_handle = pwr_ctrl_handle;          // ★ 必须挂到 host
const sdmmc_slot_config_t slot_config = {
    .cd = SDMMC_SLOT_NO_CD, .wp = SDMMC_SLOT_NO_WP,
    .width = 4, .flags = 0,                       // ★ BSP 不用 INTERNAL_PULLUP
};
mount_config.allocation_unit_size = 64 * 1024;    // ★
return esp_vfs_fat_sdmmc_mount("/sdcard", &host, &slot_config, &mount_config, &bsp_sdcard);
// 只挂载一次，不重试
```

`main/main.c` 启动顺序：显示 → `bsp_usb_host_start(BSP_USB_HOST_POWER_MODE_USB_DEV, false)`
→ `usb_input_start()` → `bsp_sdcard_mount()` → 以太网。

`main/usb_input.c` 键鼠：**不用裸 `usb_host_client_register`**，而是
`hid_host_install()`（`espressif__usb_host_hid` 组件，`create_background_task=true`），
在 `HID_HOST_DRIVER_EVENT_CONNECTED` 里 `hid_host_device_open()` + `hid_host_device_start()`。
注释明确：**不要发 `SET_PROTOCOL`/`SET_IDLE` 类请求**，否则接收器键盘接口会卡死、必须重新插拔。

## 4. SD 卡：现象链与根因

### 实机现象（`release/serial_sd_inserted.log` 等）

| 阶段 | 日志 | 判读 |
| --- | --- | --- |
| 插卡前 | `sdmmc_init_ocr: send_op_cond ... 0x107` | ACMD41 无响应 = 卡没插 / 没上电 |
| **插卡后第一次** `begin(40MHz)` | `vfs_fat_sdmmc: mount_to_vfs failed (0xffffffff)`，**无** `sdmmc_card_init failed` | **卡枚举、SCR、CSD 全部成功**，只是 FatFs 挂载读扇区失败 |
| 同一次启动第二次 `begin(20MHz)` | `sdmmc_init_sd_scr: send_scr ... 0x107` | 卡被第一次失败搞乱，第二次连 SCR 都读不到 |

连续 3 次冷复位（`serial_sd_retry1~3.log`）稳定复现，不是随机时序。

### 已排除（有实机/源码证据）

- ❌ 卡没插 / 没格式化：用户确认 **16 GB FAT32 已格式化**，且重新拔插过。
- ❌ LDO ch4 重复申请：上一轮把 `nano_sd_power_on()` 改 no-op 后，`esp_ldo_acquire_channel` 报错消失，本轮所有日志均无 LDO 错误。
- ❌ 缺内部上拉：微雪 Wiki 示例确实用 `SDMMC_SLOT_FLAG_INTERNAL_PULLUP`，但**已验证 BSP 用 `flags=0`**；本轮把 Arduino core 该行改成 `INTERNAL_PULLUP` 后四种频率/位宽仍全部 `send_scr 0x107`。**此改动已回退**（`tools/patches/SD_MMC-esp32p4-internal-pullup.patch` 保留为"已排除假设"记录，勿应用）。
- ❌ 频率/位宽：40 MHz / 20 MHz / 400 kHz、4-bit / 1-bit 全试过。
- ❌ `SD_MMC.begin()` 供电时序本身：自写 IDF 路径（不挂 `pwr_ctrl_handle`、自己拉 GPIO45）反而全部退化到 `send_op_cond 0x107`，说明 core 那套 `sd_pwr_ctrl` + GPIO45 pulse 是必需且正确的。

### 根因

**ESP32-P4 rev v3.2（esptool 探测结果）的 SDMMC/SDSPI 数据阶段缺陷**，与 Espressif
issue `IDFGH-18612` 一致：命令路径（CMD）正常、ACMD41/OCR 可过，但第一个数据阶段
（CMD51 `send_scr`、FatFs 读 sector 0）超时。该 issue 在 IDF 5.5.6 / 6.0.3 / 6.1 上均复现，
结论是**单扇区传输可成功、多扇区 DMA 传输全部 `0x107`**，且 `SPI on the same pins works`
（但那是 WIFI6 板 + IDF 6.1，本板/Arduino 3.3.11 未复现成功）。

本轮 IDF 原生 SDSPI 诊断（`serial_sdspi_idf.log`）四组配置全部
`mount_to_vfs failed (0xffffffff)` 且**同样没有** `sdmmc_card_init failed` —— 卡枚举成功、
FatFs 挂载失败，与 SDMMC 第一次尝试同构。所以本板不是"换 SPI 就能好"。

**结论：这是芯片/SDK 层面限制，不是本项目应用代码的 bug。** 主固件当前能稳定跑到
`SD card: none` 并以无盘方式启动 SeaBIOS，行为正确。

### 后续可选路线（按代价排序）

1. **换一张 SD 卡实测**（最快的排除项）：官方 issue 明确指出不同卡表现不同；换一张
   老式 Class4 / 小容量 SDSC 卡，或换 SDSPI 已验证可用的卡。
2. **对齐 BSP 的 `allocation_unit_size=64*1024` 并只挂载一次**：主固件 `sd_mount()`
   目前连试两次 `SD_MMC.begin()`，第二次会把卡状态搞乱；改成单次 + 通过
   `SD_MMC.begin` 的 mount config（需改 core 或直接调 IDF API）值得一试。
3. **改用 IDF 6.1 + 原生 BSP**（需换框架，代价最大）：`esp32p4nano` 工程本身就是
   已编译验证的基线，可用 `bsp_sdcard` 全局 `sdmmc_card_t*` 对接 `disk_access.h`。
4. **绕过 FatFs 挂载**：tiny386 的磁盘访问是 raw sector（`t386_raw_rw` →
   `sdmmc_read_sectors`），若单扇区确实可读，可让安装器/磁盘镜像走 raw 路径，
   网页文件管理器另做瘦 VFS。

## 5. USB 键鼠：根因边界

主固件 `firmware/nano_386/usb_hid.h` 是**手写的裸 USB Host client**：
`usb_host_install()` → `usb_host_client_register()` → 等 `NEW_DEV` → 自己解析配置描述符
claim HID interface。实机 `usb_host_install: 0 (peripheral_map=0x3)`、`client_register=0`
都成功，但**热插拔后始终没有 `NEW_DEV`**，stats 恒为
`usb: 0 keyboards, 0 reports; 0 mice, 0 reports`。

已验证工程的做法完全不同（`main/usb_input.c` + `espressif__usb_host_hid` 组件）：

| 差异 | 主固件（A） | 已验证 BSP |
| --- | --- | --- |
| HID 层 | 手写 client | `hid_host_install()`（Hub-capable class driver） |
| 板载 USB Hub | **无 Hub 驱动** → 挂在 Hub 后面的键鼠永远不产生 `NEW_DEV` | 组件自带 Hub 枚举 |
| 类请求 | `usb_hid_request(k, 0x0B, 0)` 发 `SET_PROTOCOL` | **明确不发**，否则键盘接口 wedge |
| 双根口 | 已补 `BIT(0)\|BIT(1)` ✅ | 同 ✅ |
| `NO_CLIENTS` → `device_free_all()` | 已补 ✅ | 同 ✅ |

**根因：缺板载 USB Hub 枚举层 + 使用了 BSP 明令禁止的 `SET_PROTOCOL`。**
Arduino-ESP32 3.3.11 的 core 里**没有** `espressif__usb_host_hid` 组件（只有 TinyUSB 的
`hid_host.h`，不是同一套），所以要么把该组件源码引入 sketch，要么在现有裸 client 上
自己实现 Hub 枚举（Hub class request: SetFeature(PORT_RESET)/GetStatus 等）。

**下一步（推荐）**：把 `D:\hardware\esp32\esp32p4\esp32p4nano\managed_components\
espressif__usb_host_hid` + Hub 支持移植进 `A/firmware/nano_386/`，替换 `usb_hid.h` 的
裸 client；同时删掉 `SET_PROTOCOL` 调用。

## 6. 本轮状态与产物

- ✅ 主固件已烧回 `release/nano_386.ino.bin`（`0x10000`），屏幕/SeaBIOS/以太网正常。
- ✅ 错误地改到 Arduino core 的 `SD_MMC.cpp` 已**完整回退**为 `flags = 0`。
- ✅ 新增诊断工具 `tools/sd_probe/sd_probe.ino`（IDF SDSPI 版，可复用）。
- ✅ core 补丁留档 `tools/patches/`（标注为已排除假设，勿应用）。
- ✅ 日志：`serial_sd_inserted.log`、`serial_sd_retry1~3.log`、`serial_sdspi_probe.log`、
  `serial_sdspi_raw.log`、`serial_sdmmc_pullup.log`、`serial_core_patch.log`、
  `serial_sdspi_idf.log`、`serial_restored_after_replug.log`、`serial_final_state.log`。
- ⚠️ 工作区相对 `v1.0.0` 仍为脏（SD/USB 修复 + 本轮诊断产物尚未提交）。
- ⚠️ `SD card: none` 与 `usb: 0 keyboards/mice` 仍是当前已知未解决项，两者均已定位到
  芯片/SDK 与组件缺失层面，非应用逻辑错误。

## 追加（2026-11-29 晚）：结论更新

- **SD 已解决**：换 32 GB FAT32 卡后稳定挂载（29832 MB），`cda.iso` 可见。
  16 GB 卡的 `mount_to_vfs failed` + `send_scr 0x107` 是卡个体差异叠加
  `sd_mount()` 二次 begin / `tab5_restart()` 重启循环；单次挂载改造后不再出现。
  此前"SDMMC 数据阶段缺陷"的判断**仅限那张 16 GB 卡**，不是本板普遍缺陷。
- **USB 已按方案 3 移植**：`espressif__usb_host_hid` 组件源码已进 sketch，
  手写裸 client 与 SET_PROTOCOL 已删除；Arduino `libusb.a` 自带 hub 驱动，
  无需移植 `espressif__usb`。启动顺序、root port 手动上电均已对齐 BSP。
  软件侧全部到位，但设备连接事件仍未出现 —— 剩余为物理层/热插拔触发问题，
  见 `编译状态报告.md` §9。

## 追加 2（2026-11-29 深夜）：USB 结论重写

**撤销**「键鼠在板载 USB Hub 后面、需移植 hub 枚举」的结论：那是
ESP32-P4-Module-DEV-KIT（另一块板，带 Hub）的 BSP。微雪官方硬件参考对
ESP32-P4-NANO(-WIFI6-DB) 明确写的是「USB 2.0 高速 OTG，Type-A，接 ESP32-P4
**内置 USB PHY，专用 DM/DP 引脚**」，**无板载 Hub 芯片**、GPIO 全表无 VBUS
使能脚、供电仅 Type-C 5V 输入或 PoE / 外部 5V。

**新结论（实测）**：`bus devices=0` —— root port 未检测到任何设备连接。
自建裸 client + `usb_host_device_addr_list_fill()` 探针（主固件与最小诊断
固件一致）证明这一点；`libusb.a` 因 `CONFIG_LOG_MAXIMUM_LEVEL=1` 裁掉全部
系统日志，此前"无日志"的判断方法不成立。

曾出现的 `HCD Pipe alloc error / hub.c:435 abort` 是诊断固件自己注入的
`root_port_power(false→true)` 竞态造成的假象，已去除，**不是板子故障**。

→ 剩余唯一方向：**Type-A 的 VBUS 5V 供电 / HS PHY 物理层**。
下一步优先级：① 确认键鼠是否真的得到 5V（键盘灯 / 鼠标光 / 万用表量
Type-A VBUS 对 GND），并确认是否接了外部 5V 或 PoE；② 若供电正常，用
ESP-IDF 原生 USB Host 例程验证，以区分「Arduino core 3.3.11 对 P4 HS Host
支持不全」（官方已注明 Arduino 适配有限）与硬件问题。
HID 组件移植本身正确且无害，保留。

---

## 终局更正（同日晚，用户确认「有电」后）

**上文「剩余唯一方向：Type-A 的 VBUS 5 V 供电 / HS PHY 物理层」已被实测推翻。**

1. 用户确认键鼠有电；官方原理图 `ESP32-P4-NANO.pdf` 亦证实 VBUS_OUT 由
   DIO7003HEST5（EN 常上拉）固定输出，无 GPIO/跳线控制。
2. **ESP-IDF 6.1.1 原生 USB Host 探针在同一块板、同一根线、同一套键鼠下
   `NEW_DEV addr=1`、`bus devices=1` 持续 39 次** → 物理层完全正常。
3. Arduino core 3.3.11 的 `libusb.a` 为旧代组件（换 IDF 6.1.1 库时链接缺
   `usb_dwc_hal_get_xfer_size_limit` / `usb_new_phy` / `usb_del_phy`）；
   手动配 UTMI HS PHY 成功仍 0 设备 → 缺陷在旧版 host 栈内部。

→ **根因：Arduino-ESP32 3.3.11 预编译 USB Host 库不支持 ESP32-P4 HS Host。**
完整证据、官方仓库评估与三条修复路径见 `USB根因定位与官方源码对照.md`。
