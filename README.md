# Rescue Robot Lab

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

A disaster-rescue robot simulation lab: autonomous navigation, victim detection, and structured mission logging — in pure C99 with a web dashboard.

一个灾害救援机器人仿真实验包：自主导航、被困人员检测、结构化任务日志——纯 C99 实现，附 Web 仪表盘。

---

## What's inside / 项目包含

| Directory / 目录 | Description / 说明 |
|---|---|
| [`rescue_agent/`](rescue_agent/) | Main simulator: perception → decision → execution loop, BFS pathfinding, risk-aware exploration, JSON Lines mission logs, browser dashboard. / 主仿真程序：感知→决策→执行闭环、BFS 寻路、风险规避探索、JSON Lines 任务日志、浏览器仪表盘。 |
| [`rescue_baseline/`](rescue_baseline/) | Baseline snapshots: golden output of the earlier build (self-test, FSM, HAL, keys, report-check), for regression comparison. / 基线快照：早期版本的黄金输出（自检、状态机、执行层、按键、日志校验），用于回归对比。 |

## 智能体介绍 / About the agent

**救援机器人智能体（Rescue Agent）** 运行在网格仿真地图上，把「感知—决策—执行」串成闭环，每回合循环一次，直到救出被困人员、电量耗尽或人工接管。它是仿真程序，不是真机器人。

**感知层**：用 Darknet YOLOv3-tiny（416×416 输入）识别照片中的被困人员，置信度超阈值才确认为目标；维护「已探索地图」与风险图，只在未知区域摸索前进。

**决策层**：有限状态机（待机、巡航、前往救援、执行救援、返航、完成、急停、手动）配合 BFS 最短路径与「前沿探索」——找离自己最近的未探索入口，逐步照亮整张地图。开启自主级别 1 后会绕开高风险格，遇突发坍塌触发避险撤离。

**执行层**：沿路径逐格移动，每步耗 1 点电；到达目标后固定三步救援——生命探测、抛投救援包、声光报警。

**安全设计**：电量低于 20% 强制返航；连续 3 次移动失败或连续 5 回合位置未变，自动急停（电机断电、抱闸）。操作员可随时用 `s` 急停、`m/r/a` 切换手动/自动、`q` 退出。

**可追溯性**：每次运行写成 JSON Lines 日志（序号连续、时间单调、首尾完整），自带校验器，并以「故意改坏日志」的反证测试证明校验器不是摆设；Web 仪表盘可回放全过程。

全部逻辑为纯 C99，除 Darknet 静态库外无第三方运行时依赖，Windows/Linux 平台代码分层隔离。

**In English**: A grid-world rescue agent that loops through perception → decision → execution. It detects victims with YOLOv3-tiny, plans shortest paths with BFS, explores unknown areas via frontier search, and runs a finite state machine. Low battery forces a return; repeated move failures or a stuck watchdog trigger an emergency stop. Every run is recorded as a self-verified JSON Lines log, replayable in the browser dashboard. Pure C99, no third-party runtime dependencies.

---

## Requirements / 环境要求

- Windows: MinGW-w64 (`gcc` + `make`/`mingw32-make`) on `PATH`, or run `build\build.bat` with MinGW installed / Windows：PATH 中有 MinGW-w64（gcc + make/mingw32-make），或装好 MinGW 后直接运行 `build\build.bat`
- Linux: `gcc` + `make` + pthread / Linux：gcc + make + pthread
- Browser for the dashboard / 浏览器（用于仪表盘）

Note: prebuilt `.exe` files are intentionally excluded from git (see `.gitignore`); build from source first.
注意：编译好的 `.exe` 按 `.gitignore` 刻意不入库，需先从源码编译。

## Quick start / 快速开始

```bash
cd rescue_agent
make                       # or: mingw32-make / build\build.bat
./build/rescue_agent.exe --selftest --report run.jsonl
./build/rescue_agent.exe --report-check run.jsonl
```

Open `rescue_agent/web/index.html` in a browser to replay the mission log.

在浏览器打开 `rescue_agent/web/index.html` 即可回放任务日志。

See [`rescue_agent/docs/`](rescue_agent/docs/) for interface contracts, HAL, web, and report format details.
详细接口契约、执行层、Web 与日志格式见 [`rescue_agent/docs/`](rescue_agent/docs/)。

## Features / 特性

- Pure C99, no third-party runtime dependencies (Darknet YOLOv3-tiny static lib included) / 纯 C99，无第三方运行时依赖（自带 Darknet YOLOv3-tiny 静态库）
- Finite state machine + BFS + frontier exploration / 有限状态机 + BFS + 前沿探索
- Risk-aware autonomy, watchdog, emergency stop / 风险规避、看门狗、急停
- Machine-readable JSON Lines logs with self-verification / 机器可读 JSON Lines 日志，自带校验
- Built-in self-tests proving the verifier can fail / 内置自检，并证明校验器能真正报错

## License / 许可

[MIT](LICENSE) — free to use, modify, and distribute with attribution.
[MIT](LICENSE) — 可自由使用、修改和分发，保留署名即可。
