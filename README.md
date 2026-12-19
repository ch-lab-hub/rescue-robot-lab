# 救援机器人智能体

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

> Rescue Robot Lab — 灾害救援机器人仿真实验包

大一学生空余时间自研用纯 C99 实现的救援智能体：在未知地图中自主探索、识别被困人员、规划最短路径并执行救援，全过程可记录、可校验、可回放。

---

## 智能体介绍

这是一个运行在 20×20 网格地图上的**救援智能体仿真程序**。它把「感知 — 决策 — 执行」做成一个每回合循环一次的闭环，直到救出被困人员、电量耗尽或操作员接管。需要说明的是：这是仿真程序，不是真机器人。

### 感知层 —— 看清环境

- 用 Darknet YOLOv3-tiny 对现场照片做人形检测（416×416 输入，person 类别），置信度超过阈值才确认为目标，避免误报
- 维护两张图：「真实地图」（障碍固定）与「已探索地图」（初始全未知）。机器人只能看见周围 3 格，未知区域和障碍都不可通行——它不会贸然走进迷雾
- 维护风险图：可注入火源、坍塌、余震三类灾害，风险值随回合衰减

### 决策层 —— 自己拿主意

- 有限状态机管理 8 种状态：待机、巡航、前往救援、执行救援、返航、完成、急停、手动
- BFS 广度优先搜索计算最短路径，沿「前驱」回溯还原整条路线
- 前沿探索：优先走向已知区域与未知区域的交界，一步步把地图照亮，而不是随机乱走
- 自主级别 1 下启用风险规避：绕开高风险格；脚下突发坍塌时触发避险撤离，撤离目标连续不可达超过上限会自动解除，避免死锁

### 执行层 —— 把决定落地

- 沿规划路径逐格移动，每走一格耗 1 点电
- 到达目标后按固定三步施救：生命探测 → 抛投救援包 → 声光报警
- 急停时电机断电、抱闸锁死

### 安全设计 —— 知道什么时候停

- 电量低于 20% 强制返航，生命优先于任务
- 连续 3 次移动失败 → 自动急停
- 连续 5 回合位置没有变化（看门狗）→ 自动急停，防止「以为在走、其实卡住」
- 操作员随时可接管：`s` 急停、`m` 手动、`r`/`a` 自动、`q` 退出

### 可追溯性 —— 每一步都有据可查

- 每次运行写成 JSON Lines 任务日志：序号连续、时间单调、有开始有结束
- 自带校验器，并用「故意改坏日志」的反证测试证明校验器不是摆设
- Web 仪表盘加载日志即可回放全过程

**实现特点**：纯 C99，除 Darknet 静态库外无第三方运行时依赖；Windows / Linux 平台代码分层隔离；核心源码数千行，配套 5 篇技术文档。

---

## 项目结构 / What's inside

| 目录 | 说明 |
|---|---|
| [`rescue_agent/`](rescue_agent/) | 主仿真程序：感知→决策→执行闭环、BFS 寻路、风险规避探索、JSON Lines 任务日志、浏览器仪表盘 |
| [`rescue_baseline/`](rescue_baseline/) | 基线快照：早期版本的黄金输出（自检、状态机、执行层、按键、日志校验），用于回归对比 |

## 环境要求 / Requirements

- Windows：PATH 中有 MinGW-w64（gcc + make/mingw32-make），或装好 MinGW 后运行 `build\build.bat`
- Linux：gcc + make + pthread
- 浏览器（用于仪表盘）

> 编译好的 `.exe` 按 `.gitignore` 刻意不入库，需先从源码编译。

## 快速开始 / Quick start

```bash
cd rescue_agent
make                       # 或 mingw32-make / build\build.bat
./build/rescue_agent.exe --selftest --report run.jsonl
./build/rescue_agent.exe --report-check run.jsonl
```

浏览器打开 `rescue_agent/web/index.html` 即可回放任务日志。

更多模式：`--fsm-test`（状态机）、`--hal-test`（执行层）、`--keys <script>`（按键脚本）、`--random`（随机地图）、`--flaky`（注入失败）、`--autonomy 1 --hazard-demo`（风险规避演示）。

详细接口契约、执行层、Web 与日志格式见 [`rescue_agent/docs/`](rescue_agent/docs/)。

## 特性 / Features

- 纯 C99，无第三方运行时依赖（自带 Darknet YOLOv3-tiny 静态库）
- 有限状态机 + BFS + 前沿探索
- 风险规避、看门狗、急停
- 机器可读 JSON Lines 日志，自带校验
- 内置自检，并证明校验器能真正报错

## 许可 / License

[MIT](LICENSE) — 可自由使用、修改和分发，保留署名即可。
