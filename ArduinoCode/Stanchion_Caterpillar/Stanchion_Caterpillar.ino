#include <Arduino.h>
#include <esp_arduino_version.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <ArduinoJson.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <WiFi.h>
#include <esp_now.h>

// ============================================================
// Stanchion 机器人控制器 —— 毛毛虫版（Caterpillar）
// 在 Stanchion_Follow_Sync_Map 基础上新增"毛毛虫模式"（小火车式跟随）：
//   队长网页上可以在 Mirror / Caterpillar 两种跟随模式之间切换。
//   Mirror（默认）：和原来一样，2、3 号立刻镜像执行队长的指令。
//   Caterpillar：2 号把队长的指令延迟 N 秒再执行，3 号延迟 2N 秒
//   （N 默认 1 秒，队长页面滑条 0.2~3.0 秒随时可调，拖动即生效）——
//   三台像小火车一样依次沿队长的路线行进（开环复制，路线是
//   平移副本；行进时队伍拉长、停下时收拢，像毛毛虫伸缩）。
// 安全规则：
//   停止包永不延迟（急停收到立刻清队列停车）；
//   模式切换瞬间全体停车清队列；
//   从机 400ms 没收到新广播包 -> 清队列立刻停车（防止队长断电后
//   从机把队列里 1~2 秒的"存货"跑完才停）。
// 电机部分、定位地图部分与 Follow_Sync_Map 完全一致，零改动。
//
// ★ 烧录前只需要改这一行：三台机器人分别写 1、2、3。
//   1 号自动成为队长；2、3 号自动成为从机（开机默认跟随）。
//   注意：ESP-NOW 要求同信道，所以三台热点统一用信道 1。
// ============================================================
const uint8_t ROBOT_ID = 2;

// 依赖库（库管理器安装）：ArduinoJson (v7)、WebSockets (Markus Sattler)
// esp_now 是 ESP32 核心自带的，不用安装。

// ############################################################
// 第 0 部分：所有共用类型 + 跟随同步的共用定义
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

// 步进电机运行状态（主循环斜坡逻辑用；真正发脉冲在硬件定时器中断里）
struct Motor {
  float targetRate = 0.0f;    // signed microsteps/s
  float currentRate = 0.0f;   // signed microsteps/s
  bool logicalForward = true;
  uint32_t lastDirChangeUs = 0;
};

// 通信安全状态机：BOOT -> DISABLED -> ENABLED <-> MOVING；任何异常回到 DISABLED。
enum class RobotState { Boot, Disabled, Enabled, Moving };

// ---------- 跟随同步（ESP-NOW）共用定义 ----------
// 1 号是队长：手机控制它，同时把指令广播出去。2、3 号是从机：默认照做。
const bool IS_LEADER = (ROBOT_ID == 1);

// 广播包格式。魔数用来过滤空中别人的 ESP-NOW 包。
constexpr uint32_t FOLLOW_MAGIC = 0x53544E31;  // "STN1"
struct __attribute__((packed)) FollowPacket {
  uint32_t magic;
  uint32_t bootId;      // 队长每次开机随机生成；变了说明队长重启过，从机要重置序号
  uint32_t sequence;    // 队长广播计数（递增，防乱序/旧包）
  float x;              // 以下与 RobotCommand 同语义（队长已做过死区和限幅）
  float y;
  float rotation;
  float speedScale;
  uint8_t enabled;      // 1 = 执行移动指令，0 = 停止
  uint8_t leaderState;  // 队长当前状态（仅诊断用）
  uint8_t target;       // 0 = 全体镜像；2/3 = 只给那台（地图页定向直行用）
  uint8_t mode;         // 0 = Mirror 立刻执行；1 = Caterpillar 延迟执行（毛毛虫）
  uint16_t delayMs;     // 毛毛虫每台基础延迟（队长滑条当前值；从机算法 = (编号-1)×它）
};

// 位姿回传包（从机 -> 队长，每 500ms 一个）。和 FollowPacket 靠
// "包长度 + 魔数"双重区分：长度不同的包直接走不同分支，互不干扰。
constexpr uint32_t POSE_MAGIC = 0x53544E50;  // "STNP"
struct __attribute__((packed)) PosePacket {
  uint32_t magic;
  uint8_t robotId;    // 2 或 3
  uint8_t state;      // RobotState 枚举值（队长网页显示从机状态用）
  uint8_t following;  // 1 = 正在跟随
  float x;            // mm，从机自己里程计坐标系（开机位置为原点）
  float y;            // mm
  float theta;        // 弧度，逆时针为正（开机朝向为 0）
};
static_assert(sizeof(PosePacket) != sizeof(FollowPacket),
              "两种包长度必须不同，接收端靠长度区分");

// 从机的跟随开关。开机默认跟随；本机网页一旦接管（Enable/急停），
// 自动关闭跟随，必须在网页上手动 Resume Following 才会恢复——
// 防止急停之后机器人又自己听队长的跑起来。
bool followEnabled = !IS_LEADER;
uint32_t followBroadcastSeq = 0;          // 队长：已广播的包数
volatile uint32_t followPacketsSeen = 0;  // 从机：收到的包数（含被拒的）
uint32_t lastFollowSequence = 0;          // 从机：已接受的最新广播序号
uint32_t leaderBootId = 0;                // 从机：记录队长的 bootId
bool espNowReady = false;

// ---------- 毛毛虫模式（新增） ----------
// 每台从机的延迟 = (ROBOT_ID - 1) × 基础延迟：2 号 ×1，3 号 ×2。
// 基础延迟默认 1000ms，队长网页上有滑条可随时调（随广播包下发给从机）。
constexpr uint16_t CATERPILLAR_DELAY_DEFAULT_MS = 1000;
constexpr uint16_t CATERPILLAR_DELAY_MIN_MS = 200;   // 防呆限幅
constexpr uint16_t CATERPILLAR_DELAY_MAX_MS = 3000;
uint16_t caterpillarDelayMs = CATERPILLAR_DELAY_DEFAULT_MS;  // 队长：滑条当前值
uint16_t lastSeenDelayMs = CATERPILLAR_DELAY_DEFAULT_MS;     // 从机：最近收到的值（诊断用）

// 队长的当前跟随模式（网页按钮切换）。从机以收到的包里的 mode 为准。
bool caterpillarMode = false;  // false = Mirror, true = Caterpillar

// 从机的延迟队列（环形缓冲）。只在主循环里读写，不涉及中断/其他任务，
// 不需要加锁。容量按最坏情况算：3 号延迟 = 2 × 3.0s 上限 = 6 秒，
// 6s × 25Hz = 150 条，取 192 留余量（192 × 24 字节 ≈ 4.6KB，内存无压力）。
struct DelayedCommand {
  uint32_t executeAtMs;  // 到这个时刻才执行
  uint32_t sequence;
  float x, y, rotation, speedScale;
};
constexpr uint16_t DELAY_QUEUE_SIZE = 192;
DelayedCommand delayQueue[DELAY_QUEUE_SIZE];
uint16_t delayQueueCount = 0;  // 当前存了几条
uint16_t delayQueueHead = 0;   // 最老一条的位置
uint32_t lastFollowArrivalMs = 0;  // 最近一次收到有效跟随包的时间（到包看门狗用）
uint8_t lastSeenMode = 0;          // 从机记录的队长模式（变化时清队列停车）

void delayQueueClear() {
  delayQueueCount = 0;
  delayQueueHead = 0;
}

// ############################################################
// 第 1 部分：三轮万向轮电机（与 Diagnostic 版完全一致，零改动；
// 仅 STATUS 指令末尾多打一行跟随统计）
// ============================================================
// THREE NEMA17 OMNI-WHEEL CONTROLLER (XIAO ESP32-S3)
// STEP pulses are generated by a hardware GPTimer interrupt with
// per-motor phase accumulators (DDS). Ramping stays in the main loop.
// NO stepper library, NO UART driver setup.
// USB serial: 115200, newline. External 12V to each driver's VM/GND.
// Frame (top view): +X right, +Y forward, +omega CCW in rad/s.
// Velocities are commands, not measured speeds (open-loop).
// ############################################################

constexpr uint8_t MOTOR_COUNT = 3;
//wendy版本
constexpr uint8_t STEP_PINS[MOTOR_COUNT] = {D1, D8, D3};
constexpr uint8_t DIR_PINS[MOTOR_COUNT]  = {D0, D9, D4};
//shaung版本
// constexpr uint8_t STEP_PINS[MOTOR_COUNT] = {D1, D3, D8};
// constexpr uint8_t DIR_PINS[MOTOR_COUNT]  = {D0, D4, D9};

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
constexpr float WHEEL_CENTER_DISTANCE_MM = 253.66f;
constexpr float WHEEL_RADIUS_MM[MOTOR_COUNT] = {29.0f, 29.0f, 29.0f};
constexpr float GEAR_RATIO[MOTOR_COUNT] = {1.0f, 1.0f, 1.0f};
constexpr float SPEED_GAIN[MOTOR_COUNT] = {1.0f, 1.0f, 1.0f};

constexpr uint32_t FULL_STEPS_PER_REV = 200;
constexpr uint32_t MICROSTEPS = 8; // Must match driver settings
constexpr float MAX_MOTOR_RPM = 180.0f;
constexpr float START_RPM = 2.0f;
constexpr float ACCEL_REV_PER_SEC2 = 1.0f; // Diagnostic: gentler acceleration
constexpr uint32_t DIR_SETTLE_US = 15;
constexpr uint32_t DRIVER_ENABLE_SETTLE_US = 2000;
constexpr float TARGET_DEADBAND_STEPS_S = 0.5f;

// ---- 硬件定时器脉冲发生器（GPTimer + 相位累加器）参数 ----
// 中断每 25 µs 触发一次；每个电机一个 32 位相位累加器，每次中断
// 加上与速度成正比的增量，累加器溢出就发一个 STEP。
// 平均频率精确等于目标速度，单步抖动最多一个 tick（25 µs）。
constexpr uint32_t STEP_TIMER_HZ = 40000;  // 25 µs/tick（最高 4800 步/秒时每步约 8 tick）
constexpr double PHASE_INC_PER_STEP_S = 4294967296.0 / STEP_TIMER_HZ;  // 2^32 / tick 频率
constexpr uint32_t RAMP_INTERVAL_MS = 5;   // 主循环加减速斜坡的更新周期

constexpr float PI2 = 6.2831853071795864769f;
constexpr float SQRT3 = 1.7320508075688772f;
constexpr float CENTER_TO_WHEEL_MM = WHEEL_CENTER_DISTANCE_MM / SQRT3;
constexpr float STEPS_PER_REV = float(FULL_STEPS_PER_REV * MICROSTEPS);
constexpr float START_STEPS_S = STEPS_PER_REV * START_RPM / 60.0f;
constexpr float MAX_STEPS_S = STEPS_PER_REV * MAX_MOTOR_RPM / 60.0f;
constexpr float ACCEL_STEPS_S2 = STEPS_PER_REV * ACCEL_REV_PER_SEC2;
// 车体加速度（由电机加速度折算成 mm/s²），用于三轮比例同步的斜坡
constexpr float BODY_ACCEL_MM_S2 = ACCEL_REV_PER_SEC2 * PI2 * WHEEL_RADIUS_MM[0];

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

// ---- 与中断共享的数据 ----
// volatile + 32 位对齐，在 ESP32 上单次读写是原子的，主循环和中断可安全共享。
// DRAM_ATTR 确保数据在内存而非 flash（flash 被占用的瞬间中断去读 flash 会崩溃）。
hw_timer_t* stepTimer = nullptr;
DRAM_ATTR volatile uint32_t stepPhaseInc[MOTOR_COUNT] = {0, 0, 0};   // 每 tick 的相位增量
DRAM_ATTR volatile uint32_t stepPhaseAcc[MOTOR_COUNT] = {0, 0, 0};   // 相位累加器
DRAM_ATTR volatile uint32_t stepPulsesSent[MOTOR_COUNT] = {0, 0, 0}; // 诊断计数
DRAM_ATTR volatile bool stepGenEnabled = false;
DRAM_ATTR uint8_t stepPinsIsr[MOTOR_COUNT] = {0, 0, 0};  // setup 时从 STEP_PINS 拷贝

// 中断服务程序：只做整数加法和发脉冲，无浮点、无打印，单次约 1~2 µs。
void IRAM_ATTR onStepTimer() {
  if (!stepGenEnabled) return;
  bool pulsed[MOTOR_COUNT];
  bool any = false;
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    pulsed[i] = false;
    const uint32_t inc = stepPhaseInc[i];
    if (inc == 0) continue;
    const uint32_t before = stepPhaseAcc[i];
    const uint32_t after = before + inc;
    stepPhaseAcc[i] = after;
    if (after < before) {  // 溢出 = 该发一步
      digitalWrite(stepPinsIsr[i], HIGH);
      pulsed[i] = true;
      any = true;
    }
  }
  if (any) {
    delayMicroseconds(1);  // TMC2209 要求 STEP 高电平 >100 ns，1 µs 足够
    for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
      if (pulsed[i]) {
        digitalWrite(stepPinsIsr[i], LOW);
        ++stepPulsesSent[i];
      }
    }
  }
}

bool driversEnabled = false;
float vxCommand = 0, vyCommand = 0, omegaCommand = 0;
// 斜坡的目标值与当前值（车体速度空间）。加减速在这一层做，
// 三个分量按同一比例推进，三个轮子的速度比例才能全程保持正确。
float targetVx = 0, targetVy = 0, targetOmega = 0;
float rampVx = 0, rampVy = 0, rampOmega = 0;

// ---- 航位推算（里程计，新增）----
// 把斜坡后的车体速度随时间积分，得到估算位姿。开机位置为原点、
// 开机朝向为 +Y（theta=0）。开环估算：打滑/轮径差会累积漂移。
float poseX_mm = 0.0f, poseY_mm = 0.0f, poseTheta_rad = 0.0f;
uint32_t lastMoveMs = 0;
char line[90];
uint8_t lineLength = 0;

void disableMotors() {
  stepGenEnabled = false;  // 先停中断发脉冲，再断使能
  digitalWrite(ENABLE_PIN, HIGH);
  driversEnabled = false;
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    m[i].targetRate = 0;
    m[i].currentRate = 0;
    stepPhaseInc[i] = 0;
    stepPhaseAcc[i] = 0;
    digitalWrite(STEP_PINS[i], LOW);
  }
  vxCommand = vyCommand = omegaCommand = 0;
  targetVx = targetVy = targetOmega = 0;
  rampVx = rampVy = rampOmega = 0;
}

void enableMotors() {
  if (driversEnabled) return;
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    digitalWrite(STEP_PINS[i], LOW);
    stepPhaseInc[i] = 0;
    stepPhaseAcc[i] = 0;
  }
  digitalWrite(ENABLE_PIN, LOW);
  delayMicroseconds(DRIVER_ENABLE_SETTLE_US);
  driversEnabled = true;
  stepGenEnabled = true;  // 使能稳定后才允许中断发脉冲
}

void setBodyVelocity(float vx, float vy, float omega) {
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
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) m[i].targetRate = proposed[i] * scale;  // 仅供 STATUS 显示
  // 真正的斜坡目标是限幅后的"车体速度"，由 updateMotorRamps 比例同步地逼近。
  targetVx = vx * scale;
  targetVy = vy * scale;
  targetOmega = omega * scale;
  vxCommand = vx;
  vyCommand = vy;
  omegaCommand = omega;
  lastMoveMs = millis();
  if (vx != 0 || vy != 0 || omega != 0) enableMotors();

  // 日志限流：摇杆拖动时指令高频变化，每条都打印会拖慢主循环、
  // 造成 STEP 脉冲迟到（轮子一卡一卡）。最多每 500ms 打一行。
  static uint32_t lastBodyPrintMs = 0;
  if ((uint32_t)(millis() - lastBodyPrintMs) >= 500) {
    lastBodyPrintMs = millis();
    Serial.printf("BODY vx=%.1f vy=%.1f omega=%.3f | wheel steps/s: %.1f %.1f %.1f\n",
                  vx, vy, omega, m[0].targetRate, m[1].targetRate, m[2].targetRate);
    if (scale < 1.0f) Serial.printf("Limit applied: all speeds scaled by %.3f\n", scale);
  }
}

// 主循环的"慢逻辑"：车体速度斜坡 + 三轮速率换算 + DIR 切换。
// 关键设计：加减速在"车体速度空间"做直线逼近，三个分量按同一比例推进，
// 任意时刻三个轮子的速度比例都与目标一致。若让每个轮子独立加速，
// 加速过程中三轮速度之和不为零，起步/刹车就会出现多余的自转（歪头）。
void updateMotorRamps() {
  static uint32_t lastRampMs = 0;
  const uint32_t now = millis();
  const uint32_t elapsed = now - lastRampMs;
  if (elapsed < RAMP_INTERVAL_MS) return;
  lastRampMs = now;
  if (!driversEnabled) return;
  // 按实际流逝时间积分（上限 50 ms，防止异常长的停顿造成速度跳变）
  const float dt = fminf((float)elapsed, 50.0f) / 1000.0f;

  // 1) 车体速度向目标直线逼近（角速度乘轮心距，折算成 mm/s 统一量纲）
  const float ex = targetVx - rampVx;
  const float ey = targetVy - rampVy;
  const float ew = (targetOmega - rampOmega) * CENTER_TO_WHEEL_MM;
  const float errNorm = sqrtf(ex * ex + ey * ey + ew * ew);
  const float maxStep = BODY_ACCEL_MM_S2 * dt;
  if (errNorm <= maxStep) {
    rampVx = targetVx;
    rampVy = targetVy;
    rampOmega = targetOmega;
  } else {
    const float k = maxStep / errNorm;
    rampVx += ex * k;
    rampVy += ey * k;
    rampOmega += (ew * k) / CENTER_TO_WHEEL_MM;
  }

  // 1.5) 航位推算（新增，只读速度不写电机变量）：
  // 机体坐标 x 右 / y 前，theta 逆时针为正；用半步角度（中点法）稍微提高精度。
  {
    const float thMid = poseTheta_rad + 0.5f * rampOmega * dt;
    const float c = cosf(thMid), s = sinf(thMid);
    poseX_mm += (rampVx * c - rampVy * s) * dt;
    poseY_mm += (rampVx * s + rampVy * c) * dt;
    poseTheta_rad += rampOmega * dt;
    if (poseTheta_rad > PI) poseTheta_rad -= PI2;        // 归一化到 ±180°
    else if (poseTheta_rad < -PI) poseTheta_rad += PI2;  // 保持浮点精度
  }

  // 2) 由当前车体速度投影出每个轮子的步进速率（与 setBodyVelocity 同一套公式）
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    const float a = DRIVE_ANGLE_DEG[i] * (PI / 180.0f);
    const float tx = cosf(a), ty = sinf(a);
    const float wheelLinearMMs = tx * (rampVx - rampOmega * WHEEL_Y_MM[i])
                               + ty * (rampVy + rampOmega * WHEEL_X_MM[i]);
    float rate = wheelLinearMMs / (PI2 * WHEEL_RADIUS_MM[i])
                 * GEAR_RATIO[i] * STEPS_PER_REV * SPEED_GAIN[i];
    if (fabsf(rate) < TARGET_DEADBAND_STEPS_S) rate = 0.0f;
    m[i].currentRate = rate;

    // 3) 方向切换：直线逼近保证符号翻转只发生在该轮速度过零附近，
    //    此时脉冲间隔很长，先停一个周期再切 DIR 是安全的。
    if (rate != 0.0f) {
      const bool forward = rate > 0.0f;
      if (forward != m[i].logicalForward) {
        stepPhaseInc[i] = 0;  // 本周期不发脉冲，先切方向
        digitalWrite(DIR_PINS[i], (forward != INVERT_DIRECTION[i]) ? HIGH : LOW);
        m[i].logicalForward = forward;
        m[i].lastDirChangeUs = micros();
        continue;  // 下个周期再发脉冲（5 ms 远大于 DIR 建立时间）
      }
    }
    stepPhaseInc[i] = (uint32_t)(fabsf(rate) * PHASE_INC_PER_STEP_S);
  }
}

void printHelp() {
  Serial.println("V vx vy omega : mm/s, mm/s, rad/s. Example: V 0 30 0");
  Serial.println("P angle speed : degrees and mm/s. Example: P 45 30");
  Serial.println("ROT omega     : rad/s. Example: ROT 0.2");
  Serial.println("STOP / S      : smooth stop, motor holds torque");
  Serial.println("OFF / X       : immediate disable/release");
  Serial.println("STATUS        : target/current step rates and ISR pulse counters");
  Serial.println("RESETSTATS    : reset ISR pulse counters");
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
      Serial.printf("M%d: target=%+.1f current=%+.1f steps/s, ISR pulses=%lu\n",
                    i + 1, m[i].targetRate, m[i].currentRate,
                    (unsigned long)stepPulsesSent[i]);
    }
    Serial.println("Note: STEP pulses come from the hardware timer ISR; counters are not measured RPM.");
    // 估算位姿（新增）
    Serial.printf("Odometry: x=%+.0f mm, y=%+.0f mm, theta=%+.1f deg (estimated, drifts)\n",
                  poseX_mm, poseY_mm, poseTheta_rad * 180.0f / PI);
    // 跟随同步统计（新增）
    if (IS_LEADER) {
      Serial.printf("Follow sync: LEADER, broadcasts sent=%lu, mode=%s\n",
                    (unsigned long)followBroadcastSeq,
                    caterpillarMode ? "CATERPILLAR" : "MIRROR");
    } else {
      Serial.printf("Follow sync: %s, packets seen=%lu, accepted seq=%lu\n",
                    followEnabled ? "ON" : "OFF",
                    (unsigned long)followPacketsSeen,
                    (unsigned long)lastFollowSequence);
      Serial.printf("Caterpillar: delay=%lu ms (base %u x %u), queue depth=%u, last seen mode=%s\n",
                    (unsigned long)((uint32_t)(ROBOT_ID - 1) * lastSeenDelayMs),
                    (unsigned)lastSeenDelayMs, (unsigned)(ROBOT_ID - 1),
                    (unsigned)delayQueueCount,
                    lastSeenMode ? "CATERPILLAR" : "MIRROR");
    }
  } else if (!strcasecmp(cmd, "RESETSTATS")) {
    for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
      stepPulsesSent[i] = 0;
    }
    Serial.println("ISR pulse counters reset");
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
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    digitalWrite(STEP_PINS[i], LOW);
    pinMode(STEP_PINS[i], OUTPUT);
    // Logical forward means traction direction defined above.
    m[i].logicalForward = true;
    digitalWrite(DIR_PINS[i], !INVERT_DIRECTION[i] ? HIGH : LOW);
    pinMode(DIR_PINS[i], OUTPUT);
    m[i].lastDirChangeUs = micros();
  }
  lastMoveMs = millis();

  // 把 STEP 引脚号拷贝进内存数组供中断使用，然后启动 40 kHz 硬件定时器。
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) stepPinsIsr[i] = STEP_PINS[i];
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
  stepTimer = timerBegin(1000000);  // 1 MHz 计数基准（Arduino-ESP32 核心 3.x API）
  timerAttachInterrupt(stepTimer, &onStepTimer);
  timerAlarm(stepTimer, 1000000 / STEP_TIMER_HZ, true, 0);  // 每 25 µs 触发，自动重载
#else
  stepTimer = timerBegin(0, 80, true);  // 80 MHz / 80 = 1 MHz（核心 2.x API）
  timerAttachInterrupt(stepTimer, &onStepTimer, true);
  timerAlarmWrite(stepTimer, 1000000 / STEP_TIMER_HZ, true);
  timerAlarmEnable(stepTimer);
#endif

  Serial.println("Hardware-timer STEP generation (40 kHz ISR), ready (drivers OFF)");
  Serial.printf("Wheel-center distance: %.2f mm | center-to-wheel: %.2f mm\n",
                WHEEL_CENTER_DISTANCE_MM, CENTER_TO_WHEEL_MM);
  printHelp();
  Serial.printf("Web rotation calibration reversed: %s\n", REVERSE_WEB_ROTATION ? "YES" : "NO");
}

// 网页/跟随指令 -> 车体速度 -> 原来的 setBodyVelocity()。约 25 Hz 调用一次。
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
  // 指令每 40 ms 重发一次（心跳）。数值没变就不重复计算/打印。
  if (vx == vxCommand && vy == vyCommand && omega == omegaCommand) return;
  setBodyVelocity(vx, vy, omega);
}

// 断线 / 400 ms 超时 / 急停按钮 / 锁屏：立即断使能（= 串口 OFF 指令）。可重复调用。
void emergencyStop() {
  const bool wasEnabled = driversEnabled;
  disableMotors();
  if (wasEnabled) Serial.println("Drivers OFF (emergency stop)");
}

// 原万向轮 loop()：发 STEP + 读 USB 串口指令（指令完全不变）
void motorInterfaceLoop() {
  updateMotorRamps();
  // Only consume a few USB characters at a time.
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
// 第 2 部分：控制网页（在原版基础上新增 Sync 状态行和从机的
// Follow 开关按钮。%%ROBOT_ID%% 等占位符发送时被替换。）
// ############################################################

// 网页字符串在 web_pages.h（控制页 PAGE_HTML + 地图页 MAP_PAGE_HTML）。
// 注意：不要把它们搬回 .ino——Arduino 预处理器会误解析 raw string
// 里的 JS，造成 "function does not name a type" 编译错误。
#include "web_pages.h"

// ############################################################
// 第 2.5 部分：独立地图页面（http://192.168.4.1/map）
// 控制页保持原版一屏布局；地图、Set Formation、直行按钮都在这里。
// 本页也是一个普通 WebSocket 客户端，受同样的单控制者规则约束：
// 第一个连上的设备是 Controller（直行按钮可用），其余是 Viewer（只看）。
// ############################################################

// （MAP_PAGE_HTML 字符串本体在 web_pages.h 里，理由见上面 include 处。）

// ############################################################
// 第 3 部分：通信 + 跟随同步
// 热点、控制网页、WebSocket、指令校验、超时保护、状态机（原逻辑不变），
// 新增：ESP-NOW 广播（队长）/ 接收（从机）、从机接管规则、Follow 开关。
// ############################################################

// ---------- 配置 ----------
const char* AP_PASSWORD = "stanchion123";
const uint32_t COMMAND_TIMEOUT_MS = 400;  // 失联自动停止（本机网页和跟随包共用）
const float DEADZONE = 0.08f;             // 摇杆死区（ESP32 侧最终保障）
const uint32_t STATE_BROADCAST_MS = 500;  // 定期向所有页面广播状态
// ESP-NOW 要求所有机器人同信道，三台热点统一用信道 1。
// （控制流量很小，三个热点同信道没有问题；原来的 1/6/11 错开作废。）
const uint8_t AP_CHANNEL = 1;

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
// 地图页连上后发 hello 自报身份，被标记为 observer：
// 永远不占控制位，手机控制页随时可以连上拿到 Controller。
bool observerClient[WEBSOCKETS_SERVER_CLIENT_MAX] = {false};

// ---------- 跟随同步运行数据 ----------
// 接收回调跑在 Wi-Fi 任务里，主循环在另一个任务，用自旋锁保护拷贝。
const uint8_t FOLLOW_BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
portMUX_TYPE followMux = portMUX_INITIALIZER_UNLOCKED;
FollowPacket pendingFollowPacket;
volatile bool followPacketPending = false;
uint32_t myBootId = 0;  // 队长开机时随机生成

// ---------- 位姿回传/汇总（新增） ----------
constexpr uint32_t POSE_SEND_MS = 500;  // 从机回传位姿的周期
constexpr uint32_t POSE_WEB_MS = 300;   // 向网页广播位姿 JSON 的周期
constexpr uint32_t POSE_STALE_MS = 2000; // 超过这个时间没收到从机位姿 = 离线

// 队长收集到的从机位姿（下标 = robotId-1，只用 [1]、[2]）。
// 接收回调跑在 Wi-Fi 任务里，和跟随包一样用自旋锁保护拷贝。
struct FollowerPose {
  float x, y, theta;
  uint8_t state;
  uint8_t following;
  uint32_t lastSeenMs;
  bool ever;  // 是否收到过至少一个包
};
portMUX_TYPE poseMux = portMUX_INITIALIZER_UNLOCKED;
FollowerPose followerPoses[3];  // 全局零初始化，ever 默认 false
uint32_t lastPoseSentMs = 0;    // 从机：上次 ESP-NOW 回传时间
uint32_t lastPoseWebMs = 0;     // 上次向网页广播位姿 JSON 的时间

const char* stateName(RobotState value) {
  switch (value) {
    case RobotState::Boot: return "BOOT";
    case RobotState::Disabled: return "DISABLED";
    case RobotState::Enabled: return "ENABLED";
    case RobotState::Moving: return "MOVING";
  }
  return "UNKNOWN";
}

const char* followModeName() {
  if (IS_LEADER) return "LEADER";
  return followEnabled ? "ON" : "OFF";
}

void broadcastState(const char* reason) {
  char message[224];
  // ctl = 当前是否有控制页占着控制位（地图页据此启用/禁用直行按钮）。
  // mode = 跟随模式（队长网页的 Mirror/Caterpillar 按钮显示用）。
  snprintf(
      message,
      sizeof(message),
      "{\"type\":\"state\",\"state\":\"%s\",\"reason\":\"%s\",\"follow\":\"%s\","
      "\"ctl\":%s,\"mode\":\"%s\",\"delay\":%u}",
      stateName(state),
      reason,
      followModeName(),
      controllerClient >= 0 ? "true" : "false",
      (IS_LEADER ? caterpillarMode : (lastSeenMode == 1)) ? "CATERPILLAR"
                                                          : "MIRROR",
      (unsigned)(IS_LEADER ? caterpillarDelayMs : lastSeenDelayMs));
  webSocket.broadcastTXT(message);
}

void setState(RobotState next, const char* reason) {
  if (state == next) return;
  state = next;
  Serial.printf("STATE -> %s | reason=%s\n", stateName(next), reason);
  broadcastState(reason);
}

// 队长专用：把当前指令广播给从机。driveEnabled=false 表示"停止"包。
void broadcastFollowCommand(bool driveEnabled) {
  if (!IS_LEADER || !espNowReady) return;
  FollowPacket packet;
  packet.magic = FOLLOW_MAGIC;
  packet.bootId = myBootId;
  packet.sequence = ++followBroadcastSeq;
  packet.x = driveEnabled ? latestCommand.x : 0.0f;
  packet.y = driveEnabled ? latestCommand.y : 0.0f;
  packet.rotation = driveEnabled ? latestCommand.rotation : 0.0f;
  packet.speedScale = latestCommand.speedScale;
  packet.enabled = driveEnabled ? 1 : 0;
  packet.leaderState = (uint8_t)state;
  packet.target = 0;  // 发给全体从机
  packet.mode = caterpillarMode ? 1 : 0;  // 从机按这个字段决定立刻执行还是延迟
  packet.delayMs = caterpillarDelayMs;    // 滑条当前值随包下发
  esp_now_send(FOLLOW_BROADCAST_MAC, (const uint8_t*)&packet, sizeof(packet));
}

// 队长专用：定向直行包（地图页的 Hold R2 / Hold R3 按钮）。
// 只有 target 那台从机会执行，其余忽略。与镜像包共用同一序号流。
void sendTargetedStraight(uint8_t target, float y, bool driveEnabled) {
  if (!IS_LEADER || !espNowReady) return;
  FollowPacket packet;
  packet.magic = FOLLOW_MAGIC;
  packet.bootId = myBootId;
  packet.sequence = ++followBroadcastSeq;
  packet.x = 0.0f;                        // 严格直行：只有 y 分量
  packet.y = driveEnabled ? y : 0.0f;
  packet.rotation = 0.0f;
  packet.speedScale = 0.3f;               // 直行固定 0.3 档
  packet.enabled = driveEnabled ? 1 : 0;
  packet.leaderState = (uint8_t)state;
  packet.target = target;
  packet.mode = 0;  // 定向直行是标定用的，永远立刻执行，不参与毛毛虫延迟
  packet.delayMs = caterpillarDelayMs;
  esp_now_send(FOLLOW_BROADCAST_MAC, (const uint8_t*)&packet, sizeof(packet));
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

  // 队长停了，从机必须马上停：连发 3 遍停止包（宁可重复，不能丢）。
  // 即使 3 遍全丢，从机还有自己的 400ms 失联兜底。
  if (IS_LEADER) {
    for (uint8_t k = 0; k < 3; ++k) broadcastFollowCommand(false);
  }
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
// 地图页（observer）永远跳过，不参与控制权分配。
void assignNextController() {
  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i++) {
    if (observerClient[i]) continue;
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

// 校验 + 死区 + 状态机 + 下发电机。
// 本机网页指令（handleDrive）和队长的跟随包（followSyncLoop）共用这一套，
// 所以从机自动继承全部安全规则：回中才能 Enable、失联超时、重启默认 Disabled。
// 返回 false 表示被拒绝（Disabled 状态下摇杆不在中心，不允许 Enable）。
bool processDriveCommand(uint32_t sequence, float rawX, float rawY,
                         float rawRotation, float rawSpeedScale) {
  const float x = applyDeadzone(constrain(rawX, -1.0f, 1.0f));
  const float y = applyDeadzone(constrain(rawY, -1.0f, 1.0f));
  const float rotation = applyDeadzone(constrain(rawRotation, -1.0f, 1.0f));
  const float speedScale = constrain(rawSpeedScale, 0.0f, 1.0f);
  const bool isZeroMotion = x == 0.0f && y == 0.0f && rotation == 0.0f;

  // 状态机：DISABLED 时只接受"摇杆在中心"的指令作为 Enable。
  if (state == RobotState::Disabled || state == RobotState::Boot) {
    if (!isZeroMotion) {
      // 限流：从机重启后如果队长正在移动，每个跟随包（25Hz）都会走到这里，
      // 不限流会刷爆串口。每秒最多提示一次；队长回零后从机自动 Enable。
      static uint32_t lastRejectPrintMs = 0;
      if ((uint32_t)(millis() - lastRejectPrintMs) >= 1000) {
        lastRejectPrintMs = millis();
        Serial.println("Rejected: enable requires centered joystick");
        broadcastState("Center joystick, then enable");
      }
      return false;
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
  return true;
}

void handleDrive(uint8_t client, JsonDocument& document, uint32_t sequence) {
  const bool applied = processDriveCommand(
      sequence,
      document["x"] | 0.0f,
      document["y"] | 0.0f,
      document["rotation"] | 0.0f,
      document["speedScale"] | 0.0f);
  if (!applied) return;

  // 队长：指令生效后立刻广播给从机（约 25Hz，兼作从机的心跳）。
  if (IS_LEADER) broadcastFollowCommand(true);

  // ack 限流：每条指令都回 ack 会增加 Wi-Fi 发送负担，挤占 STEP 脉冲时间。
  // 网页上的 "ESP32 ack" 只是显示用，每 250ms 回一次足够。
  static uint32_t lastAckAtMs = 0;
  if ((uint32_t)(millis() - lastAckAtMs) >= 250) {
    lastAckAtMs = millis();
    sendAck(client, latestCommand);
  }
}

void handleWebSocketEvent(uint8_t client, WStype_t type, uint8_t* payload, size_t length) {
  if (type == WStype_CONNECTED) {
    Serial.printf("WebSocket client %u connected\n", client);
    observerClient[client] = false;  // 新连接默认不是地图页，等 hello 自报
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
    observerClient[client] = false;
    if (controllerClient == client) {
      stopRobot("Controller disconnected");
      assignNextController();
    }
    return;
  }

  if (type != WStype_TEXT) {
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

  // 地图页自报身份：标记为 observer，永远不占控制位。
  // （连接瞬间可能已被自动分配成控制者——此时让出并转交给其他控制页。）
  if (strcmp(messageType, "hello") == 0) {
    const char* who = document["client"] | "";
    if (strcmp(who, "map") == 0 && !observerClient[client]) {
      observerClient[client] = true;
      if (controllerClient == client) {
        controllerClient = -1;
        assignNextController();  // 没有其他控制页就空置，等下一个连上
      }
      webSocket.sendTXT(client, "{\"type\":\"role\",\"role\":\"observer\"}");
      broadcastState("Map connected");
      Serial.printf("Client %u is a map observer\n", client);
    }
    return;
  }

  // 地图页的定向直行按钮。target == 本机 -> 本机执行；
  // 队长收到 target 2/3 -> 转成定向 ESP-NOW 包，只有那台从机执行。
  // 门控：有控制页占着控制位时拒绝（防两路指令打架）；控制位空闲时
  // 接受地图页的直行。不做 sequence 去重——WebSocket 走 TCP，单连接
  // 内消息不会乱序，而跨客户端的序号本来就不可比。
  // 注意：本机直行不广播镜像包——直行校验一次只动一台车。
  if (strcmp(messageType, "straight") == 0) {
    if (controllerClient >= 0 && controllerClient != client) {
      static uint32_t lastStraightRejectMs = 0;
      if ((uint32_t)(millis() - lastStraightRejectMs) >= 1000) {
        lastStraightRejectMs = millis();
        Serial.println("Straight rejected: a controller page is connected");
      }
      return;
    }
    const uint8_t target = document["target"] | 0;
    const bool stopFlag = document["stop"] | false;
    const float y = document["y"] | 0.0f;
    if (target == robotId) {
      // 从机上本机直行 = 本地接管，关闭跟随（与 drive/stop 同一规则）。
      if (!IS_LEADER && followEnabled) {
        followEnabled = false;
        Serial.println("Local straight took over control; follow OFF");
        broadcastState("Local takeover");
      }
      if (stopFlag) {
        latestCommand.sequence = sequence;
        stopRobot("Straight released");
      } else {
        processDriveCommand(sequence, 0.0f, y, 0.0f, 0.3f);
      }
    } else if (IS_LEADER && target >= 2 && target <= 3) {
      if (stopFlag) {
        // 和急停同样的纪律：停止包连发 3 遍，宁可重复不能丢。
        for (uint8_t k = 0; k < 3; ++k) sendTargetedStraight(target, 0.0f, false);
      } else {
        sendTargetedStraight(target, y, true);
      }
    }
    return;
  }

  // 其余消息（follow / drive / stop）维持单控制者规则：非控制者一律拒绝。
  if (controllerClient != client) {
    Serial.printf("Rejected message from non-controller client %u\n", client);
    sendRole(client, false);
    return;
  }

  // 拒绝重复或过期的 sequence（乱序/迟到的旧指令）。
  if (sequence <= lastSequence) {
    Serial.printf("Rejected stale sequence: %lu\n", static_cast<unsigned long>(sequence));
    return;
  }
  lastSequence = sequence;

  // 队长专用：网页上的 Mirror/Caterpillar 模式开关（热切换，不停车）。
  // 队长照常开；从机收到新 mode 的包会清掉旧队列：
  //   切入 Caterpillar：从机平滑停 1~2 秒等时间差建立，到点自动接上；
  //   切回 Mirror：从机立刻跳到当前指令（有加速度斜坡兜底）。
  if (strcmp(messageType, "caterpillar") == 0) {
    if (IS_LEADER) {
      const bool on = document["on"] | false;
      if (on != caterpillarMode) {
        caterpillarMode = on;
        Serial.printf("Follow mode: %s (hot switch)\n", on ? "CATERPILLAR" : "MIRROR");
        broadcastState(on ? "Caterpillar mode" : "Mirror mode");
      }
    }
    return;
  }

  // 队长专用：毛毛虫延迟滑条（每台基础延迟，毫秒）。随广播包下发给从机，
  // 拖动即生效不停车：调大时从机短暂"喂零"等待后接上；调小时在旧存货
  // 排完后（最多一个旧延迟的时间）过渡到新节奏。两端都限幅防呆。
  if (strcmp(messageType, "cdelay") == 0) {
    if (IS_LEADER) {
      const int ms = document["ms"] | (int)CATERPILLAR_DELAY_DEFAULT_MS;
      const uint16_t clamped = (uint16_t)constrain(
          ms, (int)CATERPILLAR_DELAY_MIN_MS, (int)CATERPILLAR_DELAY_MAX_MS);
      if (clamped != caterpillarDelayMs) {
        caterpillarDelayMs = clamped;
        Serial.printf("Caterpillar delay: %u ms per robot\n", caterpillarDelayMs);
        broadcastState("Delay changed");
      }
    }
    return;
  }

  // 从机专用：网页上的 Follow 开关。开启前先停车（安全基线），
  // 之后队长的"摇杆回中"指令会让从机自动重新 Enable。
  if (strcmp(messageType, "follow") == 0) {
    if (!IS_LEADER) {
      const bool on = document["on"] | false;
      stopRobot(on ? "Follow resuming" : "Follow OFF");
      followEnabled = on;
      Serial.printf("Follow %s via web page\n", on ? "ON" : "OFF");
      broadcastState(on ? "Following leader" : "Follow OFF");
    }
    return;
  }

  // 从机安全规则：本机网页发来的任何控制消息（Enable/驾驶/急停）
  // 都会接管控制并关闭跟随，防止"人想停、队长包又让它跑"的打架。
  // 想恢复跟随必须在网页上点 Resume Following。
  if (!IS_LEADER && followEnabled &&
      (strcmp(messageType, "drive") == 0 || strcmp(messageType, "stop") == 0)) {
    followEnabled = false;
    Serial.println("Local page took over control; follow OFF");
    broadcastState("Local takeover");
  }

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

// ---------- 跟随同步：ESP-NOW 收发 ----------

// 接收处理（跑在 Wi-Fi 任务）：只验证、拷贝、置标志，保持短快，
// 和 WebSocket 回调同一纪律——绝不在这里做电机逻辑或打印。
// 两种包按"长度 + 魔数"区分：
//   FollowPacket（队长 -> 从机的指令）：从机处理；
//   PosePacket（从机 -> 队长的位姿）：队长处理，其余机器人忽略。
void handleEspNowBytes(const uint8_t* data, int len) {
  if (len == (int)sizeof(FollowPacket)) {
    if (IS_LEADER) return;  // 队长不执行自己的指令包（正常也收不到）
    FollowPacket packet;
    memcpy(&packet, data, sizeof(packet));
    if (packet.magic != FOLLOW_MAGIC) return;
    followPacketsSeen = followPacketsSeen + 1;
    portENTER_CRITICAL(&followMux);
    pendingFollowPacket = packet;
    followPacketPending = true;
    portEXIT_CRITICAL(&followMux);
    return;
  }
  if (len == (int)sizeof(PosePacket)) {
    if (!IS_LEADER) return;  // 从机之间互相听到的位姿包直接忽略
    PosePacket packet;
    memcpy(&packet, data, sizeof(packet));
    if (packet.magic != POSE_MAGIC) return;
    if (packet.robotId < 2 || packet.robotId > 3) return;
    portENTER_CRITICAL(&poseMux);
    FollowerPose& slot = followerPoses[packet.robotId - 1];
    slot.x = packet.x;
    slot.y = packet.y;
    slot.theta = packet.theta;
    slot.state = packet.state;
    slot.following = packet.following;
    slot.lastSeenMs = millis();
    slot.ever = true;
    portEXIT_CRITICAL(&poseMux);
  }
}

// 主循环里处理收到的跟随包（从机专用）。
void followSyncLoop() {
  if (IS_LEADER || !followPacketPending) return;

  FollowPacket packet;
  portENTER_CRITICAL(&followMux);
  packet = pendingFollowPacket;
  followPacketPending = false;
  portEXIT_CRITICAL(&followMux);

  // 队长重启过（bootId 变了）：重置序号计数，接受新一轮指令。
  if (packet.bootId != leaderBootId) {
    leaderBootId = packet.bootId;
    lastFollowSequence = 0;
    Serial.println("Leader (re)started; follow sequence reset");
  }
  // 乱序/旧包：丢弃。
  if (packet.sequence <= lastFollowSequence) return;
  lastFollowSequence = packet.sequence;

  // 定向包（直行校验）：不是发给我的直接忽略；0 = 全体包。
  if (packet.target != 0 && packet.target != robotId) return;

  // 跟随被关闭（本机网页接管过）：只计数，不执行。
  if (!followEnabled) return;

  // 到包看门狗的时间戳：收到任何有效包都刷新。
  lastFollowArrivalMs = millis();

  // 队长切换了模式（Mirror <-> Caterpillar）：热切换，不停车，只清旧队列，
  // 防止旧模式的存货指令和新指令混着执行。不 return：这个包按新模式处理。
  //   -> Caterpillar：包开始进队列，caterpillarQueueLoop 的"填充期喂零"
  //      会让本机平滑减速等待，1~2 秒后到点的指令自动接上；
  //   -> Mirror：这个包立刻执行，从"旧指令"跳到"当前指令"（斜坡兜底）。
  // 只看全体包（target==0）：定向直行包固定 mode=0，不代表队长切了模式。
  if (packet.target == 0 && packet.mode != lastSeenMode) {
    lastSeenMode = packet.mode;
    delayQueueClear();
    Serial.printf("Follow mode -> %s (hot switch)\n",
                  packet.mode ? "CATERPILLAR" : "MIRROR");
  }

  // 停止包永不延迟：清空队列、立刻停车（急停的底线）。
  if (!packet.enabled) {
    delayQueueClear();
    stopRobot("Leader stop");
    return;
  }

  // 毛毛虫模式下的普通包 -> 进延迟队列，到点再执行。
  // 定向直行包（target != 0）是标定用的，永远立刻执行，不延迟。
  if (packet.mode == 1 && packet.target == 0) {
    // 本机延迟 = (编号-1) × 队长滑条当前值（随包下发，收端再限幅防呆）。
    lastSeenDelayMs = constrain(packet.delayMs,
                                CATERPILLAR_DELAY_MIN_MS, CATERPILLAR_DELAY_MAX_MS);
    const uint32_t myDelayMs = (uint32_t)(ROBOT_ID - 1) * lastSeenDelayMs;
    if (delayQueueCount >= DELAY_QUEUE_SIZE) {
      // 队列满（按 25Hz 和最大延迟算正常跑不满）：丢最老的一条，保最新的。
      delayQueueHead = (uint16_t)((delayQueueHead + 1) % DELAY_QUEUE_SIZE);
      --delayQueueCount;
      static uint32_t lastFullPrintMs = 0;
      if ((uint32_t)(millis() - lastFullPrintMs) >= 1000) {
        lastFullPrintMs = millis();
        Serial.println("WARN: caterpillar queue full, dropping oldest");
      }
    }
    const uint16_t slot =
        (uint16_t)((delayQueueHead + delayQueueCount) % DELAY_QUEUE_SIZE);
    delayQueue[slot].executeAtMs = millis() + myDelayMs;
    delayQueue[slot].sequence = packet.sequence;
    delayQueue[slot].x = packet.x;
    delayQueue[slot].y = packet.y;
    delayQueue[slot].rotation = packet.rotation;
    delayQueue[slot].speedScale = packet.speedScale;
    ++delayQueueCount;
    return;
  }

  // Mirror 模式（或定向直行包）：和原来一样立刻执行。
  // 走和网页指令完全相同的校验+状态机+电机路径。
  // 这会更新 lastValidCommandAt，所以 400ms 失联兜底对队长同样生效：
  // 队长断电/走远/死机，从机 400ms 内自动停。
  processDriveCommand(packet.sequence, packet.x, packet.y,
                      packet.rotation, packet.speedScale);
}

// 毛毛虫延迟队列的执行 + 到包看门狗（从机专用，主循环每圈调用）。
void caterpillarQueueLoop() {
  if (IS_LEADER || delayQueueCount == 0) return;

  // 本机网页已接管（跟随关闭）：队列里的存货全部作废。
  if (!followEnabled) {
    delayQueueClear();
    return;
  }

  const uint32_t now = millis();

  // 到包看门狗：队列里还有存货、却 400ms 没收到任何新广播包 ——
  // 说明队长断电/死机/走远了。立刻清队列停车，不把存货跑完。
  // （显式急停不靠它：停止包是立刻执行的，这里只兜"队长消失"。）
  if ((uint32_t)(now - lastFollowArrivalMs) > COMMAND_TIMEOUT_MS) {
    delayQueueClear();
    stopRobot("Leader packets lost (caterpillar)");
    return;
  }

  // 把所有"到点"的指令按顺序出队，只真正执行最后一条
  // （中间的已经过时，执行最新的即可；25Hz 下通常一次只有一条到点）。
  bool haveDue = false;
  DelayedCommand due = {};
  while (delayQueueCount > 0) {
    const DelayedCommand& front = delayQueue[delayQueueHead];
    if ((int32_t)(now - front.executeAtMs) < 0) break;  // 最老的还没到点
    due = front;
    haveDue = true;
    delayQueueHead = (uint16_t)((delayQueueHead + 1) % DELAY_QUEUE_SIZE);
    --delayQueueCount;
  }
  static uint32_t lastDueExecMs = 0;  // 上次执行"到点指令"的时间
  if (haveDue) {
    lastDueExecMs = now;
    processDriveCommand(due.sequence, due.x, due.y, due.rotation, due.speedScale);
    return;
  }

  // 填充期喂零（热切换的关键）：刚切入毛毛虫模式（或刚清过队列）时，
  // 最早的指令还要等 1~2 秒才到点，这段时间持续执行"零速度"指令：
  //   ① 本机平滑减速停住等待（斜坡兜底，不是急停）；
  //   ② 喂住 400ms 执行超时，不会被误判成失联；
  //   ③ 如果本机还在 DISABLED，零指令正好满足"回中才能 Enable"，自动使能。
  // 正常重放时相邻指令只隔 40ms，到不了 200ms 的门槛，不会误触发。
  // （applyRobotCommand 对数值没变的指令直接跳过，这里不会刷屏/抖动。）
  if ((uint32_t)(now - lastDueExecMs) > 200) {
    processDriveCommand(latestCommand.sequence, 0.0f, 0.0f, 0.0f,
                        latestCommand.speedScale);
  }
}

// ---------- 位姿回传 + 网页位姿广播（新增） ----------

// 把本机（+ 队长手里的从机）位姿拼成 JSON 广播给所有网页。
// 约 300ms 一次、仅在有页面连接时发送，流量很小。
void sendPoseToWeb() {
  char msg[512];
  int n = snprintf(msg, sizeof(msg),
                   "{\"type\":\"pose\",\"robots\":[{\"id\":%u,\"x\":%.0f,\"y\":%.0f,"
                   "\"th\":%.3f,\"st\":\"%s\",\"on\":true}",
                   robotId, poseX_mm, poseY_mm, poseTheta_rad, stateName(state));
  if (IS_LEADER) {
    for (uint8_t id = 2; id <= 3 && n > 0 && n < (int)sizeof(msg) - 140; ++id) {
      FollowerPose fp;
      portENTER_CRITICAL(&poseMux);
      fp = followerPoses[id - 1];
      portEXIT_CRITICAL(&poseMux);
      if (!fp.ever) continue;  // 还没收到过这台从机的位姿，先不画
      const bool online = (uint32_t)(millis() - fp.lastSeenMs) < POSE_STALE_MS;
      n += snprintf(msg + n, sizeof(msg) - n,
                    ",{\"id\":%u,\"x\":%.0f,\"y\":%.0f,\"th\":%.3f,\"st\":\"%s\","
                    "\"fol\":%s,\"on\":%s}",
                    id, fp.x, fp.y, fp.theta,
                    stateName((RobotState)fp.state),
                    fp.following ? "true" : "false",
                    online ? "true" : "false");
    }
  }
  if (n <= 0 || n >= (int)sizeof(msg) - 3) return;
  snprintf(msg + n, sizeof(msg) - n, "]}");
  webSocket.broadcastTXT(msg);
}

// 主循环调用：从机定期回传位姿；有页面连接时定期广播位姿 JSON。
void poseLoop() {
  const uint32_t now = millis();
  if (!IS_LEADER && espNowReady && (uint32_t)(now - lastPoseSentMs) >= POSE_SEND_MS) {
    lastPoseSentMs = now;
    PosePacket packet;
    packet.magic = POSE_MAGIC;
    packet.robotId = robotId;
    packet.state = (uint8_t)state;
    packet.following = followEnabled ? 1 : 0;
    packet.x = poseX_mm;
    packet.y = poseY_mm;
    packet.theta = poseTheta_rad;
    esp_now_send(FOLLOW_BROADCAST_MAC, (const uint8_t*)&packet, sizeof(packet));
  }
  if ((uint32_t)(now - lastPoseWebMs) >= POSE_WEB_MS) {
    lastPoseWebMs = now;
    if (webSocket.connectedClients() > 0) sendPoseToWeb();
  }
}

void followSyncSetup() {
  if (esp_now_init() != ESP_OK) {
    Serial.println("ERROR: ESP-NOW init failed; follow sync disabled");
    return;
  }

  // 现在收发是双向的：队长发指令、收位姿；从机收指令、发位姿。
  // 所以三台都要加广播 peer（发送用）+ 注册接收回调。
  if (IS_LEADER) myBootId = esp_random();

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, FOLLOW_BROADCAST_MAC, 6);
  peer.channel = 0;         // 0 = 跟随当前信道（即热点的信道 1）
  peer.ifidx = WIFI_IF_AP;  // 从热点接口发送
  peer.encrypt = false;
  if (esp_now_add_peer(&peer) != ESP_OK) {
    Serial.println("ERROR: ESP-NOW add broadcast peer failed; follow sync disabled");
    return;
  }

  // 接收回调（核心 2.x / 3.x 回调签名不同，按版本编译）
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
  esp_now_register_recv_cb([](const esp_now_recv_info_t*, const uint8_t* data, int len) {
    handleEspNowBytes(data, len);
  });
#else
  esp_now_register_recv_cb([](const uint8_t*, const uint8_t* data, int len) {
    handleEspNowBytes(data, len);
  });
#endif

  espNowReady = true;
  Serial.printf("Follow sync ready: %s\n",
                IS_LEADER ? "LEADER (broadcasting commands, collecting poses)"
                          : "FOLLOWER (listening, follow ON by default, reporting pose)");
}

void communicationSetup(uint8_t id) {
  robotId = constrain(id, 1, 3);

  char ssid[16];
  snprintf(ssid, sizeof(ssid), "Stanchion-0%u", robotId);

  WiFi.mode(WIFI_AP);
  WiFi.setSleep(false);
  if (!WiFi.softAP(ssid, AP_PASSWORD, AP_CHANNEL, 0, 4)) {
    Serial.println("FATAL: Wi-Fi access point failed to start");
    return;
  }

  httpServer.on("/", HTTP_GET, []() {
    String page = FPSTR(PAGE_HTML);
    page.replace("%%ROBOT_ID%%", String(robotId));
    page.replace("%%WEB_MAX_SPEED%%", String(WEB_MAX_SPEED_MM_S, 2));
    page.replace("%%INITIAL_SPEED%%", String(0.30f * WEB_MAX_SPEED_MM_S, 0));
    page.replace("%%IS_LEADER%%", IS_LEADER ? "true" : "false");
    httpServer.sendHeader("Cache-Control", "no-store, max-age=0");
    httpServer.send(200, "text/html; charset=utf-8", page);
  });
  // 独立地图页：控制页保持原版一屏布局，地图/Set Formation/直行都在这里。
  httpServer.on("/map", HTTP_GET, []() {
    String page = FPSTR(MAP_PAGE_HTML);
    page.replace("%%ROBOT_ID%%", String(robotId));
    page.replace("%%IS_LEADER%%", IS_LEADER ? "true" : "false");
    httpServer.sendHeader("Cache-Control", "no-store, max-age=0");
    httpServer.send(200, "text/html; charset=utf-8", page);
  });
  httpServer.onNotFound([]() {
    httpServer.send(404, "text/plain", "Not found");
  });
  httpServer.begin();

  webSocket.begin();
  webSocket.onEvent(handleWebSocketEvent);

  // 热点就绪后再启动 ESP-NOW（它依赖 Wi-Fi 已初始化）。
  followSyncSetup();

  // 重启后必须默认禁止移动。
  setState(RobotState::Disabled, "Boot complete");

  Serial.printf("Robot ID: %u (%s)\n", robotId, IS_LEADER ? "LEADER" : "FOLLOWER");
  Serial.printf("Wi-Fi name: %s (channel %u, shared by all robots for ESP-NOW)\n",
                ssid, AP_CHANNEL);
  Serial.printf("Wi-Fi password: %s\n", AP_PASSWORD);
  Serial.printf("Open: http://%s/ (console) | http://%s/map (map)\n",
                WiFi.softAPIP().toString().c_str(), WiFi.softAPIP().toString().c_str());
  Serial.println("HTTP and WebSocket servers started.");
}

void communicationLoop() {
  httpServer.handleClient();
  webSocket.loop();

  // 最终安全保障：失联 400ms 自动停止（不依赖网页行为）。
  // 从机跟随时，lastValidCommandAt 由跟随包更新，所以这一条
  // 同时兜底"队长消失"：队长断电/死机/走远，从机 400ms 内停。
  if ((state == RobotState::Enabled || state == RobotState::Moving) &&
      millis() - lastValidCommandAt > COMMAND_TIMEOUT_MS) {
    stopRobot("400 ms command timeout");
  }

  // 定期广播状态，网页用它更新 "Last message" 和 Sync 显示。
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
  Serial.printf("STANCHION-0%u ROBOT CONTROLLER (CATERPILLAR)\n", ROBOT_ID);
  Serial.printf("Role: %s\n", IS_LEADER ? "LEADER (phone-controlled, broadcasts to followers)"
                                        : "FOLLOWER (mirrors leader; own web page can take over)");
  Serial.println("========================================");

  motorInterfaceSetup();        // 引脚初始化，驱动器默认 OFF
  communicationSetup(ROBOT_ID); // 热点 / 网页 / WebSocket / ESP-NOW
}

void loop() {
  // STEP 脉冲由硬件定时器中断发出，loop 只做慢逻辑：
  // 电机加减速斜坡 + 通信处理 + 跟随包处理。
  motorInterfaceLoop();
  communicationLoop();
  followSyncLoop();        // 从机：接收队长广播（Mirror 立刻执行 / Caterpillar 入队）
  caterpillarQueueLoop();  // 从机：延迟队列到点执行 + 队长消失看门狗
  poseLoop();              // 从机回传位姿；有页面在看时广播位姿 JSON
}
