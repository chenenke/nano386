> 【归档快照】本文件为 2026-11-29 归档时的上级目录方案文档副本，原始位置 `esp32p4nano/<同名文件>`。内容保留当时原貌，实测结论以 `编译状态报告.md` / `迁移适配全过程.md` 为准。

# tab5-pc → 微雪 ESP32-P4-NANO 移植工程

> 调研日期：2026-11-28
> 目标：把 [yejun/tab5-pc](https://github.com/yejun/tab5-pc) 的 x86 PC 模拟器（tiny386 内核 + FreeDOS/Sprig Linux + 网页传文件）移植到微雪 **ESP32-P4-NANO**，做成可以自定义开发的"Nano PC"。

---

## 0. 一句话结论（先看这个）

**那份"修改要点"不能照着做——它把原工程的结构整个说错了。**

它描述的是 `bsp/`、`main/board.c`、`main/lcd.c`、`main/touch.c`、`sdkconfig`、ESP-IDF v5.x 这一套；
而 **tab5-pc 实际是一个 Arduino 工程**（`firmware/tab5_386/tab5_386.ino`，一个 1450 行的 `.ino` + 一堆 `.h`，
用 `arduino-cli` + `m5stack:esp32` 3.3.10 编译）。它列出的那些文件**一个都不存在**。

要点里约一半的**硬件事实是对**（SD 引脚、I2C 7/8、背光 0x45/0x96、去 IOEXP、PSRAM、4bit SD），
但**软件工程层面的描述几乎全错**：框架错了、文件错了、配置方式错了、芯片版本结论也错了。
照它动手，会在一个不存在的文件结构上找文件，白白浪费时间。

**核心难点不是"改引脚"，而是换掉整个软件栈**：
tab5-pc 深度依赖 **M5Unified / M5GFX / lgfx Panel_DSI / LVGL / PPA / Arduino WiFi / WebServer**，
Nano 现在能跑的工程是 **ESP-IDF v6.1.1 原生 BSP**。两条路我都评估了，见 `移植方案.md`。

---

## 1. 另一个关键结论：目标板和手里资料要分清

`D:\hardware\esp32\esp32p4\esp32p4nano` 里的现成工程是：
- **微雪 ESP32-P4-Module-DEV-KIT**（不是 NANO）+ 10.1 寸 **JD9366** 触摸屏
- IDF v6.1.1，BSP 2.0.1，竖屏 800×1280，GT911 触摸，PLC HMI
- 它是**可编译、已烧录验证过的显示/触摸/SD/USB 底座**，是我们移植最有价值的资产

真正的 NANO 板：
- 同一颗 P4NRW32X（32MB PSRAM）+ 16MB Flash，也有 C6、DSI、CSI、Type-A OTG、SDMMC、RJ45
- 用户资料里这批大概率是 **rev v3.2**（现成工程按 `CONFIG_ESP32P4_REV_MIN_300` 编译）→ **对应 tab5-pc 的 `postv3` 分支，不是预编译的 `prev3.bin`**

> ⚠️ 注意：Tab5-PC 的 Release 固件是 `prev3`（给 P4 v1.x），**刷到 v3.x 的 Nano 上不会启动**，必须自己编译 postv3 版本。

---

## 2. 本地资料清单

```
D:/hardware/esp32p4nano/
├── README.md                    ← 本文档（总入口 + 结论）
├── 要点勘误.md                   ← 逐条核对那份"修改要点"：哪些对、哪些错、为什么
├── 移植方案.md                   ← 两条技术路线对比 + 推荐路线 + 文件级改动清单
├── 硬件映射表.md                 ← 两边真实引脚/屏幕/SD/USB/WiFi 对照（从源码提取，非猜测）
├── 环境搭建.md                   ← Windows 下怎么补齐编译环境（arduino-cli / WSL / 依赖）
├── tab5-pc/                     ← 原仓库完整克隆（含 40+ tiny386 补丁）
├── reference/                   ← Nano 现成工程的文档副本（弯路总结 / 踩坑铁律）
├── A/                           ← 路线 A 工作区（Arduino shim，已完成代码移植）
└── (后续) B/                    ← 路线 B（IDF 全量重写，保留将来）
```

## 3. 快速索引

| 我想知道 | 看哪个文件 |
|---|---|
| 那份要点靠不靠谱？ | `要点勘误.md` |
| 到底怎么移植、工作量多大？ | `移植方案.md` |
| SD/触摸/背光/USB 引脚怎么接？ | `硬件映射表.md` |
| 本机缺什么工具、怎么装？ | `环境搭建.md` |
| 原工程真实结构长什么样？ | `tab5-pc/README.md`、`tab5-pc/docs/NOTES.md` |
| Nano 底座工程踩过什么坑？ | `reference/nano_project_docs/LESSONS_CN.md` |

## 4. 当前状态

- ✅ 两个仓库/工程资料已拉到本机，源码逐行分析完成
- ✅ 要点逐条核对完成，两条技术路线已评估
- ✅ **已选定路线 A（Arduino shim），完整实现落在 `A/`** —— 见 `A/README.md`
  - tiny386 核心/LVGL/Web 原样复用；用 `M5Unified.h`/`WiFi.h` shim 映射到 Nano
  - 屏 800×1280（JD9366）、以太网代替 C6 WiFi、41 个 tiny386 补丁已应用
- ⏳ 路线 B（IDF 全量重写）保留为将来选项，需要时新建 `B/`
- ❌ 尚未做首次真实编译/烧录（本机 arduino-cli 下载慢，代码侧已全部就绪）

## 5. 快速进入路线 A

```
A/README.md          ← 总体说明、完成项、已知风险
A/改动清单.md         ← 逐文件改了什么
A/编译与烧录.md       ← 环境搭建、编译、烧录、实机验证清单
```
