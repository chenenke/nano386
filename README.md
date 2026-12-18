# esp32p4nano —— ESP32-P4-NANO 触摸版西门子 HMI

## 本目录：W700 7 寸屏适配副本

这是从 `D:\hardware\esp32p4nano\B` 整份复制出的独立工程，原工程保持不动。
新增 `-DESP386_TARGET=nano_w700`：微雪 ESP32-P4-NANO + 沃乐康 W700BH018I-30Z
（JD9165BA，1024×600，2-lane MIPI，GT911 触摸），带升压转接板。

- 构建：`powershell -NoProfile -File build_w700.ps1`（独立 `build_nano_w700/`）
- 屏资料：`docs/W700BH018I-30Z_init_vendor.txt`（厂家初始化命令，1:1 转录）、
  `docs/W700BH018I-30Z_pinout.pdf`（30PIN 定义）
- 完整资料源目录：`D:\hardware\7寸屏\`（规格书、JD9165BA 数据手册、乐鑫驱动组件、
  厂家 IDF/LVGL 验证工程与固件）
- 1280×720 逻辑桌面缩放到 1024×576，垂直居中（上下各 12 像素黑边）；触摸按同一比例反算。
- **尚未实机验证**：上电前先确认转接板已提供 AVDD/VGH/VGL/VCOM，且 RESET 是否接到 GPIO23
  （未接则注释掉 `targets/nano_w700.h` 里的 `BOARD_PANEL_RST`）。


微雪 **ESP32-P4-NANO** + DSI 触摸屏（GT911）上运行的
**西门子 S7-200 SMART 触摸式 HMI**：LVGL 桌面 + 触摸操作 + TF 卡相册 + 以太网 S7 通信。
（键鼠版前身见 esp32p4_plc；本版输入为触摸，USB 键鼠代码已停用但保留编译。）

> 开发复盘与踩坑总结见 [docs/LESSONS_CN.md](docs/LESSONS_CN.md)（20 条弯路 + 10 条铁律，建议先读）。

## 硬件接法

| 板上接口 | 接什么 |
| --- | --- |
| Type-C | 电脑 USB 线（供电 + 烧录 + 日志 115200，CH343） |
| Type-A (OTG) | 可空置（本版未用键鼠） |
| TF 卡槽 | FAT32 卡，根目录 `photos/` 放 PNG |
| RJ45 | 网线直连 S7-200 SMART |

## 编译烧录（ESP-IDF v6.1.x）

```powershell
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1   # 或任意 IDF 激活脚本
cd esp32p4_plc
idf.py set-target esp32p4
idf.py build
idf.py -p COM4 flash monitor
```

**重要**：`managed_components/waveshare__esp32_p4_platform` 会被组件管理器重新下载并
**还原掉本项目的 3 处关键补丁**（无触摸屏防崩溃 ×2、USB 双根端口）。首次 set-target 后，
用 `patched_waveshare_bsp/` 目录整体覆盖 `managed_components/waveshare__esp32_p4_platform/`
再 build，否则无触摸屏会无限重启（绿屏闪）。

## 功能

- 屏幕竖屏 800x1280 LVGL 桌面（P4 Desktop）
- USB 无线键鼠（鼠标解析器针对报告 ID 0x02 的 7 字节格式：12 位 X + 4 位 Y；
  键盘按报文长度自适应 boot/报告协议；含杂报文过滤与防漂移）
- 相册：浏览 TF 卡 `/sdcard/photos/*.png`（`tools/convert_photos.py` 批量转换照片）
- **PLC 监控页**：S7-200 SMART 以太网直连（静态 IP 192.168.2.10 ↔ PLC 192.168.2.1，
  自研 C 版 S7comm 客户端，无需 snap7）
  - I0/Q0 各 8 路指示灯、VW0/VW2 数值显示、轮询周期与心跳指示
  - 设定值 VW10（±1/±10 按钮写入）
  - START/STOP 按钮向 V100.0/V100.1 发脉冲命令
  - 心跳位 V101.0 每 300ms 翻转（PLC 侧应做超时联锁）

## PLC 侧数据约定（与梯形图程序配合）

| 地址 | 方向 | 用途 |
| --- | --- | --- |
| VW0 / VW2 | HMI 读 | 过程数值显示 |
| IB0 / QB0 / MB0 | HMI 读 | 数字量输入/输出/中间继电器状态 |
| VW10 | HMI 读写 | 设定值 |
| V100.0 / V100.1 | HMI 写脉冲 | START / STOP 命令位（PLC 程序须联锁裁决） |
| V101.0 | HMI 写 | 心跳（PLC 检测超时后拒绝 HMI 命令） |

## 安全提醒（工控铁律）

HMI 永远不直接写 Q 点驱动执行器——只写命令位/设定值到 V 区，由 PLC 梯形图校验联锁后动作；
急停等安全回路必须走硬线，不经 HMI。

## 许可

代码可自由使用；`managed_components` 下各组件遵循其原始许可（Apache-2.0 / MIT 等）。
