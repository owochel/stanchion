#include <Arduino.h>
#include <FastAccelStepper.h>
#if !CONFIG_IDF_TARGET_ESP32S3
#error "Select XIAO_ESP32S3 for this RMT controller"
#endif
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <ArduinoJson.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <WiFi.h>

// ============================================================
// Stanchion 机器人控制器 —— 单文件版
// 通信（热点 + 网页 + WebSocket + 安全状态机） + 三轮 NEMA17 万向轮
//
// ★ 烧录前只需要改这一行：三台机器人分别写 1、2、3。
//   编号决定热点名 Stanchion-01/02/03 和 Wi-Fi 信道 1/6/11。
// ============================================================
const uint8_t ROBOT_ID = 1;

// Libraries: ArduinoJson 7, WebSockets, FastAccelStepper 2.0.1

// ############################################################
// 第 0 部分：所有共用类型
// （放在最前面，Arduino 自动生成函数声明时才不会报"类型未定义"）
// ############################################################

// 通信模块与电机模块共用的指令结构（原 robot_command.h）。
// 坐标约定（机器人自身坐标）：
//   x > 0 向右，y > 0 向前，范围 -1.0 ~ 1.0
//   rotation > 0 顺时针，范围 -1.0 ~ 1.0
//   speedScale 总速度上限 0.0 ~ 1.0（新手模式约 0.3）
struct RobotCommand {
  uint32_t sequence;
  float x;
  float y;
  float rotation;
  float speedScale;
  bool enabled;
};

// 步进电机运行状态（原万向轮代码）
struct Motor {
  FastAccelStepper* stepper = nullptr;
  float targetRate = 0.0f;
  float currentRate = 0.0f; // Library estimate, not encoder feedback
  int32_t appliedHz = 0;
  bool logicalForward = true;
  bool braking = false;
};

// 通信安全状态机：BOOT -> DISABLED -> ENABLED <-> MOVING；任何异常回到 DISABLED。
enum class RobotState { Boot, Disabled, Enabled, Moving };

// ############################################################
// 第 1 部分：三轮万向轮电机（原万向轮代码，逻辑与指令未改）
// ============================================================
// THREE NEMA17 OMNI-WHEEL CONTROLLER (XIAO ESP32-C6 / ESP32-S3)
// RMT generates STEP pulses independently of HTTP/WebSocket processing.
// FastAccelStepper owns STEP/DIR and acceleration; no TMC UART setup.
// USB serial: 115200, newline. External 12V to each driver's VM/GND.
// Frame (top view): +X right, +Y forward, +omega CCW in rad/s.
// Velocities are commands, not measured speeds (open-loop).
// ############################################################

constexpr uint8_t MOTOR_COUNT = 3;
constexpr uint8_t STEP_PINS[MOTOR_COUNT] = {D1, D8, D3};
constexpr uint8_t DIR_PINS[MOTOR_COUNT]  = {D0, D9, D4};
constexpr uint8_t ENABLE_PIN = D2; // shared, active LOW
// Calibrate each motor: true reverses its physical rotation.
constexpr bool INVERT_DIRECTION[MOTOR_COUNT] = {false, false, false};

// --------- BODY DIRECTION CALIBRATION -----------------------
// Web buttons use rotation +1 = clockwise, -1 = counterclockwise.
// If "clockwise" on the web moves counterclockwise on the floor,
// set REVERSE_WEB_ROTATION = true. This changes rotation only,
// keeping joystick X/Y and each motor's wiring calibration intact.
constexpr bool REVERSE_WEB_ROTATION = true; // calibrated for reported reversal


// --------- GEOMETRY AND MOTOR LIMITS -------------------------
// The three wheel centers form an equilateral triangle.
constexpr float WHEEL_CENTER_DISTANCE_MM = 260.0f;
constexpr float WHEEL_RADIUS_MM[MOTOR_COUNT] = {29.0f, 29.0f, 29.0f};
constexpr float GEAR_RATIO[MOTOR_COUNT] = {1.0f, 1.0f, 1.0f};
constexpr float SPEED_GAIN[MOTOR_COUNT] = {1.0f, 1.0f, 1.0f};

constexpr uint32_t FULL_STEPS_PER_REV = 200;
constexpr uint32_t MICROSTEPS = 8; // Must match driver settings
constexpr float MAX_MOTOR_RPM = 180.0f;
constexpr float ACCEL_REV_PER_SEC2 = 0.35f; // Diagnostic: gentler acceleration
constexpr uint32_t DIR_SETTLE_US = 15;
constexpr uint32_t DRIVER_ENABLE_SETTLE_US = 2000;
constexpr float TARGET_DEADBAND_STEPS_S = 0.5f;

constexpr float PI2 = 6.2831853071795864769f;
constexpr float SQRT3 = 1.7320508075688772f;
constexpr float CENTER_TO_WHEEL_MM = WHEEL_CENTER_DISTANCE_MM / SQRT3;
constexpr float STEPS_PER_REV = float(FULL_STEPS_PER_REV * MICROSTEPS);
constexpr float MAX_STEPS_S = STEPS_PER_REV * MAX_MOTOR_RPM / 60.0f;
constexpr float ACCEL_STEPS_S2 = STEPS_PER_REV * ACCEL_REV_PER_SEC2;

// Joystick full-scale speed derived from hardware. These are
// commanded theoretical limits; motor RPM is ultimately capped below.
// This assumes identical wheel radii and 1:1 direct drive.
constexpr float MAX_WHEEL_LINEAR_SPEED_MM_S =
    MAX_MOTOR_RPM * PI2 * WHEEL_RADIUS_MM[0] / 60.0f;
constexpr float WEB_MAX_SPEED_MM_S = MAX_WHEEL_LINEAR_SPEED_MM_S;
constexpr float WEB_MAX_OMEGA_RAD_S =
    MAX_WHEEL_LINEAR_SPEED_MM_S / CENTER_TO_WHEEL_MM;

// M1: left; M2: bottom-right; M3: top-right.
// Each wheel's traction direction is tangential to its circle.
// Positive traction orientations: 90, 210, 330 degrees.
// All 3 positive wheel rates produce clockwise body rotation.
const float WHEEL_X_MM[MOTOR_COUNT] = {
  -CENTER_TO_WHEEL_MM, 0.5f * CENTER_TO_WHEEL_MM, 0.5f * CENTER_TO_WHEEL_MM
};
const float WHEEL_Y_MM[MOTOR_COUNT] = {
  0.0f, -0.5f * WHEEL_CENTER_DISTANCE_MM, 0.5f * WHEEL_CENTER_DISTANCE_MM
};
constexpr float DRIVE_ANGLE_DEG[MOTOR_COUNT] = {90.0f, 210.0f, 330.0f};

// If true, stop after a period without new movement commands.
// USB manual tests: leave false. For remote driving, set true.
// （网页遥控已经有通信模块的 400 ms 失联保护，这里保持 false 即可）
constexpr bool USE_WATCHDOG = false;
constexpr uint32_t WATCHDOG_MS = 1500;

Motor m[MOTOR_COUNT];
FastAccelStepperEngine stepEngine;
bool motorReady = false;
// Shared EN is gated independently of the network loop. All engine calls
// stay in loop(); the watchdog only disables outputs and latches a trip.
portMUX_TYPE safetyMux = portMUX_INITIALIZER_UNLOCKED;
bool remoteArmed = false;
bool remoteExpired = false;
uint32_t remoteLastMs = 0;
constexpr uint32_t REMOTE_TIMEOUT_MS = 400;

bool remoteHasExpired() {
  portENTER_CRITICAL(&safetyMux);
  const bool expired = remoteExpired;
  portEXIT_CRITICAL(&safetyMux);
  return expired;
}

bool refreshRemoteDeadline() {
  portENTER_CRITICAL(&safetyMux);
  const bool accepted = !remoteExpired;
  if (accepted) {
    remoteLastMs = millis();
    remoteArmed = true;
  }
  portEXIT_CRITICAL(&safetyMux);
  return accepted;
}

void checkRemoteDeadline() {
    portENTER_CRITICAL(&safetyMux);
    if (remoteArmed && uint32_t(millis() - remoteLastMs) >= REMOTE_TIMEOUT_MS) {
      digitalWrite(ENABLE_PIN, HIGH);
      remoteExpired = true;
      remoteArmed = false;
    }
    portEXIT_CRITICAL(&safetyMux);
}

void remoteWatchdogTask(void*) {
  for (;;) {
    checkRemoteDeadline();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

bool driversEnabled = false;
float vxCommand = 0, vyCommand = 0, omegaCommand = 0;
uint32_t lastMoveMs = 0;
char line[90];
uint8_t lineLength = 0;

void disableMotors() {
  portENTER_CRITICAL(&safetyMux);
  digitalWrite(ENABLE_PIN, HIGH);
  remoteArmed = false;
  remoteExpired = false;
  portEXIT_CRITICAL(&safetyMux);
  driversEnabled = false;
  for (auto &motor : m) {
    if (motor.stepper) motor.stepper->forceStopAndNewPosition(0);
    motor.targetRate = motor.currentRate = 0;
    motor.appliedHz = 0;
    motor.braking = false;
  }
  vxCommand = vyCommand = omegaCommand = 0;
}

void enableMotors() {
  if (driversEnabled || !motorReady) return;
  portENTER_CRITICAL(&safetyMux);
  if (!remoteExpired) {
    digitalWrite(ENABLE_PIN, LOW);
    driversEnabled = true;
  }
  portEXIT_CRITICAL(&safetyMux);
  if (driversEnabled) delayMicroseconds(DRIVER_ENABLE_SETTLE_US);
}

void setBodyVelocity(float vx, float vy, float omega) {
  if (!motorReady || remoteHasExpired()) return;
  if (!isfinite(vx) || !isfinite(vy) || !isfinite(omega)) {
    Serial.println("ERROR: invalid velocity");
    return;
  }
  // Project body velocity onto each wheel's traction direction.
  // v_at_wheel = (vx - omega*y_i, vy + omega*x_i).
  float proposed[MOTOR_COUNT];
  float highestAbs = 0.0f;
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    const float a = DRIVE_ANGLE_DEG[i] * (PI / 180.0f);
    const float tx = cosf(a), ty = sinf(a);
    const float wheelLinearMMs = tx * (vx - omega * WHEEL_Y_MM[i])
                               + ty * (vy + omega * WHEEL_X_MM[i]);
    proposed[i] = wheelLinearMMs / (PI2 * WHEEL_RADIUS_MM[i])
                  * GEAR_RATIO[i] * STEPS_PER_REV * SPEED_GAIN[i];
    if (fabsf(proposed[i]) < TARGET_DEADBAND_STEPS_S) proposed[i] = 0.0f;
    highestAbs = fmaxf(highestAbs, fabsf(proposed[i]));
  }
  // Preserve the commanded heading/turn by scaling all 3 equally.
  const float scale = highestAbs > MAX_STEPS_S ? MAX_STEPS_S / highestAbs : 1.0f;
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) m[i].targetRate = proposed[i] * scale;
  vxCommand = vx;
  vyCommand = vy;
  omegaCommand = omega;
  lastMoveMs = millis();
  if (vx != 0 || vy != 0 || omega != 0) enableMotors();

}

// Submit changed targets only. Hardware keeps stepping while Wi-Fi is busy.
// A reversal first completes a controlled stop, then starts the new direction.
void serviceMotors() {
  if (!driversEnabled || !motorReady || remoteHasExpired()) return;
  for (auto &motor : m) {
    FastAccelStepper* stepper = motor.stepper;
    motor.currentRate = stepper->getCurrentSpeedInMilliHz() / 1000.0f;
    const int32_t targetHz = lroundf(motor.targetRate);
    const bool active = stepper->isRunning();
    if (motor.braking) {
      if (active) continue;
      motor.braking = false;
      motor.appliedHz = 0;
    }
    if (targetHz == 0 || (active && (targetHz > 0) != motor.logicalForward)) {
      if (active) {
        stepper->stopMove();
        motor.braking = true;
      }
      motor.appliedHz = 0;
      continue;
    }
    if (targetHz == motor.appliedHz && active) continue;
    if (stepper->setSpeedInHz(uint32_t(abs(targetHz))) != 0) {
      disableMotors();
      motorReady = false;
      Serial.println("Motor speed rejected; reset required.");
      return;
    }
    const auto result = targetHz > 0 ? stepper->runForward() : stepper->runBackward();
    if (result != MOVE_OK) {
      disableMotors();
      motorReady = false;
      Serial.println("Motor command rejected; reset required.");
      return;
    }
    motor.logicalForward = targetHz > 0;
    motor.appliedHz = targetHz;
  }
}

void printHelp() {
  Serial.println("V vx vy omega : mm/s, mm/s, rad/s. Example: V 0 30 0");
  Serial.println("P angle speed : degrees and mm/s. Example: P 45 30");
  Serial.println("ROT omega     : rad/s. Example: ROT 0.2");
  Serial.println("STOP / S      : smooth stop, motor holds torque");
  Serial.println("OFF / X       : immediate disable/release");
  Serial.println("STATUS        : target/current step rates (RMT)");
  Serial.println("HELP          : print help");
}

void parseLine(char *cmd) {
  float a, b, c;
  if (sscanf(cmd, "V %f %f %f", &a, &b, &c) == 3 ||
      sscanf(cmd, "v %f %f %f", &a, &b, &c) == 3) {
    setBodyVelocity(a,b,c);
  } else if (sscanf(cmd, "P %f %f", &a, &b) == 2 ||
             sscanf(cmd, "p %f %f", &a, &b) == 2) {
    float heading = a * (PI / 180.0f);
    setBodyVelocity(b * cosf(heading), b * sinf(heading), 0);
  } else if (sscanf(cmd, "ROT %f", &a) == 1 ||
             sscanf(cmd, "rot %f", &a) == 1) {
    setBodyVelocity(0, 0, a);
  } else if (!strcasecmp(cmd, "STOP") || !strcasecmp(cmd, "S")) {
    setBodyVelocity(0, 0, 0);
  } else if (!strcasecmp(cmd, "OFF") || !strcasecmp(cmd, "X")) {
    disableMotors();
    Serial.println("Drivers OFF");
  } else if (!strcasecmp(cmd, "STATUS")) {
    Serial.printf("Enabled=%d, Wheel distance=%.2f mm\n", driversEnabled, WHEEL_CENTER_DISTANCE_MM);
    for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
      const float actual = m[i].stepper ? m[i].stepper->getCurrentSpeedInMilliHz() / 1000.0f : 0;
      Serial.printf("M%d: target=%+.1f current=%+.1f steps/s\n", i + 1, m[i].targetRate, actual);
    }
    Serial.println("RMT rates are commanded/estimated; verify edges with a logic analyzer.");
  } else if (!strcasecmp(cmd, "HELP") || !strcmp(cmd, "?")) {
    printHelp();
  } else if (cmd[0]) {
    Serial.println("Unknown command. Send HELP");
  }
}

// ---------- 电机接口（原 motor_interface.cpp 的三个函数） ----------

// 原万向轮 setup() 的引脚部分（Serial.begin 已在 setup() 里做）
void motorInterfaceSetup() {
  digitalWrite(ENABLE_PIN, HIGH);
  pinMode(ENABLE_PIN, OUTPUT);
  stepEngine.init(1); // S3 core 1; Wi-Fi normally runs on core 0.
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    m[i].stepper = stepEngine.stepperConnectToPin(STEP_PINS[i], DRIVER_RMT);
    if (!m[i].stepper) {
      disableMotors();
      Serial.println("RMT allocation failed; motors disabled.");
      return;
    }
    m[i].stepper->setDirectionPin(DIR_PINS[i], !INVERT_DIRECTION[i], DIR_SETTLE_US);
    m[i].stepper->setAutoEnable(false); // Shared EN is controlled here, never per axis.
    if (m[i].stepper->setAcceleration(lroundf(ACCEL_STEPS_S2)) != 0) {
      disableMotors();
      Serial.println("Acceleration rejected; motors disabled.");
      return;
    }
  }
  if (xTaskCreatePinnedToCore(remoteWatchdogTask, "remote-stop", 2048, nullptr,
                              3, nullptr, 1) != pdPASS) {
    disableMotors();
    Serial.println("Watchdog task failed; motors disabled.");
    return;
  }
  motorReady = true;
  lastMoveMs = millis();
  Serial.println("RMT STEP engine ready; drivers OFF.");
  printHelp();
}

// 网页指令 -> 车体速度 -> 原来的 setBodyVelocity()。约 25 Hz 调用一次。
void applyRobotCommand(const RobotCommand& command) {
  float vx = 0.0f, vy = 0.0f, omega = 0.0f;
  if (command.enabled) {
    const float s = command.speedScale;
    vx = command.x * s * WEB_MAX_SPEED_MM_S;
    vy = command.y * s * WEB_MAX_SPEED_MM_S;
    // 网页 rotation > 0 是顺时针；万向轮代码 omega > 0 是逆时针，所以取负号
    // Original mapping: web positive = CW, body positive = CCW.
    // Flip this one sign if physical clockwise/counterclockwise are reversed.
    const float webRotationSign = REVERSE_WEB_ROTATION ? 1.0f : -1.0f;
    omega = webRotationSign * command.rotation * s * WEB_MAX_OMEGA_RAD_S;
  }
  // 网页每 40 ms 重发一次同样的指令（心跳）。数值没变就不重复计算/打印。
  if (vx == vxCommand && vy == vyCommand && omega == omegaCommand) return;
  setBodyVelocity(vx, vy, omega);
}

// 断线 / 400 ms 超时 / 急停按钮 / 锁屏：立即断使能（= 串口 OFF 指令）。可重复调用。
void emergencyStop() {
  const bool wasEnabled = driversEnabled;
  disableMotors();
  if (wasEnabled) Serial.println("Drivers OFF (emergency stop)");
}

// Submit motor targets and read USB commands; pulses run independently.
void motorInterfaceLoop() {
  serviceMotors();
  // Bound serial parsing work so network input remains responsive.
  for (uint8_t k = 0; k < 8 && Serial.available(); ++k) {
    char ch = (char)Serial.read();
    if (ch == '\n' || ch == '\r') {
      if (lineLength) {
        line[lineLength] = '\0';
        parseLine(line);
        lineLength = 0;
      }
    } else if (lineLength < sizeof(line) - 1) {
      line[lineLength++] = ch;
    } else {
      lineLength = 0;
    }
  }
  if (USE_WATCHDOG && (uint32_t)(millis() - lastMoveMs) > WATCHDOG_MS &&
      (vxCommand != 0 || vyCommand != 0 || omegaCommand != 0)) {
    setBodyVelocity(0, 0, 0);
  }
}

// ############################################################
// 第 2 部分：控制网页（原 web_page.h）
// %%ROBOT_ID%% 会在发送时被替换成机器人编号。
// ############################################################

const char PAGE_HTML[] PROGMEM = R"HTML(
<!doctype html>
<html lang="zh-CN">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
  <title>Stanchion-0%%ROBOT_ID%% 控制台</title>
  <style>
    :root { color-scheme: dark; font-family: system-ui, sans-serif; }
    * { box-sizing: border-box; -webkit-tap-highlight-color: transparent; }
    body { margin: 0; min-height: 100vh; display: grid; place-items: center; background: #0b1220; color: #e8f0ff; overscroll-behavior: none; }
    main { width: min(94vw, 440px); padding: 20px; }
    h1 { margin: 0 0 6px; font-size: 1.4rem; }
    .subtitle { margin: 0 0 14px; color: #91a4bf; }
    .panel { padding: 16px; border: 1px solid #2b3a52; border-radius: 18px; background: #141e30; }
    .status { display: grid; grid-template-columns: 1fr auto; gap: 7px; margin-bottom: 14px; font-size: .92rem; }
    .label { color: #91a4bf; }
    .good { color: #42d69c; }
    .bad { color: #ff7676; }
    .warn { color: #f0b429; }
    #pad { position: relative; width: 220px; height: 220px; margin: 14px auto; border-radius: 50%; background: #0f1727; border: 2px solid #2b3a52; touch-action: none; }
    #pad::before, #pad::after { content: ''; position: absolute; background: #1c2940; }
    #pad::before { left: 50%; top: 8px; bottom: 8px; width: 2px; transform: translateX(-50%); }
    #pad::after { top: 50%; left: 8px; right: 8px; height: 2px; transform: translateY(-50%); }
    #knob { position: absolute; left: 50%; top: 50%; width: 76px; height: 76px; border-radius: 50%; background: #273754; box-shadow: inset 0 -4px #172238; transform: translate(-50%, -50%); z-index: 1; transition: background .1s; }
    #knob.active { background: #2563eb; }
    .rotate { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; margin: 6px 0 14px; }
    button { border: 0; border-radius: 14px; color: #f6f9ff; font: inherit; font-weight: 750; touch-action: none; user-select: none; }
    button:disabled { opacity: .35; }
    .rotate button { padding: 13px; font-size: 1.3rem; background: #273754; box-shadow: inset 0 -4px #172238; }
    .rotate button:active, .rotate button.active { background: #2563eb; transform: translateY(2px); box-shadow: inset 0 -2px #153b91; }
    .speed { margin: 0 0 14px; }
    .speed label { display: flex; justify-content: space-between; color: #91a4bf; font-size: .9rem; margin-bottom: 6px; }
    .speed input { width: 100%; accent-color: #2563eb; }
    .actions { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; }
    .enable { padding: 15px; background: #13795b; }
    .enable.enabled { background: #b7791f; }
    .stop { padding: 15px; background: #bd3030; }
    .viewer-lock { display: none; margin: 0 0 14px; padding: 12px; border-radius: 12px; background: #3a2b14; color: #f0b429; font-size: .9rem; text-align: center; }
    body.viewer .viewer-lock { display: block; }
    body.viewer #pad { opacity: .35; }
    .note { margin-top: 14px; color: #71839e; font-size: .82rem; line-height: 1.45; }
  </style>
</head>
<body>
<main>
  <h1>Stanchion-0%%ROBOT_ID%% 控制台</h1>
  <p class="subtitle">确认手机连接的 Wi-Fi 是 Stanchion-0%%ROBOT_ID%%，不要连到其他机器人。</p>
  <section class="panel">
    <div class="status">
      <span class="label">WebSocket</span><strong id="connection" class="bad">连接中</strong>
      <span class="label">身份</span><strong id="role">--</strong>
      <span class="label">机器人状态</span><strong id="robotState">--</strong>
      <span class="label">Last message</span><strong id="lastMessage">--</strong>
      <span class="label">最新指令</span><strong id="command">STOP</strong>
      <span class="label">ESP32确认</span><strong id="ack">--</strong>
    </div>

    <div class="viewer-lock">另一台设备控制中，本页面为观看模式</div>

    <div id="pad"><div id="knob"></div></div>

    <div class="rotate">
      <button id="rotateLeft" aria-label="逆时针旋转">&#x21BA; 逆时针</button>
      <button id="rotateRight" aria-label="顺时针旋转">&#x21BB; 顺时针</button>
    </div>

    <div class="speed">
      <label>速度上限 speedScale <span id="speedValue">0.30（%%INITIAL_SPEED%% mm/s）</span></label>
      <input id="speed" type="range" min="0.1" max="1" step="0.05" value="0.3">
    </div>

    <div class="actions">
      <button id="enable" class="enable">Enable Control</button>
      <button id="stop" class="stop">EMERGENCY STOP</button>
    </div>
    <div class="note">安全保障在 ESP32 侧：失联超过 400 ms 自动停止。网页关闭、锁屏、切后台都会先主动发送 Stop。</div>
  </section>
</main>

<script>
  const SEND_INTERVAL_MS = 40;   // 约 25 Hz
  const DEADZONE = 0.08;         // 摇杆死区
  const WEB_MAX_SPEED_MM_S = %%WEB_MAX_SPEED%%; // ESP32 replaces this value from the same C++ constant

  let socket;
  let sequence = 0;
  let enabled = false;
  let isController = false;
  let currentX = 0;
  let currentY = 0;
  let currentRotation = 0;
  let speedScale = 0.3;
  let lastMessageAt = 0;

  const connectionEl = document.querySelector('#connection');
  const roleEl = document.querySelector('#role');
  const robotStateEl = document.querySelector('#robotState');
  const lastMessageEl = document.querySelector('#lastMessage');
  const commandEl = document.querySelector('#command');
  const ackEl = document.querySelector('#ack');
  const enableButton = document.querySelector('#enable');
  const stopButton = document.querySelector('#stop');
  const pad = document.querySelector('#pad');
  const knob = document.querySelector('#knob');
  const speedSlider = document.querySelector('#speed');
  const speedValueEl = document.querySelector('#speedValue');

  function applyDeadzone(value) {
    return Math.abs(value) < DEADZONE ? 0 : value;
  }

  function setRole(controller) {
    isController = controller;
    document.body.classList.toggle('viewer', !controller);
    roleEl.textContent = controller ? '控制者' : '观看者';
    roleEl.className = controller ? 'good' : 'warn';
    enableButton.disabled = !controller;
    stopButton.disabled = !controller;
    if (!controller) setDisabled('Viewer mode');
  }

  function showRobotState(state) {
    robotStateEl.textContent = state;
    robotStateEl.className = state === 'MOVING' ? 'warn' : (state === 'ENABLED' ? 'good' : '');
  }

  function connect() {
    socket = new WebSocket(`ws://${location.hostname}:81/`);
    socket.onopen = () => {
      connectionEl.textContent = 'Connected';
      connectionEl.className = 'good';
    };
    socket.onclose = () => {
      setDisabled('Disconnected');
      setRole(false);
      roleEl.textContent = '--';
      connectionEl.textContent = 'Disconnected';
      connectionEl.className = 'bad';
      setTimeout(connect, 1000);
    };
    socket.onerror = () => socket.close();
    socket.onmessage = event => {
      lastMessageAt = Date.now();
      const message = JSON.parse(event.data);
      if (message.type === 'role') {
        setRole(message.role === 'controller');
      }
      if (message.type === 'state') {
        showRobotState(message.state);
        if (message.state === 'DISABLED' && enabled) {
          setDisabled(message.reason || 'Stopped');
        }
      }
      if (message.type === 'ack') {
        ackEl.textContent = `#${message.sequence} (${message.x}, ${message.y}, r${message.rotation})`;
        if (message.state) showRobotState(message.state);
      }
    };
  }

  // 每 100ms 刷新"距上一条 ESP32 消息过去了多久"。超过 1 秒变红。
  setInterval(() => {
    if (!lastMessageAt) return;
    const age = Date.now() - lastMessageAt;
    lastMessageEl.textContent = `${age} ms ago`;
    lastMessageEl.className = age > 1000 ? 'bad' : (age > 600 ? 'warn' : 'good');
  }, 100);

  function send(object) {
    if (socket && socket.readyState === WebSocket.OPEN) {
      socket.send(JSON.stringify(object));
    }
  }

  function sendDrive() {
    if (!enabled || !isController) return;
    sequence += 1;
    send({
      type: 'drive',
      sequence,
      x: Number(currentX.toFixed(2)),
      y: Number(currentY.toFixed(2)),
      rotation: currentRotation,
      speedScale,
      enabled: true
    });
    commandEl.textContent = `x ${currentX.toFixed(2)}, y ${currentY.toFixed(2)}, r ${currentRotation}`;
  }

  function sendStop(reason) {
    if (!isController) return;
    sequence += 1;
    send({ type: 'stop', sequence, reason });
  }

  function resetKnob() {
    currentX = 0;
    currentY = 0;
    knob.classList.remove('active');
    knob.style.transform = 'translate(-50%, -50%)';
  }

  function setDisabled(reason) {
    enabled = false;
    currentRotation = 0;
    resetKnob();
    commandEl.textContent = 'STOP';
    enableButton.textContent = 'Enable Control';
    enableButton.classList.remove('enabled');
    document.querySelectorAll('.rotate button').forEach(button => button.classList.remove('active'));
    if (reason) robotStateEl.textContent = `DISABLED (${reason})`;
  }

  enableButton.addEventListener('click', () => {
    if (!socket || socket.readyState !== WebSocket.OPEN || !isController) return;
    if (!enabled) {
      // Enable 前要求摇杆在中心（松手状态）。ESP32 侧也会再检查一次。
      if (joystickPointerId !== null || currentX !== 0 || currentY !== 0 || currentRotation !== 0) return;
      enabled = true;
      enableButton.textContent = 'Disable Control';
      enableButton.classList.add('enabled');
      sendDrive();
    } else {
      enabled = false;
      sendStop('User disabled');
      setDisabled('Disabled');
    }
  });

  stopButton.addEventListener('click', () => {
    sendStop('Emergency button');
    setDisabled('Emergency stop');
  });

  speedSlider.addEventListener('input', () => {
    speedScale = Number(speedSlider.value);
    speedValueEl.textContent = `${speedScale.toFixed(2)}（${(speedScale * WEB_MAX_SPEED_MM_S).toFixed(0)} mm/s）`;
  });

  // 摇杆：在圆盘内拖动，数值限制在圆内，带死区。
  let joystickPointerId = null;

  function updateKnob(event) {
    const rect = pad.getBoundingClientRect();
    const radius = rect.width / 2;
    const knobRange = radius - 38; // 旋钮不超出圆盘边缘
    let dx = event.clientX - (rect.left + radius);
    let dy = event.clientY - (rect.top + radius);
    const distance = Math.hypot(dx, dy);
    if (distance > knobRange) {
      dx = dx * knobRange / distance;
      dy = dy * knobRange / distance;
    }
    currentX = applyDeadzone(dx / knobRange);
    currentY = applyDeadzone(-dy / knobRange); // 屏幕Y向下，机器人Y向前
    knob.style.transform = `translate(calc(-50% + ${dx}px), calc(-50% + ${dy}px))`;
    sendDrive();
  }

  pad.addEventListener('pointerdown', event => {
    event.preventDefault();
    if (!enabled || !isController || joystickPointerId !== null) return;
    joystickPointerId = event.pointerId;
    pad.setPointerCapture(event.pointerId);
    knob.classList.add('active');
    updateKnob(event);
  });
  pad.addEventListener('pointermove', event => {
    if (event.pointerId !== joystickPointerId) return;
    event.preventDefault();
    updateKnob(event);
  });
  const releaseJoystick = event => {
    if (event.pointerId !== joystickPointerId) return;
    event.preventDefault();
    joystickPointerId = null;
    resetKnob();
    sendDrive(); // 松手 40ms 内发出零值（远小于 100ms 要求）
  };
  pad.addEventListener('pointerup', releaseJoystick);
  pad.addEventListener('pointercancel', releaseJoystick);

  // 旋转按钮：按住旋转，松手归零。
  [['#rotateLeft', -1], ['#rotateRight', 1]].forEach(([selector, value]) => {
    const button = document.querySelector(selector);
    button.addEventListener('pointerdown', event => {
      event.preventDefault();
      if (!enabled || !isController) return;
      button.setPointerCapture(event.pointerId);
      button.classList.add('active');
      currentRotation = value;
      sendDrive();
    });
    const release = event => {
      event.preventDefault();
      button.classList.remove('active');
      if (!enabled || !isController) return;
      currentRotation = 0;
      sendDrive();
    };
    button.addEventListener('pointerup', release);
    button.addEventListener('pointercancel', release);
  });

  // 心跳：启用时每 40ms 发送当前指令，喂 ESP32 的 400ms 看门狗。
  setInterval(sendDrive, SEND_INTERVAL_MS);
  window.addEventListener('blur', () => { sendStop('Page blur'); setDisabled('Page inactive'); });
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) { sendStop('Page hidden'); setDisabled('Page hidden'); }
  });
  connect();
</script>
</body>
</html>
)HTML";

// ############################################################
// 第 3 部分：通信（原 communication.cpp，逻辑未改）
// 热点、控制网页、WebSocket、指令校验、超时保护、状态机。
// ############################################################

// ---------- 配置 ----------
const char* AP_PASSWORD = "stanchion123";
const uint32_t COMMAND_TIMEOUT_MS = REMOTE_TIMEOUT_MS;  // 失联自动停止
const float DEADZONE = 0.08f;             // 摇杆死区（ESP32 侧最终保障）
const uint32_t STATE_BROADCAST_MS = 500;  // 定期向所有页面广播状态

// ---------- 服务器 ----------
WebServer httpServer(80);
WebSocketsServer webSocket(81);

// ---------- 运行数据 ----------
RobotState state = RobotState::Boot;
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

  emergencyStop(); // Disable outputs before logging or network I/O.
  if (wasActive) {
    Serial.printf("EMERGENCY STOP | reason=%s\n", reason);
  }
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
  if (!motorReady || remoteHasExpired()) {
    stopRobot("Motor fault or remote timeout; enable again");
    return;
  }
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

  if (!refreshRemoteDeadline()) {
    stopRobot("Remote timeout; enable again");
    return;
  }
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
    page.replace("%%WEB_MAX_SPEED%%", String(WEB_MAX_SPEED_MM_S, 2));
    page.replace("%%INITIAL_SPEED%%", String(0.30f * WEB_MAX_SPEED_MM_S, 0));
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
  if (remoteHasExpired()) stopRobot("400 ms independent watchdog");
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

// ############################################################
// 第 4 部分：setup / loop
// ############################################################

void setup() {
  Serial.begin(115200);
  const uint32_t serialWaitStartedAt = millis();
  while (!Serial && millis() - serialWaitStartedAt < 3000) {
    delay(10);
  }

  Serial.println();
  Serial.println("========================================");
  Serial.printf("STANCHION-0%u ROBOT CONTROLLER\n", ROBOT_ID);
  Serial.println("Communication + 3-wheel RMT motor build (FastAccelStepper 2.0.1).");
  Serial.println("========================================");

  motorInterfaceSetup();        // 引脚初始化，驱动器默认 OFF
  communicationSetup(ROBOT_ID); // 热点 / 网页 / WebSocket
}

void loop() {
  // RMT owns the pulse timing. This loop only handles targets and networking.
  if (remoteHasExpired()) stopRobot("400 ms independent watchdog");
  motorInterfaceLoop();
  communicationLoop();
  motorInterfaceLoop();
  delay(1); // Yield to background tasks; does not pause RMT pulses.
}
