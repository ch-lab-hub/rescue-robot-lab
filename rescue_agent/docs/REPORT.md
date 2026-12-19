# 任务日志（任务生命周期 + JSON Lines）说明

本文用大白话讲：为什么要写任务日志、日志里都有哪些事件、
怎么用、以及怎么证明校验器不是"永远 PASS"。

---

## 1. 为什么要结构化日志

- 现在的 `printf` 只能**人眼看**：屏幕一直在滚，程序自己没法回读，
  出了事只能翻屏、截图、人肉对时间线。
- `JSON Lines`（一行一条 JSON）是**机器可解析**的：
  可以一行 `json.loads` 全部读进来，直接喂给图表脚本、评分脚本、
  或者发到上位机做回溯。
- 自带 `--report-check` **自校验**：程序能证明"这份日志是真的完整
  （有开始、有结束、序号连续、事件顺序合法）"，而不是"看起来有"。
  后续接真硬件时，日志+自校验就是排查现场事故的第一手证据。

---

## 2. 事件表

| type | 什么时候产生 | round 取值 | payload 字段 | 含义 |
|------|-------------|-----------|--------------|------|
| `mission_start` | 程序 init 成功、进入主循环前 | 0 | `{}` | 任务开始（整个运行只此一条，永不重复） |
| `state_change` | 机器人状态机状态切换的当回合 | 当前回合 | `{"from","to"}` | 出现一次切换记一条，from/to 都是英文状态名 |
| `victim_found` | 感知到被困人员 | 当前回合 | `{"x","y"}` | 报告发现被困人员的位置格子 |
| `victim_rescued` | 一次救援动作全做完 | 当前回合 | `{"x","y","index"}` | 完成一次营救，index 是累计第几名 |
| `estop` | 操作员按键 s 急停 | 当前回合 | `{"reason":"operator"}` | 人工急停事件 |
| `manual_enter` | 操作员按键 m 进入手动 | 当前回合 | `{}` | 人工接管开始 |
| `manual_exit` | 操作员按键 r / a 退出手动回到巡航 | 当前回合 | `{}` | 人工接管结束 |
| `mission_end` | 主循环结束、run_finished 时 | 当前回合 | `{"state","reason","rescued","rounds","elapsed_ms"}` | 任务收尾，state 是最终任务状态（ABORTED/COMPLETED） |
| `telemetry` | 每回合结束、急停/手动保持时 | 当前回合 | `{"battery","x","y","explored","remaining","state"}` | 实时状态快照，供 Web 仪表盘 |

- `telemetry` 每回合一条（含初始化回合 round 0），由 `--report` 模式写入，
  供前端按 SSE/轮询实时刷新；**旧日志没有 telemetry 仍然兼容**——它只是
  新增事件类型，结构校验器只要求事件在 9 类白名单内，不强制每类都出现。
- `mission_end` 的 `reason` 是英文枚举：`battery_empty` / `low_battery` /
  `completed` / `operator_quit` / `loop_end`，前端自行映射中文文案。
- `elapsed_ms` 只在终态（ABORTED/COMPLETED）有效，标识本次任务毫秒耗时。

单行格式（字段顺序固定）：
```json
{"seq":1,"t_ms":1234,"round":0,"type":"mission_start","mission":"M1A2B3C4D","payload":{}}
```

- `seq`：从 1 开始连续递增
- `t_ms`：单调时钟毫秒（platform_now_ms）
- `round`：回合号（mission_start 固定为 0）
- `mission`：本次任务 id（"M"+8 位十六进制，按开机毫秒生成，每次运行不同）
- `payload`：事件专属负载

---

## 3. 怎么用（三条命令）

```bat
:: 1) 跑一次自检并写日志
rescue_agent.exe --selftest --report r.jsonl
::    → 预期：SELFTEST PASS rounds=103 rescued=1 battery=0；
::      stderr 有 "[上报] 任务日志已开启：r.jsonl"（提示走 stderr 不污染 stdout）；
::      r.jsonl 生成，首条是 mission_start、结尾是 mission_end

:: 2) 校验这份日志的结构
rescue_agent.exe --report-check r.jsonl
::    → 预期：REPORTCHECK PASS records=N（退出码 0）

:: 3) 用标准 JSON 解析器（例如 python）逐行解析，证明文件是合法 JSON Lines：
::    python -c "import json,sys;[json.loads(l) for l in open('r.jsonl')]"
```

注意两个模式互不干扰：
- `--report` 一律配合正常/自检/脚本逻辑一起跑，把运行过程记下来；
- `--report-check <file>` 是独立校验入口，只读文件、不进主循环、
  不打印横幅，输出就一行 `REPORTCHECK ...`。

> **报告素材**：`docs/samples/r.jsonl` 是本项目保留的一份任务日志示例，
> 由 `rescue_agent.exe --selftest --report r.jsonl` 生成（103 回合
> 电量耗尽收尾，8 条事件），供阅读与 `--report-check` 校验演示使用。

---

## 4. 怎么证明校验器不是"永远 PASS"

光看 `REPORTCHECK PASS` 会说"可能有名单爱好者"——所以要做反证，
故意制造坏文件，看校验器是不是真的会报错：

```bat
:: 场景一：删掉最后一行（mission_end 丢失）
copy r.jsonl bad1.jsonl
powershell -Command "Get-Content bad1.jsonl | Select-Object -SkipLast 1 | Set-Content bad1.jsonl"
rescue_agent.exe --report-check bad1.jsonl
:: → 预期：REPORTCHECK FAIL reason=end_not_last（退出码 1）
::   因为"任务没结束"还能 PASS 的话，等于日志永远合格，没有意义

:: 场景二：把第二行的 seq 篡改成 99
copy r.jsonl bad2.jsonl
powershell -Command "$t=Get-Content bad2.jsonl; $t[1]=$t[1] -replace '\"seq\":2','\"seq\":99'; Set-Content bad2.jsonl $t"
rescue_agent.exe --report-check bad2.jsonl
:: → 预期：REPORTCHECK FAIL reason=seq_not_increasing（退出码 1）
::   序号断链说明中间缺记录（掉日志大概率就是断 seq），必须拦

:: 场景三：空文件
type nul > empty.jsonl
rescue_agent.exe --report-check empty.jsonl
:: → 预期：REPORTCHECK FAIL reason=empty_file（退出码 1）
```

为什么这两三条"反证"测试重要：
> 一个永远打印 PASS 的校验器等于没有校验。
> 只有我们亲手把它打 FAIL，才证明它真的在干活。

---

## 附：payload 字符白名单（为什么"原因"只能是英文）

payload 里只允许 ASCII 的字母、数字和 `{ } [ ] " : , _ - . 空格`。
这意味着我们**不需要写 JSON 转义器**（没有反斜杠、没有中文、没有
嵌引号嵌套），一行 for 循环就能保证输出永远是合法单行 JSON。
代价是"原因"这类文字只能用英文枚举：`battery_empty` /
`low_battery` / `completed` / `operator_quit` / `loop_end`。
这是刻意取舍——换来的是**纯 C 实现、零第三方依赖**、每行必胜合法。