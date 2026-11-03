#include <Arduino.h>

#include "communication.h"
#include "motor_interface.h"

// ============================================================
// Stanchion 机器人控制器（通信正式版）
//
// ★ 烧录前只需要改这一行：三台机器人分别写 1、2、3。
//   编号决定热点名 Stanchion-01/02/03 和 Wi-Fi 信道 1/6/11。
// ============================================================
const uint8_t ROBOT_ID = 1;

void setup() {
  Serial.begin(115200);
  const uint32_t serialWaitStartedAt = millis();
  while (!Serial && millis() - serialWaitStartedAt < 3000) {
    delay(10);
  }

  Serial.println();
  Serial.println("========================================");
  Serial.printf("STANCHION-0%u ROBOT CONTROLLER\n", ROBOT_ID);
  Serial.println("Communication build: motor output is a placeholder.");
  Serial.println("========================================");

  motorInterfaceSetup();
  communicationSetup(ROBOT_ID);
}

void loop() {
  communicationLoop();
  delay(2);
}
