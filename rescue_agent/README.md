# rescue_agent

主仿真程序：一个在未知网格地图中自主探索、发现并救援被困人员的机器人智能体。纯 C99 实现，附浏览器仪表盘。

Main simulator: an autonomous robot agent that explores an unknown grid map, detects and rescues victims. Pure C99, with a browser dashboard.

## Build / 编译

Requires MinGW-w64 (gcc + make) on Windows, or gcc + make on Linux. Prebuilt exes are not in git.
需要 Windows 装 MinGW-w64（gcc + make），或 Linux 装 gcc + make；可执行文件不入库。

```bash
# Windows (Git Bash / MinGW)
make                       # 或 mingw32-make，或直接运行 build\build.bat
# Linux
make PLATFORM=linux
```

产物输出到 `build/`：`rescue_agent.exe`、`vision_test.exe`。

## Run / 运行

```bash
# 正常演示（每秒一格）
./build/rescue_agent.exe
# 快速自检（无延时，输出机器可解析结果）
./build/rescue_agent.exe --selftest
# 写任务日志
./build/rescue_agent.exe --selftest --report run.jsonl
# 校验日志结构
./build/rescue_agent.exe --report-check run.jsonl
```

其他模式：`--fsm-test`（状态机）、`--hal-test`（执行层）、`--keys <script>`（按键脚本）、`--random`（随机地图）、`--flaky`（注入失败）、`--autonomy 1 --hazard-demo`（风险规避演示）。

## Architecture / 架构

```
perception.c  感知：地图、YOLOv3-tiny 人形检测、风险图
decision.c    决策：BFS 寻路、前沿探索、有限状态机
execution.c   执行：移动、救援动作、急停
control.c     人工干预：键盘 / 脚本注入
mission.c     任务生命周期状态
report.c      JSON Lines 任务日志与校验
platform_*.c  平台隔离层
```

## Web dashboard / Web 仪表盘

用浏览器打开 `web/index.html`，加载 `--report` 生成的 `.jsonl` 即可回放任务全过程。详见 [`docs/WEB.md`](docs/WEB.md)。

## Docs / 文档

- [`docs/INTERFACE.md`](docs/INTERFACE.md) — 全部对外函数契约
- [`docs/HAL.md`](docs/HAL.md) — 执行层说明
- [`docs/REPORT.md`](docs/REPORT.md) — 任务日志格式与反证测试
- [`docs/WEB.md`](docs/WEB.md) — Web 仪表盘使用

## Test / 测试

```bash
make test                  # 视觉检测单元测试
./build/rescue_agent.exe --selftest
./build/rescue_agent.exe --fsm-test
./build/rescue_agent.exe --hal-test
```
