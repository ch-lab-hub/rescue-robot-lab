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
