// =====================================================================
//  重力数字时钟  —  Waveshare ESP32-S3-Touch-LCD-4B (480x480 ST7701 + GT911)
//
//  * 按 BOOT 键: 全部数字掉落 (Box2D 物理), 指针扫动/夹住数字, 夹紧后弹出
//  * 再按 BOOT 键: 数字飞回原位
//  * 长按屏幕 0.8 秒: 设置界面
//      [TIME] 页: 手动设置时间 (保存后秒归零, 立即生效)
//      [ALARM] 页: 闹钟时分 / 开关
//      顶部 LIGHT - / + : 背光亮度
//  * 掉电丢失时间后, 开机自动进入 [TIME] 设置页
//
//  Arduino IDE: ESP32S3 Dev Module (esp32 >= 3.2.0), Flash 16MB, PSRAM OPI PSRAM,
//               Partition 16M Flash (3MB APP/9.9MB FATFS), USB CDC On Boot Enabled
//  依赖库: GFX Library for Arduino (1.6.0 / 1.7.0)
//
//  版本: v2.3
//   - 去掉 WiFi (v2.2 中 WiFi 在屏幕之前启动, 占用内存导致屏幕帧缓冲分配失败 -> 黑屏重启)
//   - 新增手动设置时间 (直接写板载 RTC, 不写 Flash)
//   - 闹钟/亮度保存: 写入保留内存 -> 自动重启 -> 屏幕启动前写入 Flash (避免运行中写 Flash 崩溃)
// =====================================================================
#include <Arduino_GFX_Library.h>
#include <Preferences.h>
#include "esp_system.h"
#if __has_include("esp32s3/rom/cache.h")
#include "esp32s3/rom/cache.h"
#endif
#include "board_config.h"
#include "hw.h"
#include "render.h"
#include "physics.h"

// ---------------- 显示驱动 (与微雪官方示例一致) ----------------
Arduino_XCA9554SWSPI *expander = new Arduino_XCA9554SWSPI(
  EXIO_LCD_RST, EXIO_LCD_CS, EXIO_LCD_SCK, EXIO_LCD_MOSI, &Wire, ADDR_TCA9554);
Arduino_ESP32RGBPanel *rgbpanel = new Arduino_ESP32RGBPanel(
  17 /* DE */, 3 /* VSYNC */, 46 /* HSYNC */, 9 /* PCLK */,
  10, 11, 12, 13, 14,
  21, 8, 18, 45, 38, 39,
  40, 41, 42, 2, 1,
  1, 10, 8, 50,
  1, 10, 8, 20,
  0 /* pclk_active_neg */, RGB_PCLK_HZ, false /* useBigEndian */,
  0 /* de_idle_high */, 0 /* pclk_idle_high */, RGB_BOUNCE_PX);
Arduino_RGB_Display *gfx = new Arduino_RGB_Display(
  LCD_W, LCD_H, rgbpanel, 0, true, expander, GFX_NOT_DEFINED,
  st7701_type1_init_operations, sizeof(st7701_type1_init_operations));
Arduino_Canvas *canvas = nullptr;
uint16_t *frontFb = nullptr;

// ---------------- 颜色 ----------------
static const uint16_t COL_HOUR = rgb565(100, 240, 245);
static const uint16_t COL_MIN  = rgb565(253, 250, 150);
static const uint16_t COL_SEC  = rgb565(245, 72, 32);
static const uint16_t COL_BASE = rgb565(1, 14, 36);
static const uint16_t COL_WHITE = 0xFFFF;
static const uint16_t COL_GREY  = rgb565(70, 74, 96);

#define HOUR_R0 11
#define HOUR_R1 149
#define HOUR_W  3.0f
#define MIN_R0  11
#define MIN_R1  170
#define MIN_W   4.6f
#define SEC_TAIL 34
#define SEC_TIP  211
#define SEC_W    1.8f

// ---------------- 状态 ----------------
enum Mode { M_CLOCK, M_FALL, M_RETURN };
static volatile Mode mode = M_CLOCK;
static bool uiOpen = false;
static bool forceFull = true;

static ClockTime nowT = { 0, 0, 0, 1, 1, 2026 };
static uint32_t secBaseMs = 0;
static float handSecA = 0, handMinA = 0, handHourA = 0;

static uint8_t alarmH = 7, alarmM = 0;
static bool alarmOn = false;
static bool ringing = false;
static uint32_t ringStart = 0;
static int lastAlarmKey = -1;

// ---------------- 设置保存 (不在屏幕运行时写 Flash) ----------------
struct PendingSave { uint32_t magic; uint8_t ah, am, on, bl; uint32_t check; };
#define PENDING_MAGIC 0x47435633UL
RTC_NOINIT_ATTR PendingSave pendingSave;
static uint32_t pendingCheck(const PendingSave &p) {
  return p.magic ^ (p.ah * 16777619UL) ^ (p.am * 2166136261UL) ^ (p.on * 31UL) ^ (p.bl * 977UL);
}

// ---------------- 背光 ----------------
static uint8_t blLevel = BL_DEFAULT;
static void backlightSet(int pct) {
  pct = constrain(pct, BL_MIN, 100);
  const uint32_t top = (1UL << BL_PWM_BITS) - 1;
#if BL_ACTIVE_LOW
  uint32_t duty = (uint32_t)((100 - pct) * 0.47f * top / (100 - BL_MIN) + 0.5f);
#else
  uint32_t duty = (uint32_t)(pct * top / 100);
#endif
  ledcWrite(PIN_LCD_BL, duty);
}

static uint32_t returnT0 = 0;

// ---------------- 物理线程同步 ----------------
#if PHYSICS_ON_CORE0
static SemaphoreHandle_t physMux = nullptr;
static inline void physLock() { xSemaphoreTake(physMux, portMAX_DELAY); }
static inline void physUnlock() { xSemaphoreGive(physMux); }
#else
static inline void physLock() {}
static inline void physUnlock() {}
#endif
static volatile float physHourA = 0, physMinA = 0, physSecA = 0;
static float snapX[GLYPH_COUNT], snapY[GLYPH_COUNT], snapA[GLYPH_COUNT];

static float dHourA = -100, dMinA = -100, dSecA = -100;
#define MAX_HAND_RECTS 24
static Rect handRects[3][MAX_HAND_RECTS];
static int nHandRects[3] = { 0, 0, 0 };

static const Rect BANNER = { 90, 292, 390, 342 };
static bool bannerShown = false;

// =====================================================================
//  屏幕输出
// =====================================================================
static void presentRect(const Rect &r) {
  if (rectEmpty(r)) return;
  int w = r.x1 - r.x0;
  for (int y = r.y0; y < r.y1; y++)
    memcpy(frontFb + y * LCD_W + r.x0, back + y * LCD_W + r.x0, w * 2);
  uint32_t start = (uint32_t)(uintptr_t)(frontFb + r.y0 * LCD_W + r.x0);
  uint32_t len = ((r.y1 - 1 - r.y0) * LCD_W + w) * 2;
  Cache_WriteBack_Addr(start, len);
}

// =====================================================================
//  指针
// =====================================================================
static inline void polar(float ang, float r, float &x, float &y) {
  x = DIAL_CX + sinf(ang) * r;
  y = DIAL_CY - cosf(ang) * r;
}
static void addCapsuleRects(Rect *out, int &n, float x0, float y0, float x1, float y1, float rad) {
  float len = hypotf(x1 - x0, y1 - y0);
  int k = max(1, (int)ceilf(len / 22.0f));
  for (int i = 0; i < k && n < MAX_HAND_RECTS; i++) {
    float a = (float)i / k, b = (float)(i + 1) / k;
    out[n++] = rectClipScreen(capsuleBounds(x0 + (x1 - x0) * a, y0 + (y1 - y0) * a,
                                            x0 + (x1 - x0) * b, y0 + (y1 - y0) * b, rad));
  }
}
static int buildOneHandRects(int which, float ang, Rect *out) {
  int n = 0;
  float x0, y0, x1, y1;
  if (which == 0) { polar(ang, HOUR_R0, x0, y0); polar(ang, HOUR_R1, x1, y1); addCapsuleRects(out, n, x0, y0, x1, y1, HOUR_W); }
  else if (which == 1) { polar(ang, MIN_R0, x0, y0); polar(ang, MIN_R1, x1, y1); addCapsuleRects(out, n, x0, y0, x1, y1, MIN_W); }
  else {
    polar(ang, -SEC_TAIL, x0, y0); polar(ang, SEC_TIP, x1, y1);
    addCapsuleRects(out, n, x0, y0, x1, y1, 2.8f);
    if (n < MAX_HAND_RECTS) out[n++] = Rect{ 224, 224, 257, 257 };
  }
  return n;
}
static void drawHands(const Rect &clip) {
  float x0, y0, x1, y1;
  polar(dHourA, HOUR_R0, x0, y0); polar(dHourA, HOUR_R1, x1, y1);
  drawCapsule(x0, y0, x1, y1, HOUR_W, COL_HOUR, clip);
  polar(dMinA, MIN_R0, x0, y0); polar(dMinA, MIN_R1, x1, y1);
  drawCapsule(x0, y0, x1, y1, MIN_W, COL_MIN, clip);
  polar(dSecA, -SEC_TAIL, x0, y0); polar(dSecA, SEC_TIP, x1, y1);
  drawCapsule(x0, y0, x1, y1, SEC_W, COL_SEC, clip);
  polar(dSecA, -14, x0, y0); polar(dSecA, -SEC_TAIL, x1, y1);
  drawCapsule(x0, y0, x1, y1, 2.6f, COL_SEC, clip);
  drawHub(DIAL_CX, DIAL_CY, 7.6f, 11.0f, COL_SEC, COL_BASE, clip);
}

// =====================================================================
//  数字
// =====================================================================
static inline bool bodyUpright(const Body &b) {
  return b.dx == b.homeX && b.dy == b.homeY && b.da == 0.0f;
}
static Rect bodyRect(int i) {
  const Glyph &g = GLYPHS[i];
  const Body &b = bodies[i];
  if (bodyUpright(b)) return Rect{ g.ox, g.oy, (int16_t)(g.ox + g.w), (int16_t)(g.oy + g.h) };
  return rectClipScreen(alphaRotBounds(g.w, g.h, g.cx, g.cy, b.dx, b.dy, b.da, 1.0f));
}
static void drawBody(int i, const Rect &clip) {
  const Glyph &g = GLYPHS[i];
  const Body &b = bodies[i];
  if (!rectHit(b.drawn, clip)) return;
  if (bodyUpright(b)) blitAlpha(g.alpha, g.w, g.h, g.ox, g.oy, g.color, clip);
  else drawAlphaRot(g.alpha, g.w, g.h, g.cx, g.cy, b.dx, b.dy, b.da, 1.0f, g.color, clip);
}

static void drawBanner(const Rect &clip) {
  if (!bannerShown || !rectHit(BANNER, clip)) return;
  canvas->fillRoundRect(BANNER.x0, BANNER.y0, BANNER.x1 - BANNER.x0, BANNER.y1 - BANNER.y0, 14, COL_SEC);
  char s[16];
  snprintf(s, sizeof(s), "ALARM %02d:%02d", alarmH, alarmM);
  canvas->setTextSize(3);
  canvas->setTextColor(COL_WHITE);
  canvas->setCursor(240 - (int)strlen(s) * 9, 306);
  canvas->print(s);
}

// =====================================================================
//  脏矩形合成
// =====================================================================
#define MAX_DIRTY 200
static Rect dirty[MAX_DIRTY];
static int nDirty = 0;
static inline void addDirty(const Rect &r) {
  Rect c = rectClipScreen(r);
  if (!rectEmpty(c) && nDirty < MAX_DIRTY) dirty[nDirty++] = c;
}
static inline int rectArea(const Rect &r) { return rectEmpty(r) ? 0 : (r.x1 - r.x0) * (r.y1 - r.y0); }
static void mergeDirty() {
  bool merged = true;
  while (merged) {
    merged = false;
    for (int i = 0; i < nDirty && !merged; i++) {
      for (int j = i + 1; j < nDirty; j++) {
        Rect u = rectOr(dirty[i], dirty[j]);
        int sum = rectArea(dirty[i]) + rectArea(dirty[j]) - rectArea(rectAnd(dirty[i], dirty[j]));
        if (rectArea(u) <= sum * 5 / 4 + 64) {
          dirty[i] = u;
          dirty[j] = dirty[--nDirty];
          merged = true;
          break;
        }
      }
    }
  }
  long total = 0;
  for (int i = 0; i < nDirty; i++) total += rectArea(dirty[i]);
  if (total > (long)LCD_W * LCD_H * 6 / 10) { dirty[0] = Rect{ 0, 0, LCD_W, LCD_H }; nDirty = 1; }
}

static void composeRect(const Rect &r) {
  restoreBg(r);
  for (int i = 0; i < GLYPH_COUNT; i++) drawBody(i, r);
  drawHands(r);
  drawBanner(r);
}

static void renderFrame() {
  nDirty = 0;
  bool full = forceFull;
  forceFull = false;

  float *drawnA[3] = { &dHourA, &dMinA, &dSecA };
  float curA[3] = { handHourA, handMinA, handSecA };
  const float eps[3] = { 0.0012f, 0.0008f, 0.0004f };
  for (int k = 0; k < 3; k++) {
    if (full || fabsf(curA[k] - *drawnA[k]) > eps[k]) {
      for (int i = 0; i < nHandRects[k]; i++) addDirty(handRects[k][i]);
      *drawnA[k] = curA[k];
      nHandRects[k] = buildOneHandRects(k, curA[k], handRects[k]);
      for (int i = 0; i < nHandRects[k]; i++) addDirty(handRects[k][i]);
    }
  }

  physLock();
  Mode m = mode;
  for (int i = 0; i < GLYPH_COUNT; i++) { snapX[i] = bodies[i].x; snapY[i] = bodies[i].y; snapA[i] = bodies[i].a; }
  physUnlock();
  for (int i = 0; i < GLYPH_COUNT; i++) {
    Body &b = bodies[i];
    bool atHome = (m == M_CLOCK);
    float tx = atHome ? b.homeX : snapX[i], ty = atHome ? b.homeY : snapY[i], ta = atHome ? 0.0f : snapA[i];
    if (full || fabsf(tx - b.dx) > 0.25f || fabsf(ty - b.dy) > 0.25f || fabsf(ta - b.da) > 0.01f) {
      addDirty(b.drawn);
      b.dx = tx; b.dy = ty; b.da = ta;
      b.drawn = bodyRect(i);
      addDirty(b.drawn);
    }
  }
  bool wantBanner = ringing && ((millis() / 450) % 2 == 0);
  if (wantBanner != bannerShown) { bannerShown = wantBanner; addDirty(BANNER); }

  if (full) { nDirty = 1; dirty[0] = Rect{ 0, 0, LCD_W, LCD_H }; }
  else mergeDirty();

  for (int i = 0; i < nDirty; i++) composeRect(dirty[i]);
  for (int i = 0; i < nDirty; i++) presentRect(dirty[i]);
}

// =====================================================================
//  时间
// =====================================================================
static void updateTime() {
  static uint32_t lastRead = 0;
  uint32_t now = millis();
  if (now - lastRead >= 25) {
    lastRead = now;
    ClockTime t;
    if (rtcRead(t)) {
      if (t.s != nowT.s) secBaseMs = now;
      nowT = t;
    }
  }
  float frac = min(0.999f, (now - secBaseMs) / 1000.0f);
  float sec = nowT.s + frac;
  handSecA = sec * (2 * PI / 60.0f);
  handMinA = (nowT.m + sec / 60.0f) * (2 * PI / 60.0f);
  handHourA = ((nowT.h % 12) + nowT.m / 60.0f + sec / 3600.0f) * (2 * PI / 12.0f);
}

// =====================================================================
//  模式切换
// =====================================================================
static void startFall() {
  physLock();
  physStartFall(physHourA, physMinA, physSecA, esp_random());
  for (int i = 0; i < GLYPH_COUNT; i++) physGetDigit(i, bodies[i].x, bodies[i].y, bodies[i].a);
  mode = M_FALL;
  physUnlock();
}
static void startReturn() {
  physLock();
  for (int i = 0; i < GLYPH_COUNT; i++) {
    Body &b = bodies[i];
    b.sx = b.x; b.sy = b.y;
    float a = fmodf(b.a, 2 * PI);
    if (a > PI) a -= 2 * PI; else if (a < -PI) a += 2 * PI;
    b.sa = a;
  }
  returnT0 = millis();
  mode = M_RETURN;
  physUnlock();
}
static void updateReturn() {
  physLock();
  float t0 = (millis() - returnT0) / 1000.0f;
  bool done = true;
  for (int i = 0; i < GLYPH_COUNT; i++) {
    Body &b = bodies[i];
    float t = (t0 - i * 0.018f) / 0.9f;
    t = constrain(t, 0.0f, 1.0f);
    if (t < 1) done = false;
    float e = 1 - (1 - t) * (1 - t) * (1 - t);
    b.x = b.sx + (b.homeX - b.sx) * e;
    b.y = b.sy + (b.homeY - b.sy) * e;
    b.a = b.sa * (1 - e);
  }
  if (done) {
    for (int i = 0; i < GLYPH_COUNT; i++) { bodies[i].x = bodies[i].homeX; bodies[i].y = bodies[i].homeY; bodies[i].a = 0; }
    mode = M_CLOCK;
    forceFull = true;
  }
  physUnlock();
}

static void physicsUpdate(float dt) {
  static float acc = 0;
  if (mode != M_FALL) { acc = 0; return; }
  const float H = 1.0f / PHYS_HZ;
  acc += min(dt, 0.1f);
  int steps = 0;
  while (acc >= H && steps < 3) { physStep(physHourA, physMinA, physSecA); acc -= H; steps++; }
  if (steps == 3) acc = 0;
  if (steps)
    for (int i = 0; i < GLYPH_COUNT; i++) physGetDigit(i, bodies[i].x, bodies[i].y, bodies[i].a);
}
#if PHYSICS_ON_CORE0
static void physicsTask(void *) {
  uint32_t last = millis();
  for (;;) {
    uint32_t now = millis();
    float dt = (now - last) / 1000.0f;
    last = now;
    physLock();
    physicsUpdate(dt);
    physUnlock();
    vTaskDelay(pdMS_TO_TICKS(4));
  }
}
#endif

static void stopRinging() {
  if (!ringing) return;
  ringing = false;
  soundRing(false);
}
static void checkAlarm() {
  int key = nowT.h * 60 + nowT.m;
  // 掉电后时间还没设置 (rtcValid=false) 时不响铃
  if (alarmOn && rtcValid && !ringing && nowT.h == alarmH && nowT.m == alarmM && lastAlarmKey != key) {
    lastAlarmKey = key;
    ringing = true;
    ringStart = millis();
    soundRing(true);
    if (mode != M_FALL) startFall();
    Serial.println("[ALARM] ring!");
  }
  if (ringing && millis() - ringStart > 60000) stopRinging();
}

// =====================================================================
//  设置界面 (长按屏幕打开)
// =====================================================================
static const Btn B_TAB_T = { 82, 28, 236, 62 }, B_TAB_A = { 244, 28, 398, 62 };
static const Btn B_BLDN = { 80, 68, 150, 100 }, B_BLUP = { 330, 68, 400, 100 };
static const Btn B_HUP = { 95, 108, 225, 172 }, B_HDN = { 95, 278, 225, 346 };
static const Btn B_MUP = { 255, 108, 385, 172 }, B_MDN = { 255, 278, 385, 346 };
static const Btn B_TOG = { 140, 354, 340, 400 };
static const Btn B_CANCEL = { 80, 412, 230, 462 }, B_SAVE = { 250, 412, 400, 462 };

enum { PAGE_TIME = 0, PAGE_ALARM = 1 };
static uint8_t uiPage = PAGE_TIME;
static uint8_t uiTH, uiTM;          // 时间页
static bool uiTimeEdited = false;
static uint8_t uiAH, uiAM, uiBl;    // 闹钟页 / 亮度
static bool uiOn;
static uint32_t uiLastAct = 0;
static bool uiWasPressed = true;
static uint32_t uiRepeatT = 0;

static inline bool inBtn(const Btn &b, int x, int y) { return x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1; }

static void uiText(const char *s, int cx, int y, int size, uint16_t col) {
  canvas->setTextSize(size);
  canvas->setTextColor(col);
  canvas->setCursor(cx - (int)strlen(s) * 3 * size, y);
  canvas->print(s);
}
static void uiNumber(uint8_t v, int cx, int cy, uint16_t col) {
  const float sc = 1.3f;
  const FontGlyph &a = UIFONT[v / 10], &b = UIFONT[v % 10];
  float gap = 6;
  float wa = a.w * sc, wb = b.w * sc;
  float left = cx - (wa + wb + gap) / 2;
  Rect all = { 0, 0, LCD_W, LCD_H };
  drawAlphaRot(a.a, a.w, a.h, a.w / 2.0f, a.h / 2.0f, left + wa / 2, cy, 0, sc, col, all);
  drawAlphaRot(b.a, b.w, b.h, b.w / 2.0f, b.h / 2.0f, left + wa + gap + wb / 2, cy, 0, sc, col, all);
}
static void uiArrow(const Btn &b, bool up, uint16_t col) {
  int cx = (b.x0 + b.x1) / 2, cy = (b.y0 + b.y1) / 2;
  if (up) canvas->fillTriangle(cx, cy - 18, cx - 30, cy + 16, cx + 30, cy + 16, col);
  else canvas->fillTriangle(cx, cy + 18, cx - 30, cy - 16, cx + 30, cy - 16, col);
}
static void uiButton(const Btn &b, uint16_t fill, const char *label) {
  canvas->fillRoundRect(b.x0, b.y0, b.x1 - b.x0, b.y1 - b.y0, 12, fill);
  uiText(label, (b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2 - 8, 2, COL_WHITE);
}
static void uiRender() {
  memcpy(back, bgbuf, LCD_W * LCD_H * 2);
  canvas->fillRoundRect(60, 22, 360, 450, 26, rgb565(8, 24, 56));
  canvas->drawRoundRect(60, 22, 360, 450, 26, rgb565(77, 248, 252));
  // 页签
  uint16_t on = rgb565(40, 110, 190);
  uiButton(B_TAB_T, uiPage == PAGE_TIME ? on : COL_GREY, "TIME");
  uiButton(B_TAB_A, uiPage == PAGE_ALARM ? on : COL_GREY, "ALARM");
  // 亮度
  uiButton(B_BLDN, COL_GREY, "-");
  uiButton(B_BLUP, COL_GREY, "+");
  char bl[16];
  snprintf(bl, sizeof(bl), "LIGHT %d%%", uiBl);
  uiText(bl, 240, 77, 2, COL_WHITE);
  // 时 : 分
  uiArrow(B_HUP, true, COL_MIN);  uiArrow(B_HDN, false, COL_MIN);
  uiArrow(B_MUP, true, COL_HOUR); uiArrow(B_MDN, false, COL_HOUR);
  uint8_t h = uiPage == PAGE_TIME ? uiTH : uiAH;
  uint8_t m = uiPage == PAGE_TIME ? uiTM : uiAM;
  uiNumber(h, 160, 225, COL_MIN);
  uiNumber(m, 320, 225, COL_HOUR);
  canvas->fillCircle(240, 207, 6, COL_WHITE);
  canvas->fillCircle(240, 243, 6, COL_WHITE);
  if (uiPage == PAGE_ALARM) {
    uiButton(B_TOG, uiOn ? rgb565(30, 170, 90) : COL_GREY, uiOn ? "ALARM ON" : "ALARM OFF");
  } else {
    // 时间页: 提示状态
    if (!rtcValid && !uiTimeEdited) uiText("PLEASE SET TIME", 240, 370, 2, rgb565(255, 120, 90));
    else if (uiTimeEdited)          uiText("SAVE -> SEC = 00", 240, 370, 2, rgb565(160, 200, 255));
    else                            uiText("CURRENT TIME", 240, 370, 2, rgb565(160, 200, 255));
  }
  uiButton(B_CANCEL, COL_GREY, "CANCEL");
  uiButton(B_SAVE, rgb565(245, 72, 32), "SAVE");
  presentRect(Rect{ 0, 0, LCD_W, LCD_H });
}
static void uiOpenNow(uint8_t page) {
  uiOpen = true;
  uiPage = page;
  uiTH = nowT.h; uiTM = nowT.m; uiTimeEdited = false;
  uiAH = alarmH; uiAM = alarmM; uiOn = alarmOn;
  uiBl = blLevel;
  uiWasPressed = true;
  uiLastAct = millis();
  uiRender();
}
static void uiClose(bool save) {
  if (save) {
    // 1) 时间: 直接写 RTC (I2C), 立即生效, 不需要重启
    if (uiTimeEdited) {
      rtcSetHMS(uiTH, uiTM, 0);
      secBaseMs = millis();
      updateTime();
    }
    // 2) 闹钟 / 亮度: 需要写 Flash -> 保留内存 + 重启
    bool changed = (uiAH != alarmH) || (uiAM != alarmM) || (uiOn != alarmOn) || (uiBl != blLevel);
    alarmH = uiAH; alarmM = uiAM; alarmOn = uiOn;
    blLevel = uiBl;
    lastAlarmKey = -1;
    if (changed) {
      pendingSave.magic = PENDING_MAGIC;
      pendingSave.ah = alarmH; pendingSave.am = alarmM;
      pendingSave.on = alarmOn; pendingSave.bl = blLevel;
      pendingSave.check = pendingCheck(pendingSave);
      memcpy(back, bgbuf, LCD_W * LCD_H * 2);
      uiText("SAVING...", 240, 228, 3, COL_WHITE);
      presentRect(Rect{ 0, 0, LCD_W, LCD_H });
      Serial.printf("[SAVE] alarm %02d:%02d %s, BL %d%% -> restart to write flash\n", alarmH, alarmM, alarmOn ? "ON" : "OFF", blLevel);
      Serial.flush();
      delay(300);
      esp_restart();
    }
  } else {
    backlightSet(blLevel);
  }
  uiOpen = false;
  forceFull = true;
}
static bool uiArrowAction(int x, int y) {
  if (inBtn(B_BLUP, x, y)) { uiBl = min(100, uiBl + 5); backlightSet(uiBl); return true; }
  if (inBtn(B_BLDN, x, y)) { uiBl = max(BL_MIN, uiBl - 5); backlightSet(uiBl); return true; }
  uint8_t &h = (uiPage == PAGE_TIME) ? uiTH : uiAH;
  uint8_t &m = (uiPage == PAGE_TIME) ? uiTM : uiAM;
  bool hit = true;
  if (inBtn(B_HUP, x, y)) h = (h + 1) % 24;
  else if (inBtn(B_HDN, x, y)) h = (h + 23) % 24;
  else if (inBtn(B_MUP, x, y)) m = (m + 1) % 60;
  else if (inBtn(B_MDN, x, y)) m = (m + 59) % 60;
  else hit = false;
  if (hit && uiPage == PAGE_TIME) uiTimeEdited = true;
  return hit;
}
static void uiLoop() {
  uint32_t now = millis();
  bool p = gtPressed;
  if (p && !uiWasPressed) {
    uiLastAct = now;
    uiRepeatT = now + 450;
    if (uiArrowAction(gtX, gtY)) uiRender();
    else if (inBtn(B_TAB_T, gtX, gtY)) { uiPage = PAGE_TIME; uiRender(); }
    else if (inBtn(B_TAB_A, gtX, gtY)) { uiPage = PAGE_ALARM; uiRender(); }
    else if (uiPage == PAGE_ALARM && inBtn(B_TOG, gtX, gtY)) { uiOn = !uiOn; uiRender(); }
    else if (inBtn(B_SAVE, gtX, gtY)) { uiClose(true); }
    else if (inBtn(B_CANCEL, gtX, gtY)) { uiClose(false); }
  } else if (p && uiWasPressed && now >= uiRepeatT) {
    if (uiArrowAction(gtX, gtY)) { uiRender(); uiLastAct = now; }
    uiRepeatT = now + 110;
  }
  uiWasPressed = p;
  // 时间页未修改时, 显示的时间跟着走
  if (uiOpen && uiPage == PAGE_TIME && !uiTimeEdited && (uiTH != nowT.h || uiTM != nowT.m)) {
    uiTH = nowT.h; uiTM = nowT.m;
    uiRender();
  }
  // 30 秒无操作自动退出 (时间未设置时不退出)
  if (uiOpen && rtcValid && now - uiLastAct > 30000) uiClose(false);
}

// =====================================================================
//  输入
// =====================================================================
static void onBootPress() {
  if (uiOpen) { uiClose(false); return; }
  if (ringing) { stopRinging(); return; }
  if (mode == M_FALL) startReturn();
  else startFall();
}
static void pollBoot() {
  static bool last = HIGH;
  static uint32_t t = 0;
  bool b = digitalRead(PIN_BOOT_KEY);
  if (b != last && millis() - t > 40) {
    t = millis();
    last = b;
    if (b == LOW) onBootPress();
  }
}
static void pollTouchGestures() {
  static bool prev = false, consumed = false;
  static uint32_t downT = 0;
  static int16_t downX = 0, downY = 0;
  uint32_t now = millis();
  if (gtPressed && !prev) {
    downT = now; downX = gtX; downY = gtY; consumed = false;
    if (ringing) { stopRinging(); consumed = true; }
  }
  if (gtPressed && !consumed) {
    if (abs(gtX - downX) > 30 || abs(gtY - downY) > 30) consumed = true;
    else if (now - downT > 800) { consumed = true; uiOpenNow(PAGE_TIME); }
  }
  prev = gtPressed;
}

// =====================================================================
//  启动阶段的 Flash 读写 (屏幕启动前完成)
// =====================================================================
static void loadSettingsBeforeDisplay() {
  Preferences prefs;
  prefs.begin("gclock", false);
  if (pendingSave.magic == PENDING_MAGIC && pendingSave.check == pendingCheck(pendingSave)) {
    prefs.putUChar("ah", pendingSave.ah);
    prefs.putUChar("am", pendingSave.am);
    prefs.putBool("on", pendingSave.on != 0);
    prefs.putUChar("bl", pendingSave.bl);
    Serial.println("[SAVE] settings written to flash");
  }
  pendingSave.magic = 0;
  alarmH = prefs.getUChar("ah", 7);
  alarmM = prefs.getUChar("am", 0);
  alarmOn = prefs.getBool("on", false);
  blLevel = prefs.getUChar("bl", BL_DEFAULT);
  prefs.end();
  if (alarmH > 23) alarmH = 7;
  if (alarmM > 59) alarmM = 0;
  blLevel = constrain(blLevel, BL_MIN, 100);
  Serial.printf("[ALARM] %02d:%02d %s, BL %d%%\n", alarmH, alarmM, alarmOn ? "ON" : "OFF", blLevel);
}

// =====================================================================
//  setup / loop
// =====================================================================
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\n== Gravity Clock v2.3 (Box2D, manual time) / ESP32-S3-Touch-LCD-4B ==");
  Serial.printf("[BOOT] reset reason %d, PSRAM free %u, internal free %u\n", (int)esp_reset_reason(),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  pinMode(PIN_BOOT_KEY, INPUT_PULLUP);

  loadSettingsBeforeDisplay();

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  if (!gfx->begin()) Serial.println("gfx->begin() failed!");
  Wire.setClock(400000);
  if (!ledcAttach(PIN_LCD_BL, BL_PWM_FREQ, BL_PWM_BITS)) Serial.println("[BL] ledcAttach failed");
  backlightSet(blLevel);
  frontFb = gfx->getFramebuffer();
  if (!frontFb) {
    Serial.println("[LCD] frame buffer NULL: check Tools -> PSRAM = OPI PSRAM");
    while (1) delay(1000);
  }
  gfx->fillScreen(0x0000);

  canvas = new Arduino_Canvas(LCD_W, LCD_H, gfx);
  if (!canvas->begin(GFX_SKIP_OUTPUT_BEGIN)) Serial.println("canvas alloc failed (PSRAM?)");
  back = canvas->getFramebuffer();
  bgbuf = (uint16_t *)heap_caps_malloc(LCD_W * LCD_H * 2, MALLOC_CAP_SPIRAM);
  if (!back || !bgbuf) {
    Serial.println("Memory alloc failed: Tools -> PSRAM = OPI PSRAM");
    while (1) delay(1000);
  }
  buildBackground();

  rtcBegin();
  touchBegin();
#if USE_IMU_GRAVITY
  imuBegin();
#endif
  soundBegin();

  randomSeed(esp_random());
  if (!physicsInit()) Serial.println("[PHYS] Box2D world alloc failed!");
  else Serial.printf("[PHYS] Box2D ready, free internal heap %u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
#if PHYSICS_ON_CORE0
  physMux = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(physicsTask, "phys", 12288, nullptr, 3, nullptr, 0);
#endif

  updateTime();
  physHourA = handHourA; physMinA = handMinA; physSecA = handSecA;
  forceFull = true;
  renderFrame();

#if AUTO_OPEN_TIME_SET
  if (!rtcValid) uiOpenNow(PAGE_TIME);     // 掉电后时间丢失 -> 直接进入设置时间
#endif
}

void loop() {
  static uint32_t lastFrame = millis();
  uint32_t now = millis();
  float dt = (now - lastFrame) / 1000.0f;
  lastFrame = now;
  (void)dt;

  pollBoot();
  touchPoll();
  updateTime();
  checkAlarm();

  if (uiOpen) { uiLoop(); delay(10); return; }
  pollTouchGestures();
  if (uiOpen) return;

  physHourA = handHourA; physMinA = handMinA; physSecA = handSecA;
#if USE_IMU_GRAVITY
  if (mode == M_FALL) {
    float gx, gy;
    if (imuGravity(gx, gy)) {
      float m = sqrtf(gx * gx + gy * gy);
      physLock();
      if (m > 0.25f) physSetGravity(gx / m * PHYS_GRAVITY_PX, gy / m * PHYS_GRAVITY_PX);
      else physSetGravity(0, PHYS_GRAVITY_PX);
      physUnlock();
    }
  }
#endif
  static uint32_t lastLog = 0;
  if (mode == M_FALL && now - lastLog > 5000) {
    lastLog = now;
    Serial.printf("[PHYS] step %u us, pops %u\n", (unsigned)physLastStepUs(), (unsigned)physPopCount());
  }
#if !PHYSICS_ON_CORE0
  physicsUpdate(dt);
#endif
  if (mode == M_RETURN) updateReturn();

  renderFrame();

  uint32_t used = millis() - now;
  if (used < 25) delay(25 - used);
  else delay(1);
}
