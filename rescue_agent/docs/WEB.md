# Web 实时对接说明

本文讲 C 端任务日志如何被前端页面实时消费：日志源、启动方式、
事件结构、SSE 桥接协议，以及"哪些数据还没接"的诚实约定。

---

## 1. 数据源：build/run.jsonl

C 程序用 `--report <path>` 把运行过程写成一个 **JSON Lines** 文件
（每行一条合法 JSON，行尾只一个 `\n`）。文件路径任意，建议与下面
桥接命令保持一致。

启动方式（两种）：

```bat
:: 实时演示：默认 1 秒/回合，边跑边写，适合网页实时刷新
build\rescue_agent.exe --report build\run.jsonl

:: 快速回放：--selftest 瞬间跑完（零等待），生成完整日志后回放
build\rescue_agent.exe --selftest --report build\run.jsonl
```

`--report-check` 可以随时校验文件结构：
```bat
build\rescue_agent.exe --report-check build\run.jsonl
```
预期输出 `REPORTCHECK PASS records=N`。

---

## 2. 固定字段

每一行都包含 6 个固定字段，顺序固定：

| 字段 | 含义 |
|------|------|
| `seq` | 从 1 开始连续递增的序号 |
| `t_ms` | 单调时钟毫秒（platform_now_ms） |
| `round` | 回合号（mission_start / 初始化回合为 0） |
| `type` | 事件类型（下表 9 类之一） |
| `mission` | 本次任务 id（"M" + 8 位十六进制，每次运行不同） |
| `payload` | 事件专属负载（大括号 JSON 对象） |

示例行：
```json
{"seq":1,"t_ms":1234,"round":0,"type":"mission_start","mission":"M1A2B3C4D","payload":{}}
```

---

## 3. 9 类事件表

| type | 什么时候产生 | payload 字段 |
|------|-------------|--------------|
| `mission_start` | 程序 init 成功、进入主循环前（round=0） | `{}` |
| `state_change` | 状态机状态切换的当回合 | `{"from","to"}` |
| `victim_found` | 感知到被困人员 | `{"x","y"}` |
| `victim_rescued` | 一次救援动作全做完 | `{"x","y","index"}` |
| `estop` | 操作员按键 s 急停 | `{"reason":"operator"}` |
| `manual_enter` | 操作员按键 m 进入手动 | `{}` |
| `manual_exit` | 操作员按键 r / a 退出手动回到巡航 | `{}` |
| `mission_end` | 主循环结束、run_finished 时 | `{"state","reason","rescued","rounds","elapsed_ms"}` |
| `telemetry` | 每回合结束、急停/手动保持时 | `{"battery","x","y","explored","remaining","state"}` |

---

## 4. 前端回放示例（纯前端，无服务端）

纯静态页面直接 fetch 日志文件即可：

如果前端页面不在项目根目录，请按静态服务器的实际路径调整，
或把 build/run.jsonl 复制到页面同目录。

```js
fetch('build/run.jsonl')
  .then(r => r.text())
  .then(t => t.trim().split('\n').map(JSON.parse))
  .then(records => {
    for (const rec of records) {
      if (rec.type === 'telemetry') {
        console.log(`round=${rec.round} battery=${rec.payload.battery} ` +
                    `pos=(${rec.payload.x},${rec.payload.y}) state=${rec.payload.state}`);
      }
    }
  });
```

---

## 5. 实时约定（SSE 桥接）

演示/实时页面不想反复整文件轮询，可以用仓库附带的桥接脚本
`tools/log_bridge.py` 把新增行实时推给浏览器：

```bat
python tools/log_bridge.py --log build/run.jsonl --port 8000
```

- `GET /health` → 200，正文 `ok`
- `GET /events` → `text/event-stream`，每条消息：
  ```
  data: <原样一行JSON>
  
  ```
- 其它路径 → 404
- 支持多客户端同时连接（ThreadingHTTPServer）。每个 SSE 连接都有独立
  的文件读取偏移，新连接会从文件头开始重放历史数据；前端应按 seq
  去重，不要假设只会收到新行。

前端订阅：
```js
const es = new EventSource('http://127.0.0.1:8000/events');
es.onmessage = e => console.log(JSON.parse(e.data));
```

> 注意：桥接本身不生成任何数据，数据合法性由 C 端 `--report` 写盘保证；
> 每个新连接都会从日志开头重放历史行，之后持续推送新增行，
> 前端必须按 seq 去重，不能假设只会收到新行。

当前桥接默认只监听 `127.0.0.1`，适合前端和 C 程序在同一台电脑上联调。
如果前端在另一台电脑，不能直接连 `127.0.0.1:8000`；
需要端口转发，或后续给 `log_bridge.py` 增加 `--host 0.0.0.0` 并用局域网 IP。
当前版本不要直接暴露到公网。

---

## 6. 状态枚举映射

`state` 字段是英文枚举，前端显示前自行映射：

| 枚举 | 含义（前端建议文案） |
|------|---------------------|
| `PATROL` | 巡航搜索 |
| `GO_RESCUE` | 前往救援 |
| `RESCUING` | 执行救援 |
| `RETURN` | 返航 |
| `MANUAL` | 手动控制 |
| `ESTOP` | 急停 |
| `DONE` | 任务完成 |

`mission_end` 的 `state` 是任务状态（`ABORTED` / `COMPLETED`），
`reason` 是英文枚举：`battery_empty` / `low_battery` / `completed` /
`operator_quit` / `loop_end`，也由前端自行映射中文。

---

## 7. 未接入数据（诚实约定）

当前日志**没有**视频、红外、震动、AI 分析等传感器数据。
页面里与这些相关的仪表必须标注"**待接入**"状态，显示占位（0 或
空值），**不要用随机造假数据**填充。只有 C 端真实写盘的事件
（上表 9 类）可以显示为真实数值。

---

## 8. 前端入口说明

仓库 `web/` 下有三个页面，定位明确如下：

| 页面 | 定位 |
|------|------|
| `web/index.html` | **正式交付入口**：数据验收、联调、演示都以此页为准 |
| `web/index-standalone.html` | 离线单文件备份/演示版：功能与正式版一致，独立可分发，脱机时用 |
| `web/demo.html` | 旧视觉样稿：仅作早期设计参考保留，**不**作为正式数据验收入口 |

约定：

- `web/index.html` 是正式交付入口，验收前端功能一律打开它；
- `web/index-standalone.html` 是离线单文件备份/演示版，不参与正式数据验收；
- `web/demo.html` 只是旧视觉样稿，保留但不作为正式数据验收入口。