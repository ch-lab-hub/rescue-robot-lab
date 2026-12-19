# INTERFACE.md —— 救援机器人智能体 · 接口契约

> 仿真基线固化文档。
> 本文档列出 `perception.h` / `decision.h` / `execution.h` 以及
> `mission.h` / `report.h` 中**所有对外函数**的参数含义、返回值、
> 副作用与线程安全性。函数签名与头文件完全一致，
> 若头文件有改动，本文档必须同步更新。
>
> **版本对应**：本文档与当前代码（第 4 步「任务生命周期 + 结构化日志」
> 之后的收尾快照）保持同步。§1~§2 对应 perception/decision，
> §3 对应 execution.h，§4 对应 platform.h，§6 对应 mission.h，
> §7 对应 report.h。
>
> **已声明边界**：`--report-check` 做的是**结构校验（JSON Lines 结构），
> 不是完整 JSON 解析**——它保证一行一条、字段齐全、seq 连续、t_ms 单调、
> 首尾事件正确，不做嵌套对象/数组的深度解析。这是刻意取舍，换第三方
> 库反而违反"纯 C 无依赖"约束。

约束前提：

- 纯 C99，只依赖标准库 + `darknet`（Darknet CPU 静态库）。
- 三模块无交叉调用（perception 只被 main 调；decision 只被 main 调；
  execution 只被 main 调），模块间依赖关系唯一，无头文件循环。
- **线程安全约定**：本项目全部函数均**不是线程安全**的——
  感知层持有全局网络/地图状态、决策层使用 `static` 局部数组，
  均不允许在多个线程里同时调用。未来如需上实时系统，需加锁或改为
  单线程事件循环，此处只做记录。

---

## 1. perception（感知层）

### 1.1 vision_detect_survivor（Darknet YOLOv3-tiny 人形检测）

| 项 | 说明 |
|---|---|
| 原型 | `int vision_detect_survivor(const char *image_path, float *out_confidence);` |
| 参数 | `image_path`：待检测照片路径（如 `data/scene_1_1.jpg`）；`out_confidence`：输出参数，带回 person 类别最高置信度(0~1)，可为 NULL |
| 返回值 | `1` = 检测到超过 `VISION_CONF_THRESHOLD` 的人；`0` = 无人 / 图片不存在 / 模型未就绪 / 类别索引无效 |
| 副作用 | 首次调用时懒加载 Darknet 网络（读 cfg/weights/names，打印网络表到 stderr），之后复用；控制台打印检测信息；全局分配的资源在函数末尾释放 |
| 线程安全 | 否（持有全局 darknet 网络句柄与全局类别索引） |

### 1.2 map_init

| 项 | 说明 |
|---|---|
| 原型 | `void map_init(void);` |
| 参数 | 无 |
| 返回值 | 无 |
| 副作用 | 重建"真实地图"：只放固定障碍物，不放置被困人员（由视觉动态发现）；**同时清空"已探索地图" known[][]（全部置为 MAP_UNKNOWN）**；地图内容固定，非随机填充 |
| 线程安全 | 否（写全局地图状态） |

### 1.3 map_get

| 项 | 说明 |
|---|---|
| 原型 | `int map_get(int x, int y);` |
| 参数 | `x, y`：真实地图坐标 |
| 返回值 | `MAP_EMPTY` / `MAP_OBSTACLE` / `MAP_VICTIM` |
| 副作用 | 无 |
| 线程安全 | 否（只读共享全局数组，但未加并发保护） |

### 1.4 is_valid_position

| 项 | 说明 |
|---|---|
| 原型 | `int is_valid_position(int x, int y);` |
| 参数 | `x, y`：坐标 |
| 返回值 | `1` = 在 `[0,MAP_WIDTH) × [0,MAP_HEIGHT)`内；`0` = 越界 |
| 副作用 | 无 |
| 线程安全 | 否（读全局维度，未加锁） |

### 1.5 is_obstacle

| 项 | 说明 |
|---|---|
| 原型 | `int is_obstacle(int x, int y);` |
| 参数 | `x, y`：坐标 |
| 返回值 | `1` = 该格是障碍物；`0` = 不是（含越界=>0） |
| 副作用 | 无 |
| 线程安全 | 否 |

### 1.6 detect_victim

| 项 | 说明 |
|---|---|
| 原型 | `int detect_victim(const RescueAgent *agent, Point *victim);` |
| 参数 | `agent`：机器人（读取其位置，向周围 3 格搜救）；`victim`：输出参数，发现时写入被困人员坐标 |
| 返回值 | `1` = 在周围发现被困人员；`0` = 没有 |
| 副作用 | 把 `agent` 周围 3 格的探测结果写入"已探索地图" known[][]；发现 victim 时控制台打印 |
| 线程安全 | 否（改全局已探索地图） |

### 1.7 get_battery_remaining

| 项 | 说明 |
|---|---|
| 原型 | `int get_battery_remaining(void);` |
| 返回值 | 当前剩余电量（0~MAX_BATTERY） |
| 副作用 | 无 |
| 线程安全 | 否 |

### 1.8 consume_battery

| 项 | 说明 |
|---|---|
| 原型 | `void consume_battery(void);` |
| 返回值 | 无 |
| 副作用 | 全局电量 `-1`（下限 0） |
| 线程安全 | 否 |

### 1.9 victim_rescued

| 项 | 说明 |
|---|---|
| 原型 | `void victim_rescued(Point p);` |
| 参数 | `p`：被困人员坐标 |
| 返回值 | 无 |
| 副作用 | 把真实地图该格由 `MAP_VICTIM` 改为 `MAP_EMPTY`；已探索地图同步更新为空地 |
| 线程安全 | 否 |

### 1.10 remaining_victims

| 项 | 说明 |
|---|---|
| 原型 | `int remaining_victims(void);` |
| 返回值 | 真实地图上剩余的被困人员数量 |
| 副作用 | 无 |
| 线程安全 | 否 |

### 1.11 get_known（未知环境探索）

| 项 | 说明 |
|---|---|
| 原型 | `int get_known(int x, int y);` |
| 参数 | `x, y`：坐标 |
| 返回值 | `MAP_UNKNOWN` = 尚未探测；否则返回真实格子值 |
| 副作用 | 无 |
| 线程安全 | 否 |

### 1.12 get_explored_percent

| 项 | 说明 |
|---|---|
| 原型 | `int get_explored_percent(void);` |
| 返回值 | 已探索格子占全图的比例（0~100） |
| 副作用 | 无 |
| 线程安全 | 否 |

### 1.13 have_unexplored_frontier

| 项 | 说明 |
|---|---|
| 原型 | `int have_unexplored_frontier(void);` |
| 返回值 | `1` = 还存在前沿格子（已知空地 + 4 邻域有未知）；`0` = 无 |
| 副作用 | 无 |
| 线程安全 | 否 |

---

## 2. decision（决策层）

### 2.1 find_path_bfs

| 项 | 说明 |
|---|---|
| 原型 | `int find_path_bfs(Point start, Point goal, Point path[]);` |
| 参数 | `start`：起点；`goal`：终点；`path`：输出数组（调用方提供，容量至少 `MAX_PATH_LEN`；路径含起点在 [0]） |
| 返回值 | 路径长度（不含起点）；`0` = 找不到路径，或 **start/goal 越界（P0-b 入口校验直接返回 0）** |
| 副作用 | 写入 `path[]`；使用模块内 static 二维数组做 BFS 辅助，无全局污染 |
| 线程安全 | 否（内部使用 static 数组 `visited/prev/queue`，重入会互相覆盖） |

### 2.2 find_nearest_frontier

| 项 | 说明 |
|---|---|
| 原型 | `int find_nearest_frontier(Point start, Point *goal);` |
| 参数 | `start`：机器人当前位置；`goal`：输出参数，最近前沿坐标 |
| 返回值 | `1` = 找到可到达前沿；`0` = 无法继续探索 |
| 副作用 | 可能覆写 `*goal`；内部同样使用 static BFS 辅助空间 |
| 线程安全 | 否 |

### 2.3 decision_update（有限状态机）

| 项 | 说明 |
|---|---|
| 原型 | `void decision_update(RescueAgent *agent, int found, Point victim);` |
| 参数 | `agent`：输入/输出，读取 pos/battery，更新 `agent->state`（含救援分支读写 `agent->rescue_step`，见 P0-c）；`found`：是否在周围发现被困人员；`victim`：其坐标 |
| 返回值 | 无 |
| 副作用 | 修改 `agent->state`；控制台打印状态迁移日志 |
| 线程安全 | 否（含模块级状态，且依赖感知层全局地图） |

### 2.4 state_name

| 项 | 说明 |
|---|---|
| 原型 | `const char *state_name(AgentState s);` |
| 参数 | `s`：状态枚举值 |
| 返回值 | 状态文字名称（`"STANDBY"` 等）；非法值返回 `"???"` |
| 副作用 | 无 |
| 线程安全 | 是（无状态、只读常量表） |

---

## 3. execution（执行层）

> 本层是"执行 HAL"：把决策层想做的事翻译成后端动作，通过
> **ExecBackend 回调结构体**把"打印模拟文案"与"真实硬件驱动"解耦。
> 当前默认 mock 后端用 `printf` 模拟全部动作；第 5 步接真底盘时
> 只实现一整套 ExecBackend 回调并 `exec_set_backend()` 挂载，
> main.c / decision.c / perception.c 一行都不用改。
>
> **所有动作函数均返回 `int`（ExecResult 枚举），不再返回 void。**

### 3.0 返回码（ExecResult，execution.h）

| 返回码 | 数值 | 含义 | 调用方该怎么做 |
|---|---|---|---|
| `EXEC_OK` | 0 | 动作成功 | 继续正常流程 |
| `EXEC_ERR_PARAM` | 1 | 参数非法 | 修正参数后重试；若是内部 bug 则修调用方 |
| `EXEC_ERR_STATE` | 2 | 执行层未初始化（g_ready==0）或状态不允许 | 先 `exec_init()` 再动作；不要在 init 前调动作 |
| `EXEC_ERR_IO` | 3 | 设备 IO 失败（串口/GPIO/PWM 读写失败） | 记录并重试；连续 3 次移动失败触发安全急停（main.c `step_along`） |
| `EXEC_ERR_TIMEOUT` | 4 | 动作超时（move 超 `MOVE_TIMEOUT_MS` / 救援动作超 `ACTION_TIMEOUT_MS`） | 按卡阻处理：重试或急停；真机上可要求堵转保护联动 |
| `EXEC_ERR_ESTOP` | 5 | 被急停打断 | 立即停止后续动作，等待操作员恢复 |

> **失败时动作函数不打印任何内容**（避免错误信息混进正常动作输出），
> 由调用方按返回值决定如何上报/重试；`exec_result_name()` 把数值翻译成
> 可读名（"OK"/"ERR_PARAM"/...）供日志用。

### 3.1 单位与超时常量（execution.h）

| 宏 | 值 | 含义 |
|---|---|---|
| `GRID_MM` | 300 | 地图一格 = 300 毫米，履带底盘一格步进尺度；真后端 move() 按轮速×时间换算成 PWM 占空比 |
| `MOVE_TIMEOUT_MS` | 3000 | 单格移动超时：move() 起算，超过判 `EXEC_ERR_TIMEOUT`（走不到位=卡阻） |
| `ACTION_TIMEOUT_MS` | 2000 | 单个救援动作超时：detector/throw/alarm 共用，串口/IO 指令发出后等待应答的预算 |

### 3.2 生命周期函数（3 个）

| 函数 | 原型 | 约定 |
|---|---|---|
| `exec_init` | `int exec_init(void)` | 必须先于任何动作调用；成功返回 `EXEC_OK`（0），失败非 0。全程不打印。后端 init 指针可为 NULL（视为成功） |
| `exec_shutdown` | `void exec_shutdown(void)` | 结束时释放后端资源；幂等（可重复/提前调用）。**全程不打印**（基线保护铁律） |
| `exec_estop` | `int exec_estop(void)` | 硬件级急停，**即使未初始化（g_ready==0）也必须执行**；回调可为 NULL（视为成功）。成功打印"断电+抱闸"文案，失败打印"请立即人工断电"。mock 后端恒 `EXEC_OK` |

### 3.3 ExecBackend（后端抽象，真实硬件的唯一挂载点）

```c
typedef struct {
    const char *name;            /* 后端名，日志用 */
    int  (*init)(void);
    void (*shutdown)(void);
    int  (*move)(void);
    int  (*stop)(void);
    int  (*detector)(void);
    int  (*throw_package)(void);
    int  (*alarm)(void);
    int  (*estop)(void);
} ExecBackend;
```

九个函数指针对应：生命周期 2 个（init/shutdown）+ 动作 7 个
（move/stop/detector/throw_package/alarm/estop）——注意 estop 既是动作也是
急停，所以回调总数是 9。

**用法**：接真硬件只做两件事——
1. 实现一整套 9 个回调；
2. `exec_set_backend(&my_backend)` 挂载。
之后 main.c / decision.c / perception.c 一行都不用改。
`exec_set_backend(NULL)` 恢复默认 mock 后端；在 exec_init 之后调用
（先 shutdown 旧后端，再 init 新后端）。当前后端名用
`exec_backend_name()` 查询（未挂载时为 "mock"）。

### 3.4 机器人动作（7 个，全部 `int` 返回）

统一套路：`g_ready==0 → EXEC_ERR_STATE`；否则调对应回调（NULL →
`EXEC_OK`）；回调成功才打印原模拟文案并返回 `EXEC_OK`；回调失败直接
返回错误码（不打印）。mock 后端下行为与旧的纯 printf 版本逐字节一致。

| 函数 | 参数 | 成功时副作用 | 返回 |
|---|---|---|---|
| `int action_move(void)` | 无 | 打印"前进一格"动作 | `ExecResult` |
| `int action_stop(void)` | 无 | 打印"停止运动"动作 | `ExecResult` |
| `int action_detector(void)` | 无 | 打印"启动生命探测仪"动作 | `ExecResult` |
| `int action_throw_package(void)` | 无 | 打印"抛投救援包"动作 | `ExecResult` |
| `int action_alarm(void)` | 无 | 打印"启动声光报警"动作 | `ExecResult` |
| `int report_victim(Point p)` | 被困人员坐标 | 打印位置上报信息 | `ExecResult` |
| `int report_status(const RescueAgent *a)` | 机器人 | 打印 位置/状态/电量 | `ExecResult` |

任何动作调用方都可写 `exec_check(name, rc)` 式包装：rc != `EXEC_OK` 打
一行"失败"警告，但**不改变控制流**——失败照样走原来的路径。
唯一例外是移动失败（main.c `step_along`）：连续 3 次移动失败触发
硬件级安全急停并切入急停状态。

---

## 4. platform（平台抽象层）

> Windows 专属 API（`Sleep`/`GetTickCount64`）已收进本层，业务代码只
> 依赖本层接口，不再直接包含 `windows.h`。实现二选一：
> `platform_win.c`（Windows，当前默认且已验证）/ `platform_linux.c`
> （Linux 骨架，面向树莓派 4B，**未在 Linux 上验证**）。

| 函数 | 参数 | 返回值 | 副作用 | 线程安全 |
|---|---|---|---|---|
| `int platform_init(void)` | 无 | `0`=成功；非 0=失败（-1） | 做平台启动准备（当前占位，无实际动作） | 否（须在主线程启动期调用一次） |
| `void platform_delay_ms(int ms)` | `ms`：毫秒数（≥0，0 立即返回） | 无 | 阻塞当前线程约 `ms` 毫秒 | 否 |
| `unsigned long long platform_now_ms(void)` | 无 | 单调时钟毫秒数（64 位，测量间隔用，不保证与墙钟一致） | 无 | 是（只读） |

- **实现差异**：Windows 用 `Sleep()`/`GetTickCount64()`；Linux 用
  `nanosleep()`/`clock_gettime(CLOCK_MONOTONIC)`。
- **约定**：`main.c` 在 `map_init()` 之前先调 `platform_init()`，
  失败则向 `stderr` 报错并以退出码 `1` 终止。

---

## 5. 仿真基线追加约定（非三模块但相关）

- **构建**：`build/Makefile`（`all`/`clean`/`test`），无 make 时等价的
  `build/build.bat`；产物一律输出到 `build/`。平台由 `PLATFORM` 变量
  切换：Windows 默认 `win`，Linux 用 `make PLATFORM=linux`（本机不验证）。
- **自检模式**：`build/rescue_agent.exe --selftest`——主循环跳过
  `platform_delay_ms(SIM_DELAY_MS)` 零等待跑完整个任务，结束打印
  `SELFTEST PASS rounds=<n> rescued=<n> battery=<n>`；
  退出码 `0` 为通过，超过 1000 回合或状态非法打印
  `SELFTEST FAIL ...` 并返回 `1`；正常模式（不带参数）输出格式不变。
- **救援计步单一来源**：`RescueAgent.rescue_step`（common.h）是唯一计数；
  常量 `RESCUE_TOTAL_STEPS`（decision.h）为 3，main 与 decision 共用。

---

## 6. mission（任务生命周期状态机）

> 描述"一次任务"从开始到结束的完整生命周期，并向报告模块提供任务 id、
> 当前阶段、结束原因等元数据。
>
> **与 AgentState 的区别（重要，别混）**：`AgentState`（common.h）=
> 机器人此刻在干什么（巡航/救援/返航/急停…）；`MissionState` =
> 这次任务整体处于什么阶段（进行中/暂停/结束…）。二者相互独立，
> 一次任务只经历一次 begin、一次 end——也就是进程的一次运行。

### 6.1 任务状态（MissionState，mission.h）

| 状态 | 值 | 语义 |
|---|---|---|
| `MISSION_IDLE` | 0 | 尚未开始（进程刚起来） |
| `MISSION_RUNNING` | 1 | 任务进行中 |
| `MISSION_PAUSED` | 2 | 暂停（急停/人工接管时） |
| `MISSION_ABORTED` | 3 | 非正常结束（没救完就退出） |
| `MISSION_COMPLETED` | 4 | 正常完成（救完所有被困人员） |

**迁移规则（mission.c 强制，取值固定、顺序不许改）**：
- `IDLE → RUNNING`：只允许由 `mission_begin()` 触发，且只能一次
- `RUNNING → PAUSED`：只能由 `mission_pause()` 触发
- `PAUSED → RUNNING`：只能由 `mission_resume()` 触发
- `(任意非终态) → ABORTED`：由 `mission_abort()` 触发（终态不可逆）
- `RUNNING/PAUSED → COMPLETED`：由 `mission_complete()` 触发

### 6.2 接口（mission.h，共 11 个）

| 函数 | 返回 | 说明 |
|---|---|---|
| `int mission_begin(unsigned long long now_ms)` | `0`/-1 | 记录起始毫秒并生成任务 id（"M"+8 位十六进制，按开机毫秒生成，每次运行不同）；非 IDLE 重复开始返回 -1 |
| `int mission_pause(void)` | `0`/-1 | 急停/人工接管时调用（RUNNING→PAUSED）；其它状态 -1 且不改状态 |
| `int mission_resume(void)` | `0`/-1 | 操作员按 r/a 恢复（PAUSED→RUNNING）；其它状态 -1 且不改状态 |
| `int mission_abort(const char *reason)` | `0`/-1 | 任一态→ABORTED（终态除外）；reason 限英文 ASCII，NULL/空串用 "unspecified" |
| `int mission_complete(void)` | `0`/-1 | RUNNING/PAUSED→COMPLETED，结束原因是 "completed"；其它状态 -1 |
| `MissionState mission_state(void)` | 枚举 | 查询当前任务状态 |
| `const char *mission_state_name(MissionState s)` | 字符串 | 枚举→"IDLE"/"RUNNING"/"PAUSED"/"ABORTED"/"COMPLETED"，非法值 "UNKNOWN" |
| `const char *mission_id(void)` | 字符串 | "M"+8 位十六进制；未开始时返回 "" |
| `const char *mission_end_reason(void)` | 字符串 | 结束原因（英文 ASCII）；未结束时返回 "" |
| `int mission_should_continue(void)` | `1`/`0` | 返回 0 仅当已 ABORTED/COMPLETED；IDLE/RUNNING/PAUSED 一律返回 1 |
| `unsigned long long mission_elapsed_ms(void)` | 毫秒 | 任务已到终态（ABORTED/COMPLETED）时返回本次任务毫秒耗时（`platform_now_ms() - 开始毫秒`）；未开始/进行中返回 0。只读接口，不改状态 |

> **统一错误规则**：所有"迁移"类函数（begin/pause/resume/abort/
> complete）在非法迁移时一律返回 -1 且不改状态，只有返回 0 才推进
> 状态。这是本模块的约定，别少判。

### 6.3 mission_should_continue 为什么 PAUSED 必须返回 1

主循环守卫返回 0 仅当已经进入终态。特别地，`PAUSED` 必须返回 1——
急停之后主循环还得继续转，才能等操作员按 `r`/`a` 恢复；若 PAUSED
返回 0，主循环当场退出，`--keys` 第 8 回合"急停后恢复巡航"就测不到，
验收必挂。这是刻意设计，不是漏判。

---

## 7. report（结构化任务日志，JSON Lines）

> main.c 里加了两个开关：`--report <path>` 把主循环里的事件以
> "一行一条 JSON"落盘；`--report-check <path>` 独立校验这份文件。
> 默认（不带 `--report`）程序行为与基线 100% 一致：日志模块只计数、
> 不落盘、零副作用。

### 7.1 单行格式（字段顺序固定，不许调换、不许加字段）

```json
{"seq":1,"t_ms":1234,"round":0,"type":"mission_start","mission":"M1A2B3C4D","payload":{}}
```

| 字段 | 说明 |
|---|---|
| `seq` | 从 1 开始连续递增（断链 = 中间缺记录） |
| `t_ms` | 单调时钟毫秒（`platform_now_ms()`），单调不减 |
| `round` | 当前回合号（mission_start 固定为 0） |
| `type` | 事件类型，9 个白名单之一 |
| `mission` | 本次任务 id（每次运行不同） |
| `payload` | 事件专属负载，必须是合法单行 JSON 对象 |

### 7.2 事件类型白名单（9 个）

`mission_start` / `state_change` / `victim_found` / `victim_rescued` /
`estop` / `manual_enter` / `manual_exit` / `mission_end` / `telemetry`。
其中 `mission_start` 恰 1 条、居首位且 seq=1；`mission_end` 恰 1 条且
必须是最后一行。`telemetry` 每回合一条，急停/手动保持时也会写，
供 Web 仪表盘使用。

### 7.3 payload 的 ASCII 字符白名单（为什么不需要转义器）

`report_emit` 的 payload 只允许 ASCII 字母/数字和
`{ } [ ] " : , _ - .` 以及空格。因为白名单里**没有反斜杠、没有中文、
没有嵌引号嵌套**，一行 for 循环即可保证输出永远是合法单行 JSON——
所以**完全不需要 JSON 转义器**，纯 C99 零第三方依赖。
代价是"结束原因"这类文字只能用英文枚举：`battery_empty` /
`low_battery` / `completed` / `operator_quit` / `loop_end`。这是刻意取舍。

### 7.4 命令行开关

| 开关 | 用法 |
|---|---|
| `--report <path>` | 配合正常/--selftest/--keys 运行把日志落盘到 `<path>`；`report_init` 用 "w" 模式（重跑覆盖，不会追加出重复 seq）；成功/失败提示只走 stderr |
| `--report-check <path>` | 独立校验入口：只读文件、不进主循环、不打印横幅，stdout 只有一行 `REPORTCHECK ...` |

### 7.5 report_verify 的失败原因（先声明边界）

`report_verify` 是**结构校验，不是完整 JSON 解析**：它不解析 JSON 语义，
只逐行检查下面这些结构性质。失败时打印
`REPORTCHECK FAIL line=<n> reason=<原因>` 并返回 1；全部通过打印
`REPORTCHECK PASS records=<n>` 并返回 0。原因共 11 类：

| reason | 触发条件 |
|---|---|
| `cannot_open` | 文件打不开 |
| `bad_braces` | 行首不是 `{` 或行尾不是 `}`，或括号数量不等 |
| `missing_field` | 4 个关键字段（seq/t_ms/round/type）缺一个或多个 |
| `seq_not_increasing` | seq 不等于期望的连续值 |
| `t_ms_decreasing` | 时间戳比上一行小 |
| `bad_type` | type 不在 9 个白名单里 |
| `empty_file` | 一条记录都没有 |
| `start_not_first` | 没有 mission_start，或其 seq 不是 1 |
| `too_many_start` | mission_start 不止一条 |
| `end_not_last` | 没有 mission_end，或最后一行不是 mission_end |
| `too_many_end` | mission_end 不止一条 |

---

## 8. 6 种运行模式速查表

| 模式 | 命令（在项目根目录） | 期望输出（关键行） | 期望退出码 |
|---|---|---|---|
| 默认演示 | `build\rescue_agent.exe` | 横幅 + 逐回合 位置/状态/电量/探索进度，结束打印"模拟运行结束"汇总 | 0 |
| 自检 | `build\rescue_agent.exe --selftest` | 最后一行 `SELFTEST PASS rounds=103 rescued=1 battery=0` | 0 |
| 按键脚本 | `build\rescue_agent.exe --keys "5:s>ESTOP,8:r>PATROL,12:m>MANUAL,15:a>PATROL"` | 4 行 `KEYTEST round=N 状态=X 与期望一致` + 最后一行 `KEYTEST PASS rounds=112 rescued=1 battery=0` | 0 |
| HAL 自测 | `build\rescue_agent.exe --hal-test` | 5 个动作文案 + 急停文案 + `HALTEST PASS actions=5 init=0 estop=0` | 0 |
| 状态机自检 | `build\rescue_agent.exe --fsm-test` | `FSMTEST PASS cases=7` | 0 |
| 日志校验 | `build\rescue_agent.exe --report-check docs\samples\r.jsonl` | 一行 `REPORTCHECK PASS records=8` | 0 |

> `--report <path>` 不是独立模式，是对上述模式的附加开关：先用
> `--selftest --report <path>` 生成日志，再 `--report-check <path>` 校验。