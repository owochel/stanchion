# Stanchion three-wheel RMT controller

Based on the STEP timing diagnostic added in commit `17b06f0`.
Open `Stanchion_3Wheel_RMT_Controller.ino` in Arduino IDE.

The diagnostic and integrated sketches generate each STEP edge in the same
Arduino loop that handles HTTP, WebSocket, JSON and Serial output. At 180 RPM
and 1/8 microstepping, each wheel needs an edge every 208.3 microseconds.
Network processing can postpone those edges, causing uneven speed and noise.
The diagnostic's lateness counters report that problem but do not isolate timing.

This version uses FastAccelStepper's ESP32-S3 RMT backend for all three STEP
outputs. Its background ramp engine owns acceleration and pulse queues. The
Arduino loop submits changed speed targets; identical heartbeats do not restart
the ramp. Reversals finish decelerating before changing direction. Per-command
BODY logging is removed; use STATUS for an on-demand snapshot.

## Build

- Board: XIAO_ESP32S3, USB CDC On Boot enabled.
- Tested with Espressif Arduino core 3.3.12.
- Libraries: ArduinoJson 7.4.3, WebSockets 2.7.2, FastAccelStepper 2.0.1.
- Serial Monitor: 115200 baud, Newline.
- Robot ID defaults to 1: Stanchion-01, password stanchion123,
  controller at http://192.168.4.1.

## Calibration inherited from the latest diagnostic

| Logical motor | STEP | DIR |
|---|---|---|
| 1, left | D1 | D0 |
| 2, rear-right | D8 | D9 |
| 3, front-right | D3 | D4 |

Shared EN is D2, active low. This swaps motors 2/3 compared with the older
integrated sketch. Confirm this matches the wiring used for the diagnostic.
The diagnostic's reversed web rotation setting is also retained.

Wheel diameter is 58 mm, wheel-center triangle side 260 mm, microsteps 8,
direct drive. Motor cap is 180 RPM and acceleration is 0.35 rev/s^2, as in the
pulled diagnostic. These are commanded limits, not verified mechanical ratings.
The slider still starts at 30%. No motor moves at boot.

## Stops and timeout

- STOP / S decelerates and holds; OFF / X immediately disables all drivers and
  aborts all queued motion. Web emergency stop also disables before logging.
- A task independent of the network loop checks the web-command deadline every
  10 ms and raises EN when the 400 ms deadline expires. It latches the event so
  a late command cannot immediately reenable outputs. The network loop then
  reconciles the UI state and requires centered Enable again.
- Direct Serial motion retains the diagnostic's manual behavior: it does not
  time out. Send STOP or OFF explicitly. Web timeout applies after web Enable.
- This software watchdog is not a certified emergency-stop circuit; loss of
  power, processor failure and electrical faults are outside its guarantees.

## Verification and hardware check

`python3 test_motor_control.py` compiles the actual motor functions with a mock
driver boundary and checks zero-wheel behavior, repeated commands, reversal,
stop/restart, proportional speed limiting, timeout rollover and fault shutdown.
This does not verify the RMT library, physical GPIO timing or actual motor speed.

Compiled successfully for XIAO ESP32-S3. Hardware validation remains pending.

1. Support the robot with wheels clear of the ground; start with a low slider.
2. Verify motor ordering and rotation before floor operation.
3. Compare Serial and web operation at matching target rates (use STATUS).
4. Hold a steady web command and open a second page as a viewer. Pulse spacing
   should remain steady. With a scope/logic analyzer, check STEP at each driver.
5. Test joystick release, direction reversal, emergency stop, browser close and
   Wi-Fi disconnect. Confirm disabled state does not resume without Enable.
6. Recheck under load before increasing speed. If roughness remains with clean
   STEP timing, inspect driver current, supply droop, load and mechanical resonance.

Network latency can still delay a new target. Very long interruptions to the
background engine or RMT interrupt service can still underrun its queue. This
change removes ordinary main-loop pulse scheduling; it is not proof of zero jitter.

Library reference: https://github.com/gin66/FastAccelStepper
