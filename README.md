# 路线 A：tab5-pc → 微雪 ESP32-P4-NANO（Arduino shim 移植）

> 归档日期：2026-11-29　｜　版本：`v1.0.0`
> **状态：已完成并可运行** —— 编译通过、烧录 COM6、启动到 SeaBIOS、以太网 up、屏幕显示正常。
> 本文件 §3/§5/§6/§7 保留的是**移植当时（2026-11-28）的记录**，其中「等待首次编译验证」
> 等结论已被实测推翻，**最终状态与完整过程请以 `迁移适配全过程.md` 和 `编译状态报告.md` 为准**。
> 对应技术路线见 `docs/00-方案与勘误/移植方案.md` 的「路线 A」。路线 B 将来另建 `../B/`。

---

## 0. 一句话结论

**没有重写 tab5-pc，而是给它套了一层硬件 shim。** tiny386 模拟器内核（十几万行 C）、
41 个补丁、LVGL 机箱 UI、网页文件管理器、FreeDOS/Linux 安装器全部原样复用；
只换了三样东西：**屏幕（JD9366 800×1280）、网络（以太网代替 C6 WiFi）、板级 I2C 外设**。

---

## 1. 设计：为什么这样能成立

tab5-pc 是 Arduino 工程，板级交互**全部**收敛到两个全局对象：`M5`（显示/触摸/音频/电源/RTC）
和 `WiFi`（联网）。应用代码（`web.h`/`settings_ui.h`/`side_ui.h`/`fd_install.h`…）从不直接碰引脚。

Arduino 的 include 规则是 **sketch 本地头文件优先于库**。所以我在 sketch 目录放了同名的
`M5Unified.h` 和 `WiFi.h`，它们**遮蔽**（shadow）真实的 M5Unified/WiFi 库，把 API 映射到 Nano 硬件。
应用层一行都不用改，tiny386 核心更是一个字节都没动。

```
tab5-pc 原架构                         Nano 路线 A（本目录）
─────────────────                      ──────────────────────────────
#include <M5Unified.h>      ──────►    sketch/M5Unified.h  (shim)
  M5.Display (M5GFX)                     NanoDisplay: 真 M5GFX + Panel_JD9366
  M5.Touch / Speaker / …                 NanoTouch(TDDI/GT911) / NanoSpeaker(ES8311)
#include <WiFi.h>           ──────►    sketch/WiFi.h  (shim)
  WiFi.localIP()                         IP101 以太网 (esp_netif)
tiny386 core / LVGL / WebServer ──────►  100% 原样复用
```

**关键事实核对**（都来自源码/本机已验证工程，不是猜测）：
- Arduino-ESP32 3.3.x 完整支持 P4 的 DSI/PPA/DSI PHY，`ChipVariant=postv3` 对应 v3.x（Nano 是 v3.2）
- Nano 屏：JD9366 800×1280 竖屏、2-lane MIPI-DSI、RGB565、76 MHz DPI、背光 I2C 0x45/0x96
- SD：Slot0 4bit，CLK43/CMD44/D0..D3=39..42，**片内 LDO ch4 供电**（不是 GPIO）
- I2C：SDA7/SCL8；触摸 INT 不接（轮询）；P4 无原生 WiFi，但板上有 IP101 RJ45

---

## 2. 目录结构

```
A/
├── README.md                  ← 本文档
├── 编译与烧录.md               ← 完整环境搭建 + 编译 + 烧录 + 验证清单
├── 改动清单.md                 ← 逐文件列出改了什么、为什么
├── firmware/nano_386/          ← 可直接编译的 Arduino sketch
│   ├── nano_386.ino            ← 主程序（仅改 fb 尺寸/PPA pad/SD 供电/重启方式）
│   ├── M5Unified.h   ★shim     ← M5 兼容层：Display/Touch/Speaker/Power/Rtc/I2C
│   ├── WiFi.h        ★shim     ← 以太网兼容层：WiFi API → IP101
│   ├── m5_shim.cpp             ← 全局 M5 / WiFi 对象定义
│   ├── nano_board.h            ← Nano 全部硬件常量（从已验证工程提取）
│   ├── Panel_JD9366.h          ← lgfx DSI 面板子类（自动生成，92 条 JD9366 命令）
│   ├── audio.h / clock.h / ... ← 原工程板级头（由 shim 吸收硬件差异，基本未改）
│   └── src/                    ← tiny386 核心 + 41 补丁（核心未改）
│       ├── bios_rom.c          ← 由 tools/gen_bios.sh 生成
│       └── esp_hosted_sdio.c.disabled  ← Nano 不用 C6 WiFi，已禁用
├── tools/
│   ├── build.sh                ← 编译脚本（FQBN: esp32:esp32:esp32p4, postv3）
│   ├── fetch_vendor.sh         ← 拉 tiny386 + BIOS（已去掉 esp-hosted）
│   ├── gen_panel_init.py       ← 从 IDF 驱动生成 Panel_JD9366.h
│   └── (其余 upstream 工具原样)
├── vendor/
│   ├── tiny386/                ← pin 提交 c74cb71 + 41 个补丁已应用
│   ├── bios.bin / vgabios.bin  ← tiny386 continuous release
│   ├── patches/nano-9999-dynamic-fmopl.patch  ← 免 host gcc 生成 AdLib 表
│   └── *.lock / *.commit
└── docs/, reference/           ← 原工程文档 + 本机已验证 Nano 工程参考
```

---

## 3. 已完成的移植工作

| # | 项目 | 状态 | 实现位置 |
|---|---|---|---|
| 1 | 工作区与基线 | ✅ | `firmware/nano_386/`、`vendor/tiny386`（41 补丁已应用） |
| 2 | M5 硬件抽象 shim | ✅ | `M5Unified.h` + `m5_shim.cpp` |
| 3 | JD9366 DSI 面板 | ✅ | `Panel_JD9366.h`（92 条命令，连续 list 编号，SLPOUT/DISPON 延时正确） |
| 4 | 显示链适配 800×1280 | ✅ | `nano_386.ino` + `settings_ui.h` 的 PPA 映射加 40px 居中 pad |
| 5 | 触摸（TDDI 0x68/GT911） | ✅ | `M5Unified.h::NanoTouch`（轮询，坐标旋转映射） |
| 6 | SD 卡（LDO ch4 供电） | ✅ | `nano_386.ino::sd_mount()` + `WiFi.h::nano_sd_power_on()` |
| 7 | 网络（以太网→web） | ✅ | `WiFi.h` shim（IP101 DHCP，`localIP()` 供 web.h） |
| 8 | 音频（ES8311） | ✅ | `M5Unified.h::NanoSpeaker`（I2S + ES8311 初始化） |
| 9 | RTC / 电源 / 电池 | ✅ | shim 用系统时钟+NVS；电池无电量计返回 0（UI 显示 Absent） |
| 10 | 编译脚本与工具链 | ✅ | `tools/build.sh`（postv3 / huge_app / XIP / tp 检查） |
| 11 | BIOS 镜像 | ✅ | release 镜像已生成 `bios_rom.c`（**指纹与 bios.lock 不符，见 §5**） |
| 12 | 首次编译验证 | ⚠️ 环境受阻 | arduino-cli 已装好；**esp32 core 下载被本机网络阻断**（GitHub Release 大文件，xtensa 工具链 HEAD 请求超时），首次真实编译需在网络正常/有镜像的机器上做 |

---

## 4. 与原工程的关键差异（一句话版）

| 差异 | Tab5 原版 | Nano 路线 A |
|---|---|---|
| 屏幕 | 720×1280 → 1280×720 横屏 | 800×1280 → PPA 居中留 40px，逻辑桌面仍 1280×720 |
| 联网 | C6 SDIO WiFi（esp-hosted） | 板载 IP101 以太网（WiFi.h shim 顶替） |
| 音频 | ES8388 + IOEXP 功放 | ES8311 + GPIO53 功放 |
| 电池 | INA226 电量计 | 无（返回 0，侧栏电池图标显示无电池） |
| 供电控制 | IOEXP 控 SD/USB 5V | 片内 LDO ch4（SD）；USB 5V 固定 |
| 芯片版本 | Release 固件 prev3 | **必须 postv3 自行编译** |
| 重启 | deep-sleep 模拟硬复位 | ESP.restart()（Nano 无对应唤醒源） |

---

## 5. 已知限制与风险（务必读）

1. **BIOS 指纹不符**：`vendor/bios.bin` 来自 tiny386 continuous release（SeaBIOS rel-1.17.0-24），
   而 `bios.lock` 锁定的是 rel-1.17.0-20（用本机 32 位 gcc 重建版）。两者同源、功能等价，
   但**不是原工程逐字节验证过的镜像**。首次 DOS 启动若异常，在有 `gcc -m32` 的机器上执行
   `BIOS_FROM_SOURCE=1 tools/fetch_vendor.sh` 重建。
2. **触摸屏寄存器布局为最佳推测**：JD9366 TDDI @0x68 的坐标寄存器按常见 TDDI 布局实现，
   本机无实机验证。若触摸不动，用 I2C 扫描 + 串口打印核对寄存器（见 `编译与烧录.md` §6）。
3. **AdLib 音效改为动态表**：为免 host gcc，加了 `nano-9999-dynamic-fmopl.patch`，
   AdLib(FM) 表在启动时分配（慢几毫秒），SB16/PC 喇叭不受影响。
4. **以太网需插网线**：web 文件管理器在 `http://<nano-ip>/`，IP 由路由器 DHCP 分配，
   串口启动时打印。要改回 WiFi 需重新引入 esp-hosted（属路线 A 后续增强）。
5. **ES8311 寄存器序列为数据手册典型值**：声音若无声/杂音，对照 Nano BSP 的 ES8311 配置微调。
6. **状态文字略偏上**：lgfx `setRotation(1)` 后逻辑屏是 1280×800（Nano 物理 800×1280），
   而 PC 桌面是 1280×720（PPA 居中留 40px）。开机状态文字按 SCR_H/2=360 画，比物理中心高 40px，
   只是提示文字位置，不影响 PC 画面和触摸。
7. **本机首次编译未完成**：arduino-cli v1.6.0 已装好（`D:\hardware\tools\arduino-cli\`），
   但 `esp32:esp32@3.3.11` core 安装被本机网络阻断——GitHub Release 的 xtensa 工具链压缩包
   （约 200MB+）HEAD 请求超时（本机对 github release CDN 的拦截，与之前下载 Tab5 固件遇到的同一问题）。
   首次真实编译需在网络正常或配了 ESP-IDF/Arduino 国内镜像的机器上做。这不是代码问题——
   所有板级差异都已在 shim 中处理，vendor/BIOS/补丁已就绪。
   可用国内镜像加速：在 arduino-cli 的 `board_manager.additional_urls` 加
   `https://arduino.me/download/packages/espressif/package_esp32_index.json`（Arduino 中文社区镜像）。

---

## 6. 里程碑（对照 ../移植方案.md）

| 阶段 | 目标 | 状态 |
|---|---|---|
| M0 环境 | 工具链/vendor/BIOS 就绪 | 代码侧就绪；arduino-cli 下载中 |
| M1 点亮 | Nano 显示+触摸+SD | 代码就绪，待烧录 |
| M2 模拟器 | tiny386 跑 SeaBIOS | 代码就绪，待烧录 |
| M3 DOS | FreeDOS 装到 C.IMG | 待实机（需 SD 卡镜像，tools/make_sdcard.py） |
| M4 完整 | 网页传文件 + 中文 DOS | 待实机 |

---

## 7. 下一步（你要做的）

1. 按 `编译与烧录.md` 装 arduino-cli + esp32 core 3.3.x + M5GFX/lvgl，执行 `tools/build.sh`
2. 把 Nano 接到电脑，**先备份现有固件**，再 `tools/build.sh upload COMx`
3. 串口看 `Display up`、`SD card: xxx MB`、`Ethernet up`、`SeaBIOS` 日志
4. 把遇到的问题发我，我按实测微调 shim（触摸寄存器/ES8311/分区）

> 路线 B（IDF 全量重写）保留在 `../B/` 目录，将来需要时独立推进，与本目录互不影响。
