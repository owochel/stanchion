#pragma once
// ============================================================
// 控制页 + 地图页的完整 HTML/JS（PROGMEM 字符串）。
// 为什么单独放头文件：Arduino 的 sketch 预处理器（自动生成函数原型）
// 会误解析 .ino 里的复杂 raw string——网页里的 JS 代码被当成 C++，
// 报 "function does not name a type"。头文件不经过该预处理器。
// 占位符 %%ROBOT_ID%% / %%IS_LEADER%% 等在发送网页时被替换。
// ============================================================

const char PAGE_HTML[] PROGMEM = R"HTML(
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
  <title>Stanchion-0%%ROBOT_ID%% Console</title>
  <style>
    :root { color-scheme: light; font-family: system-ui, sans-serif; }
    * { box-sizing: border-box; -webkit-tap-highlight-color: transparent; user-select: none; -webkit-user-select: none; -webkit-touch-callout: none; }
    body { margin: 0; min-height: 100vh; display: grid; place-items: center; background: #faf9f5; color: #29261f; overscroll-behavior: none; }
    main { width: min(92vw, 400px); padding: 14px 0 18px; }
    h1 { margin: 0 0 2px; font-size: 1.05rem; font-weight: 600; font-family: ui-serif, Georgia, 'Times New Roman', serif; }
    .subtitle { margin: 0 0 10px; color: #87816f; font-size: .75rem; line-height: 1.4; }
    .panel { padding: 0; }
    .status { display: grid; grid-template-columns: 1fr auto; gap: 5px 12px; padding: 9px 0; margin-bottom: 2px; font-size: .75rem; border-top: 1px solid #e8e4d8; border-bottom: 1px solid #e8e4d8; }
    .status strong { font-weight: 600; text-align: right; }
    .label { color: #87816f; }
    .good { color: #5d8a4e; }
    .bad { color: #b3482f; }
    .warn { color: #9c6b1e; }
    #pad { position: relative; width: 208px; height: 208px; margin: 14px auto; border-radius: 50%; background: #f4f2ec; border: 1px solid #e3dfd2; touch-action: none; }
    #pad::before, #pad::after { content: ''; position: absolute; background: #e3dfd2; }
    #pad::before { left: 50%; top: 12px; bottom: 12px; width: 1px; transform: translateX(-50%); }
    #pad::after { top: 50%; left: 12px; right: 12px; height: 1px; transform: translateY(-50%); }
    #knob { position: absolute; left: 50%; top: 50%; width: 66px; height: 66px; border-radius: 50%; background: #e0dbcc; transform: translate(-50%, -50%); z-index: 1; transition: background .12s; }
    #knob.active { background: #d97757; }
    .rotate { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; margin: 0 0 12px; }
    button { border: 1px solid transparent; border-radius: 12px; background: none; color: #29261f; font: inherit; font-weight: 500; touch-action: none; user-select: none; }
    button:disabled { opacity: .35; }
    .rotate button { padding: 7px; font-size: 1.35rem; line-height: 1.2; background: #f0eee6; border-color: #e3dfd2; }
    .rotate button:active, .rotate button.active { background: #d97757; border-color: #d97757; color: #fff; }
    .speed { margin: 0 0 14px; }
    .speed label { display: flex; justify-content: space-between; color: #87816f; font-size: .72rem; margin-bottom: 7px; }
    .speed input { width: 100%; accent-color: #d97757; -webkit-appearance: none; appearance: none; height: 4px; border-radius: 2px; background: #e3dfd2; }
    .speed input::-webkit-slider-thumb { -webkit-appearance: none; width: 22px; height: 22px; border-radius: 50%; background: #d97757; border: 0; }
    .speed input::-moz-range-thumb { width: 22px; height: 22px; border-radius: 50%; background: #d97757; border: 0; }
    .actions { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; }
    .enable { padding: 12px; background: #f0eee6; border-color: #cdd6c4; color: #4d7a3f; font-weight: 600; }
    .enable.enabled { border-color: #e3d2a4; color: #9c6b1e; }
    .stop { padding: 12px; background: #b3382c; border-color: #b3382c; color: #fff; font-weight: 600; }
    #followToggle, #modeToggle { display: none; width: 100%; margin-top: 10px; padding: 12px; background: #f0eee6; border-color: #e3dfd2; color: #29261f; font-weight: 600; }
    #modeToggle.caterpillar { border-color: #d97757; color: #d97757; }
    .subtitle a { color: #9c6b1e; }
    .viewer-lock { display: none; margin: 0 0 10px; padding: 5px 0; color: #9c6b1e; font-size: .75rem; text-align: center; }
    body.viewer .viewer-lock { display: block; }
    body.viewer #pad { opacity: .45; }
    .note { margin-top: 12px; color: #a19a87; font-size: .68rem; line-height: 1.5; text-align: center; }
  </style>
</head>
<body>
<main>
  <h1>Stanchion-0%%ROBOT_ID%% Console</h1>
  <p class="subtitle">Connect to Wi-Fi "Stanchion-0%%ROBOT_ID%%" only. &middot; <a href="/map">Map &rarr;</a></p>
  <section class="panel">
    <div class="status">
      <span class="label">WebSocket</span><strong id="connection" class="bad">Connecting</strong>
      <span class="label">Role</span><strong id="role">--</strong>
      <span class="label">Sync</span><strong id="sync">--</strong>
      <span class="label">Robot state</span><strong id="robotState">--</strong>
      <span class="label">Last message</span><strong id="lastMessage">--</strong>
      <span class="label">Last command</span><strong id="command">STOP</strong>
      <span class="label">ESP32 ack</span><strong id="ack">--</strong>
    </div>

    <div class="viewer-lock">Another device is in control. This page is view-only.</div>

    <div id="pad"><div id="knob"></div></div>

    <div class="rotate">
      <button id="rotateLeft" aria-label="Rotate counterclockwise">&#x21BA;</button>
      <button id="rotateRight" aria-label="Rotate clockwise">&#x21BB;</button>
    </div>

    <div class="speed">
      <label>Speed limit (speedScale) <span id="speedValue">0.30 (%%INITIAL_SPEED%% mm/s)</span></label>
      <input id="speed" type="range" min="0.1" max="1" step="0.05" value="0.3">
    </div>

    <div class="actions">
      <button id="enable" class="enable">Enable Control</button>
      <button id="stop" class="stop">EMERGENCY STOP</button>
    </div>
    <button id="followToggle">Resume Following</button>
    <button id="modeToggle">Formation: Mirror</button>
    <div class="speed" id="delayRow" style="display:none; margin:10px 0 0;">
      <label>Caterpillar delay per robot <span id="delayValue">1.0 s (R2 1.0 s, R3 2.0 s)</span></label>
      <input id="delaySlider" type="range" min="0.2" max="3" step="0.1" value="1">
    </div>
    <div class="note">Auto-stop after 400 ms without commands. Leaving this page sends Stop.<span id="modeNote"></span></div>
  </section>
</main>

<script>
  const SEND_INTERVAL_MS = 40;   // 约 25 Hz
  const DEADZONE = 0.08;         // 摇杆死区
  const WEB_MAX_SPEED_MM_S = %%WEB_MAX_SPEED%%; // ESP32 replaces this value from the same C++ constant
  const IS_LEADER = %%IS_LEADER%%;              // ESP32 按 ROBOT_ID 替换

  let socket;
  let sequence = 0;
  let enabled = false;
  let isController = false;
  let currentX = 0;
  let currentY = 0;
  let currentRotation = 0;
  let speedScale = 0.3;
  let lastMessageAt = 0;
  let followOn = false;
  let caterpillarOn = false;

  const connectionEl = document.querySelector('#connection');
  const roleEl = document.querySelector('#role');
  const syncEl = document.querySelector('#sync');
  const robotStateEl = document.querySelector('#robotState');
  const lastMessageEl = document.querySelector('#lastMessage');
  const commandEl = document.querySelector('#command');
  const ackEl = document.querySelector('#ack');
  const enableButton = document.querySelector('#enable');
  const stopButton = document.querySelector('#stop');
  const followButton = document.querySelector('#followToggle');
  const modeButton = document.querySelector('#modeToggle');
  const modeNoteEl = document.querySelector('#modeNote');
  const delayRow = document.querySelector('#delayRow');
  const delaySlider = document.querySelector('#delaySlider');
  const delayValueEl = document.querySelector('#delayValue');
  let delayMs = 1000;          // 每台基础延迟（以 ESP32 广播为准）
  let lastDelayInputAt = 0;    // 本地拖动滑条的时间（短期内不被状态广播覆盖）
  const pad = document.querySelector('#pad');
  const knob = document.querySelector('#knob');
  const speedSlider = document.querySelector('#speed');
  const speedValueEl = document.querySelector('#speedValue');

  function applyDeadzone(value) {
    return Math.abs(value) < DEADZONE ? 0 : value;
  }

  // 显示跟随状态：队长显示 Leader + 当前编队模式；从机显示 Following/OFF。
  function showFollow(mode) {
    if (mode === 'LEADER') {
      syncEl.textContent = caterpillarOn ? 'Leader (Caterpillar)' : 'Leader (Mirror)';
      syncEl.className = 'good';
      return;
    }
    followOn = (mode === 'ON');
    syncEl.textContent = followOn ? 'Following leader' : 'Follow OFF';
    syncEl.className = followOn ? 'good' : 'warn';
    followButton.style.display = 'block';
    followButton.textContent = followOn ? 'Stop Following' : 'Resume Following';
  }

  // 延迟数值显示（滑条标签 + 底部说明都从 delayMs 现算）。
  function updateDelayLabel() {
    const s = delayMs / 1000;
    delayValueEl.textContent = `${s.toFixed(1)} s (R2 ${s.toFixed(1)} s, R3 ${(2 * s).toFixed(1)} s)`;
    if (IS_LEADER && caterpillarOn) {
      modeNoteEl.textContent =
        ` Caterpillar: R2 replays your commands ${s.toFixed(1)} s late, R3 ${(2 * s).toFixed(1)} s late.` +
        ' Switching is live: entering Caterpillar, followers pause briefly to build the offset, then follow automatically.';
    }
  }

  // 队长专用：Mirror/Caterpillar 编队模式按钮（状态以 ESP32 广播为准）。
  function showMode(mode) {
    caterpillarOn = (mode === 'CATERPILLAR');
    if (!IS_LEADER) return;
    modeButton.style.display = 'block';
    modeButton.classList.toggle('caterpillar', caterpillarOn);
    modeButton.textContent = caterpillarOn
      ? 'Formation: Caterpillar (tap for Mirror)'
      : 'Formation: Mirror (tap for Caterpillar)';
    delayRow.style.display = caterpillarOn ? 'block' : 'none';
    if (caterpillarOn) updateDelayLabel();
    else modeNoteEl.textContent = '';
  }

  function setRole(controller) {
    isController = controller;
    document.body.classList.toggle('viewer', !controller);
    roleEl.textContent = controller ? 'Controller' : 'Viewer';
    roleEl.className = controller ? 'good' : 'warn';
    enableButton.disabled = !controller;
    stopButton.disabled = !controller;
    followButton.disabled = !controller;
    modeButton.disabled = !controller;
    delaySlider.disabled = !controller;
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
        // 延迟值以 ESP32 为准（重连/多页同步）；刚拖过滑条的 1.5 秒内
        // 不覆盖本地值，避免广播把正在拖动的滑条拽回去。
        if (message.delay && Date.now() - lastDelayInputAt > 1500 && message.delay !== delayMs) {
          delayMs = message.delay;
          delaySlider.value = (delayMs / 1000).toFixed(1);
          updateDelayLabel();
        }
        if (message.mode) showMode(message.mode);    // 先更新模式，Sync 行才能显示对
        if (message.follow) showFollow(message.follow);
        if (message.state === 'DISABLED' && enabled) {
          setDisabled(message.reason || 'Stopped');
        }
      }
      if (message.type === 'ack') {
        ackEl.textContent = `#${message.sequence} (${message.x}, ${message.y}, r${message.rotation})`;
        if (message.state) showRobotState(message.state);
      }
      // 'pose' 消息由 /map 页面使用，本页忽略。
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
    // Bug 修复：所有复位路径（松手、setDisabled、急停、blur）统一在这里
    // 清掉"当前控制手指"的记录。以前丢了松手事件后这个值永远不清，
    // 导致再按圆盘被当成"已有手指在控制"而忽略，摇杆就死了只能刷新。
    joystickPointerId = null;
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

  // 从机专用：开/关跟随。开启前 ESP32 会先停车再恢复跟随（安全起见）。
  followButton.addEventListener('click', () => {
    if (!isController || !socket || socket.readyState !== WebSocket.OPEN) return;
    sequence += 1;
    send({ type: 'follow', on: !followOn, sequence });
  });

  // 队长专用：切换 Mirror/Caterpillar（热切换：不停车、不用重新 Enable）。
  // 切入 Caterpillar 时 R2/R3 会自己平滑停 1~2 秒建立时间差，然后自动接上。
  modeButton.addEventListener('click', () => {
    if (!isController || !socket || socket.readyState !== WebSocket.OPEN) return;
    sequence += 1;
    send({ type: 'caterpillar', on: !caterpillarOn, sequence });
  });

  // 队长专用：毛毛虫延迟滑条。拖动即发给 ESP32（随广播包下发从机），
  // 不停车即时生效；ESP32 侧限幅 0.2~3.0 秒。
  delaySlider.addEventListener('input', () => {
    delayMs = Math.round(Number(delaySlider.value) * 1000);
    lastDelayInputAt = Date.now();
    updateDelayLabel();
    if (!isController || !socket || socket.readyState !== WebSocket.OPEN) return;
    sequence += 1;
    send({ type: 'cdelay', ms: delayMs, sequence });
  });

  speedSlider.addEventListener('input', () => {
    speedScale = Number(speedSlider.value);
    speedValueEl.textContent = `${speedScale.toFixed(2)} (${(speedScale * WEB_MAX_SPEED_MM_S).toFixed(0)} mm/s)`;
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
    // 注意：这里不直接 sendDrive()。pointermove 每秒可触发 60~120 次，
    // 直接发送会把 ESP32 主循环堵住、STEP 脉冲迟到，轮子就会一卡一卡。
    // 数值只更新到 currentX/currentY，由 40ms 心跳统一发送（约 25 Hz）。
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
  // Bug 修复（偶发"旋钮卡在圆盘边缘"）：
  // 兜底一：指针捕获意外丢失（iOS 系统手势打断、误触等场景下浏览器
  // 可能既不发 pointerup 也不发 pointercancel）时，也当作松手处理。
  pad.addEventListener('lostpointercapture', releaseJoystick);
  // 兜底二：就算捕获失败、松手事件落在页面其他元素上，window 层也能接住。
  // 正常松手时 pad 的监听先执行并清掉 joystickPointerId，这里因 id 不匹配
  // 直接返回，不会重复发零；其他按钮的松手事件同样因 id 不匹配被忽略。
  window.addEventListener('pointerup', releaseJoystick);
  window.addEventListener('pointercancel', releaseJoystick);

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

const char MAP_PAGE_HTML[] PROGMEM = R"HTML(
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
  <title>Stanchion-0%%ROBOT_ID%% Map</title>
  <style>
    :root { color-scheme: light; font-family: system-ui, sans-serif; }
    * { box-sizing: border-box; -webkit-tap-highlight-color: transparent; user-select: none; -webkit-user-select: none; -webkit-touch-callout: none; }
    body { margin: 0; min-height: 100vh; display: grid; place-items: center; background: #faf9f5; color: #29261f; overscroll-behavior: none; }
    main { width: min(92vw, 420px); padding: 14px 0 18px; }
    h1 { margin: 0 0 2px; font-size: 1.05rem; font-weight: 600; font-family: ui-serif, Georgia, 'Times New Roman', serif; }
    .subtitle { margin: 0 0 10px; color: #87816f; font-size: .75rem; line-height: 1.4; }
    .subtitle a { color: #9c6b1e; }
    .status { display: grid; grid-template-columns: 1fr auto 1fr auto; gap: 5px 10px; padding: 8px 0; margin-bottom: 10px; font-size: .72rem; border-top: 1px solid #e8e4d8; border-bottom: 1px solid #e8e4d8; }
    .status strong { font-weight: 600; text-align: right; }
    .label { color: #87816f; }
    .good { color: #5d8a4e; }
    .bad { color: #b3482f; }
    .warn { color: #9c6b1e; }
    .btnrow { display: grid; grid-auto-flow: column; grid-auto-columns: 1fr; gap: 8px; margin-bottom: 8px; }
    button { border: 1px solid #e3dfd2; border-radius: 12px; background: #f0eee6; color: #29261f; font: inherit; font-weight: 600; font-size: .74rem; padding: 9px 4px; touch-action: none; user-select: none; }
    button:disabled { opacity: .35; }
    .r1 { color: #d97757; } .r2 { color: #4e8a8a; } .r3 { color: #7a64a8; }
    .setOne:active { background: #e0dbcc; }
    .straightBtn.active { background: #d97757; border-color: #d97757; color: #fff !important; }
    #map { width: 100%; aspect-ratio: 1 / 1; border: 1px solid #e3dfd2; border-radius: 12px; background: #fdfcf9; display: block; }
    .note { margin-top: 10px; color: #a19a87; font-size: .68rem; line-height: 1.5; text-align: center; }
  </style>
</head>
<body>
<main>
  <h1>Stanchion-0%%ROBOT_ID%% Map</h1>
  <p class="subtitle">Odometry estimate &mdash; drifts over time. &middot; <a href="/">Console &rarr;</a></p>
  <div class="status">
    <span class="label">WebSocket</span><strong id="connection" class="bad">Connecting</strong>
    <span class="label">Control</span><strong id="role">--</strong>
    <span class="label">Robot state</span><strong id="robotState">--</strong>
    <span class="label">Sync</span><strong id="sync">--</strong>
  </div>
  <div class="btnrow">
    <button class="setOne r1" data-id="1">Set R1 in dock</button>
    <button class="setOne r2" data-id="2">Set R2 in dock</button>
    <button class="setOne r3" data-id="3">Set R3 in dock</button>
  </div>
  <div class="btnrow">
    <button class="straightBtn r1" data-id="1">Hold R1 &uarr;</button>
    <button class="straightBtn r2" data-id="2">Hold R2 &uarr;</button>
    <button class="straightBtn r3" data-id="3">Hold R3 &uarr;</button>
  </div>
  <canvas id="map" width="360" height="360"></canvas>
  <div class="note">Dock workflow: tape ONE parking spot on the floor. Place a robot in it (by hand is fine), press its Set button &mdash; that pins the dock as map origin, facing up. Then DRIVE it out (hand-pushing is invisible to odometry and breaks tracking). Repeat per robot: same dock, same facing. Hold Rn &uarr; drives only that robot straight forward at low speed (auto-enables, release = stop) &mdash; use it along a tape line to verify heading. Hold buttons are disabled while any console page is connected (this map page never takes the controller slot). Grid: 500 mm.</div>
</main>

<script>
  const IS_LEADER = %%IS_LEADER%%;   // ESP32 按 ROBOT_ID 替换
  const SELF_ID = %%ROBOT_ID%%;      // 本机编号
  const SEND_INTERVAL_MS = 40;       // 直行时的心跳（约 25 Hz，喂 400ms 看门狗）
  const STRAIGHT_Y = 0.5;            // 直行指令：y=0.5（ESP32 侧固定 0.3 档）

  let socket;
  let sequence = 0;
  // 本页是 observer（连上后发 hello 自报身份），永远不占控制位，
  // 所以手机控制页随时能连上拿到 Controller。直行按钮只在
  // "控制位空闲"（没有任何控制页连着）时可用，由 state 消息的 ctl 字段告知。
  let controlFree = false;
  let holdingTarget = null;  // 正在按住哪台的直行按钮（null = 没有）

  const connectionEl = document.querySelector('#connection');
  const roleEl = document.querySelector('#role');
  const robotStateEl = document.querySelector('#robotState');
  const syncEl = document.querySelector('#sync');

  // 从机页面只显示自己的那对按钮（队长页三对全显示）。
  document.querySelectorAll('.setOne, .straightBtn').forEach(button => {
    if (!IS_LEADER && Number(button.dataset.id) !== SELF_ID) button.style.display = 'none';
  });

  function send(object) {
    if (socket && socket.readyState === WebSocket.OPEN) {
      socket.send(JSON.stringify(object));
    }
  }

  // 定向直行消息：target=1 由本机执行，2/3 由队长转成定向 ESP-NOW 包。
  function sendStraightMsg(target, y) {
    sequence += 1;
    send({ type: 'straight', sequence, target, y });
  }
  function sendStraightStop(target) {
    sequence += 1;
    send({ type: 'straight', sequence, target, stop: true });
  }

  function stopStraight() {
    if (holdingTarget === null) return;
    const target = holdingTarget;
    holdingTarget = null;
    document.querySelectorAll('.straightBtn').forEach(b => b.classList.remove('active'));
    sendStraightStop(target);
  }

  // 控制位状态显示 + 直行按钮可用性（随 500ms 状态广播实时更新）。
  function updateControl(free) {
    controlFree = free;
    roleEl.textContent = free ? 'Free' : 'Console active';
    roleEl.className = free ? 'good' : 'warn';
    document.querySelectorAll('.straightBtn').forEach(b => { b.disabled = !free; });
    if (!free) stopStraight();  // 控制页中途连入时立即停直行（另有400ms兜底）
  }

  function connect() {
    socket = new WebSocket(`ws://${location.hostname}:81/`);
    socket.onopen = () => {
      connectionEl.textContent = 'Connected';
      connectionEl.className = 'good';
      send({ type: 'hello', client: 'map' });  // 自报身份：不占控制位
    };
    socket.onclose = () => {
      holdingTarget = null;
      document.querySelectorAll('.straightBtn').forEach(b => b.classList.remove('active'));
      updateControl(false);
      roleEl.textContent = '--';
      connectionEl.textContent = 'Disconnected';
      connectionEl.className = 'bad';
      setTimeout(connect, 1000);
    };
    socket.onerror = () => socket.close();
    socket.onmessage = event => {
      const message = JSON.parse(event.data);
      // role 消息只在刚连上、hello 还没生效的瞬间出现，忽略即可；
      // 按钮可用性完全由 state 消息的 ctl 字段决定。
      if (message.type === 'state') {
        robotStateEl.textContent = message.state;
        robotStateEl.className = message.state === 'MOVING' ? 'warn' : (message.state === 'ENABLED' ? 'good' : '');
        if (message.ctl !== undefined) updateControl(!message.ctl);
        if (message.follow) {
          syncEl.textContent = message.follow === 'LEADER' ? 'Leader'
                             : (message.follow === 'ON' ? 'Following' : 'Follow OFF');
          syncEl.className = message.follow === 'OFF' ? 'warn' : 'good';
        }
      }
      if (message.type === 'pose') handlePoseMessage(message);
    };
  }

  // ---------- 每台一个的直行按钮（按住 = 那台直行，松手 = 停） ----------
  // 按下先发零指令：目标机器人若处于 DISABLED 会被 Enable（"回中才能
  // Enable"规则正好满足）；随后心跳发 y=0.5。松手发 stop 回 DISABLED。
  // 全程继承 400ms 失联保护；一次只能按住一台。
  document.querySelectorAll('.straightBtn').forEach(button => {
    const target = Number(button.dataset.id);
    button.addEventListener('pointerdown', event => {
      event.preventDefault();
      if (!controlFree || holdingTarget !== null ||
          !socket || socket.readyState !== WebSocket.OPEN) return;
      holdingTarget = target;
      button.setPointerCapture(event.pointerId);
      button.classList.add('active');
      sendStraightMsg(target, 0);           // Enable（已 Enable 则无副作用）
      sendStraightMsg(target, STRAIGHT_Y);  // 立即开始直行
    });
    const release = event => {
      event.preventDefault();
      stopStraight();
    };
    button.addEventListener('pointerup', release);
    button.addEventListener('pointercancel', release);
  });
  setInterval(() => { if (holdingTarget !== null) sendStraightMsg(holdingTarget, STRAIGHT_Y); }, SEND_INTERVAL_MS);
  window.addEventListener('blur', stopStraight);
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) stopStraight();
  });

  // ---------- 地图（全部在浏览器里算，ESP32 只发原始位姿） ----------
  // 每台机器人的位姿都在"它自己开机时的坐标系"里。单车位标定：
  // 把某台车摆进胶带车位（朝向车位的"上"方向），按它的 Set 按钮，
  // 就把那一刻它的位姿钉在地图原点。三台轮流用同一个车位 -> 坐标系统一。
  const mapCanvas = document.querySelector('#map');
  const mapCtx = mapCanvas.getContext('2d');
  const ROBOT_COLORS = { 1: '#d97757', 2: '#4e8a8a', 3: '#7a64a8' };
  const ROBOT_RADIUS_MM = 146;  // 画图用的车体半径（约等于轮心距）
  let poses = {};   // id -> 最新原始位姿 {x,y,th,st,on,fol}
  let refs = {};    // id -> 按 Set 时记下的参考位姿（车位）
  let trails = {};  // id -> 地图坐标系下的轨迹点

  // 原始位姿 -> 地图坐标：相对车位参考点的位移，旋转进车位朝向的坐标系。
  function worldPose(id) {
    const p = poses[id], r = refs[id];
    if (!p || !r) return null;
    const dx = p.x - r.x, dy = p.y - r.y;
    const c = Math.cos(r.th), s = Math.sin(r.th);
    return {
      x: c * dx + s * dy,
      y: -s * dx + c * dy,
      th: p.th - r.th,
      st: p.st,
      on: p.on !== false,
      fol: p.fol
    };
  }

  function handlePoseMessage(message) {
    for (const rp of message.robots) {
      poses[rp.id] = rp;
      if (!refs[rp.id]) refs[rp.id] = { x: rp.x, y: rp.y, th: rp.th };
      const w = worldPose(rp.id);
      if (w && w.on) {
        const t = trails[rp.id] || (trails[rp.id] = []);
        const last = t[t.length - 1];
        if (!last || Math.hypot(w.x - last[0], w.y - last[1]) > 15) {
          t.push([w.x, w.y]);
          if (t.length > 300) t.shift();
        }
      }
    }
    drawMap();
  }

  // 单车标定：按下 = 把这台车此刻的位姿钉在地图原点（车位）。
  document.querySelectorAll('.setOne').forEach(button => {
    const id = Number(button.dataset.id);
    button.addEventListener('click', () => {
      const p = poses[id];
      if (!p) return;  // 还没收到这台的位姿（从机没开机/没回传）
      refs[id] = { x: p.x, y: p.y, th: p.th };
      trails[id] = [];
      drawMap();
    });
  });

  function drawMap() {
    const ctx = mapCtx, W = mapCanvas.width, H = mapCanvas.height;
    ctx.clearRect(0, 0, W, H);
    // 视野至少 1.8m 见方，自动扩大到装下所有机器人和轨迹
    let minX = -900, maxX = 900, minY = -900, maxY = 900;
    const expand = (x, y) => {
      minX = Math.min(minX, x - 300); maxX = Math.max(maxX, x + 300);
      minY = Math.min(minY, y - 300); maxY = Math.max(maxY, y + 300);
    };
    for (const id in poses) { const w = worldPose(id); if (w) expand(w.x, w.y); }
    for (const id in trails) for (const pt of trails[id]) expand(pt[0], pt[1]);
    const span = Math.max(maxX - minX, maxY - minY);
    const scale = (W - 20) / span;
    const cx = (minX + maxX) / 2, cy = (minY + maxY) / 2;
    const toPx = (x, y) => [W / 2 + (x - cx) * scale, H / 2 - (y - cy) * scale];

    // 网格：每 500mm 一条
    ctx.strokeStyle = '#efece3';
    ctx.lineWidth = 1;
    const step = 500;
    for (let gx = Math.ceil((cx - span / 2) / step) * step; gx <= cx + span / 2; gx += step) {
      const px = toPx(gx, 0)[0];
      ctx.beginPath(); ctx.moveTo(px, 0); ctx.lineTo(px, H); ctx.stroke();
    }
    for (let gy = Math.ceil((cy - span / 2) / step) * step; gy <= cy + span / 2; gy += step) {
      const py = toPx(0, gy)[1];
      ctx.beginPath(); ctx.moveTo(0, py); ctx.lineTo(W, py); ctx.stroke();
    }

    // 车位标记：原点画一个小方框 + 朝向小箭头
    {
      const [px, py] = toPx(0, 0);
      const d = Math.max(170 * scale, 10);
      ctx.strokeStyle = '#c9c3b2';
      ctx.setLineDash([4, 3]);
      ctx.lineWidth = 1.5;
      ctx.strokeRect(px - d, py - d, 2 * d, 2 * d);
      ctx.setLineDash([]);
      ctx.beginPath();
      ctx.moveTo(px, py - d + 3); ctx.lineTo(px, py - d - 6);
      ctx.stroke();
    }

    // 轨迹（淡色细线）
    for (const id in trails) {
      const t = trails[id];
      if (t.length < 2) continue;
      ctx.strokeStyle = (ROBOT_COLORS[id] || '#999999') + '55';
      ctx.lineWidth = 2;
      ctx.beginPath();
      t.forEach((pt, i) => {
        const [px, py] = toPx(pt[0], pt[1]);
        i ? ctx.lineTo(px, py) : ctx.moveTo(px, py);
      });
      ctx.stroke();
    }

    // 机器人：圆 + 朝向线 + 标签（离线变灰）
    for (const id in poses) {
      const w = worldPose(id);
      if (!w) continue;
      const [px, py] = toPx(w.x, w.y);
      const r = Math.max(ROBOT_RADIUS_MM * scale, 9);
      const color = w.on ? (ROBOT_COLORS[id] || '#999999') : '#b5b0a1';
      ctx.lineWidth = 2;
      ctx.strokeStyle = color;
      ctx.fillStyle = color + '22';
      ctx.beginPath(); ctx.arc(px, py, r, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
      // 朝向线：th=0 朝上（+Y），逆时针为正
      ctx.beginPath();
      ctx.moveTo(px, py);
      ctx.lineTo(px - Math.sin(w.th) * r, py - Math.cos(w.th) * r);
      ctx.stroke();
      ctx.fillStyle = color;
      ctx.font = '600 11px system-ui';
      ctx.textAlign = 'center';
      ctx.fillText('R' + id + (w.on ? '' : ' (offline)'), px, py + r + 12);
      ctx.fillStyle = '#a19a87';
      ctx.font = '9px system-ui';
      const sub = (w.st || '') + (w.fol === false ? ' / follow OFF' : '');
      ctx.fillText(sub, px, py + r + 23);
    }
  }

  drawMap();  // 先画一次空网格
  connect();
</script>
</body>
</html>
)HTML";
