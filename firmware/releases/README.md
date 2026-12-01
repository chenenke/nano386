# 预编译固件（已实机验证）

本目录收录三块支持板的**稳定固件三件套**，均来自 ESP-IDF 6.1.1 实际编译产物，
并在对应硬件上完成实机验证（触摸 / WiFi / 存储 / USB 键鼠）。可直接烧录，无需本地编译。

> 源码与构建方法见仓库根目录 [README.md](../../README.md)；移植新板见
> [docs/PORTING.md](../../docs/PORTING.md)；屏与触摸排错见
> [docs/屏幕问题排查手册.md](../../docs/屏幕问题排查手册.md)。

## 三个固件

| 目录 | 目标板 | 板载协处理器 | 串口 | 验证内容 |
|---|---|---|---|---|
| [`nano386/`](nano386/) | 微雪 ESP32-P4-NANO | ESP32-C6 | `COM6`（原生 USB CDC） | 全功能：WiFi / 存储 / 键鼠 / 侧栏 / 面板 |
| [`p4wifi6kit/`](p4wifi6kit/) | 微雪 ESP32-P4-WIFI6-DEV-KIT | ESP32-C6 | `COM4`（CH343） | 屏闪 / 触摸坐标 / C6 WiFi（2026-12-01） |
| [`osptek_c5/`](osptek_c5/) | OSPTek ESP32-P4C5-Module + 10.1" JD9366 触摸屏 | ESP32-C5 | `COM11`（CH343） | 屏闪 / 触摸坐标 / C5 WiFi（2026-12-01） |

每个目录内含：

```
bootloader.bin          # 0x2000
partition-table.bin     # 0x8000
nano386_idf.bin         # 0x10000，主 app（三板共用同一文件名）
```

三板的 `partition-table.bin` 完全相同（MD5 `c8db61a6b46e3b7e0334eecdc5e902c7`）；
`bootloader.bin` 与 app 因 C5/C6 从机配置不同而各自独立，**请勿混用**。

## 烧录方法

以 Windows + ESP-IDF 6.1.1 环境为例，`$py` 指向 IDF 的 Python：

```powershell
$py = "C:\Espressif\tools\python\v6.1.1\venv\Scripts\python.exe"
```

### 1. nano386（COM6，原生 USB CDC）

```powershell
& $py -m esptool --chip esp32p4 -p COM6 -b 460800 `
  --before default-reset --after hard-reset write_flash `
  --flash-mode dio --flash-freq 80m --flash-size 16MB `
  0x2000 firmware\releases\nano386\bootloader.bin `
  0x8000 firmware\releases\nano386\partition-table.bin `
  0x10000 firmware\releases\nano386\nano386_idf.bin
```

### 2. p4wifi6kit / ESP32-P4-WIFI6-DEV-KIT（COM4）

```powershell
& $py -m esptool --chip esp32p4 -p COM4 -b 460800 `
  --before default-reset --after hard-reset write_flash `
  0x2000 firmware\releases\p4wifi6kit\bootloader.bin `
  0x8000 firmware\releases\p4wifi6kit\partition-table.bin `
  0x10000 firmware\releases\p4wifi6kit\nano386_idf.bin
```

COM4 是原生 USB / CH343，stub 正常；仅迭代 app 时可只烧 `0x10000`。

### 3. osptek_c5（COM11，特殊注意事项）

**两点硬性要求**：

1. 板上拨动开关必须拨到 **P4 侧**才能烧 P4；
2. stub 起不来，必须加 `--no-stub`（ROM 直写，约 2 分钟）；且必须
   `--flash-mode dio`（QIO 头会导致 bootloader 起不来：`Illegal instruction`）。

```powershell
& $py -m esptool --chip esp32p4 -p COM11 -b 460800 `
  --no-stub --before default-reset --after hard-reset write_flash `
  --flash-mode dio --flash-freq 80m --flash-size 16MB `
  0x2000 firmware\releases\osptek_c5\bootloader.bin `
  0x8000 firmware\releases\osptek_c5\partition-table.bin `
  0x10000 firmware\releases\osptek_c5\nano386_idf.bin
```

> ⚠️ **串口不要搞混**：`COM6` 是 Nano 板、`COM11` 是 OSPTek C5 板、`COM4` 是 DEV-KIT。
> 三块板的固件互不通用，烧错端口或烧错固件都会导致无法启动。

## 固件来源与已知状态

- **C5 / C6 两块板**（2026-12-01）：包含 PSRAM 200MHz（修复 DSI underrun 屏闪）、
  软件 I2C 时钟拉伸等待（修复 JD9366 TDDI 触摸总线 wedge）、触摸坐标 `PAD` 修正
  （`(PANEL_W-720)/2`，修复逻辑 Y 偏移 240px）、报点裸读 `0x20021120`。
  从机配置由编译参数 `ESP386_TARGET` 自动派生 C5/C6，详见
  [HANDOVER §5.1](../../docs/HANDOVER.md)。

- **nano386**：采用已标注的稳定版（含音频三重修复、C6 WiFi 全通），为
  `nano386` 目标的默认固件；Nano 屏不走 TDDI 直读路径，不受上述触摸修复影响。

- 烧录 OSPTek 板时，若抓取开机日志开头出现 `LP_WDT → abort → HP_WDT` 复位序列，
  多为抓日志脚本打开串口时 DTR/RTS 翻转造成的假象，并非固件故障（详见排错手册）。
