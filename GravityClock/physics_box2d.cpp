// =====================================================================
//  Box2D 2.3 物理世界 (Erin Catto, zlib license, 源码见 src/Box2D)
//  - 数字: 动态刚体 (一组圆); 表盘边缘: 静态链形闭环; 中心轴: 静态圆
//  - 时/分/秒针: 运动学刚体, 跟随真实时间旋转, 可扫动、夹住数字
//  - 被相对方向挤压持续 PHYS_SQUEEZE_TIME 秒后弹出
//  - 防插住: 掉落瞬间与指针重叠、或跨在同一根指针两侧的数字暂时穿透指针
//  注意: 本文件不包含 Arduino.h, 避免 Box2D 类型名与 ESP-IDF 冲突
// =====================================================================
#include "src/Box2D/Box2D.h"
#include "physics_api.h"
#include <new>
#include <chrono>
#include <cmath>
#include <cstdint>

extern "C" void *gc_phys_alloc(size_t n);
extern "C" void gc_phys_free(void *p);

namespace {

const int MAXD = 40;
const float CXP = 240.0f, CYP = 240.0f;
inline float M(float px) { return px / PHYS_PPM; }

enum : intptr_t { TAG_DIGIT = 1, TAG_HAND = 1000, TAG_WALL = 2000, TAG_HUB = 2001 };

struct DigitDef { float hx, hy, density; int nc; const float *circ; };
DigitDef defs[MAXD];
int nDigits = 0;

b2World *world = nullptr;
b2Body *digit[MAXD];
b2Body *hand[3];

bool ghost[MAXD];
float ghostT[MAXD];
float sqT[MAXD];
float press[MAXD];
uint32_t pops = 0, lastUs = 0;
float gX = 0, gY = PHYS_GRAVITY_PX;

uint32_t rng = 12345;
float frand() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) * (1.0f / 16777216.0f); }
float frange(float a, float b) { return a + (b - a) * frand(); }

inline intptr_t tagOf(b2Fixture *f) { return (intptr_t)f->GetUserData(); }
inline int digitOf(intptr_t t) { return (t >= TAG_DIGIT && t < TAG_DIGIT + MAXD) ? (int)(t - TAG_DIGIT) : -1; }
inline bool isHand(intptr_t t) { return t >= TAG_HAND && t < TAG_HAND + 3; }

float wrapPi(float a) {
  while (a > b2_pi) a -= 2 * b2_pi;
  while (a < -b2_pi) a += 2 * b2_pi;
  return a;
}

class Listener : public b2ContactListener {
 public:
  void PreSolve(b2Contact *c, const b2Manifold *) override {
    intptr_t ta = tagOf(c->GetFixtureA()), tb = tagOf(c->GetFixtureB());
    int da = digitOf(ta), db = digitOf(tb);
    if ((da >= 0 && ghost[da] && isHand(tb)) || (db >= 0 && ghost[db] && isHand(ta))) c->SetEnabled(false);
  }
  void PostSolve(b2Contact *c, const b2ContactImpulse *imp) override {
    float s = 0;
    for (int k = 0; k < imp->count; k++) s += imp->normalImpulses[k];
    int da = digitOf(tagOf(c->GetFixtureA())), db = digitOf(tagOf(c->GetFixtureB()));
    if (da >= 0) press[da] += s;
    if (db >= 0) press[db] += s;
  }
};
Listener listener;

void driveHand(int k, float target, float h) {
  b2Body *b = hand[k];
  float d = wrapPi(target - b->GetAngle());
  if (fabsf(d) > 0.6f) {                    // 时间跳变 (手动改时间): 直接放到位
    b->SetTransform(b->GetPosition(), target);
    b->SetAngularVelocity(0);
  } else {
    b->SetAngularVelocity(d / h);
  }
}

void popDigit(int d, bool opposing, b2Vec2 n1, b2Vec2 n2) {
  b2Body *b = digit[d];
  b2Vec2 out = b->GetWorldCenter() - b2Vec2(M(CXP), M(CYP));
  if (out.Normalize() < 1e-4f) out.Set(0, -1);
  b2Vec2 dir;
  if (opposing) {
    b2Vec2 m = n1 - n2;
    m.Normalize();
    dir.Set(-m.y, m.x);
    float k = b2Dot(dir, out);
    if (fabsf(k) > 0.3f) { if (k < 0) dir = -dir; }
    else if (dir.y > 0) dir = -dir;
  } else {
    dir = 0.5f * out + b2Vec2(0, -1);
    dir.Normalize();
  }
  float sp = M(frange(PHYS_POP_SPEED_MIN, PHYS_POP_SPEED_MAX));
  b->SetLinearVelocity(sp * dir + b2Vec2(0, M(-200.0f)));
  b->SetAngularVelocity(frange(6.0f, 14.0f) * (frand() < 0.5f ? -1.0f : 1.0f));
  b->SetAwake(true);
  ghost[d] = true; ghostT[d] = 0; sqT[d] = 0;
  pops++;
}

struct Rec { intptr_t tag; b2Vec2 n; };

void squeezeCheck(float h) {
  static Rec recs[MAXD][10];
  static int nrec[MAXD];
  static bool handTouch[MAXD];
  for (int i = 0; i < nDigits; i++) { nrec[i] = 0; handTouch[i] = false; }
  for (b2Contact *c = world->GetContactList(); c; c = c->GetNext()) {
    if (!c->IsTouching()) continue;
    intptr_t ta = tagOf(c->GetFixtureA()), tb = tagOf(c->GetFixtureB());
    int da = digitOf(ta), db = digitOf(tb);
    if (da >= 0 && isHand(tb)) handTouch[da] = true;
    if (db >= 0 && isHand(ta)) handTouch[db] = true;
    if (!c->IsEnabled()) continue;
    if ((da >= 0) == (db >= 0)) continue;
    b2WorldManifold wm;
    c->GetWorldManifold(&wm);
    if (da >= 0 && nrec[da] < 10) recs[da][nrec[da]++] = { tb, -wm.normal };
    if (db >= 0 && nrec[db] < 10) recs[db][nrec[db]++] = { ta, wm.normal };
  }
  float g = sqrtf(gX * gX + gY * gY) / PHYS_PPM;
  for (int d = 0; d < nDigits; d++) {
    if (ghost[d]) {
      ghostT[d] += h;
      if (ghostT[d] > 0.15f && !handTouch[d]) ghost[d] = false;
      sqT[d] = 0;
      continue;
    }
    bool opposing = false, straddle = false;
    b2Vec2 n1(0, 0), n2(0, 0);
    for (int p = 0; p < nrec[d]; p++)
      for (int q = p + 1; q < nrec[d]; q++) {
        if (!isHand(recs[d][p].tag) && !isHand(recs[d][q].tag)) continue;
        if (b2Dot(recs[d][p].n, recs[d][q].n) < -0.5f) {
          if (recs[d][p].tag == recs[d][q].tag) straddle = true;
          else { opposing = true; n1 = recs[d][p].n; n2 = recs[d][q].n; }
        }
      }
    if (straddle) { ghost[d] = true; ghostT[d] = 0; continue; }
    float w = digit[d]->GetMass() * g * h;
    bool squeezed = (opposing && press[d] > 3.0f * w) || (handTouch[d] && press[d] > 25.0f * w);
    sqT[d] = squeezed ? sqT[d] + h : b2Max(0.0f, sqT[d] - 0.5f * h);
    if (sqT[d] > PHYS_SQUEEZE_TIME) popDigit(d, opposing, n1, n2);
  }
}

}  // namespace

void physAddDigit(int idx, float homeX, float homeY, float density, int ncirc, const float *circ) {
  if (idx < 0 || idx >= MAXD) return;
  defs[idx] = { homeX, homeY, density, ncirc, circ };
  if (idx + 1 > nDigits) nDigits = idx + 1;
}

bool physBuild() {
  void *mem = gc_phys_alloc(sizeof(b2World));
  if (!mem) return false;
  world = new (mem) b2World(b2Vec2(M(gX), M(gY)));
  world->SetContactListener(&listener);
  world->SetAllowSleeping(true);
  world->SetContinuousPhysics(true);
  {
    b2BodyDef bd;
    b2Body *wall = world->CreateBody(&bd);
    const int N = 128;
    b2Vec2 v[N];
    for (int i = 0; i < N; i++) {
      float a = 2 * b2_pi * i / N;
      v[i].Set(M(CXP + cosf(a) * PHYS_WALL_R), M(CYP + sinf(a) * PHYS_WALL_R));
    }
    b2ChainShape chain;
    chain.CreateLoop(v, N);
    b2FixtureDef fd;
    fd.shape = &chain;
    fd.friction = PHYS_WALL_FRICTION;
    fd.restitution = PHYS_WALL_REST;
    fd.userData = (void *)(intptr_t)TAG_WALL;
    wall->CreateFixture(&fd);
    b2CircleShape hub;
    hub.m_p.Set(M(CXP), M(CYP));
    hub.m_radius = M(PHYS_HUB_R);
    b2FixtureDef hf;
    hf.shape = &hub;
    hf.friction = PHYS_WALL_FRICTION;
    hf.restitution = 0.3f;
    hf.userData = (void *)(intptr_t)TAG_HUB;
    wall->CreateFixture(&hf);
  }
  const float r0[3] = { PHYS_HOUR_R0, PHYS_MIN_R0, PHYS_SEC_R0 };
  const float r1[3] = { PHYS_HOUR_R1, PHYS_MIN_R1, PHYS_SEC_R1 };
  const float hw[3] = { PHYS_HOUR_HW, PHYS_MIN_HW, PHYS_SEC_HW };
  for (int k = 0; k < 3; k++) {
    b2BodyDef bd;
    bd.type = b2_kinematicBody;
    bd.position.Set(M(CXP), M(CYP));
    hand[k] = world->CreateBody(&bd);
    b2PolygonShape box;
    box.SetAsBox(M(hw[k]), M((r1[k] - r0[k]) * 0.5f), b2Vec2(0, -M((r0[k] + r1[k]) * 0.5f)), 0);
    b2FixtureDef fd;
    fd.shape = &box;
    fd.friction = PHYS_HAND_FRICTION;
    fd.restitution = 0.15f;
    fd.userData = (void *)(intptr_t)(TAG_HAND + k);
    hand[k]->CreateFixture(&fd);
  }
  for (int i = 0; i < nDigits; i++) {
    const DigitDef &d = defs[i];
    b2BodyDef bd;
    bd.type = b2_dynamicBody;
    bd.position.Set(M(d.hx), M(d.hy));
    bd.linearDamping = 0.05f;
    bd.angularDamping = 0.25f;
    digit[i] = world->CreateBody(&bd);
    for (int k = 0; k < d.nc; k++) {
      b2CircleShape cs;
      cs.m_p.Set(M(d.circ[3 * k]), M(d.circ[3 * k + 1]));
      cs.m_radius = M(d.circ[3 * k + 2]);
      b2FixtureDef fd;
      fd.shape = &cs;
      fd.density = d.density;
      fd.friction = PHYS_DIGIT_FRICTION;
      fd.restitution = PHYS_DIGIT_REST;
      fd.userData = (void *)(intptr_t)(TAG_DIGIT + i);
      digit[i]->CreateFixture(&fd);
    }
    ghost[i] = false; sqT[i] = 0; ghostT[i] = 0;
  }
  return true;
}

void physStartFall(float hourA, float minA, float secA, uint32_t seed) {
  if (!world) return;
  rng = seed ? seed : 1;
  const float ang[3] = { hourA, minA, secA };
  for (int k = 0; k < 3; k++) {
    hand[k]->SetTransform(b2Vec2(M(CXP), M(CYP)), ang[k]);
    hand[k]->SetAngularVelocity(0);
  }
  for (int i = 0; i < nDigits; i++) {
    b2Body *b = digit[i];
    b->SetTransform(b2Vec2(M(defs[i].hx), M(defs[i].hy)), 0);
    b->SetLinearVelocity(b2Vec2(M(frange(-40, 40)), M(frange(-60, 0))));
    b->SetAngularVelocity(frange(-1.5f, 1.5f));
    b->SetAwake(true);
    ghost[i] = false; sqT[i] = 0; ghostT[i] = 0;
    for (b2Fixture *fa = b->GetFixtureList(); fa && !ghost[i]; fa = fa->GetNext())
      for (int k = 0; k < 3 && !ghost[i]; k++)
        for (b2Fixture *fb = hand[k]->GetFixtureList(); fb; fb = fb->GetNext())
          if (b2TestOverlap(fa->GetShape(), 0, fb->GetShape(), 0, b->GetTransform(), hand[k]->GetTransform())) {
            ghost[i] = true;
            break;
          }
  }
}

void physStep(float hourA, float minA, float secA) {
  if (!world) return;
  const float h = 1.0f / PHYS_HZ;
  for (int i = 0; i < nDigits; i++) press[i] = 0;
  driveHand(0, hourA, h);
  driveHand(1, minA, h);
  driveHand(2, secA, h);
  auto t0 = std::chrono::steady_clock::now();
  world->Step(h, PHYS_VEL_ITERS, PHYS_POS_ITERS);
  squeezeCheck(h);
  lastUs = (uint32_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
}

void physGetDigit(int idx, float &x, float &y, float &a) {
  const b2Vec2 &p = digit[idx]->GetPosition();
  x = p.x * PHYS_PPM;
  y = p.y * PHYS_PPM;
  a = digit[idx]->GetAngle();
}

void physSetGravity(float gx, float gy) {
  if (!world) return;
  bool changed = fabsf(gx - gX) + fabsf(gy - gY) > 80.0f;
  gX = gx; gY = gy;
  world->SetGravity(b2Vec2(M(gx), M(gy)));
  if (changed)
    for (int i = 0; i < nDigits; i++) digit[i]->SetAwake(true);
}

uint32_t physPopCount() { return pops; }
uint32_t physLastStepUs() { return lastUs; }
