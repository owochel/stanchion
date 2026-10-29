#include <Arduino.h>
#include <math.h>

// XIAO ESP32-S3 (also compatible with C6) -> three HW-216 drivers.
// Select the matching XIAO board in Arduino IDE; D labels map per board.
// Read WIRING.txt before connecting power. No external libraries required.
constexpr uint8_t MOTOR_COUNT = 3;
constexpr uint8_t STEP_PINS[MOTOR_COUNT] = {D0, D3, D8};
constexpr uint8_t DIR_PINS[MOTOR_COUNT] = {D1, D4, D9};
constexpr uint8_t ENABLE_PIN = D2; // Shared EN; LOW enables all three drivers
// Flip a value if a motor's physical forward direction needs reversing.
constexpr bool INVERT_DIRECTION[MOTOR_COUNT] = {false, false, false};

constexpr uint32_t FULL_STEPS_PER_REV = 200; // 1.8 degree motor; use 400 for 0.9 degree
constexpr uint32_t MICROSTEPS = 8; // DRV8825: M0=3V3, M1=3V3, M2=GND
constexpr uint32_t RPM = 60;      // Continuous cruise speed after acceleration
constexpr uint32_t STEPS_PER_REV = FULL_STEPS_PER_REV * MICROSTEPS;
constexpr float START_SPEED = STEPS_PER_REV * 6.0f / 60.0f; // 6 RPM
constexpr float MAX_SPEED = STEPS_PER_REV * RPM / 60.0f;
constexpr float ACCELERATION = STEPS_PER_REV * 2.0f; // 2 rev/s^2
constexpr uint32_t STEP_INTERVAL_US = 60000000UL / (RPM * STEPS_PER_REV);
constexpr uint32_t PULSE_US = 5;
static_assert(STEP_INTERVAL_US > PULSE_US + 5, "Reduce RPM or microstepping");

bool running = false;
bool forwardDirection = true;
float currentSpeed = START_SPEED;
uint32_t lastStepUs = 0;
uint32_t stepIntervalUs = 0;

void releaseMotors() {
  running = false;
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    digitalWrite(STEP_PINS[i], LOW);
  }
  digitalWrite(ENABLE_PIN, HIGH);
}

void startMove(bool forward) {
  if (running) {
    Serial.println(forward == forwardDirection ? "Already running; send s to stop."
                                              : "Send s before reversing direction.");
    return;
  } 
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    digitalWrite(DIR_PINS[i], (forward != INVERT_DIRECTION[i]) ? HIGH : LOW);
  }
  digitalWrite(ENABLE_PIN, LOW);
  // Allow the outputs and direction to settle before the first pulse.
  delay(2);
  forwardDirection = forward;
  currentSpeed = START_SPEED;
  stepIntervalUs = uint32_t(1000000.0f / currentSpeed);
  running = true;
  lastStepUs = micros();
  Serial.println(forward ? "All 3 forward; send s to stop." : "All 3 reverse; send s to stop.");
}

void setup() {
  // External 10k pull-up on EN keeps the driver disabled during reset.
  digitalWrite(ENABLE_PIN, HIGH);
  pinMode(ENABLE_PIN, OUTPUT);
  for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
    digitalWrite(STEP_PINS[i], LOW);
    pinMode(STEP_PINS[i], OUTPUT);
    digitalWrite(DIR_PINS[i], LOW);
    pinMode(DIR_PINS[i], OUTPUT);
  }
  Serial.begin(115200);
  // Do not wait for USB Serial: the board can run without a computer.
}

void loop() {
  if (Serial.available()) {
    const char command = Serial.read();
    switch (command) {
      case 'f': case 'F': startMove(true); break;
      case 'r': case 'R': startMove(false); break;
      case 's': case 'S':
        releaseMotors();
        Serial.println("Stopped; all 3 motors released.");
        break;
      case '\r': case '\n': case ' ': break;
      default: Serial.println("f: all forward | r: all reverse | s: stop/release all");
    }
  }

  if (running && uint32_t(micros() - lastStepUs) >= stepIntervalUs) {
    lastStepUs = micros(); // Never burst pulses to catch up after a delayed loop.
    // One shared schedule keeps all three pulse counts and ramps identical.
    // GPIO writes are sequential, so edges differ by a few microseconds.
    for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
      digitalWrite(STEP_PINS[i], HIGH);
    }
    delayMicroseconds(PULSE_US);
    for (uint8_t i = 0; i < MOTOR_COUNT; ++i) {
      digitalWrite(STEP_PINS[i], LOW);
    }
    if (currentSpeed < MAX_SPEED) {
      // v_next^2 = v^2 + 2*a for one microstep. Saturates without a step counter.
      currentSpeed = fminf(MAX_SPEED, sqrtf(currentSpeed * currentSpeed + 2.0f * ACCELERATION));
      stepIntervalUs = uint32_t(1000000.0f / currentSpeed);
    }
  }
  delayMicroseconds(50);
}
