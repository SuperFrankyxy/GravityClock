// =====================================================================
//  渲染侧的数字状态 + Box2D 物理接口
// =====================================================================
#pragma once
#include <Arduino.h>
#include "digits_assets.h"
#include "render.h"
#include "physics_api.h"

struct Body {
  float x, y, a;
  float homeX, homeY;
  float sx, sy, sa;
  float dx, dy, da;
  Rect drawn;
};
static Body bodies[GLYPH_COUNT];

// Box2D 内存分配: 内部 SRAM 余量充足时才用, 否则用 PSRAM
extern "C" void *gc_phys_alloc(size_t n) {
  void *p = nullptr;
  if (n <= 16384 && heap_caps_get_free_size(MALLOC_CAP_INTERNAL) > 90000)
    p = heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!p) p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p;
}
extern "C" void gc_phys_free(void *p) { heap_caps_free(p); }

static bool physicsInit() {
  for (int i = 0; i < GLYPH_COUNT; i++) {
    const Glyph &g = GLYPHS[i];
    Body &b = bodies[i];
    b.homeX = g.ox + g.cx;
    b.homeY = g.oy + g.cy;
    b.x = b.homeX; b.y = b.homeY; b.a = 0;
    b.dx = b.x; b.dy = b.y; b.da = 0;
    b.drawn = Rect{ 0, 0, 0, 0 };
    float density = g.big ? 1.0f : 1.6f;
    physAddDigit(i, b.homeX, b.homeY, density, g.ncirc, (const float *)g.circ);
  }
  return physBuild();
}
