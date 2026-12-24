# 重力数字时钟 v2.3 — Waveshare ESP32-S3-Touch-LCD-4B

## v2.3 更新
- 去掉 WiFi 校时。v2.2 让 WiFi 在屏幕之前启动, 占用内存, 导致屏幕帧缓冲分配失败
  (`no mem for frame buffer`) -> 黑屏 + 循环重启
- 新增 **手动设置时间**: 长按屏幕 -> [TIME] 页 -> ▲▼ 调时分 -> SAVE (秒归零, 立即生效, 不重启)
- 掉电后时间丢失时, 开机自动进入 [TIME] 设置页; 设置前闹钟不会响
- 闹钟 / 亮度保存: 显示 SAVING... 后自动重启约 2 秒 (避免屏幕运行中写 Flash 崩溃), 时间不受影响

## 烧录
1. 删除旧工程文件夹, 解压后打开 `GravityClock/GravityClock.ino`
2. Tools: ESP32S3 Dev Module / Flash Size 16MB / PSRAM OPI PSRAM /
   Partition 16M Flash (3MB APP/9.9MB FATFS) / USB CDC On Boot Enabled
3. 库: GFX Library for Arduino (1.6.0 或 1.7.0)
4. Verify -> Upload  (不需要再填 WiFi)

## 操作
| 操作 | 效果 |
|---|---|
| 按 BOOT | 数字全部掉落 (Box2D 物理) |
| 再按 BOOT | 数字飞回原位 |
| 长按屏幕 0.8 秒 | 设置界面 (默认 TIME 页) |
| TIME 页 ▲▼ + SAVE | 设置时间, 秒归零, 立即生效 |
| ALARM 页 | 闹钟时分 / ALARM ON/OFF |
| LIGHT - / + | 背光亮度 |
| CANCEL 或 BOOT | 不保存退出 |

对时技巧: 把分钟调到 "下一分钟", 等手机时间秒数走到 00 的瞬间点 SAVE。

## 第三方代码
`GravityClock/src/Box2D`: Box2D 2.3.x, Copyright (c) 2006-2013 Erin Catto, zlib 许可 (见 Box2D-License.txt)。
已修改 (文件内有标注): include 改为相对路径; 关闭 b2Assert; 栈分配器 100KB→40KB; 内存分配改用 gc_phys_alloc 钩子。
