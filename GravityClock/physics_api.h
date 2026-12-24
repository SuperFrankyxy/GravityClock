// =====================================================================
//  物理引擎接口 (实现见 physics_box2d.cpp, 基于 Box2D 2.3 by Erin Catto)
//  坐标: 屏幕像素, y 向下; 角度: 弧度, 12 点方向为 0, 顺时针为正
// =====================================================================
#pragma once
#include <stdint.h>

#define PHYS_PPM            50.0f
#define PHYS_GRAVITY_PX     1500.0f
#define PHYS_HZ             60.0f    // 卡顿时改 50
#define PHYS_VEL_ITERS      8        // 卡顿时改 6
#define PHYS_POS_ITERS      3

#define PHYS_DIGIT_REST     0.42f    // 数字弹性
#define PHYS_WALL_REST      0.55f    // 表盘边缘弹性
#define PHYS_DIGIT_FRICTION 0.40f
#define PHYS_WALL_FRICTION  0.35f
#define PHYS_HAND_FRICTION  0.30f

#define PHYS_WALL_R         235.0f
#define PHYS_HUB_R          11.5f

#define PHYS_HOUR_R0  11.0f
#define PHYS_HOUR_R1  149.0f
#define PHYS_HOUR_HW  3.0f
#define PHYS_MIN_R0   11.0f
#define PHYS_MIN_R1   170.0f
#define PHYS_MIN_HW   4.6f
#define PHYS_SEC_R0   (-34.0f)
#define PHYS_SEC_R1   211.0f
#define PHYS_SEC_HW   2.6f

#define PHYS_SQUEEZE_TIME   0.10f    // 被夹多久(秒)后弹出
#define PHYS_POP_SPEED_MIN  600.0f
#define PHYS_POP_SPEED_MAX  900.0f

void physAddDigit(int idx, float homeX, float homeY, float density, int ncirc, const float *circ);
bool physBuild();
void physStartFall(float hourA, float minA, float secA, uint32_t seed);
void physStep(float hourA, float minA, float secA);
void physGetDigit(int idx, float &x, float &y, float &a);
void physSetGravity(float gx, float gy);
uint32_t physPopCount();
uint32_t physLastStepUs();
