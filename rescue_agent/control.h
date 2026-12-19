/*
 * ============================================================================
 * control.h —— 人工干预控制模块（头文件）
 * ----------------------------------------------------------------------------
 * 作用：把"操作员按键/脚本"翻译成结构化命令（Command），并对外提供
 * 命令轮询与名称映射。所有底层按键读取都走 platform_poll_key()，
 * 控制模块自身不直接接触任何平台 API，保持与 platform 层的隔离。
 *
 * 按键约定（s/r/m/a/q）：
 *   s → 急停 ESTOP（进入 STATE_ESTOP，主循环只上报不自动决策）
 *   r → 恢复 PATROL（从急停/手动回到自动巡航）
 *   m → 手动 MANUAL（进入 STATE_MANUAL，主循环只上报不自动决策）
 *   a → 自动 PATROL（回自动模式，同 r 的效果）
 *   q → 退出 QUIT（结束主循环）
 *
 * --keys 脚本模式：由 control_load_script() 预载
 *   "回合:按键>期望状态名,..." 形式的确定性测试脚本，
 *   control_script_cmd(round) 按回合返回应注入的命令，配合
 *   control_script_expected() 与 control_state_en() 做断言（KEYTEST）；
 *   该模式下 control_poll() 不读键盘（返回 CMD_NONE）。
 * ============================================================================
 */

#ifndef CONTROL_H
#define CONTROL_H

#include "common.h"        /* AgentState */

typedef enum {
    CMD_NONE,        /* 无命令（本轮无按键 / 脚本未命中） */
    CMD_ESTOP,       /* 急停：s */
    CMD_RESUME,      /* 恢复自动巡航：r */
    CMD_MANUAL,      /* 进入手动：m */
    CMD_AUTO,        /* 切回自动：a */
    CMD_QUIT         /* 退出运行：q */
} Command;

/* 非阻塞轮询一个操作员命令（读一个按键并翻译）。
 * 无按键返回 CMD_NONE；--keys 脚本模式激活时恒返回 CMD_NONE
 * （脚本命令由 control_script_cmd() 单独提供）。
 * 参数：无。返回：Command。副作用：消费一次按键。 */
Command control_poll(void);

/* Command 枚举 → 中文名（用于日志打印，如 "急停"）。
 * 参数：c 命令。返回：静态字符串。副作用：无。 */
const char *control_name(Command c);

/* AgentState 枚举 → 英文标识（用于 --keys 脚本断言的"期望状态名"，
 * 如 STATE_PATROL→"PATROL"。注意：与 decision 层的 state_name()
 * 中文显示名是两个体系，互不干扰）。
 * 参数：s 状态。返回：静态字符串。副作用：无。 */
const char *control_state_en(AgentState s);

/* 预载 --keys 确定性测试脚本。
 * 格式："回合:按键>期望状态名,..."，按键限 s/r/m/a/q，
 * 期望状态名为英文大写标识（PATROL/MANUAL/ESTOP/RETURN/DONE 等）。
 * 参数：script 脚本字符串。返回：成功解析的条目数；格式非法返回 0。
 * 副作用：覆盖并清空上一份脚本缓冲。 */
int control_load_script(const char *script);

/* 脚本已预载且含有效条目时返回 1，否则 0。 */
int control_script_active(void);

/* 按当前回合取应注入的脚本命令；未命中返回 CMD_NONE。
 * 参数：round 当前回合号（>=1）。副作用：命中时内部推进脚本游标，
 * 并把该条目的期望状态名暴露给 control_script_expected()。 */
Command control_script_cmd(int round);

/* 最近一次命中的脚本条目对应的"期望英文状态名"（用于断言）。
 * 仅在 control_script_cmd() 返回非 CMD_NONE 后有定义。 */
const char *control_script_expected(void);

#endif /* CONTROL_H */