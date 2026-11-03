#pragma once

#include "robot_command.h"

// ============================================================
// 电机控制接口 —— 由电机组员实现（只改 motor_interface.cpp）
// ============================================================
//
// 通信模块对这三个函数的保证：
// 1. 都在主循环上下文中调用，不在中断里。
// 2. applyRobotCommand() 收到的数值已限幅在合法范围，
//    且已套用 0.08 死区（松手后一定是精确的 0）。
// 3. 任何异常（断线、400ms 超时、急停按钮、手机锁屏）都会
//    调用 emergencyStop()，并且之后不会自动恢复移动，
//    必须由用户重新 Enable。
// 4. ESP32 重启后处于 DISABLED 状态，在用户 Enable 之前
//    不会调用 applyRobotCommand()。
//
// 对电机组员的要求：
// 1. 这两个函数必须快速返回（不要 delay、不要长循环）。
//    持续的步进脉冲请用硬件定时器 / RMT / FastAccelStepper。
// 2. emergencyStop() 必须让所有电机立即停止，且可以被
//    连续多次调用而不出错。
// 3. 三轮运动学、轮子编号、正反转方向都在你们这一侧处理。

// 开机初始化（配置驱动器引脚、步进库等）。通信启动前调用一次。
void motorInterfaceSetup();

// 应用最新一条运动指令。约每 40ms 收到一次（约 25 Hz）。
void applyRobotCommand(const RobotCommand& command);

// 立即停止所有电机。
void emergencyStop();
