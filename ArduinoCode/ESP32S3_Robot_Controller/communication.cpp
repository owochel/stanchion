#include "communication.h"

#include <ArduinoJson.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <WiFi.h>

#include "motor_interface.h"
#include "robot_command.h"
#include "web_page.h"

namespace {

// ---------- 配置 ----------
const char* AP_PASSWORD = "stanchion123";
const uint32_t COMMAND_TIMEOUT_MS = 400;  // 失联自动停止
const float DEADZONE = 0.08f;             // 摇杆死区（ESP32 侧最终保障）
const uint32_t STATE_BROADCAST_MS = 500;  // 定期向所有页面广播状态

// ---------- 服务器 ----------
WebServer httpServer(80);
WebSocketsServer webSocket(81);

// ---------- 安全状态机 ----------
// BOOT -> DISABLED -> ENABLED <-> MOVING；任何异常回到 DISABLED。
enum class RobotState { Boot, Disabled, Enabled, Moving };
RobotState state = RobotState::Boot;

// ---------- 运行数据 ----------
uint8_t robotId = 1;
RobotCommand latestCommand{0, 0.0f, 0.0f, 0.0f, 0.0f, false};
int controllerClient = -1;
uint32_t lastSequence = 0;
uint32_t lastValidCommandAt = 0;
uint32_t lastStateBroadcastAt = 0;

const char* stateName(RobotState value) {
  switch (value) {
    case RobotState::Boot: return "BOOT";
    case RobotState::Disabled: return "DISABLED";
    case RobotState::Enabled: return "ENABLED";
    case RobotState::Moving: return "MOVING";
  }
  return "UNKNOWN";
}

void broadcastState(const char* reason) {
  char message[160];
  snprintf(
      message,
      sizeof(message),
      "{\"type\":\"state\",\"state\":\"%s\",\"reason\":\"%s\"}",
      stateName(state),
      reason);
  webSocket.broadcastTXT(message);
}

void setState(RobotState next, const char* reason) {
  if (state == next) return;
  state = next;
  Serial.printf("STATE -> %s | reason=%s\n", stateName(next), reason);
  broadcastState(reason);
}

// 任何异常入口都走这里：清零、进入 DISABLED、调用电机急停。
void stopRobot(const char* reason) {
  const bool wasActive = state == RobotState::Enabled || state == RobotState::Moving;
  latestCommand.x = 0.0f;
  latestCommand.y = 0.0f;
  latestCommand.rotation = 0.0f;
  latestCommand.enabled = false;

  if (wasActive) {
    Serial.printf("EMERGENCY STOP | reason=%s\n", reason);
  }
  emergencyStop();  // 电机接口要求可重复调用
  setState(RobotState::Disabled, reason);
}

float applyDeadzone(float value) {
  return fabsf(value) < DEADZONE ? 0.0f : value;
}

void sendRole(uint8_t client, bool isController) {
  if (isController) {
    webSocket.sendTXT(client, "{\"type\":\"role\",\"role\":\"controller\"}");
  } else {
    webSocket.sendTXT(client, "{\"type\":\"role\",\"role\":\"viewer\"}");
  }
}

// 控制者断开后，把控制权交给编号最小的在线设备（需重新 Enable）。
void assignNextController() {
  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i++) {
    if (webSocket.clientIsConnected(i)) {
      controllerClient = i;
      lastSequence = 0;
      sendRole(i, true);
      Serial.printf("Client %u is now the controller\n", i);
      return;
    }
  }
  controllerClient = -1;
  Serial.println("No clients left; waiting for a new controller.");
}

void sendAck(uint8_t client, const RobotCommand& command) {
  char message[200];
  snprintf(
      message,
      sizeof(message),
      "{\"type\":\"ack\",\"sequence\":%lu,\"x\":%.2f,\"y\":%.2f,\"rotation\":%.2f,"
      "\"speedScale\":%.2f,\"state\":\"%s\"}",
      static_cast<unsigned long>(command.sequence),
      command.x,
      command.y,
      command.rotation,
      command.speedScale,
      stateName(state));
  webSocket.sendTXT(client, message);
}

void handleDrive(uint8_t client, JsonDocument& document, uint32_t sequence) {
  const float x = applyDeadzone(constrain(document["x"] | 0.0f, -1.0f, 1.0f));
  const float y = applyDeadzone(constrain(document["y"] | 0.0f, -1.0f, 1.0f));
  const float rotation = applyDeadzone(constrain(document["rotation"] | 0.0f, -1.0f, 1.0f));
  const float speedScale = constrain(document["speedScale"] | 0.0f, 0.0f, 1.0f);
  const bool isZeroMotion = x == 0.0f && y == 0.0f && rotation == 0.0f;

  // 状态机：DISABLED 时只接受"摇杆在中心"的指令作为 Enable。
  if (state == RobotState::Disabled || state == RobotState::Boot) {
    if (!isZeroMotion) {
      Serial.println("Rejected: enable requires centered joystick");
      broadcastState("Center joystick, then enable");
      return;
    }
    setState(RobotState::Enabled, "Enabled with centered joystick");
  }

  if (state == RobotState::Enabled && !isZeroMotion) {
    setState(RobotState::Moving, "Drive input");
  } else if (state == RobotState::Moving && isZeroMotion) {
    setState(RobotState::Enabled, "Joystick centered");
  }

  latestCommand.sequence = sequence;
  latestCommand.x = x;
  latestCommand.y = y;
  latestCommand.rotation = rotation;
  latestCommand.speedScale = speedScale;
  latestCommand.enabled = true;
  lastValidCommandAt = millis();

  applyRobotCommand(latestCommand);
  sendAck(client, latestCommand);
}

void handleWebSocketEvent(uint8_t client, WStype_t type, uint8_t* payload, size_t length) {
  if (type == WStype_CONNECTED) {
    Serial.printf("WebSocket client %u connected\n", client);
    if (controllerClient < 0) {
      controllerClient = client;
      lastSequence = 0;
      sendRole(client, true);
      Serial.printf("Client %u is the controller\n", client);
    } else {
      sendRole(client, false);
      Serial.printf("Client %u is a viewer (controller is %d)\n", client, controllerClient);
    }
    broadcastState("Client connected");
    return;
  }

  if (type == WStype_DISCONNECTED) {
    Serial.printf("WebSocket client %u disconnected\n", client);
    if (controllerClient == client) {
      stopRobot("Controller disconnected");
      assignNextController();
    }
    return;
  }

  if (type != WStype_TEXT) {
    return;
  }

  // 单控制者：其他设备的消息一律拒绝。
  if (controllerClient != client) {
    Serial.printf("Rejected message from non-controller client %u\n", client);
    sendRole(client, false);
    return;
  }

  JsonDocument document;
  const DeserializationError error = deserializeJson(document, payload, length);
  if (error) {
    Serial.printf("Rejected invalid JSON: %s\n", error.c_str());
    return;
  }

  const char* messageType = document["type"] | "";
  const uint32_t sequence = document["sequence"] | 0;

  // 拒绝重复或过期的 sequence（乱序/迟到的旧指令）。
  if (sequence <= lastSequence) {
    Serial.printf("Rejected stale sequence: %lu\n", static_cast<unsigned long>(sequence));
    return;
  }
  lastSequence = sequence;

  if (strcmp(messageType, "stop") == 0) {
    const char* reason = document["reason"] | "Stop message";
    latestCommand.sequence = sequence;
    stopRobot(reason);
    return;
  }

  if (strcmp(messageType, "drive") != 0 || !(document["enabled"] | false)) {
    return;
  }

  handleDrive(client, document, sequence);
}

}  // namespace

void communicationSetup(uint8_t id) {
  robotId = constrain(id, 1, 3);

  // 三台机器人错开信道（1/6/11 互不重叠），减少同场干扰。
  const uint8_t channels[] = {1, 6, 11};
  const uint8_t channel = channels[robotId - 1];

  char ssid[16];
  snprintf(ssid, sizeof(ssid), "Stanchion-0%u", robotId);

  WiFi.mode(WIFI_AP);
  WiFi.setSleep(false);
  if (!WiFi.softAP(ssid, AP_PASSWORD, channel, 0, 4)) {
    Serial.println("FATAL: Wi-Fi access point failed to start");
    return;
  }

  httpServer.on("/", HTTP_GET, []() {
    String page = FPSTR(PAGE_HTML);
    page.replace("%%ROBOT_ID%%", String(robotId));
    httpServer.sendHeader("Cache-Control", "no-store, max-age=0");
    httpServer.send(200, "text/html; charset=utf-8", page);
  });
  httpServer.onNotFound([]() {
    httpServer.send(404, "text/plain", "Not found");
  });
  httpServer.begin();

  webSocket.begin();
  webSocket.onEvent(handleWebSocketEvent);

  // 重启后必须默认禁止移动。
  setState(RobotState::Disabled, "Boot complete");

  Serial.printf("Robot ID: %u\n", robotId);
  Serial.printf("Wi-Fi name: %s (channel %u)\n", ssid, channel);
  Serial.printf("Wi-Fi password: %s\n", AP_PASSWORD);
  Serial.printf("Open: http://%s/\n", WiFi.softAPIP().toString().c_str());
  Serial.println("HTTP and WebSocket servers started.");
}

void communicationLoop() {
  httpServer.handleClient();
  webSocket.loop();

  // 最终安全保障：失联 400ms 自动停止（不依赖网页行为）。
  if ((state == RobotState::Enabled || state == RobotState::Moving) &&
      millis() - lastValidCommandAt > COMMAND_TIMEOUT_MS) {
    stopRobot("400 ms command timeout");
  }

  // 定期广播状态，网页用它更新 "Last message" 显示。
  if (millis() - lastStateBroadcastAt >= STATE_BROADCAST_MS) {
    lastStateBroadcastAt = millis();
    broadcastState("Heartbeat");
  }
}
