# Nano386 · 把 ESP32-P4 变成一台真正的 386 DOS PC

> GitHub：[chenenke/nano386](https://github.com/chenenke/nano386)（原名 espos，2026-12-01 更名）

> *One ESP32-P4 dev board, one complete 80386 PC: DOS, Windows 3.1, USB keyboard & mouse, WiFi, a web file manager, and an on-screen "chassis" with power/reset/CD-tray buttons.*

在一块 ESP32-P4 开发板上完整复刻一台 80386 台式 PC：tiny386 模拟器内核运行
MS-DOS / FreeDOS / Windows 3.1，USB 键盘鼠标即插即用，板载 WiFi 提供 Web 文件管理页
（浏览器直接上传/下载 DOS 程序与镜像），SD 卡做硬盘，ES8311 音箱出声——屏幕侧边还有
一块 LVGL "机箱面板"：电源、复位、光驱托盘、甚至 holiday 彩灯，都是实体 PC 才有的仪式感。

---

## ✨ 它能做什么

| | |
|---|---|
| 💻 **一台完整的 386** | [tiny386](main/src/) 模拟器内核：软盘 / IDE 硬盘 / CD-ROM / Sound Blaster 16 / AdLib，可装 FreeDOS、MS-DOS + Windows 3.1，甚至 Linux |
| ⌨️ **USB 键鼠** | P4 原生 USB Host，键鼠即插即用；DOS 下配 CTMOUSE 即有鼠标 |
| 📶 **WiFi** | 板载 C6/C5 协处理器走 esp_wifi_remote + esp_hosted；STA 联网 + 内建 Web 管理页，浏览器里直接传大文件 |
| 🖥️ **10.1" MIPI-DSI** | JD9366 800×1280，横置显示 1280×720 的 DOS 桌面 |
| 🖱️ **鼠标操作一切** | 无需触摸：USB 鼠标直接点选 Setup 页面与侧边机箱按钮（带光标） |
| 🔊 **音频** | ES8311 codec + NS4150 功放，44.1 kHz 混音（AdLib/SB16 合成） |
| 💾 **存储** | SD 卡 = 硬盘镜像 + 配置；网页上传；FreeDOS/Linux 一键安装器 |

## 📦 支持的板子

| 目标 | 板子 | 协处理器 | 状态 |
|---|---|---|---|
| `nano386` | **Waveshare ESP32-P4-NANO** | C6 | ✅ 默认目标，全功能实机验证 |
| `p4wifi6kit` | Waveshare ESP32-P4-WIFI6-DEV-KIT | C6 | ✅ 屏 / 触摸 / WiFi 实机验证（2026-12-01） |
| `osptek_c5` | OSPTEK ESP32-P4C5-Module + 10.1" 触摸屏 | C5 | ✅ 屏闪 / 触摸 / WiFi 实机验证（2026-12-01） |
| 你的板子 | 任何 ESP32-P4 板 | — | 📖 **[docs/PORTING.md](docs/PORTING.md) — 拷一个头文件就能加入** |

> 📦 **不想编译？** 三块板的预编译三件套固件在
> [`firmware/releases/`](firmware/releases/README.md)，含各自烧录命令与注意事项。

> 💡 新板只需 **一个头文件**（引脚表 + 屏参数），板间差异全部收敛在
> [`main/targets/`](main/targets/) —— 模拟器内核、USB、WiFi、Web、LVGL UI 完全共用。

## 🚀 构建

需要 [ESP-IDF v6.1](https://docs.espressif.com/projects/esp-idf/)。

```bash
git clone https://github.com/chenenke/nano386.git && cd nano386
idf.py set-target esp32p4
idf.py build                          # 默认目标 nano386
idf.py -DESP386_TARGET=osptek_c5 build   # 换一块板
idf.py -p COM6 flash monitor
```

无 WiFi 板（如未接 C6 的裸模块）也能编：见 `main/net.h` 顶部的 `g_wifi_absent`。

## 🗂️ 目录

```
main/
├── targets/        # 板级差异全部在这里：每块板一个头文件
├── src/             # tiny386 80386 模拟器内核
├── nano_386.ino.cpp # 应用主体（Arduino 风格，带薄 shim）
├── M5Unified.h      # Arduino 垫片：M5/LVGL/音频/触摸 → IDF 硬件
├── WiFi.h          # Arduino WiFi API → esp_wifi_remote STA
├── web.h / settings_ui.h / side_ui.h / audio.h ...
components/arduino_compat/   # SD_MMC / Serial 等 Arduino 兼容层
docs/                        # 移植指南、交付与验证记录
firmware/releases/           # 三块板已验证的预编译固件 bin
```

## ⚠️ 已知限制（nano386）

- `nano386` 的面板触摸未启用（该屏路径未验证，用 USB 鼠标操作面板）；`p4wifi6kit` / `osptek_c5` 的 JD9366 TDDI 触摸已实机验证，详见 [屏幕问题排查手册](docs/屏幕问题排查手册.md)
- 背光运行时亮度调节未生效（0x45 LDO 协议细节待解）
- DOS 下 PC 屏鼠标需 CTMOUSE；面板鼠标流畅度一般（接收器分辨率低）

## 📜 许可

MIT（见 [LICENSE](LICENSE)）。模拟器内核等第三方组件的许可见
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

## 🙏 致谢

- **tiny386** — Chunhui He 的 80386 模拟器内核（BSD-3-Clause），本项目的地基
- 乐鑫 **esp_hosted** + **esp_wifi_remote** — C6/C5 协处理器 WiFi
- 微雪 ESP32-P4-NANO 官方 BSP（屏 / 音频初始化参考）
- LVGL、M5Unified 的 API 约定（本项目为 IDF 全量重写，含 Arduino 兼容垫片）
