# rescue_baseline

基线快照目录：保存早期版本的一次完整自检运行输出，作为回归对比的"黄金样本"。

Baseline snapshots: golden output from a full self-test run of the earlier build, kept for regression comparison.

## Contents / 内容

| File | Meaning / 说明 |
|---|---|
| `selftest.out` / `selftest.err` | 主自检运行输出（103 回合，救出 1 人，电量耗尽结束）/ Main self-test (103 rounds, 1 rescued, battery exhausted) |
| `fsm.out` / `fsm.err` | 状态机自检 / FSM self-test |
| `hal.out` / `hal.err` | 执行层自检 / Hardware abstraction layer self-test |
| `keys.out` / `keys.err` | 人工干预按键脚本测试 / Manual-control key script test |
| `reportcheck.out` / `reportcheck.err` | 任务日志结构校验 / Mission-log structure check |

## Why keep it / 为什么保留

回归测试的意义不只是"通过"，还要能证明输出没有悄悄漂移。把历史输出固定下来，改完代码后重跑一遍对比，就能发现意外变化。

Regression testing is not just about "passing" — it proves output has not silently drifted. Pinning a historical run lets you catch unintended changes by diffing a fresh run against it.

## Compare / 对比方法

```bash
cd ../rescue_agent
./build/rescue_agent.exe --selftest > ../rescue_baseline/selftest.new.out
diff ../rescue_baseline/selftest.out ../rescue_baseline/selftest.new.out
```

当前版本与基线在 `selftest.out` 上仅差一个 UTF-8 BOM，行为一致。
The current build differs from the baseline only by a UTF-8 BOM in `selftest.out`; behavior is identical.
