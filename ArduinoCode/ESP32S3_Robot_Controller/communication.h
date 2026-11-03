#pragma once

#include <Arduino.h>

// 通信模块：热点、控制网页、WebSocket、指令校验、超时保护、状态机。
// 电机组员不需要阅读或修改通信模块的实现。

// 启动热点与服务器。robotId 取 1/2/3，对应热点 Stanchion-01/02/03，
// Wi-Fi 信道自动取 1/6/11 互相错开。
void communicationSetup(uint8_t robotId);

// 在 loop() 中每轮调用：处理 HTTP/WebSocket、检查 400ms 超时、广播状态。
void communicationLoop();
