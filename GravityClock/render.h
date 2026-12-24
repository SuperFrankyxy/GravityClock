// =====================================================================
//  软件渲染: 背景 / 抗锯齿数字贴图(旋转+缩放) / 抗锯齿指针
//  所有绘制写入 PSRAM 后台缓冲 back[], 再按脏矩形整块拷贝到屏幕 -> 无闪烁
// =====================================================================
#pragma once
#include <Arduino.h>
#include <math.h>
#include "board_config.h"
#include "digits_assets.h"

struct Rect { int16_t x0, y0, x1, y1; };   // [x0,x1) x [y0,y1)

static inline bool rectEmpty(const Rect &r) { return r.x0 >= r.x1 || r.y0 >= r.y1; }
static inline bool rectHit(const Rect &a, const Rect &b) {
  return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1;
}
static inline Rect rectAnd(const Rect &a, const Rect &b) {
  Rect r = { max(a.x0, b.x0), max(a.y0, b.y0), min(a.x1, b.x1), min(a.y1, b.y1) };
  return r;
}
static inline Rect rectOr(const Rect &a, const Rect &b) {
  Rect r = { min(a.x0, b.x0), min(a.y0, b.y0), max(a.x1, b.x1), max(a.y1, b.y1) };
  return r;
}
static inline Rect rectClipScreen(Rect r) {
  Rect s = { 0, 0, LCD_W, LCD_H };
  return rectAnd(r, s);
}

static uint16_t *back = nullptr;
static uint16_t *bgbuf = nullptr;

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}
static inline uint16_t blend565(uint8_t alpha, uint16_t fgc, uint16_t bgc) {
  uint32_t rxb = bgc & 0xF81F;
  rxb += ((fgc & 0xF81F) - rxb) * (alpha >> 2) >> 6;
  uint32_t xgx = bgc & 0x07E0;
  xgx += ((fgc & 0x07E0) - xgx) * alpha >> 8;
  return (rxb & 0xF81F) | (xgx & 0x07E0);
}

#define DIAL_CX   240.0f
#define DIAL_CY   240.0f
#define DIAL_R    238.0f
static void buildBackground() {
  static const uint8_t bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
  for (int y = 0; y < LCD_H; y++) {
    for (int x = 0; x < LCD_W; x++) {
      float dx = x + 0.5f - DIAL_CX, dy = y + 0.5f - DIAL_CY;
      float r = sqrtf(dx * dx + dy * dy);
      float rim = constrain((DIAL_R - r) / 7.0f, 0.0f, 1.0f);
      float inside = constrain(DIAL_R - r + 0.5f, 0.0f, 1.0f);
      float k = (0.35f + 0.65f * rim) * inside;
      float d = (bayer[y & 3][x & 3] + 0.5f) / 16.0f;
      int R = (int)(1.0f * k / 8.0f + d) * 8;
      int G = (int)(14.0f * k / 4.0f + d) * 4;
      int B = (int)(36.0f * k / 8.0f + d) * 8;
      bgbuf[y * LCD_W + x] = rgb565(min(R, 255), min(G, 255), min(B, 255));
    }
  }
}
static void restoreBg(const Rect &r) {
  for (int y = r.y0; y < r.y1; y++)
    memcpy(back + y * LCD_W + r.x0, bgbuf + y * LCD_W + r.x0, (r.x1 - r.x0) * 2);
}

static void blitAlpha(const uint8_t *alpha, int w, int h, int ox, int oy, uint16_t color, const Rect &clip) {
  Rect r = rectAnd(Rect{ (int16_t)ox, (int16_t)oy, (int16_t)(ox + w), (int16_t)(oy + h) }, clip);
  if (rectEmpty(r)) return;
  for (int y = r.y0; y < r.y1; y++) {
    const uint8_t *src = alpha + (y - oy) * w + (r.x0 - ox);
    uint16_t *dst = back + y * LCD_W + r.x0;
    for (int x = r.x0; x < r.x1; x++, src++, dst++) {
      uint8_t a = *src;
      if (a == 0) continue;
      *dst = (a >= 250) ? color : blend565(a, color, *dst);
    }
  }
}

static Rect alphaRotBounds(int w, int h, float cx, float cy, float px, float py, float ang, float scale) {
  float c = cosf(ang) * scale, s = sinf(ang) * scale;
  float xs[4] = { -cx, w - cx, w - cx, -cx }, ys[4] = { -cy, -cy, h - cy, h - cy };
  float minx = 1e9, miny = 1e9, maxx = -1e9, maxy = -1e9;
  for (int i = 0; i < 4; i++) {
    float X = px + c * xs[i] - s * ys[i];
    float Y = py + s * xs[i] + c * ys[i];
    minx = min(minx, X); maxx = max(maxx, X); miny = min(miny, Y); maxy = max(maxy, Y);
  }
  Rect r = { (int16_t)floorf(minx - 1), (int16_t)floorf(miny - 1), (int16_t)ceilf(maxx + 1), (int16_t)ceilf(maxy + 1) };
  return r;
}

static void drawAlphaRot(const uint8_t *alpha, int w, int h, float cx, float cy,
                         float px, float py, float ang, float scale, uint16_t color, const Rect &clip) {
  Rect r = rectAnd(rectClipScreen(alphaRotBounds(w, h, cx, cy, px, py, ang, scale)), clip);
  if (rectEmpty(r)) return;
  float c = cosf(ang) / scale, s = sinf(ang) / scale;
  int32_t du = (int32_t)(c * 65536.0f), dv = (int32_t)(-s * 65536.0f);
  for (int y = r.y0; y < r.y1; y++) {
    float dx = r.x0 + 0.5f - px, dy = y + 0.5f - py;
    int32_t u = (int32_t)((c * dx + s * dy + cx - 0.5f) * 65536.0f);
    int32_t v = (int32_t)((-s * dx + c * dy + cy - 0.5f) * 65536.0f);
    uint16_t *dst = back + y * LCD_W + r.x0;
    for (int x = r.x0; x < r.x1; x++, dst++, u += du, v += dv) {
      int iu = u >> 16, iv = v >> 16;
      if (iu < -1 || iv < -1 || iu >= w || iv >= h) continue;
      uint32_t fu = (u >> 8) & 0xFF, fv = (v >> 8) & 0xFF;
      bool l = iu >= 0, rr = iu + 1 < w, t = iv >= 0, b = iv + 1 < h;
      const uint8_t *p = alpha + iv * w + iu;
      uint32_t a00 = (l && t) ? p[0] : 0;
      uint32_t a10 = (rr && t) ? p[1] : 0;
      uint32_t a01 = (l && b) ? p[w] : 0;
      uint32_t a11 = (rr && b) ? p[w + 1] : 0;
      uint32_t top = a00 * (256 - fu) + a10 * fu;
      uint32_t bot = a01 * (256 - fu) + a11 * fu;
      uint32_t a = (top * (256 - fv) + bot * fv) >> 16;
      if (a == 0) continue;
      *dst = (a >= 250) ? color : blend565((uint8_t)a, color, *dst);
    }
  }
}

static Rect capsuleBounds(float x0, float y0, float x1, float y1, float rad) {
  Rect r = { (int16_t)floorf(min(x0, x1) - rad - 2), (int16_t)floorf(min(y0, y1) - rad - 2),
             (int16_t)ceilf(max(x0, x1) + rad + 2), (int16_t)ceilf(max(y0, y1) + rad + 2) };
  return r;
}
static void drawCapsule(float x0, float y0, float x1, float y1, float rad, uint16_t color, const Rect &clip) {
  Rect r = rectAnd(rectClipScreen(capsuleBounds(x0, y0, x1, y1, rad)), clip);
  if (rectEmpty(r)) return;
  float dx = x1 - x0, dy = y1 - y0;
  float L2 = dx * dx + dy * dy;
  float inv = L2 > 1e-6f ? 1.0f / L2 : 0;
  float rin = max(0.0f, rad - 0.5f), rout = rad + 0.5f;
  float rin2 = rin * rin, rout2 = rout * rout;
  for (int y = r.y0; y < r.y1; y++) {
    float fy = y + 0.5f - y0;
    uint16_t *dst = back + y * LCD_W + r.x0;
    for (int x = r.x0; x < r.x1; x++, dst++) {
      float fx = x + 0.5f - x0;
      float t = (fx * dx + fy * dy) * inv;
      t = t < 0 ? 0 : (t > 1 ? 1 : t);
      float ex = fx - t * dx, ey = fy - t * dy;
      float d2 = ex * ex + ey * ey;
      if (d2 >= rout2) continue;
      if (d2 <= rin2) { *dst = color; continue; }
      float a = rout - sqrtf(d2);
      *dst = blend565((uint8_t)(a * 255), color, *dst);
    }
  }
}
static void drawHub(float cx, float cy, float rin, float rout, uint16_t ringColor, uint16_t fillColor, const Rect &clip) {
  Rect r = rectAnd(Rect{ (int16_t)(cx - rout - 2), (int16_t)(cy - rout - 2), (int16_t)(cx + rout + 3), (int16_t)(cy + rout + 3) }, clip);
  if (rectEmpty(r)) return;
  for (int y = r.y0; y < r.y1; y++) {
    uint16_t *dst = back + y * LCD_W + r.x0;
    for (int x = r.x0; x < r.x1; x++, dst++) {
      float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      float d = sqrtf(dx * dx + dy * dy);
      float fa = constrain(rin + 0.5f - d, 0.0f, 1.0f);
      if (fa > 0) *dst = blend565((uint8_t)(fa * 255), fillColor, *dst);
      float ra = constrain(rout + 0.5f - d, 0.0f, 1.0f) * constrain(d - rin + 0.5f, 0.0f, 1.0f);
      if (ra > 0) *dst = blend565((uint8_t)(ra * 255), ringColor, *dst);
    }
  }
}
