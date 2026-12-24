// =====================================================================
//  外设驱动: TCA9554 / PCF85063 RTC / GT911 触摸 / QMI8658 IMU / ES8311 + I2S
// =====================================================================
#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "board_config.h"
#if ENABLE_SOUND
#include <ESP_I2S.h>
#endif

static bool i2cWrite8(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}
static bool i2cRead(uint8_t addr, uint8_t reg, uint8_t *buf, uint8_t n) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)addr, (int)n) != n) return false;
  for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}
static bool i2cProbe(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

static void exioMode(uint8_t bit, bool output) {
  uint8_t cfg = 0xFF;
  i2cRead(ADDR_TCA9554, 0x03, &cfg, 1);
  if (output) cfg &= ~(1 << bit); else cfg |= (1 << bit);
  i2cWrite8(ADDR_TCA9554, 0x03, cfg);
}
static void exioWrite(uint8_t bit, bool level) {
  uint8_t out = 0;
  i2cRead(ADDR_TCA9554, 0x01, &out, 1);
  if (level) out |= (1 << bit); else out &= ~(1 << bit);
  i2cWrite8(ADDR_TCA9554, 0x01, out);
}

// ---------------- PCF85063 RTC ----------------
struct ClockTime { uint8_t h, m, s; uint8_t day, mon; uint16_t year; };
static uint8_t bcd2dec(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
static uint8_t dec2bcd(uint8_t v) { return ((v / 10) << 4) | (v % 10); }
static bool rtcValid = false;     // false = 掉电后时间未设置

static bool rtcRead(ClockTime &t, bool *oscStopped = nullptr) {
  uint8_t b[7];
  if (!i2cRead(ADDR_RTC, 0x04, b, 7)) return false;
  if (oscStopped) *oscStopped = (b[0] & 0x80) != 0;
  t.s = bcd2dec(b[0] & 0x7F);
  t.m = bcd2dec(b[1] & 0x7F);
  t.h = bcd2dec(b[2] & 0x3F);
  t.day = bcd2dec(b[3] & 0x3F);
  t.mon = bcd2dec(b[5] & 0x1F);
  t.year = 2000 + bcd2dec(b[6]);
  return true;
}
static void rtcWrite(const ClockTime &t) {
  i2cWrite8(ADDR_RTC, 0x00, 0x00);
  Wire.beginTransmission(ADDR_RTC);
  Wire.write(0x04);
  Wire.write(dec2bcd(t.s));          // 写秒同时清除掉电标志
  Wire.write(dec2bcd(t.m));
  Wire.write(dec2bcd(t.h));
  Wire.write(dec2bcd(t.day));
  Wire.write(0);
  Wire.write(dec2bcd(t.mon));
  Wire.write(dec2bcd(t.year % 100));
  Wire.endTransmission();
}
static ClockTime compileTime() {
  static const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char mstr[4] = {0};
  int d, y, hh, mm, ss;
  sscanf(__DATE__, "%3s %d %d", mstr, &d, &y);
  sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);
  ClockTime t;
  t.mon = (strstr(months, mstr) - months) / 3 + 1;
  t.day = d; t.year = y; t.h = hh; t.m = mm; t.s = ss;
  return t;
}
static void rtcBegin() {
  ClockTime t;
  bool stopped = true;
  bool ok = rtcRead(t, &stopped);
  if (!ok || stopped || t.year < 2025) {
    ClockTime c = compileTime();
    rtcWrite(c);
    rtcValid = false;
    Serial.printf("[RTC] power lost -> temporary %02d:%02d:%02d, please set time\n", c.h, c.m, c.s);
  } else {
    i2cWrite8(ADDR_RTC, 0x00, 0x00);
    rtcValid = true;
    Serial.printf("[RTC] OK %04d-%02d-%02d %02d:%02d:%02d\n", t.year, t.mon, t.day, t.h, t.m, t.s);
  }
}
// 手动设置时间 (只写 RTC, 走 I2C, 不碰 Flash, 立即生效)
static void rtcSetHMS(uint8_t h, uint8_t m, uint8_t s) {
  ClockTime t;
  if (!rtcRead(t) || t.year < 2025) { t = compileTime(); }
  t.h = h; t.m = m; t.s = s;
  rtcWrite(t);
  rtcValid = true;
  Serial.printf("[RTC] set to %02d:%02d:%02d\n", h, m, s);
}

// ---------------- GT911 ----------------
static uint8_t gtAddr = 0;
static bool gtPressed = false;
static int16_t gtX = 0, gtY = 0;
static uint32_t gtLastReport = 0;

static bool gtReadReg(uint16_t reg, uint8_t *buf, uint8_t n) {
  Wire.beginTransmission(gtAddr);
  Wire.write(reg >> 8); Wire.write(reg & 0xFF);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((int)gtAddr, (int)n) != n) return false;
  for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}
static void gtWriteReg(uint16_t reg, uint8_t v) {
  Wire.beginTransmission(gtAddr);
  Wire.write(reg >> 8); Wire.write(reg & 0xFF); Wire.write(v);
  Wire.endTransmission();
}
static bool touchBegin() {
  exioMode(EXIO_TP_RST, true);
  exioWrite(EXIO_TP_RST, false); delay(12);
  exioWrite(EXIO_TP_RST, true);  delay(80);
  if (i2cProbe(ADDR_GT911_A)) gtAddr = ADDR_GT911_A;
  else if (i2cProbe(ADDR_GT911_B)) gtAddr = ADDR_GT911_B;
  Serial.printf("[TOUCH] GT911 %s 0x%02X\n", gtAddr ? "OK" : "NOT FOUND", gtAddr);
  return gtAddr != 0;
}
static void touchPoll() {
  if (!gtAddr) return;
  uint8_t st;
  if (!gtReadReg(0x814E, &st, 1)) return;
  uint32_t now = millis();
  if (st & 0x80) {
    uint8_t n = st & 0x0F;
    if (n > 0 && n <= 5) {
      uint8_t p[4];
      if (gtReadReg(0x8150, p, 4)) {
        int16_t x = p[0] | (p[1] << 8);
        int16_t y = p[2] | (p[3] << 8);
#if TOUCH_SWAP_XY
        int16_t tmp = x; x = y; y = tmp;
#endif
#if TOUCH_INVERT_X
        x = LCD_W - 1 - x;
#endif
#if TOUCH_INVERT_Y
        y = LCD_H - 1 - y;
#endif
        gtX = constrain(x, 0, LCD_W - 1);
        gtY = constrain(y, 0, LCD_H - 1);
        gtPressed = true;
      }
    } else {
      gtPressed = false;
    }
    gtWriteReg(0x814E, 0);
    gtLastReport = now;
  } else if (gtPressed && now - gtLastReport > 250) {
    gtPressed = false;
  }
}

#if USE_IMU_GRAVITY
static uint8_t imuAddr = 0;
static bool imuBegin() {
  uint8_t id = 0;
  if (i2cRead(ADDR_IMU, 0x00, &id, 1) && id == 0x05) imuAddr = ADDR_IMU;
  else if (i2cRead(0x6A, 0x00, &id, 1) && id == 0x05) imuAddr = 0x6A;
  if (!imuAddr) { Serial.println("[IMU] QMI8658 not found"); return false; }
  i2cWrite8(imuAddr, 0x60, 0xB0); delay(20);
  i2cWrite8(imuAddr, 0x02, 0x40);
  i2cWrite8(imuAddr, 0x03, 0x16);
  i2cWrite8(imuAddr, 0x08, 0x01);
  return true;
}
static bool imuGravity(float &gx, float &gy) {
  if (!imuAddr) return false;
  uint8_t b[6];
  if (!i2cRead(imuAddr, 0x35, b, 6)) return false;
  float ax = (int16_t)(b[0] | (b[1] << 8)) / 8192.0f;
  float ay = (int16_t)(b[2] | (b[3] << 8)) / 8192.0f;
#if IMU_AXIS_SWAP
  float t = ax; ax = ay; ay = t;
#endif
  gx = IMU_X_SIGN * ax;
  gy = IMU_Y_SIGN * ay;
  return true;
}
#endif

#if ENABLE_SOUND
static I2SClass i2s;
static bool soundOk = false;
static volatile bool soundRinging = false;

static void es8311Init() {
  i2cWrite8(ADDR_ES8311, 0x00, 0x1F); delay(20);
  i2cWrite8(ADDR_ES8311, 0x00, 0x00);
  i2cWrite8(ADDR_ES8311, 0x00, 0x80);
  i2cWrite8(ADDR_ES8311, 0x01, 0x3F);
  i2cWrite8(ADDR_ES8311, 0x02, 0x00);
  i2cWrite8(ADDR_ES8311, 0x05, 0x00);
  i2cWrite8(ADDR_ES8311, 0x03, 0x10);
  i2cWrite8(ADDR_ES8311, 0x04, 0x10);
  i2cWrite8(ADDR_ES8311, 0x07, 0x00);
  i2cWrite8(ADDR_ES8311, 0x08, 0xFF);
  i2cWrite8(ADDR_ES8311, 0x06, 0x03);
  i2cWrite8(ADDR_ES8311, 0x09, 0x0C);
  i2cWrite8(ADDR_ES8311, 0x0A, 0x0C);
  i2cWrite8(ADDR_ES8311, 0x0D, 0x01);
  i2cWrite8(ADDR_ES8311, 0x0E, 0x02);
  i2cWrite8(ADDR_ES8311, 0x12, 0x00);
  i2cWrite8(ADDR_ES8311, 0x13, 0x10);
  i2cWrite8(ADDR_ES8311, 0x1C, 0x6A);
  i2cWrite8(ADDR_ES8311, 0x37, 0x08);
  i2cWrite8(ADDR_ES8311, 0x32, ALARM_VOLUME_REG);
  i2cWrite8(ADDR_ES8311, 0x31, 0x00);
}
static void soundTask(void *) {
  const int SR = 16000;
  static int16_t buf[2 * 256];
  float ph = 0;
  for (;;) {
    if (!soundRinging) {
      memset(buf, 0, sizeof(buf));
      i2s.write((uint8_t *)buf, sizeof(buf));
      vTaskDelay(pdMS_TO_TICKS(30));
      continue;
    }
    uint32_t t = millis() % 1200;
    bool on = (t < 140) || (t > 220 && t < 360);
    float f = (t < 200) ? 1760.0f : 2093.0f;
    for (int i = 0; i < 256; i++) {
      int16_t v = 0;
      if (on) {
        v = (int16_t)(sinf(ph) * 9000);
        ph += 2.0f * PI * f / SR;
        if (ph > 2 * PI) ph -= 2 * PI;
      }
      buf[2 * i] = v; buf[2 * i + 1] = v;
    }
    i2s.write((uint8_t *)buf, sizeof(buf));
  }
}
static void soundBegin() {
  i2s.setPins(PIN_I2S_BCLK, PIN_I2S_LRCK, PIN_I2S_DOUT, PIN_I2S_DIN, PIN_I2S_MCLK);
  if (!i2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) {
    Serial.println("[SOUND] I2S begin failed");
    return;
  }
  if (!i2cProbe(ADDR_ES8311)) { Serial.println("[SOUND] ES8311 not found"); return; }
  es8311Init();
  exioMode(EXIO_SPK_EN, true);
  exioWrite(EXIO_SPK_EN, false);
  soundOk = true;
  xTaskCreatePinnedToCore(soundTask, "snd", 4096, nullptr, 2, nullptr, 0);
  Serial.println("[SOUND] ES8311 OK");
}
static void soundRing(bool on) {
  if (!soundOk) return;
  exioWrite(EXIO_SPK_EN, on);
  soundRinging = on;
}
#else
static void soundBegin() {}
static void soundRing(bool) {}
#endif
