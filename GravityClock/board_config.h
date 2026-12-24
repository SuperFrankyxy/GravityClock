// =====================================================================
//  Waveshare ESP32-S3-Touch-LCD-4B  板级配置
// =====================================================================
#pragma once
#include <stdint.h>

// ---------- 屏幕 ----------
#define LCD_W            480
#define LCD_H            480
#define PIN_LCD_BL       4
#define RGB_PCLK_HZ      12000000      // 画面抽动时改为 10000000
#define RGB_BOUNCE_PX    (LCD_W * 10)  // 中转缓冲 (与 v2.0 相同, 已验证可正常显示)

// ---------- 背光 (GPIO4 -> AP3032 FB, 反向模拟调光) ----------
#define BL_PWM_FREQ      300000
#define BL_PWM_BITS      6             // 300kHz 下只能用 6 位 (0~63)
#define BL_ACTIVE_LOW    1             // 若调高亮度反而变暗, 改为 0
#define BL_DEFAULT       100
#define BL_MIN           5             // 低亮度闪烁/熄灭时调到 15~20

// ---------- I2C ----------
#define PIN_I2C_SDA      47
#define PIN_I2C_SCL      48
#define ADDR_TCA9554     0x20
#define ADDR_RTC         0x51
#define ADDR_IMU         0x6B
#define ADDR_ES8311      0x18
#define ADDR_GT911_A     0x5D
#define ADDR_GT911_B     0x14

#define EXIO_LCD_CS      0
#define EXIO_LCD_MOSI    1
#define EXIO_LCD_SCK     2
#define EXIO_SPK_EN      3
#define EXIO_TP_RST      5
#define EXIO_LCD_RST     7

#define PIN_BOOT_KEY     0

// ---------- 音频 I2S (ES8311) ----------
#define PIN_I2S_MCLK     5
#define PIN_I2S_BCLK     16
#define PIN_I2S_LRCK     7
#define PIN_I2S_DOUT     6
#define PIN_I2S_DIN      15

// ---------- 功能开关 ----------
#define ENABLE_SOUND      1
#define ALARM_VOLUME_REG  0xBF
#define USE_IMU_GRAVITY   0
#define IMU_AXIS_SWAP     0
#define IMU_X_SIGN        (-1)
#define IMU_Y_SIGN        (1)
#define AUTO_OPEN_TIME_SET 1           // 1 = 掉电丢失时间后开机自动打开 "设置时间" 页面

#ifndef PHYSICS_ON_CORE0
#define PHYSICS_ON_CORE0  1
#endif

#define TOUCH_SWAP_XY     0
#define TOUCH_INVERT_X    0
#define TOUCH_INVERT_Y    0

// 触摸按钮区域 (放在头文件中, 保证 Arduino IDE 自动生成的函数原型能识别该类型)
struct Btn { int16_t x0, y0, x1, y1; };
