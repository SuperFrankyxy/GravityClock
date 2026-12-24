# GravityClock 重力数字时钟

> 运行在 **Waveshare ESP32-S3-Touch-LCD-4B**（480×480 RGB 屏）上的指针时钟。表盘上的数字会在掉落后变成 Box2D 刚体，并随设备倾斜、倒转和摇动产生相应的物理效果。

<img width="1492" height="917" alt="image" src="https://github.com/user-attachments/assets/1182c921-66e1-413e-9a7d-be0f8b77c1bb" />

图 1 时钟效果预览图

<img width="2521" height="421" alt="image" src="https://github.com/user-attachments/assets/4eab8d59-1734-4c5f-92d0-8b29a6a7909c" />

图 2 数字掉落后碰撞效果图
## 目录

- [项目概述](#项目概述)
- [功能](#功能)
- [版本历史](#版本历史)
- [工程文件结构](#工程文件结构)
- [编译与烧录](#编译与烧录)
- [操作说明](#操作说明)
- [数字资源 digits_assets.h](#数字资源-digits_assetsh)
- [孟菲斯配色方案（v2.6）](#孟菲斯配色方案v26)
- [渲染系统 render.h](#渲染系统-renderh)
- [物理系统](#物理系统)
- [IMU 重力感应](#imu-重力感应)
- [存储与稳定性设计](#存储与稳定性设计)
- [常见问题排查](#常见问题排查)
- [验证状态](#验证状态)

## 项目概述

- **硬件**：Waveshare ESP32-S3-Touch-LCD-4B（480×480 RGB 屏、QMI8658 六轴传感器、RTC、触摸、音频）
- **开发环境**：Arduino IDE
- **物理引擎**：Box2D
- **当前版本**：v2.6（孟菲斯配色）

表盘上的 12 个大号小时数字和 20 个小号分钟刻度，都是从参考表盘图中逐个抠出的抗锯齿数字贴图。触发掉落后，这些数字会变成 Box2D 刚体：受重力下落，与表盘边缘、指针和彼此碰撞堆积。

## 功能

- **指针时钟**：时针、分针、秒针用抗锯齿胶囊形状实时绘制，中心为圆环轴心。
- **数字掉落物理**：每个数字由多个圆近似形状，支持碰撞、堆叠和挤压弹出。
- **IMU 重力感应**：重力方向和大小随设备姿态实时变化，摇动会产生惯性抛起。
- **手动校时**：TIME 设置页，时间直接写入 RTC（v2.3 起取消 Wi-Fi NTP）。
- **闹钟与背光亮度**：设置值通过"保留内存 + 重启后先写 Flash"的方式保存。
- **BOOT 键**：短按（松开时触发）掉落数字；长按 2 秒校准 IMU 安装角度。

## 版本历史

| 版本 | 主要内容 |
|---|---|
| v2.1 | 加入 Box2D 物理和 Wi-Fi NTP 校时；出现黑屏和反复重启（Cache disabled 时访问了 Flash）。 |
| v2.2 | 调整 Wi-Fi 和 Flash 时序；仍黑屏，日志显示 framebuffer 分配失败（`no mem for frame buffer`）。 |
| v2.3 | 移除 Wi-Fi，恢复屏幕启动方式；新增 TIME 手动校时页；闹钟和亮度改用"保留内存 + 重启写 Flash"保存。 |
| v2.4 | 加入 QMI8658 重力感应：倾斜、倒转、摇动，长按 BOOT 校准；Box2D 支持任意方向重力。 |
| v2.5g | 五彩撞色柔和版数字配色。 |
| v2.6 | 孟菲斯配色：32 个数字各不相同，相邻和隔一个的数字色差 ΔE ≥ 66。只改颜色。 |

## 工程文件结构

```text
GravityClock/
├── GravityClock.ino      # 主程序
├── board_config.h        # 引脚、屏幕、背光、IMU 参数
├── hw.h                  # QMI8658、RTC、触摸、音频驱动
├── render.h              # 软件渲染
├── physics.h             # 物理接口
├── physics_api.h         # 物理接口与重力参数
├── physics_box2d.cpp     # Box2D 世界与刚体
├── digits_assets.h       # 数字贴图、碰撞圆、颜色（GLYPHS 表）
└── src/Box2D/            # Box2D 源码
```

| 文件 | 作用 |
|---|---|
| `GravityClock.ino` | 初始化、主循环（20 ms）、时间和设置页、BOOT 按键、IMU 滤波与坐标变换、校准值保存。 |
| `board_config.h` | 引脚、屏幕参数、背光，以及 IMU 开关和调节参数。 |
| `hw.h` | 底层驱动：QMI8658 读取、RTC、触摸、音频。 |
| `render.h` | 背景、数字贴图旋转缩放、指针、脏矩形刷新。 |
| `physics.h` / `physics_api.h` | 物理接口与重力参数定义。 |
| `physics_box2d.cpp` | Box2D 世界、刚体、碰撞、休眠唤醒、挤压弹出。 |
| `digits_assets.h` | 32 个数字的贴图、碰撞圆、质量和颜色，以及设置页用的 `UIFONT`。 |
| `src/Box2D` | Box2D 源码。 |

> 文件作用说明按此前各版本的设计整理。

## 编译与烧录

1. 用 Arduino IDE 打开 `GravityClock/GravityClock.ino`。
2. 沿用你目前能成功烧录的开发板和 PSRAM 设置，不要更改。数字贴图和后台缓冲都依赖 PSRAM。
3. 点击 **Verify**，再点击 **Upload**。
4. 打开串口监视器，确认开机日志里没有 framebuffer、Cache 或 I2C 相关错误。

**从旧版本更新到 v2.6**：只需用新的 `digits_assets.h` 覆盖同名文件，其他文件不动。

## 操作说明

| 操作 | 效果 |
|---|---|
| 短按 BOOT（松开时触发） | 数字开始掉落 |
| 长按 BOOT 2 秒 | 校准 IMU 安装角度（时钟竖直、12 点朝上） |
| 左右倾斜 | 数字向低的一侧滑动、堆积 |
| 倒转屏幕 | 数字向原来的"上方"落去 |
| 摇动 | 数字被惯性抛起，然后再落下 |
| 屏幕朝上平放 | `IMU_FLAT_DOWN = 0` 时数字基本不动 |
| TIME 设置页 | 手动设置时间并写入 RTC；闹钟、亮度也在设置中调整 |

## 数字资源 digits_assets.h

由 `tools/gen_assets.py` 从参考表盘图自动生成，每个数字都是一张 8 位 alpha 抗锯齿蒙版。

```cpp
struct GCircle { float x, y, r; };
struct Glyph {
  const char* name; uint8_t big; uint16_t color; uint8_t r8, g8, b8;
  int16_t w, h; int16_t ox, oy;   // 贴图尺寸、表盘上的左上角坐标
  float cx, cy;                   // 质心（相对贴图）
  float mass, inertia;            // 质量、转动惯量
  uint8_t ncirc; const GCircle* circ; const uint8_t* alpha;
};
```

- `big`：1 为大号小时数字，0 为小号分钟刻度。
- `color`：RGB565 颜色，渲染时直接使用；`r8, g8, b8` 是对应的 8 位 RGB 值。
- `ox, oy`：静止时在 480×480 屏幕上的位置。
- `circ / ncirc`：碰撞形状，由若干个圆组合近似数字轮廓。
- `GA0`–`GA31` 是数字蒙版，`GC0`–`GC31` 是碰撞圆，`FA0`–`FA9` 和 `UIFONT` 是设置页用的数字字体。

<details>
<summary><b>全部 32 个数字参数（点击展开）</b></summary>

| # | 类型 | 数字 | 尺寸 w×h | 位置 (ox, oy) | 质量 | 碰撞圆 | 颜色 | RGB565 |
|---:|---|---:|---|---|---:|---:|---|---|
| 0 | 大号小时 | 12 | 67×51 | (205, 38) | 2124.8 | 21 | ![#4FC3F7](https://placehold.co/14x14/4FC3F7/4FC3F7.png) `#4FC3F7` | `0x4E1E` |
| 1 | 大号小时 | 1 | 24×48 | (319, 61) | 774.5 | 5 | ![#FF6FB5](https://placehold.co/14x14/FF6FB5/FF6FB5.png) `#FF6FB5` | `0xFB76` |
| 2 | 大号小时 | 2 | 41×49 | (375, 126) | 1254.4 | 15 | ![#3D6BFF](https://placehold.co/14x14/3D6BFF/3D6BFF.png) `#3D6BFF` | `0x3B5F` |
| 3 | 大号小时 | 3 | 41×51 | (398, 216) | 1349.0 | 10 | ![#FFA62B](https://placehold.co/14x14/FFA62B/FFA62B.png) `#FFA62B` | `0xFD25` |
| 4 | 大号小时 | 4 | 49×49 | (369, 300) | 1229.7 | 12 | ![#7FE3A6](https://placehold.co/14x14/7FE3A6/7FE3A6.png) `#7FE3A6` | `0x7F14` |
| 5 | 大号小时 | 5 | 42×53 | (303, 363) | 1431.7 | 16 | ![#FFD93D](https://placehold.co/14x14/FFD93D/FFD93D.png) `#FFD93D` | `0xFEC7` |
| 6 | 大号小时 | 6 | 45×51 | (217, 385) | 1499.0 | 16 | ![#1FC8B4](https://placehold.co/14x14/1FC8B4/1FC8B4.png) `#1FC8B4` | `0x1E56` |
| 7 | 大号小时 | 7 | 42×51 | (133, 364) | 1223.8 | 10 | ![#F2464B](https://placehold.co/14x14/F2464B/F2464B.png) `#F2464B` | `0xF229` |
| 8 | 大号小时 | 8 | 45×51 | (65, 299) | 1583.8 | 15 | ![#C9A0FF](https://placehold.co/14x14/C9A0FF/C9A0FF.png) `#C9A0FF` | `0xCD1F` |
| 9 | 大号小时 | 9 | 43×52 | (40, 213) | 1459.1 | 15 | ![#8BD346](https://placehold.co/14x14/8BD346/8BD346.png) `#8BD346` | `0x8E88` |
| 10 | 大号小时 | 10 | 71×49 | (48, 131) | 2127.1 | 21 | ![#9B6BFF](https://placehold.co/14x14/9B6BFF/9B6BFF.png) `#9B6BFF` | `0x9B5F` |
| 11 | 大号小时 | 11 | 49×49 | (120, 61) | 1533.9 | 11 | ![#FF7A45](https://placehold.co/14x14/FF7A45/FF7A45.png) `#FF7A45` | `0xFBC8` |
| 12 | 小号分钟 | 0 | 11×14 | (234, 15) | 85.1 | 1 | ![#D45BFF](https://placehold.co/14x14/D45BFF/D45BFF.png) `#D45BFF` | `0xD2DF` |
| 13 | 小号分钟 | 3 | 11×15 | (309, 32) | 80.2 | 1 | ![#FFC266](https://placehold.co/14x14/FFC266/FFC266.png) `#FFC266` | `0xFE0C` |
| 14 | 小号分钟 | 6 | 11×15 | (369, 65) | 91.1 | 1 | ![#00E0FF](https://placehold.co/14x14/00E0FF/00E0FF.png) `#00E0FF` | `0x071F` |
| 15 | 小号分钟 | 9 | 11×15 | (410, 107) | 93.5 | 1 | ![#FFF5A0](https://placehold.co/14x14/FFF5A0/FFF5A0.png) `#FFF5A0` | `0xFFB4` |
| 16 | 小号分钟 | 12 | 18×15 | (436, 169) | 131.8 | 2 | ![#FF9ECF](https://placehold.co/14x14/FF9ECF/FF9ECF.png) `#FF9ECF` | `0xFCF9` |
| 17 | 小号分钟 | 15 | 18×14 | (449, 235) | 127.2 | 2 | ![#A8F0C4](https://placehold.co/14x14/A8F0C4/A8F0C4.png) `#A8F0C4` | `0xAF98` |
| 18 | 小号分钟 | 18 | 19×16 | (432, 293) | 148.3 | 2 | ![#E0C8FF](https://placehold.co/14x14/E0C8FF/E0C8FF.png) `#E0C8FF` | `0xE65F` |
| 19 | 小号分钟 | 21 | 17×15 | (401, 354) | 129.0 | 2 | ![#E85A2A](https://placehold.co/14x14/E85A2A/E85A2A.png) `#E85A2A` | `0xEAC5` |
| 20 | 小号分钟 | 24 | 23×15 | (358, 396) | 147.0 | 3 | ![#B896FF](https://placehold.co/14x14/B896FF/B896FF.png) `#B896FF` | `0xBCBF` |
| 21 | 小号分钟 | 27 | 21×15 | (299, 426) | 144.0 | 3 | ![#FF7F82](https://placehold.co/14x14/FF7F82/FF7F82.png) `#FF7F82` | `0xFBF0` |
| 22 | 小号分钟 | 30 | 22×15 | (229, 442) | 173.8 | 3 | ![#6F94FF](https://placehold.co/14x14/6F94FF/6F94FF.png) `#6F94FF` | `0x6CBF` |
| 23 | 小号分钟 | 33 | 22×15 | (158, 426) | 150.3 | 2 | ![#F5C400](https://placehold.co/14x14/F5C400/F5C400.png) `#F5C400` | `0xF620` |
| 24 | 小号分钟 | 36 | 22×14 | (99, 396) | 154.8 | 3 | ![#5EE0D0](https://placehold.co/14x14/5EE0D0/5EE0D0.png) `#5EE0D0` | `0x5F1A` |
| 25 | 小号分钟 | 39 | 21×15 | (59, 354) | 164.5 | 3 | ![#FFE680](https://placehold.co/14x14/FFE680/FFE680.png) `#FFE680` | `0xFF30` |
| 26 | 小号分钟 | 42 | 22×14 | (29, 294) | 153.9 | 3 | ![#13A89E](https://placehold.co/14x14/13A89E/13A89E.png) `#13A89E` | `0x1553` |
| 27 | 小号分钟 | 45 | 23×15 | (10, 234) | 162.0 | 3 | ![#FFA27A](https://placehold.co/14x14/FFA27A/FFA27A.png) `#FFA27A` | `0xFD0F` |
| 28 | 小号分钟 | 48 | 23×14 | (26, 176) | 161.6 | 3 | ![#8EDCFF](https://placehold.co/14x14/8EDCFF/8EDCFF.png) `#8EDCFF` | `0x8EFF` |
| 29 | 小号分钟 | 51 | 17×14 | (58, 109) | 126.1 | 2 | ![#B5E86B](https://placehold.co/14x14/B5E86B/B5E86B.png) `#B5E86B` | `0xB74D` |
| 30 | 小号分钟 | 54 | 22×14 | (91, 68) | 154.6 | 3 | ![#FF3FA4](https://placehold.co/14x14/FF3FA4/FF3FA4.png) `#FF3FA4` | `0xF9F4` |
| 31 | 小号分钟 | 57 | 21×14 | (155, 34) | 136.8 | 2 | ![#6CD96C](https://placehold.co/14x14/6CD96C/6CD96C.png) `#6CD96C` | `0x6ECD` |

</details>

## 孟菲斯配色方案（v2.6）

### 设计规则

- 孟菲斯式高饱和撞色：粉、黄、青、蓝、紫、橙、绿交错，不做渐变。
- 32 个数字颜色互不相同；12 个小时数字用 12 个孟菲斯主色，20 个分钟刻度用同色系的深浅变化。
- 沿表盘一圈相邻和隔一个的数字、相邻小时数字、相邻分钟刻度之间，CIELAB 色差 ΔE 均 ≥ 66。
- RGB565 换算：`((R & 0xF8) << 8) | ((G & 0xFC) << 3) | (B >> 3)`，与 `render.h` 中的 `rgb565()` 一致。

### 小时数字

| 数字 | 色名 | 颜色 | RGB565 |
|---:|---|---|---|
| 12 | 泳池蓝 | ![#4FC3F7](https://placehold.co/14x14/4FC3F7/4FC3F7.png) `#4FC3F7` | `0x4E1E` |
| 1 | 泡泡粉 | ![#FF6FB5](https://placehold.co/14x14/FF6FB5/FF6FB5.png) `#FF6FB5` | `0xFB76` |
| 2 | 钴蓝 | ![#3D6BFF](https://placehold.co/14x14/3D6BFF/3D6BFF.png) `#3D6BFF` | `0x3B5F` |
| 3 | 杏橙 | ![#FFA62B](https://placehold.co/14x14/FFA62B/FFA62B.png) `#FFA62B` | `0xFD25` |
| 4 | 薄荷绿 | ![#7FE3A6](https://placehold.co/14x14/7FE3A6/7FE3A6.png) `#7FE3A6` | `0x7F14` |
| 5 | 柠檬黄 | ![#FFD93D](https://placehold.co/14x14/FFD93D/FFD93D.png) `#FFD93D` | `0xFEC7` |
| 6 | 孔雀青 | ![#1FC8B4](https://placehold.co/14x14/1FC8B4/1FC8B4.png) `#1FC8B4` | `0x1E56` |
| 7 | 番茄红 | ![#F2464B](https://placehold.co/14x14/F2464B/F2464B.png) `#F2464B` | `0xF229` |
| 8 | 薰衣草紫 | ![#C9A0FF](https://placehold.co/14x14/C9A0FF/C9A0FF.png) `#C9A0FF` | `0xCD1F` |
| 9 | 青柠绿 | ![#8BD346](https://placehold.co/14x14/8BD346/8BD346.png) `#8BD346` | `0x8E88` |
| 10 | 电光紫 | ![#9B6BFF](https://placehold.co/14x14/9B6BFF/9B6BFF.png) `#9B6BFF` | `0x9B5F` |
| 11 | 珊瑚橙 | ![#FF7A45](https://placehold.co/14x14/FF7A45/FF7A45.png) `#FF7A45` | `0xFBC8` |

### 分钟刻度

| 刻度 | 颜色 | RGB565 | 刻度 | 颜色 | RGB565 |
|---:|---|---|---:|---|---|
| 0 | ![#D45BFF](https://placehold.co/14x14/D45BFF/D45BFF.png) `#D45BFF` | `0xD2DF` | 30 | ![#6F94FF](https://placehold.co/14x14/6F94FF/6F94FF.png) `#6F94FF` | `0x6CBF` |
| 3 | ![#FFC266](https://placehold.co/14x14/FFC266/FFC266.png) `#FFC266` | `0xFE0C` | 33 | ![#F5C400](https://placehold.co/14x14/F5C400/F5C400.png) `#F5C400` | `0xF620` |
| 6 | ![#00E0FF](https://placehold.co/14x14/00E0FF/00E0FF.png) `#00E0FF` | `0x071F` | 36 | ![#5EE0D0](https://placehold.co/14x14/5EE0D0/5EE0D0.png) `#5EE0D0` | `0x5F1A` |
| 9 | ![#FFF5A0](https://placehold.co/14x14/FFF5A0/FFF5A0.png) `#FFF5A0` | `0xFFB4` | 39 | ![#FFE680](https://placehold.co/14x14/FFE680/FFE680.png) `#FFE680` | `0xFF30` |
| 12 | ![#FF9ECF](https://placehold.co/14x14/FF9ECF/FF9ECF.png) `#FF9ECF` | `0xFCF9` | 42 | ![#13A89E](https://placehold.co/14x14/13A89E/13A89E.png) `#13A89E` | `0x1553` |
| 15 | ![#A8F0C4](https://placehold.co/14x14/A8F0C4/A8F0C4.png) `#A8F0C4` | `0xAF98` | 45 | ![#FFA27A](https://placehold.co/14x14/FFA27A/FFA27A.png) `#FFA27A` | `0xFD0F` |
| 18 | ![#E0C8FF](https://placehold.co/14x14/E0C8FF/E0C8FF.png) `#E0C8FF` | `0xE65F` | 48 | ![#8EDCFF](https://placehold.co/14x14/8EDCFF/8EDCFF.png) `#8EDCFF` | `0x8EFF` |
| 21 | ![#E85A2A](https://placehold.co/14x14/E85A2A/E85A2A.png) `#E85A2A` | `0xEAC5` | 51 | ![#B5E86B](https://placehold.co/14x14/B5E86B/B5E86B.png) `#B5E86B` | `0xB74D` |
| 24 | ![#B896FF](https://placehold.co/14x14/B896FF/B896FF.png) `#B896FF` | `0xBCBF` | 54 | ![#FF3FA4](https://placehold.co/14x14/FF3FA4/FF3FA4.png) `#FF3FA4` | `0xF9F4` |
| 27 | ![#FF7F82](https://placehold.co/14x14/FF7F82/FF7F82.png) `#FF7F82` | `0xFBF0` | 57 | ![#6CD96C](https://placehold.co/14x14/6CD96C/6CD96C.png) `#6CD96C` | `0x6ECD` |

### 已知的相近颜色

- 11 珊瑚橙 `#FF7A45` 与 21 `#E85A2A` 偏近；3 杏橙 `#FFA62B` 与 33 `#F5C400` 偏近。两组都不相邻。
- 若时针为黄色、秒针为橙红色，5 的柠檬黄，以及 11、21 的橙红，在数字堆到指针旁时可能不易分辨。

## 渲染系统 render.h

### 双缓冲与无闪烁刷新

- `back`：PSRAM 中的后台缓冲，所有绘制都先写到这里。
- `bgbuf`：预先生成的背景缓冲。每帧只把变化区域（脏矩形）从 `bgbuf` 复制回 `back`（`restoreBg()`），再画数字和指针，最后整块拷到屏幕。
- 矩形工具 `rectHit`、`rectAnd`、`rectOr`、`rectClipScreen` 用于合并和裁剪脏矩形。

### 背景表盘

`buildBackground()` 以 (240, 240) 为圆心、半径 238 绘制深蓝表盘。边缘 7 像素内逐渐变暗，形成内凹边；颜色用 4×4 Bayer 抖动后量化到 RGB565，减少色带。

### 数字与指针

- `blitAlpha()`：未旋转的数字按 alpha 直接混合；alpha ≥ 250 时直接写颜色。
- `drawAlphaRot()`：掉落后的数字按刚体角度旋转绘制，用 16.16 定点数 + 双线性插值，边缘保持抗锯齿。
- `blend565()`：RGB565 快速 alpha 混合，红蓝与绿色通道分开计算。
- `drawCapsule()`：用胶囊形状绘制指针，边缘 1 像素抗锯齿；`drawHub()` 绘制中心圆环。

## 物理系统

- **引擎**：Box2D（`src/Box2D`）。每个数字是一个动态刚体，形状由 `GCircle` 圆组合，质量和转动惯量来自 `GLYPHS` 表。
- **边界**：刚体限制在圆形表盘内，与表盘边缘、指针和其他数字碰撞。
- **任意方向重力**：重力向量由 IMU 实时给出。
- **唤醒**：重力变化超过约 60 px/s² 时，唤醒休眠的刚体。
- **挤压弹出**：被挤压时，数字沿重力反方向弹出；判定时重力至少按 1g 计算，避免平放时误触发。

## IMU 重力感应

### QMI8658 读取

| 项目 | 设定 |
|---|---|
| I2C 地址 | 依次尝试 `0x6B`、`0x6A` |
| 身份检查 | `WHO_AM_I`（寄存器 `0x00`）应返回 `0x05` |
| 配置 | CTRL1 `0x02 = 0x40`；CTRL2 `0x03 = 0x26`；CTRL7 `0x08 = 0x01` |
| 量程 | ±8g，4096 LSB/g |
| 数据 | 加速度从寄存器 `0x35` 开始读取 |

> 以上寄存器设置按 QMI8658 规格编写，尚未在真板上验证。

### 原理

- 加速度计测得的是比力：设备静止时，读数方向与重力相反，数字的有效加速度取其负值。
- 倾斜改变重力在屏幕平面内的分量，倒转让重力方向反过来，摇动产生额外的惯性加速度。
- 读数分成慢速分量（倾斜）和快速分量（摇动），快速分量乘以 `IMU_SHAKE_GAIN`。

### 安装角度校准

1. 让时钟竖直放置，12 点朝上。
2. 长按 BOOT 2 秒，程序平均 30 次 XY 读数。
3. 如果屏幕平面内的读数幅值小于 0.7g（例如设备平放），校准会被拒绝。
4. 旋转角先写入保留内存，重启后在屏幕启动前写入 Preferences。

### board_config.h 参数

| 参数 | 默认值 | 说明 |
|---|---|---|
| `USE_IMU_GRAVITY` | `1` | 1 启用 IMU 重力；0 恢复固定向下的重力。 |
| `IMU_MIRROR` | `0` | 校准后左右方向反了就改为 1，重新烧录并校准。 |
| `IMU_SMOOTH` | `0.55f` | 慢速分量的平滑系数；越大越平稳，但反应越慢。 |
| `IMU_SHAKE_GAIN` | `1.6f` | 摇动惯性放大倍数。电脑模拟中 1.0 约抛起 35 px，1.6 约 215 px。 |
| `IMU_MAX_G` | `4.0f` | 有效加速度上限，防止剧烈晃动时数字飞出。 |
| `IMU_FLAT_DOWN` | `0` | 0：平放时数字基本不动；1：平放时强制向屏幕下方。 |
| `IMU_DEBUG` | `0` | 1 时串口输出 IMU 调试信息。 |

## 存储与稳定性设计

- RGB 屏运行期间不访问 Flash。v2.1 的 `Cache disabled but cached memory region accessed` 崩溃，就是因为屏幕运行时写了 Flash。
- 闹钟、亮度、IMU 校准角先写入保留内存，软件重启后、屏幕启动前再写入 Flash（Preferences）。
- 时间设置直接写 RTC，不访问 Flash。
- v2.2 黑屏是 framebuffer 内存不足（`no mem for frame buffer`）导致的；v2.3 起去掉 Wi-Fi 并恢复原来的屏幕启动顺序。

## 常见问题排查

| 现象 | 可能原因 | 处理方法 |
|---|---|---|
| 颜色没有变化 | 烧录的是旧文件，或其他文件另有写死的颜色 | 确认覆盖并保存后重新 Upload；检查 `.ino` 中是否另外设置了数字颜色 |
| 开机黑屏，日志有 `no mem for frame buffer` | PSRAM 或内存设置不对 | 恢复到能正常运行的开发板设置 |
| `[IMU] QMI8658 not found` | I2C 地址或初始化不匹配 | 保存串口日志；可暂时把 `USE_IMU_GRAVITY` 设为 0 |
| 倾斜时左右方向反了 | 传感器镜像安装 | `IMU_MIRROR` 改为 1，重新烧录并校准 |
| 摇动过猛或没有反应 | 增益不合适 | 调整 `IMU_SHAKE_GAIN`，例如 1.0–2.0 |
| 平放时数字不动 | `IMU_FLAT_DOWN = 0` 的正常物理表现 | 希望平放时也往下落，改为 1 |

## 验证状态

| 项目 | 状态 |
|---|---|
| v2.6 `digits_assets.h` | 与原文件逐行对比，只改 32 个数字的颜色字段；g++ 语法检查通过 |
| v2.6 预览图 | 用数字蒙版、坐标和 RGB565 颜色在电脑上合成 |
| IMU 物理效果 | 仅做过电脑模拟（安装角度 90° 和 −135°） |
| 真板运行 | v2.6 尚未在开发板上烧录验证；实机颜色可能略有偏差 |
