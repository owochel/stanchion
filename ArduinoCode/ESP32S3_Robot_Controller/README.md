# Stanchion 机器人控制器（通信正式版）

## 这是什么

阶段1~5全部功能的整合正式版。一套代码支持三台机器人，
电机部分是占位接口，不设置GPIO，不驱动电机。

## 文件职责

| 文件 | 内容 | 谁改 |
|---|---|---|
| `ESP32S3_Robot_Controller.ino` | 初始化 + 主循环 + 机器人编号 | 烧录时改编号 |
| `web_page.h` | 控制网页（HTML/CSS/JS） | 通信组（你） |
| `communication.h/.cpp` | 热点、网页服务、WebSocket、校验、超时、状态机 | 通信组（你） |
| `robot_command.h` | RobotCommand协议定义 | 双方共用，改前先商量 |
| `motor_interface.h/.cpp` | 电机接口，当前为占位 | **电机组员只改这两个** |

Arduino IDE 打开 `.ino` 时，其余文件会自动作为标签页出现，直接一起编译。

## 烧录三台机器人

只改 `.ino` 顶部一行：

```cpp
const uint8_t ROBOT_ID = 1;   // 第二台改 2，第三台改 3
```

| 编号 | Wi-Fi名称 | 信道 | 密码 | 网页 |
|---|---|---|---|---|
| 1 | Stanchion-01 | 1 | stanchion123 | http://192.168.4.1 |
| 2 | Stanchion-02 | 6 | stanchion123 | http://192.168.4.1 |
| 3 | Stanchion-03 | 11 | stanchion123 | http://192.168.4.1 |

三台的网页地址相同（各自在自己的热点里），所以**手机连对Wi-Fi最关键**。
网页标题会显示机器人编号，操作前先核对。信道1/6/11互不重叠，减少同场干扰。

## 相比阶段4/5新增

- 死区0.08：摇杆小幅偏移视为零，防止松手后漂移。
- 发送频率5Hz→25Hz：控制更跟手，超时判断更可靠。
- 状态机 BOOT→DISABLED→ENABLED→MOVING：串口打印每次状态切换；
  任何异常（断线、超时、急停、锁屏）都回到DISABLED，不自动恢复。
- Enable要求摇杆在中心：网页和ESP32各检查一次，防止Enable瞬间窜出。
- 网页新增 Last message 显示（距上一条ESP32消息的毫秒数，变大说明信号差）
  和机器人实时状态。ESP32每500ms向所有页面广播一次状态。
- 单控制者：第一台设备是控制者，其余为观看者；控制者断开后先急停再移交。

## 给电机组员的话

只需要实现 `motor_interface.cpp` 里的三个函数，约定写在 `motor_interface.h` 的注释里。
通信层保证：数值已限幅、已套死区、异常时一定调用 `emergencyStop()`、
重启后默认DISABLED。要求：函数快速返回（不要delay/长循环），
持续步进脉冲用硬件定时器/RMT/FastAccelStepper，`emergencyStop()` 可重复调用。

## 依赖（和之前相同）

- 板：XIAO_ESP32S3，USB CDC On Boot = Enabled，串口 115200
- 库：ArduinoJson、WebSockets (links2004/arduinoWebSockets)
- 注：WebSocket 地址是 `ws://192.168.4.1:81/`（所选库按端口区分，
  等效于计划中的 `/ws` 路径方案）

## 验收清单（通信部分，不接电机）

对照计划的13条标准逐项打勾：

1. [ ] 手机可以连接 ESP32 热点。
2. [ ] 网页可以正常打开，标题显示正确的机器人编号。
3. [ ] 摇杆数据能到达 ESP32（串口COMMAND输出）。
4. [ ] x/y/rotation 始终在 -1~1；摇杆小幅偏移时串口显示精确的 0。
5. [ ] 松开摇杆后串口在 100ms 内收到零指令。
6. [ ] 断开 Wi-Fi 后串口在约 400ms 内出现 EMERGENCY STOP。
7. [ ] 手机锁屏后状态变为 DISABLED。
8. [ ] 页面刷新后不会自动恢复移动，必须重新 Enable。
9. [ ] ESP32 重启（按RESET）后串口显示 STATE -> DISABLED。
10. [ ] 第二台设备打开网页显示"观看者"，无法发出指令；
       控制者断开后串口先急停再移交，新控制者需重新 Enable。
11. [ ] 刷新页面后旧 sequence 被拒绝的情况不影响新会话
       （观察串口无 stale sequence 刷屏）。
12. [ ] 摇杆推住时直接点 EMERGENCY STOP，立即停止。
13. [ ] 连续运行 30 分钟：操作不卡顿、无重启、
       Last message 数值无持续增大趋势。

全部通过后做一次 Git commit，然后把 `motor_interface.h/.cpp`
和 `robot_command.h` 指给电机组员。

## 风险与避免

最大风险是整合搬家时丢失已验证的安全行为，所以第6、7、8、9条
（各种断线场景）必须逐一重测，不能因为"以前测过"跳过。
测试时同样不接电机、不接电池，只用USB供电看串口。
