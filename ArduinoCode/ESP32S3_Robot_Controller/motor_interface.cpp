#include "motor_interface.h"

// ============================================================
// 当前为占位实现：只打印串口，不设置任何 GPIO，不驱动电机。
// 电机组员：请只修改本文件（和 motor_interface.h 里的注释约定），
// 不需要改动通信相关的任何文件。
// ============================================================

void motorInterfaceSetup() {
  // TODO(电机组): 初始化驱动器引脚、FastAccelStepper 等。
  Serial.println("Motor interface: placeholder (no GPIO, no motor output).");
}

void applyRobotCommand(const RobotCommand& command) {
  // TODO(电机组): 三轮运动学 -> 三个轮子的目标速度 -> 步进控制。
  Serial.printf(
      "COMMAND | seq=%lu | x=%.2f | y=%.2f | rotation=%.2f | speed=%.2f | enabled=%d\n",
      static_cast<unsigned long>(command.sequence),
      command.x,
      command.y,
      command.rotation,
      command.speedScale,
      command.enabled);
}

void emergencyStop() {
  // TODO(电机组): 立即停止所有电机。必须可重复调用。
  Serial.println("EMERGENCY STOP (motor placeholder)");
}
