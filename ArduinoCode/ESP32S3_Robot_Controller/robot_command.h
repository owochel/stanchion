#pragma once

#include <Arduino.h>

// 通信模块与电机模块共用的指令结构。
// 坐标约定（机器人自身坐标，不做任何摄像机角度转换）：
//   x > 0 向右，x < 0 向左，范围 -1.0 ~ 1.0
//   y > 0 向前，y < 0 向后，范围 -1.0 ~ 1.0
//   rotation > 0 顺时针，rotation < 0 逆时针，范围 -1.0 ~ 1.0
//   speedScale 总速度上限，范围 0.0 ~ 1.0（新手模式约 0.3）
// 通信模块保证：数值已限幅、已套用死区、sequence 严格递增。
struct RobotCommand {
  uint32_t sequence;
  float x;
  float y;
  float rotation;
  float speedScale;
  bool enabled;
};
