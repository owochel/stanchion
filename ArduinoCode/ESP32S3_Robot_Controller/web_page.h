#pragma once

#include <Arduino.h>

// 控制网页。%%ROBOT_ID%% 会在发送时被替换成机器人编号。
// 只有界面和发送逻辑在这里；真正的安全保障（400ms 超时等）在 ESP32 侧。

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
      <label>速度上限 speedScale <span id="speedValue">0.30</span></label>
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
    speedValueEl.textContent = speedScale.toFixed(2);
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
