# 交接文档（HANDOVER）

> 最后更新：2026-11-30 晚。写给接手人：不看历史对话也能从这里继续干活。
> 项目：**espos** —— ESP32-P4 上的 DOS/386 一体机（原作 tiny386 / tab5-pc，从 M5Stack Tab5 移植到国产 P4 板）。

---

## 1. 项目现状一句话

一块 ESP32-P4 板 + 一块 800x1280 DSI 屏 = 一台能跑真 DOS（386 模拟器）的"PC"：USB 键鼠、WiFi（板载 C6/C5 协处理器）、Web 管理页、SD 卡虚拟硬盘、音频、侧边按键、设置面板。**路线 B：ESP-IDF 6.1.1 全量重写 + Arduino API 垫片**（不是 Arduino IDE 编译）。

## 2. 目录与仓库结构

| 目录 | 作用 |
|---|---|
| `D:\hardware\esp32p4nano\B\` | **工作工程**（直接在这里编译烧录） |
| `D:\hardware\esp32p4nano\A\` | **git 仓库** = 开源发布版（GitHub: `git@github.com:chenenke/espos.git`，main 分支）。B 的快照定期同步到 A（`main/`、`components/`、`sdkconfig*` 等） |
| `D:\hardware\.workbuddy\memory\` | 历史工作日志（按日期），细节考古用 |

> ⚠️ **易混淆点**：目录名 `A\`/`B\` 是早期探索阶段的遗留命名，**与"路线A/路线B"无关**——两条目录里都是路线 B（IDF 重写）的工程。记法：**B = Build（干活的地方），A = Archive/Publish（开源仓库）**。

A 仓库结构（= B 的镜像 + 文档）：
```
A/
├── main/               # 应用源码（含 targets/ 板级头、M5Unified.h 垫片、模拟器 glue）
├── components/arduino_compat/   # Arduino 兼容层（SD_MMC 等）
├── CMakeLists.txt      # 顶层：ESP386_TARGET 板卡选择
├── sdkconfig / sdkconfig.defaults / partitions.csv / dependencies.lock
├── patches/ m5gfx_cmake/
├── docs/               # 本文档、PORTING.md（加板指南）、历史交付结论
└── release/            # 各阶段稳定固件 .bin
```

## 3. 构建环境（Windows，绕过 idf.py）

ESP-IDF 6.1.1 装在 `C:\esp\v6.1.1\`，工具链 `C:\Espressif\tools\`。**idf.py 的安装校验过不去，直接用 cmake+ninja**：

```powershell
$env:IDF_TOOLS_PATH="C:\Espressif\tools"
$env:IDF_PATH="C:\esp\v6.1.1\esp-idf"
$env:ESP_IDF_VERSION="6.1"          # 必须，kconfig 版本判断用
$env:IDF_CCACHE_ENABLE="1"          # 强烈建议开（见 3.1 编译挂死）
$env:PATH="C:\Espressif\tools\ccache\4.12.1\;C:\Espressif\tools\cmake\4.0.3\bin;C:\Espressif\tools\ninja\1.12.1\;C:\Espressif\tools\riscv32-esp-elf\esp-15.2.0_20251204\riscv32-esp-elf\bin;C:\Espressif\tools\python\v6.1.1\venv\Scripts;C:\Espressif\tools\idf-exe\1.0.3\;$env:PATH"

# 换板重配置（默认 nano386）：
cmake.exe -S D:\hardware\esp32p4nano\B -B D:\hardware\esp32p4nano\B\build -DESP386_TARGET=osptek_c5

# 编译（在 build 目录）：
cd D:\hardware\esp32p4nano\B\build; ninja -j 4
```

### 3.1 已知坑：编译会随机挂死

全量编译（~2240 个目标，40 分钟）期间 gcc/cc1 进程会随机 CPU 归零挂死（今天出现 4 次，内存充足，疑似杀软实时扫描争用 rsp/obj）。处置：
- `Get-Process ninja,riscv32-esp-elf-gcc,cc1,cc1plus | Stop-Process -Force` 然后重跑 ninja（**ccache 开着时秒恢复**）
- 建议把 `D:\hardware\esp32p4nano\B\build\` 加入 Windows Defender 排除列表（未验证是否根因）
- sdkconfig 任何改动 = 全量重编；改 main/ 下代码 = 增量（几十秒到几分钟）

## 4. 烧录

- **NANO 板**：P4 原生 USB CDC，口 `COM6`，esptool 正常用
- **OSPTek 板**：CH343 UART 口 `COM11`，**stub 起不来必须 `--no-stub`**（ROM 直写，4MB 约 2 分钟）；板上拨动开关拨到 P4 侧才能烧 P4
- **OSPTek 板必须 `--flash-mode dio`**（QIO 头会让 bootloader 起不来——Illegal instruction）

```powershell
$py="C:\Espressif\tools\python\v6.1.1\venv\Scripts\python.exe"
& $py -m esptool --chip esp32p4 -p COM11 -b 460800 --no-stub --before default-reset --after hard-reset `
  write_flash --flash-mode dio --flash-freq 80m --flash-size 16MB `
  0x2000 build\bootloader\bootloader.bin 0x8000 build\partition_table\partition-table.bin 0x10000 build\nano386_idf.bin
```

串口监视（pyserial 脚本，115200；esptool 复位后 DTR/RTS 有时要手动翻转）。

## 5. targets 多板架构（本仓库的开源核心卖点）

```
main/targets/<board>.h    # 每板一个头文件：全部引脚/器件宏（BOARD_*）
main/board.h              # 按 ESP386_TARGET_* 宏分发 + 必备宏契约检查（缺宏 #error）
顶层 CMakeLists.txt       # ESP386_TARGET CACHE 变量
```

加一块新板 = 拷 `targets/nano386.h` 改引脚表 + 填 `board.h` 分发 + CMake 选择。详见 **docs/PORTING.md**（30 分钟指南）。

### 三块目标板状态

| 板 | 状态 | 要点 |
|---|---|---|
| **nano386**（微雪 P4NANO） | ✅ 全功能实机验证 | WiFi/上传/键鼠/侧栏全通；tag `b-wifi-c6-ok-20261130` |
| **osptek_c5**（OSPTek P4C5-Module + 10.1" JD9366 触摸屏） | 🚧 **进行中**（见 §6） | 引脚已按原理图填好；PSRAM 只能 80MHz |
| **p4wifi6kit**（微雪 ESP32-P4-WIFI6-DEV-KIT） | ⬜ 待做（见 §7 接手指引） | 骨架已建，引脚待填 |

## 6. OSPTek 板进行中的工作（交接时刻的状态）

**正有一轮编译在跑**（三项修复，编译完即烧录验证）：
1. **PSRAM 200MHz→80MHz**：这块板 200M 时序边缘不稳（bootloader 初始化后挂死→WDT 复位循环）。P4 无 120M 档，只有 250/200/80/20。sdkconfig 已改 `CONFIG_SPIRAM_SPEED_80M=y`。**注意：80M 后整机性能会掉，若 DOS/面板卡顿是已知代价**；想回去可以试 200M+调时序（hex_psram tuning），风险自担
2. **背光 PWM（屏闪根因）**：该板背光 = SY7200 恒流升压，**EN 脚 GPIO20**。固件原来按 NANO 的 I2C 0x45 LDO 管背光 → GPIO20 悬空 → 全屏闪。已在 `M5Unified.h setBrightness()` 加 `BOARD_BACKLIGHT_GPIO` LEDC PWM 分支，`osptek_c5.h` 定义 `BOARD_BACKLIGHT_GPIO 20`
3. **触摸直读**：该屏触摸 = JD9366 TDDI @0x68，**与 NANO 的屏不同——可以直读**（厂商 `esp_lcd_touch_jd9366.c` 协议：32 位寄存器，读 ID 0x40008076 验 0x9032 → backdoor 两写 0x40008004=0xA5 / 0x40008081=0x00 → 每次发 `20 02 11 20` 读 80 字节，点从 byte 3 起 5 字节 `{x_area, x, y_area, y, fix}`，坐标 = area*255+offset）。已在 `M5Unified.h NanoTouch` 加 `BOARD_TOUCH_TDDI_DIRECT` 模式（`osptek_c5.h` 打开）。**NANO 那块屏千万别开这个宏**（会挂死整条 I2C 总线）

已验证事实（OSPTek 板）：
- 屏参数与 NANO 完全同款（800x1280、76MHz DPI、同 timing、I2C 7/8）——`Panel_JD9366` 直接复用
- C5 出厂固件 = ESP-Hosted v2.12.9 从机，与我们 esp_hosted 2.12.x 主机配套（WiFi 理论直接通，**未实测**）
- SD 卡 = SDMMC slot 0 固定引脚 GPIO39-44（同 NANO）
- 音频 = ES8311(0x18) + NS4150(GPIO53)（同 NANO）；I2S 引脚 9-13 顺序按原理图文字流填的（MCLK=9 SCLK=13 LRCK=12 DOUT=11 DIN=10），**未实机验证**，跑 `spk tone` 听声确认
- 烧录：必须 no-stub + dio（§4）

## 7. 下一步：适配微雪 ESP32-P4-WIFI6-DEV-KIT（接手任务书）

资料入口：
- 官方文档：https://docs.waveshare.net/ESP32-P4-WIFI6-DEV-KIT/ （引脚表是图片，信息有限）
- **官方例程源码（引脚权威来源）**：https://github.com/waveshareteam/ESP32-P4-Platform （参考其 factory 例程，我们 NANO 的 C6 WiFi 移植就是按它的版本线做的）
- 硬件特征（文档已知）：板载 C6（SDIO，需从例程源码核对具体引脚是否 esp_hosted 默认 GPIO14-19）、ES8311+功放（型号待核）、Type-A USB OTG、SDIO3.0 卡槽、MIPI-DSI 2-lane、百兆网口

适配步骤：
1. 从 waveshareteam/ESP32-P4-Platform 例程里找板级头（bsp 或示例 main）提取引脚表：I2C、I2S（MCLK/SCLK/LRCK/DOUT/DIN）、功放 EN、SD、C6 SDIO、背光（LDO 还是 PWM？）、屏型号
2. 填 `main/targets/p4wifi6kit.h`（已建骨架，顶部 #error 防误烧，删掉后填值）
3. 按屏型号核对 `Panel_JD9366` 参数（JD9366 族直接用；其他屏要改 timing）
4. `cmake -DESP386_TARGET=p4wifi6kit` 编译烧录，按 §8 验证清单逐项过
5. 背光如果是 I2C LDO（像 NANO 0x45）用 `BOARD_BACKLIGHT_ADDR/REG`；PWM 用 `BOARD_BACKLIGHT_GPIO`——两条路都已在 `setBrightness()` 里
6. 过了验证清单后：同步快照到 A 仓库、更新 README 板卡表、提交推送

## 8. 实机验证清单（每块新板过一遍）

串口命令：`wifi`（连网状态）、`codec`（codec 寄存器）、`spk tone`（660Hz 测试音）、`i2c <addr> <reg>`（单寄存器读写）、`S`（运行统计）、`spk restart`。

1. 启动 0 panic（抓 20s 串口）
2. 屏：显示稳定不闪、DOS 画面出来、亮度可调
3. USB 键鼠：进 DOS 打字、鼠标动（DOS 里要 CTMOUSE 驱动，C: 盘 FDAUTO.BAT 已带）
4. 侧边按键（触摸或 USB 鼠标点侧栏）
5. WiFi：面板扫网、连接、`wifi: up, http://<ip>`
6. Web 管理页：上传大文件不重启（上传 100MB 级文件抓 3 分钟串口零 panic）
7. SD 卡：`SD card: xxxxx MB`
8. 音频：`spk tone` 听声、DOS 下 WT/游戏声
9. 触摸（该板协议支持时）：手指 = 触摸板，顶部下滑开面板

## 9. 遗留问题清单（按优先级）

| # | 问题 | 状态/线索 |
|---|---|---|
| 1 | **音频无声**（NANO 板，OSPTek 未验） | 三重修复已做（playRaw 字节数越读 4KB、音量寄存器 0x03=静音、官方 ES8311 序列）仍无声。怀疑 MCLK 供给或 I2S 引脚。入口：`spk tone` 命令、`M5Unified.h NanoSpeaker::codecSetup`、`audio.h mixer_callback`。可用示波器量 MCLK/I2S |
| 2 | OSPTek PSRAM 80M 性能 | 80M 换稳定；若卡顿研究 200M 时序调优（`hex_psram` timing tuning 日志） |
| 3 | OSPTek I2S 引脚顺序未验证 | `spk tone` 听声；不对就试换 9-13 的映射 |
| 4 | NANO 背光 0x45 运行时写 NACK | 100kHz 已试仍 NACK；亮度调节 NANO 上从未生效。对照 BSP `esp32_p4_platform.c` 的 `i2c_master_transmit` 用法 |
| 5 | NANO codec 寄存器读相 NACK | 写相 ACK、读相 NACK（不影响放音）；重复起始时序疑点 |
| 6 | C6 出厂固件版本未上报（NANO） | host 2.13 vs coproc 0.0.0；若 RPC 超时按微雪 P4_C6_HOSTED_WIFI 流程重刷 C6 slave |
| 7 | 编译环境随机挂死 | §3.1；Defender 排除列表未试 |
| 8 | 侧栏鼠标流畅度 | 无线接收器分辨率低；可加增益/滚轮支持（usb_hid.h vmouse） |

## 10. 关键人机约定（用户偏好）

- 交付节奏：每轮改动 → 编译 → 烧录 → 用户实机验证 → 用户说"提交推送"才提交
- 推送走 SSH（公钥已登记）；提交信息中文、描述根因
- 用户在意的点：快、省 token、别啰嗦
- 板子接哪块看用户当下接的是什么（NANO=COM6 / OSPTek=COM11，别烧错目标！**给 OSPTek 烧 NANO 固件可能损坏器件**——引脚表不同）

## 11. 快速上手三条命令

```powershell
# 编译（默认 NANO 板）
cd D:\hardware\esp32p4nano\B\build; ninja -j 4
# 烧 OSPTek（COM11，no-stub + dio！）
esptool ... --no-stub write_flash --flash-mode dio ... 0x10000 nano386_idf.bin
# 提交推送（先同步 B→A 快照）
cd D:\hardware\esp32p4nano\A; git add -A; git commit -m "..."; git push origin main
```
