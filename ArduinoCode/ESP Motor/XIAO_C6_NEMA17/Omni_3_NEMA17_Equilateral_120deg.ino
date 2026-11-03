#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// ============================================================
// THREE NEMA17 OMNI-WHEEL CONTROLLER (XIAO ESP32-C6 / ESP32-S3)
// Based on the original working micros() + digitalWrite() approach.
// NO LEDC/PWM, NO stepper library, NO UART driver setup.
// USB serial: 115200, newline. External 12V to each driver's VM/GND.
// Frame (top view): +X right, +Y forward, +omega CCW in rad/s.
// Velocities are commands, not measured speeds (open-loop).
// ============================================================

constexpr uint8_t MOTOR_COUNT = 3;
constexpr uint8_t STEP_PINS[MOTOR_COUNT] = {D0, D3, D8};
constexpr uint8_t DIR_PINS[MOTOR_COUNT]  = {D1, D4, D9};
constexpr uint8_t ENABLE_PIN = D2; // shared, active LOW
// Calibrate each motor: true reverses its physical rotation.
constexpr bool INVERT_DIRECTION[MOTOR_COUNT] = {false, false, false};

// --------- EDIT THESE GEOMETRY VALUES ------------------------
// Distance between ANY TWO wheel centers, NOT center-to-wheel.
// Assumes centers form an equilateral triangle (120 degrees).
constexpr float WHEEL_CENTER_DISTANCE_MM = 173.205f;  // CHANGE LATER
// Effective wheel radii (mm) measured at floor contact.
constexpr float WHEEL_RADIUS_MM[MOTOR_COUNT] = {30.0f, 30.0f, 30.0f};
// Motor revolutions per wheel revolution (1 for direct drive).
constexpr float GEAR_RATIO[MOTOR_COUNT] = {1.0f, 1.0f, 1.0f};
// Optional small empirical corrections; leave at 1 for first test.
constexpr float SPEED_GAIN[MOTOR_COUNT] = {1.0f, 1.0f, 1.0f};

// --------- MOTOR / DRIVER ------------------------------------
constexpr uint32_t FULL_STEPS_PER_REV = 200; // 1.8-degree NEMA17
constexpr uint32_t MICROSTEPS = 8;           // MUST match TMC2209 settings
constexpr float MAX_MOTOR_RPM = 30.0f;       // conservative for USB tests
constexpr float START_RPM = 2.0f;           // starting ramp speed
constexpr float ACCEL_REV_PER_SEC2 = 0.35f; // acceleration in motor rev/s^2
constexpr uint32_t STEP_HIGH_US = 5;
constexpr uint32_t DIR_SETTLE_US = 15;
constexpr uint32_t DRIVER_ENABLE_SETTLE_US = 2000;
constexpr float STOP_EPS_STEPS_S = 0.5f;

constexpr float PI2 = 6.2831853071795864769f;
constexpr float SQRT3 = 1.7320508075688772f;
constexpr float CENTER_TO_WHEEL_MM = WHEEL_CENTER_DISTANCE_MM / SQRT3;
constexpr float STEPS_PER_REV = float(FULL_STEPS_PER_REV * MICROSTEPS);
constexpr float START_STEPS_S = STEPS_PER_REV * START_RPM / 60.0f;
constexpr float MAX_STEPS_S = STEPS_PER_REV * MAX_MOTOR_RPM / 60.0f;
constexpr float ACCEL_STEPS_S2 = STEPS_PER_REV * ACCEL_REV_PER_SEC2;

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
constexpr bool USE_WATCHDOG = false;
constexpr uint32_t WATCHDOG_MS = 1500;

struct Motor {
  float targetRate = 0.0f;    // signed microsteps/s
  float currentRate = 0.0f;   // signed microsteps/s
  bool logicalForward = true;
  uint32_t nextReferenceUs = 0;
  uint32_t lastDirChangeUs = 0;
};
Motor m[MOTOR_COUNT];

bool driversEnabled = false;
float vxCommand = 0, vyCommand = 0, omegaCommand = 0;
uint32_t lastMoveMs = 0;
char line[90];
uint8_t lineLength = 0;

void disableMotors() {
  digitalWrite(ENABLE_PIN, HIGH);
  driversEnabled = false;
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    m[i].targetRate = 0;
    m[i].currentRate = 0;
    digitalWrite(STEP_PINS[i], LOW);
    m[i].nextReferenceUs = micros();
  }
  vxCommand = vyCommand = omegaCommand = 0;
}

void enableMotors() {
  if (driversEnabled) return;
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    digitalWrite(STEP_PINS[i], LOW);
    m[i].nextReferenceUs = micros();
  }
  digitalWrite(ENABLE_PIN, LOW);
  delayMicroseconds(DRIVER_ENABLE_SETTLE_US);
  driversEnabled = true;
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

  Serial.printf("BODY vx=%.1f vy=%.1f omega=%.3f | wheel steps/s: %.1f %.1f %.1f\n",
                vx, vy, omega, m[0].targetRate, m[1].targetRate, m[2].targetRate);
  if (scale < 1.0f) Serial.printf("Limit applied: all speeds scaled by %.3f\n", scale);
}

// Event-driven independent STEP generation. Uses same STEP pulse method
// as the original working sketch, but each motor has its own schedule.
// Acceleration uses v_next^2 = v^2 + 2*a for each generated microstep.
void serviceMotors() {
  if (!driversEnabled) return;
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    Motor &s = m[i];
    const float target = s.targetRate;
    float current = s.currentRate;

    // If the target is zero, or the direction changed, brake to zero
    // before changing the DIR pin. No steps are issued during DIR setup.
    float desiredAbs = fabsf(target);
    if (current != 0.0f && target * current <= 0.0f) desiredAbs = 0.0f;

    float speedAbs = fabsf(current);
    if (speedAbs == 0.0f && desiredAbs == 0.0f) {
      s.nextReferenceUs = micros();
      continue;
    }

    // If stopped and new target is nonzero, set direction then wait.
    if (speedAbs == 0.0f && desiredAbs > 0.0f) {
      bool forward = target > 0.0f;
      if (forward != s.logicalForward) {
        digitalWrite(DIR_PINS[i], (forward != INVERT_DIRECTION[i]) ? HIGH : LOW);
        s.logicalForward = forward;
        s.lastDirChangeUs = micros();
        s.nextReferenceUs = s.lastDirChangeUs;
        continue;
      }
      if ((uint32_t)(micros() - s.lastDirChangeUs) < DIR_SETTLE_US) continue;
      s.currentRate = forward ? START_STEPS_S : -START_STEPS_S;
      s.nextReferenceUs = micros();
      continue;
    }

    const uint32_t now = micros();
    const uint32_t intervalUs = (uint32_t)(1000000.0f / speedAbs);
    if ((uint32_t)(now - s.nextReferenceUs) < intervalUs) continue;
    s.nextReferenceUs = now; // don't send a catch-up burst after USB stalls
    digitalWrite(STEP_PINS[i], HIGH);
    delayMicroseconds(STEP_HIGH_US);
    digitalWrite(STEP_PINS[i], LOW);

    const float vSquaredStep = 2.0f * ACCEL_STEPS_S2;
    if (speedAbs < desiredAbs) {
      speedAbs = fminf(desiredAbs, sqrtf(speedAbs * speedAbs + vSquaredStep));
    } else if (speedAbs > desiredAbs) {
      speedAbs = sqrtf(fmaxf(0.0f, speedAbs * speedAbs - vSquaredStep));
      if (speedAbs < START_STEPS_S || speedAbs <= desiredAbs) speedAbs = desiredAbs;
    }
    if (speedAbs <= STOP_EPS_STEPS_S) {
      s.currentRate = 0.0f;
    } else {
      s.currentRate = s.logicalForward ? speedAbs : -speedAbs;
    }
  }
}

void printHelp() {
  Serial.println("V vx vy omega : mm/s, mm/s, rad/s. Example: V 0 30 0");
  Serial.println("P angle speed : degrees and mm/s. Example: P 45 30");
  Serial.println("ROT omega     : rad/s. Example: ROT 0.2");
  Serial.println("STOP / S      : smooth stop, motor holds torque");
  Serial.println("OFF / X       : immediate disable/release");
  Serial.println("STATUS        : current/target step rates");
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
      Serial.printf("M%d: target=%+.1f, current=%+.1f steps/s\n",
                    i + 1, m[i].targetRate, m[i].currentRate);
    }
  } else if (!strcasecmp(cmd, "HELP") || !strcmp(cmd, "?")) {
    printHelp();
  } else if (cmd[0]) {
    Serial.println("Unknown command. Send HELP");
  }
}

void setup() {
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
  Serial.begin(115200);
  lastMoveMs = millis();
  Serial.println("Original-style micros() STEP/DIR, 3-wheel omni ready (drivers OFF)");
  Serial.printf("Wheel-center distance: %.2f mm | center-to-wheel: %.2f mm\n",
                WHEEL_CENTER_DISTANCE_MM, CENTER_TO_WHEEL_MM);
  printHelp();
}

void loop() {
  serviceMotors();
  // Only consume a few USB characters at a time to prioritize STEP timing.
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
