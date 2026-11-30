# USB 键鼠根因定位与微雪官方源码对照（2026-11-29 晚）

> **一句话结论**：硬件、Type-A VBUS、D+/D-、ESP32-P4 HS PHY、键鼠本身**全部正常**。
> 根因是 **Arduino-ESP32 3.3.11 预编译 `libusb.a`（旧代 USB Host 组件）不支持 ESP32-P4 HS Host**。
> 同一块 NANO、同一根线、同一套键鼠，在 **ESP-IDF v6.1.1** 下 `NEW_DEV addr=1`、
> `bus devices=1` 连续 39 次稳定；在 Arduino 下 `bus devices=0`。

---

## 1. 触发点与分支

上一轮 `编译状态报告.md` §10.1 留下零成本判别：「键盘灯/鼠标光是否亮」。
用户答 **「有电」** → VBUS 5 V 正常、键鼠已上电 → **推翻「Type-A 没输出 5V」这条最吻合解释**。
按文档预留分支转入 ESP-IDF 原生 USB Host 验证，同时按用户要求「以微雪技术文档为准，
再对照系统层实现」把官方仓库/原理图/乐鑫 PHY 文档逐一核对。

---

## 2. 微雪官方 GitHub 仓库评估（用户提问）

仓库：`waveshareteam/ESP32-P4-Platform` @ `e789f22890e3cb83f1fcc25f63c64dad3373f69c`

- `firmware/wifi-eth-16/README_ZH.md`：**ESP32-P4-NANO / Module-DEV-KIT / WIFI6-DEV-KIT
  通用出厂固件**，16 MB Flash，芯片要求 rev3.x，**用 ESP-IDF v6.1.1 构建**。
  功能表：Wi-Fi / Ethernet / 板载音频 / microSD / 小智（**不含 USB 键鼠**）。
  提供按屏幕型号区分的合并 BIN，从 `0x0` 烧录，日志 115200 8N1 走板载 USB 转串口。
- 出厂程序源码在 `examples/factory/`（Brookesia 桌面，LVGL + 小智 + ETH/WiFi）。
- 另有 `examples/esp-idf/` 20 个基础例程、`examples/arduino/examples/` 9 个示例：
  **全部没有 USB Host / HID 键鼠例程**（IDF：板卡自检/HelloWorld/GPIO/UART/I2C/SDMMC/
  WiFi/ETH/I2S/彩条/LVGL/视频；Arduino：屏/摄像头/音频/SD/WiFi 分析仪）。
- `docs/TROUBLESHOOTING_ZH.md`、`examples/arduino/README_ZH.md` 关于 USB 只有两条：
  Arduino profile **禁用 `USB CDC On Boot`**（`Serial` → UART0）、**`USB Mode = USB-OTG (TinyUSB)`**。

**评估结论：有参考价值，且是目前最高优先级的「官方基线」，但不是键鼠驱动源码。**
它确认了三件关键事：

1. 官方出厂固件就是 **ESP-IDF v6.1.1**（官方 wiki 亦注明 P4 在 Arduino 平台适配有限、推荐 IDF）；
2. 官方 rev3.x 配置基线（`sdkconfig.defaults` / `sdkconfig.rev3_x.defaults`）；
3. 新版硬件文档站入口 `docs.waveshare.net/ESP32-P4-NANO`。

**键鼠实现仍以已验证工程 `D:\hardware\esp32\esp32p4\esp32p4nano` 为准**
（`patched_waveshare_bsp/esp32_p4_platform.c` 的 `bsp_usb_host_start()` + `main/usb_input.c`
的 `hid_host_install()`），本仓库没有可直接照搬的 USB Host 代码。

---

## 3. 官方硬件参数（不再猜）

### 3.1 微雪 NANO 官方原理图 `ESP32-P4-NANO.pdf`（已存 `tools/`）

| 项目 | 官方原理图实测 |
| --- | --- |
| Type-A 连接器 | `J2`（USB type A），VBUS=`VBUS_OUT`，DATA+=`USBD_P`，DATA-=`USBD_N` |
| 数据线 | **直连 MCU**，中间无 Hub 芯片、无 ESD/共模电感、无串阻、无 HOST/DEVICE 跳线 |
| VBUS 电源 | `VCC_5V` → **DIO7003HEST5** 限流负载开关（U2）→ `VBUS_OUT`；EN 经 R2 10K **上拉到 VCC_5V，常使能**；FLG 为过流标志 |
| MCU 侧 | pin **49 = DM**、pin **50 = DP**（HS_PHY 专用脚）；另有 FS_PHY 的 GPIO24–27 |

→ **VBUS 硬件常供电，与用户「有电」完全一致；「板载 Hub」前提再次确认不成立。**

### 3.2 乐鑫官方 USB PHY 文档（esp-iot-solution `usb_phy.rst`）

ESP32-P4 内置 **两个 FS PHY + 一个 HS PHY**：

| PHY | D+ / D- | 默认归属 |
| --- | --- | --- |
| FS_PHY1 | GPIO25 / GPIO24 | USB Serial/JTAG |
| FS_PHY2 | GPIO27 / GPIO26 | OTG_FS |
| **HS_PHY** | **pin 50 / pin 49** | 专用 USB_DP / USB_DM |

`usb_host_install()` 对每个 enabled root port 调 `usb_new_phy()`：HS 控制器用
`USB_PHY_TARGET_UTMI`，FS 控制器用 `USB_PHY_TARGET_INT`（见 `espressif__usb/src/usb_host.c:709-734`）。
`peripheral_map = 0` 在实现里等价于 `BIT0`（HS）；BSP 用 `BIT(0)|BIT(1)` 双口。

---

## 4. 决定性实验：ESP-IDF 6.1.1 原生 USB Host

临时把已验证的 IDF 工程 `main/main.c` / `main/CMakeLists.txt` 换成**最小 USB Host 探针**
（备份 `*.bak_usbprobe`，实验后已恢复），`idf.py build` 增量编译成功（app 275 KB），
烧录 COM6 三件套后抓 48 秒日志（`release/serial_idf_usb_probe.log`）：

```
I (2389) USBPROBE: === IDF 6.1.1 USB HOST PROBE ===
I (2449) USBPROBE: usb_host_install = 0 peripheral_map=0x3
I (2449) USBPROBE: client_register = 0
I (2549) USBPROBE: t= 0 bus devices=0 (err=0)
I (3549) USBPROBE: NEW_DEV addr=1
I (3549) USBPROBE: t= 1 bus devices=1 (err=0)
... 一直到 t=39 全部 bus devices=1
```

→ **设备被检测到并完成枚举，且 39 秒持续在线。**
硬件 / 供电 / 差分线 / HS PHY / 键鼠 / HID 上层逻辑全部排除。

---

## 5. 对照实验：Arduino-ESP32 3.3.11 侧

### 5.1 直接换库（失败，但给出版本证据）

用 IDF 6.1.1 编出的 `libespressif__usb.a`（`espressif/usb 1.6.1`）覆盖 Arduino
`esp32p4-libs/3.3.11/lib/libusb.a`，`arduino-cli compile` 链接失败：

```
undefined reference to `usb_dwc_hal_get_xfer_size_limit'
undefined reference to `usb_new_phy' / `usb_del_phy'
```

→ 证明 **Arduino core 3.3.11 的 `libusb.a` 是旧一代 USB Host 组件**（其内部才打包
`usb_new_phy` / HAL 符号），与 IDF 6.1.1 的 `espressif__usb 1.6.1` **不同代**。
（库已用 `libusb.a.orig` 恢复。）

### 5.2 手动配置 UTMI HS PHY（PHY 层 OK，栈层不行）

新增 `tools/usb_phy_probe/usb_phy_probe.ino`：

```
E (601) usb_phy: usb_phy_get_phy_status(480): USB_PHY is not initialized
[phy] UTMI status err=259 val=0
[phy] usb_new_phy(UTMI, HOST) = 0          ← 手动配 HS PHY 成功
[host] usb_host_install = 0 skip_phy=1 map=0x1
[host] client_register = 0
[probe] t=1..24 bus devices=0 (err=0)
```

→ **PHY 初始化不是瓶颈**；`skip_phy_setup=true` 让旧库不再重配 PHY 后仍 0 设备，
缺陷落在 Arduino 旧版 host 栈内部（HCD / hub / 枚举 / root port 连接检测）。

### 5.3 已排除清单（累计）

HID class driver、`hid_host` 组件、Hub 枚举层、枚举时序、`SET_PROTOCOL`、
三种 `peripheral_map`、软件 root-port 供电、core 日志被裁剪（观测方法问题）、
**VBUS 5 V / Type-A 供电路径 / HS PHY 物理层 / 手动 UTMI PHY 配置**。

---

## 6. 根因与修复路径

**根因**：Arduino-ESP32 3.3.11 预编译 `libusb.a`（IDF 5.x 代 USB 组件）对
ESP32-P4 HS Host 支持不全。官方 wiki 与本仓库均注明「P4 在 Arduino 平台适配有限，
推荐 ESP-IDF」，与实测一致。

可选路径（按风险/工作量排序）：

| 方案 | 说明 | 代价 |
| --- | --- | --- |
| **A. 补齐链接符号** | 把 IDF 6.1.1 的 `espressif__usb` + `esp_hal_usb` + `usb_phy` 目标文件合并成自包含静态库，在 Arduino 链接时优先于 `libusb.a`（或替换它），补齐 `usb_dwc_hal_get_xfer_size_limit` / `usb_new_phy` / `usb_del_phy` | 中；不动主固件架构，但要处理 IDF 6.1 HAL 与 Arduino core 5.x 运行时的 ABI |
| **B. 整体迁 ESP-IDF 6.1.1** | 官方推荐、一次性彻底解决。tiny386 / LVGL / WebServer 为纯 C/C++ 可复用；需把 `M5Unified.h` / `WiFi.h` shim 的显示(esp_lcd/DSI)、网络(esp_netif+IP101)、SD(sdmmc) 底层换成 IDF BSP | 大，但最稳；已有 `esp32p4nano` IDF 工程可直接抄 BSP |
| **C. 触摸先行** | 若板载 GT911 触摸可用，先让界面「能操作」，键鼠作为后续增强 | 最小；不解决 USB 本身 |

---

## 7. 板子与工程当前状态

- **板上固件已烧回 `release/nano_386.ino.bin`**（诊断固件只写 `0x10000`，均已还原）。
  串口复核：`Tab5 PC 1.8.0`、SeaBIOS、以太网、`SD card: 29832 MB` 正常；
  `usb_host_install=0` / `hid_host_install=0` / `bus devices=0`（预期，Arduino 库缺陷）。
- IDF 工程 `main/main.c` / `main/CMakeLists.txt` 已由 `*.bak_usbprobe` 恢复。
- Arduino `libusb.a` 已由 `libusb.a.orig` 恢复。
- 新增诊断资产：`tools/usb_phy_probe/`、`tools/ESP32-P4-NANO-schematic.pdf`、
  `tools/sch_mcu_usb.png` / `sch_typea_power.png` / `sch_usb_esd.png`；
  日志集中在 `release/*idf*`、`release/*phy*`。
- 官方 119 MB 示例包 `tools/ESP32-P4-NANO_Demo.zip` 保留在本机但不入库。
