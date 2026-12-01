# 交接文档（HANDOVER）

> 最后更新：2026-12-01 晚。写给接手人：不看历史对话也能从这里继续干活。
> 项目：**Nano386** —— ESP32-P4 上的 DOS/386 一体机（原作 tiny386 / tab5-pc，从 M5Stack Tab5 移植到国产 P4 板；2026-12-01 GitHub 仓库由 espos 更名为 nano386）。

---

---

## 1. 项目现状一句话

一块 ESP32-P4 板 + 一块 800x1280 DSI 屏 = 一台能跑真 DOS（386 模拟器）的"PC"：USB 键鼠、WiFi（板载 C6/C5 协处理器）、Web 管理页、SD 卡虚拟硬盘、音频、侧边按键、设置面板。**路线 B：ESP-IDF 6.1.1 全量重写 + Arduino API 垫片**（不是 Arduino IDE 编译）。

## 2. 目录与仓库结构

| 目录 | 作用 |
|---|---|
| `D:\hardware\esp32p4nano\B\` | **工作工程**（直接在这里编译烧录） |
| `D:\hardware\esp32p4nano\A\` | **git 仓库** = 开源发布版（GitHub: `https://github.com/chenenke/nano386.git`，main 分支；SSH 公钥未登记，走 HTTPS 凭据管理器）。B 的快照定期同步到 A（`main/`、`components/`、`sdkconfig*` 等） |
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

### 5.1 协处理器（C5/C6）由编译参数自动派生 —— 不要手改 sdkconfig

板载 WiFi 协处理器的型号差异（C5 vs C6）过去靠手改两份完整 sdkconfig，
容易出错（2026-12-01 就因 COM4 板载 C6 却配成 C5 导致每 14s assert 重启）。
现改为**板型决定**，一处配置，全自动：

```
CMakeLists.txt  -DESP386_TARGET=<board>
    ├─ nano386 / p4wifi6kit  → ESP386_COPROC=c6 → sdkconfig.defaults.coproc_c6
    └─ osptek_c5             → ESP386_COPROC=c5 → sdkconfig.defaults.coproc_c5
显式覆盖：-DESP386_COPROC=c5|c6（新板未登记映射时用）
```
`sdkconfig.defaults`（公共）+ `sdkconfig.defaults.coproc_<c5|c6>` 由 Kconfig
合成，生成的 sdkconfig **不再手工编辑**。加新板只需要在 CMakeLists.txt 的
映射里加一行（或构建时传 `-DESP386_COPROC`）。三份配置的完整差异见
`docs/屏幕问题排查手册.md` §3。

### 三块目标板状态

| 板 | 端口 | 从机 | 状态 |
|---|---|---|---|
| **nano386**（微雪 P4NANO） | COM6 | C6 | ✅ 全功能实机验证；tag `b-wifi-c6-ok-20261130` |
| **osptek_c5**（OSPTek P4C5-Module + 10.1" JD9366 触摸屏） | COM11 | C5 | ✅ 屏闪/触摸已修复（见 §6）；烧录用 `--no-stub`+`dio` |
| **p4wifi6kit**（微雪 ESP32-P4-WIFI6-DEV-KIT） | COM4 | C6 | ✅ 屏/触摸/C6 WiFi 已验证（见 §6）；`build_p4w.ps1` 一键构建 |

## 6. OSPTek / p4wifi6kit 屏与触摸（2026-12-01 已修复验证）

> ⚠️ **下面三条是今天的最终结论，推翻了 00:00 那版旧文档**（旧版说 PSRAM 降 80M、
> 背光是屏闪根因、后门帧读报点——全部错误，别再照旧版做）。完整经过见
> **[docs/屏幕问题排查手册.md](屏幕问题排查手册.md)**。

1. **屏闪根因 = PSRAM 带宽不足，不是背光**。800×1280×2B×60Hz≈123MB/s，
   80MHz PSRAM 撑不住 → DSI underrun → 闪（右侧更厉害）。**提到 200MHz 后
   underrun 归零、屏不闪**（`CONFIG_SPIRAM_SPEED_200M=y`，defaults 与 sdkconfig
   两处都要改）。PPA burst 128→64 节流无效，别试。背光 GPIO20 PWM 是另一回事，
   保留但不再是屏闪解释。
2. **触摸失效根因 = 软件 I2C 不支持 clock-stretch**。TDDI 拉长时钟时主机超车 →
   字节错位 → SDA wedge。`Wire.cpp` 三处必修：`_scl_high()` 先 `_set_scl(1)` 释放
   SCL 再等变高（每时钟预算 500µs）、`recover()` 9 脉冲自救、`begin()` 先 recover。
   血泪：只等不释放 SCL 会让整条总线全废（TP+codec 同时挂）。
3. **报点读法 = 裸读寄存器 `0x20021120`**（厂商驱动 v2.5 的 `rx_param`，跟读 ID
   同一路径，无后门帧）。资料 txt 的 `0x20011120` + `F2 AA 55 0F F0 68/F3 ...`
   后门帧能 ACK 但**数据全 0**。⛔ 探测/恢复路径**禁止**写 `0x40008004=0xA5` 或
   `0x40008081=0x00`（brick TP，断电才恢复）。NANO 屏别开 `BOARD_TOUCH_TDDI_DIRECT`。
4. **COM4(p4wifi6kit) 反复重启 = 从机型号配错**。板载 C6 却配成 C5，esp_hosted
   assert 每 14s 重启。已改为**编译参数自动派生协处理器**（见 §5.1），不再手改
   sdkconfig。修复后 assert=0、重启=1（正常开机）、C6 WiFi 正常。
5. **触摸坐标偏移 240px = `PAD` 用错板宽**。报点数据本身正确、随手指动，但
   `M5Unified.h` 的 `PAD=(BOARD_PANEL_H-720)/2=280` 把 W 写成 H；应为
   `(BOARD_PANEL_W-720)/2=40`，与显示端 PPA 的 `PANEL_PAD` 同源。两块板已实机
   确认"触摸完美"。
6. **COM11 抓日志开头 3 次 WDT 复位是假象**：`grab_touch.py` 的 DTR/RTS 翻转
   CH343 的 EN/BOOT 所致，非固件故障；COM4 原生 USB 无此现象。`SW_CPU_RESET`
   也可能是切机器的正常 `ESP.restart()`。判据详见 `屏幕问题排查手册.md` §3/§4。

**2026-11-30 深夜补记（三项修复首次真正编译通过）**：交接时那轮编译带着 4 个编译错，从未链出过固件，已全部修掉（否则任何板都编不过 osptek 目标）：
- `nano_386.ino.cpp` 两处（i2c_watch_poll 的 scanID、`i2c` 命令的频率选择）无条件用 `BOARD_BACKLIGHT_ADDR` → 已加 `#ifdef BOARD_BACKLIGHT_ADDR`（PWM 背光板没有该宏）
- `components/arduino_compat/Wire.h` 垫片缺 `write(const uint8_t*, size_t)` 重载（TDDI 直读的 `Wire.write(cmd,4)` 需要它）→ 已补
- `M5Unified.h readGT911()` 无条件用 `BOARD_TOUCH_GT911_ADDR`（osptek 头文件不定义）→ 函数体与调用点都加了 `#ifdef`

**⚠️ 多智能体并行警告**：用户同时开 WorkBuddy（`C:\Users\chenenke\.workbuddy\`）跑编译/烧录。2026-11-30 夜里 ZCode 的自动重启脚本与 WorkBuddy 的构建循环互相杀对方的 ninja（都把对方静默链接期当挂死），在最终链接阶段死循环了很久。**规则：见到不是自己启动的 ninja/gcc/esptool，先 `Get-CimInstance Win32_Process` 查父进程链确认归属；别人的进程绝不碰；自己要编译就用独立 build 目录（如 `build_p4wifi6kit`）。**

已验证事实（OSPTek 板）：
- 屏参数与 NANO 完全同款（800x1280、76MHz DPI、同 timing、I2C 7/8）——`Panel_JD9366` 直接复用
- C5 出厂固件 = ESP-Hosted v2.12.9 从机，与我们 esp_hosted 2.12.x 主机配套（WiFi 理论直接通，**未实测**）
- SD 卡 = SDMMC slot 0 固定引脚 GPIO39-44（同 NANO）
- 音频 = ES8311(0x18) + NS4150(GPIO53)（同 NANO）；I2S 引脚 9-13 顺序按原理图文字流填的（MCLK=9 SCLK=13 LRCK=12 DOUT=11 DIN=10），**未实机验证**，跑 `spk tone` 听声确认
- 烧录：必须 no-stub + dio（§4）

## 7. 微雪 ESP32-P4-WIFI6-DEV-KIT（p4wifi6kit）：已实机验证（2026-12-01）

**引脚结论（2026-11-30 夜，权威源核实）**：DEV-KIT 与 NANO **完全同引脚**。证据链：
- 官方例程仓库 github.com/waveshareteam/ESP32-P4-Platform 的 README 明确覆盖 ESP32-P4-WIFI6-DEV-KIT（整个微雪 P4 家族共用一套 BSP）
- 其 factory 例程依赖组件仓库的 `waveshare/esp32_p4_platform` BSP **2.0.1**（与本机 `B/managed_components/waveshare__esp32_p4_platform` 同版本，可直接翻源码）
- BSP 引脚表：I2C SCL=8/SDA=7；I2S MCLK=13 SCLK=12 WS=10 DOUT=9 DIN=11；功放 EN=53（ES8311 @0x18）；SD slot0 43/44/39-42；背光 = I2C LDO **0x45/0x96**（BSP 的 bsp_display_brightness_set 原文如此）；C6 走 esp_hosted P4 默认 SDIO（CMD=19 CLK=18 D0-3=14-17，复位 54），与 NANO 工作配置一致
- `targets/p4wifi6kit.h` 已按此填好（#error 已删），触摸遵循 NANO 规则（不探测 TDDI，防挂死总线）；以太网引脚抄 NANO 未验证（BSP 无 ETH 定义，固件里也是可选项）

**编译状态**：✅ 2026-12-01 00:45 全量编译通过（2261 目标零错误），产物 `B/build_p4wifi6kit/nano386_idf.bin`。

**一键构建**（坑都填好了）：`powershell -NoProfile -ExecutionPolicy Bypass -File B\build_p4w.ps1`。它解决了两个从 Git Bash 直配 cmake 的坑：① MSYSTEM 环境变量会泄进子进程，IDF 的 python 检查直接拒绝（"MSys/Mingw is not supported"）；② 本机安装器布局没有 `tools\python_env\idf6.1_py3.11_env`，需 `IDF_PYTHON_ENV_PATH=C:\Espressif\tools\python\v6.1.1\venv` 指到实际 venv。**独立 build 目录，不动 osptek/nano 的 build/**。

**板子到手后的首烧步骤**：
1. 确认烧录口（板上有 Type-C UART（CH343P）和 Type-C 原生 USB 两个口；wiki 说都能烧，原生 USB 大概率像 NANO 走 COM 口直接 esptool）
2. `esptool --chip esp32p4 -p <COMx> flash_id` 探实际 Flash 容量（wiki：16MB Nor + 32MB 封装内 PSRAM，与 sdkconfig 一致则不用改）
3. 烧三件套（bootloader 0x2000 / partition-table 0x8000 / nano386_idf.bin 0x10000，参考 §4 命令，flash-mode 默认即可——不是 OSPTek 那种必须 dio 的板）
4. 按 §8 清单逐项验证；重点差异项：无（引脚全同 NANO，理论上 NANO 通过的它都该通过）
5. 过清单后：更新 README 板卡表 → 同步快照 → 等用户说提交

资料入口（备查）：
- 官方文档：https://docs.waveshare.net/ESP32-P4-WIFI6-DEV-KIT/
- 官方例程源码：https://github.com/waveshareteam/ESP32-P4-Platform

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
| 2 | ~~OSPTek PSRAM 80M 性能~~ **已解决** | 80M 是错误结论：屏闪根因是带宽不足，不是时序。已改 **200MHz**，underrun=0、屏不闪（2026-12-01 实机验证）。详见 `屏幕问题排查手册.md` §1 |
| 3 | OSPTek I2S 引脚顺序未验证 | `spk tone` 听声；不对就试换 9-13 的映射 |
| 4 | NANO 背光 0x45 运行时写 NACK | 100kHz 已试仍 NACK；亮度调节 NANO 上从未生效。对照 BSP `esp32_p4_platform.c` 的 `i2c_master_transmit` 用法 |
| 5 | NANO codec 寄存器读相 NACK | 写相 ACK、读相 NACK（不影响放音）；重复起始时序疑点 |
| 6 | C6 出厂固件版本未上报（NANO） | host 2.13 vs coproc 0.0.0；若 RPC 超时按微雪 P4_C6_HOSTED_WIFI 流程重刷 C6 slave |
| 7 | 编译环境随机挂死 | §3.1；Defender 排除列表未试。**杀进程前先查父进程链确认是自己的构建**（见 §6 多智能体警告，2026-11-30 夜间一次"挂死死循环"其实是两个自动重启逻辑互杀） |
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
# 编译 p4wifi6kit（独立 build 目录，环境坑已填）
powershell -NoProfile -ExecutionPolicy Bypass -File D:\hardware\esp32p4nano\B\build_p4w.ps1
# 烧 OSPTek（COM11，no-stub + dio！）
esptool ... --no-stub write_flash --flash-mode dio ... 0x10000 nano386_idf.bin
# 提交推送（先同步 B→A 快照）
cd D:\hardware\esp32p4nano\A; git add -A; git commit -m "..."; git push origin main
```
