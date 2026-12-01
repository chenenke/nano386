# 移植指南：给你的板子加一个 target

Nano386 的全部板级差异收敛在 **一个头文件** 里：`main/targets/<board>.h`。
模拟器内核、USB 键鼠、WiFi/Web、LVGL UI、音频混音在所有板子上共用；
移植一块新 ESP32-P4 板，正常就是**填一张引脚表 + 改一处 CMake 参数**。

> 现有参考目标：[`targets/nano386.h`](../main/targets/nano386.h)（完整、实机验证）、
> [`targets/p4wifi6kit.h`](../main/targets/p4wifi6kit.h) 与
> [`targets/osptek_c5.h`](../main/targets/osptek_c5.h)（骨架，带待办清单）。

---

## 1. 拷模板

```bash
cp main/targets/nano386.h main/targets/你的板子.h
```

## 2. 对照原理图填宏

按你板子的原理图逐组核对（**所有值都必须实测核对，不要沿用模板值**——
错一个背光地址或 SD 引脚，轻则外设失联，重则烧器件）：

| 组 | 宏 | 说明 |
|---|---|---|
| **DSI 屏** | `BOARD_PANEL_W/H/LANES`、`BOARD_DPI_FREQ_MHZ`、`BOARD_HSYNC/VSYNC_*` | 局分辨率与 DPI 时序。JD9366 族 800×1280 屏可直接沿用模板值；别的屏找原厂初始化序列里的 timing |
| **I2C 总线** | `BOARD_I2C_SDA/SCL/FREQ` | codec / 触摸 / 背光共用的总线 |
| **背光** | `BOARD_BACKLIGHT_ADDR/REG` | 屏背光的调节方式（PWM LDO 寄存器 / GPIO PWM） |
| **触摸** | `BOARD_TOUCH_*` | 有则填；无触摸也没关系（USB 鼠标操作面板） |
| **SD 卡** | `BOARD_SD_*` | 注意：SDMMC **slot 0**；slot 1 留给 WiFi 协处理器的 SDIO |
| **音频** | `BOARD_I2S_*`、`BOARD_ES8311_ADDR`、`BOARD_AMP_EN`、`BOARD_AUDIO_RATE` | ES8311+NS4150 链路在 nano386/osptek 上已验证；别的 codec 需在 `M5Unified.h` 的 `NanoSpeaker` 里换寄存器序列 |
| **以太网** | `BOARD_ETH_*` | 可选（无 RJ45 可不接） |

非 ES8311 的 codec、非 JD9366 的屏需要动两处垫片（`M5Unified.h`、`Panel_JD9366.h`），
这两处都有完整注释说明改哪。

## 3. 注册目标

- `main/board.h`：加一个 `#elif defined(ESP386_TARGET_你的板)` 分支
- `CMakeLists.txt`：`ESP386_TARGET` 的注释列表里加名字

## 4. WiFi 协处理器（如果你的板子有 C6/C5/C3）

板上的协处理器需烧 **ESP-Hosted slave 固件**（乐鑫官方），P4 侧再加：

```bash
idf.py -DESP386_TARGET=你的板 build
```

- SDIO 引脚与 esp_hosted 默认（P4-EMU：CLK=18 CMD=19 D0-3=14-17 RESET=54）
  一致时无需配置；不同则覆盖 sdkconfig 的 `CONFIG_ESP_HOSTED_SDIO_*` 项
- 内存紧张的板子沿用 `sdkconfig.defaults` 里已调好的
  `ESP_HOSTED_SDIO_*_Q_SIZE=6` + `ESP_HOSTED_MEMPOOL_PREFER_SPIRAM=y`
  （上传大文件不崩的关键）

## 5. 验证清单（建议顺序）

```
1. 烧录 → 串口 115200 看启动：屏点亮、无 panic
2. 串口发 codec → ES8311 应答；spk tone → 出声
3. 插 SD 卡 → "SD card: NNNNN MB"
4. 插 USB 键鼠 → DOS 下打字、SETUP 页面操作
5. WiFi 扫描/连接 → 浏览器 172.16.x.x 上传文件不重启
```

## 6. 提 PR

`main/targets/你的板.h` + `board.h` 的分支 + README 的板卡表一行。
请附一张板子照片或启动日志，注明验证到哪一步。
