/*
 * ============================================================================
 * execution.h —— 执行层（Execution HAL，硬件抽象层）头文件
 * ----------------------------------------------------------------------------
 * 作用：把"决策层想做什么"翻译成"执行层怎么做"的统一接口。
 *
 * 现状：mock 后端（execution.c 内部 exec_backend_mock）把所有动作
 *       printf 打印模拟文字，只演示"控制信号 → 反馈"。
 * 未来：接真实底盘（树莓派 + 电机驱动器 / 舵机 / 传感器）时，
 *       只需实现一个 ExecBackend 结构体并用 exec_set_backend 挂载，
 *       main.c、decision.c、perception.c 一行都不用改。
 *
 * 返回码：所有动作函数返回 ExecResult（见下），调用方据此判断
 *         该动作是否成功。返回 EXEC_OK 之外的码时，动作函数不会
 *         打印任何内容（避免把错误信息混进正常输出）。
 * ============================================================================
 */

#ifndef EXECUTION_H
#define EXECUTION_H

#include "common.h"        /* Point、RescueAgent、AgentState */

/* ============================ 单位与超时常量 ============================
 * GRID_MM          地图一格对应的真实世界尺度 = 300 毫米。
 *                  履带式救援底盘以"一格 = 300mm"为步进单位，
 *                  真后端 move() 用轮速 × 时间把 300mm 换算成 PWM 占空比。
 * MOVE_TIMEOUT_MS  单格移动超时 3000ms：move() 起算，超过即判 EXEC_ERR_TIMEOUT
 *                  （走不到位说明卡阻，要求电机堵转保护联动).
 * ACTION_TIMEOUT_MS 单个救援动作超时 2000ms：detector/throw/alarm 共用，
 *                  串口/IO 指令发出后等待应答的预算时间。
 * ============================================================================
 */
#define GRID_MM            300   /* 地图一格 = 300 毫米，履带底盘一格尺度 */
#define MOVE_TIMEOUT_MS   3000   /* 单格移动超时 */
#define ACTION_TIMEOUT_MS 2000   /* 单个救援动作超时 */

/* ============================ 执行返回码 ============================
 * 所有执行动作函数（含生命周期、后端回调）统一用本枚举作返回值。
 * 数值固定、顺序不可改：已有调用方按数值/名称依赖。
 * ==================================================================== */
typedef enum {
    EXEC_OK          = 0,   /* 成功 */
    EXEC_ERR_PARAM   = 1,   /* 参数非法 */
    EXEC_ERR_STATE   = 2,   /* 执行层未初始化或状态不允许 */
    EXEC_ERR_IO      = 3,   /* 设备 IO 失败 */
    EXEC_ERR_TIMEOUT = 4,   /* 动作超时 */
    EXEC_ERR_ESTOP   = 5    /* 被急停打断 */
} ExecResult;

/* ============================ 生命周期（3 个） ============================
 * 统一约定：
 *   exec_init()     先于任何动作调用；成功返回 EXEC_OK（0），失败非 0。
 *   exec_shutdown() 结束时释放后端资源；可重复/提前调用，幂等。
 *   exec_estop()    硬件级急停，无条件尽力执行（g_ready==0 也执行）。
 * ========================================================================== */
int  exec_init(void);      /* 0=成功，非0=失败 */
void exec_shutdown(void);
int  exec_estop(void);     /* 硬件级急停，必须无条件尽力成功 */

/* ============================ 机器人动作（7 个） ============================
 * 返回值一律是 ExecResult（见上）。动作失败时只返回错误码、不打印，
 * 由调用方决定如何上报/重试。所有动作需要在 exec_init 成功之后调用。
 * ========================================================================== */
int action_move(void);         /* 前进一格（模拟电机转动） */
int action_stop(void);         /* 停止（模拟刹车） */
int action_detector(void);     /* 启动生命探测仪 */
int action_throw_package(void);/* 抛投救援包 */
int action_alarm(void);        /* 启动声光报警 */
int report_victim(Point p);              /* 上报被困人员位置 */
int report_status(const RescueAgent *a); /* 上报机器人当前状态 */

/* ============================ 后端抽象（本步核心） ============================
 * ExecBackend：真实硬件驱动的唯一挂载点。每个函数指针对应一个动作回调。
 * 下一步接真底盘时，只需：
 *   1) 实现一整套 9 个函数（init/shutdown/move/stop/detector/
 *      throw_package/alarm/estop）；
 *   2) 用 exec_set_backend(&my_backend) 挂载；
 *   3) main.c、decision.c、perception.c 一行都不用改。
 * ========================================================================== */
typedef struct {
    const char *name;            /* 后端名，日志用 */
    int  (*init)(void);          /* 初始化底层设备驱动 */
    void (*shutdown)(void);      /* 释放底层设备驱动 */
    int  (*move)(void);          /* 电机前进一格 = 300mm */
    int  (*stop)(void);          /* 刹车 */
    int  (*detector)(void);      /* 启动生命探测仪 */
    int  (*throw_package)(void); /* 抛投救援包 */
    int  (*alarm)(void);         /* 声光报警 */
    int  (*estop)(void);         /* 硬件级急停 */
} ExecBackend;

/* 挂载后端。传 NULL 恢复默认 mock 后端（execution.c 内置）。
 * 在 exec_init 之后调用：先 shutdown 旧后端，再 init 新后端。 */
int exec_set_backend(const ExecBackend *b);

/* 当前后端名称（未调用 exec_set_backend 时为 mock 后端名）。 */
const char *exec_backend_name(void);

/* ============================ 诊断函数 ============================ */
/* ExecResult 数值 → 可读名字，如 EXEC_OK→"OK"、EXEC_ERR_IO→"ERR_IO"。
 * 非法数值返回 "ERR_UNKNOWN"。用于日志。 */
const char *exec_result_name(int r);

/* 1 = 执行层已成功初始化（exec_init 成功且未 shutdown）。 */
int exec_is_ready(void);

/* ★ 仿真增强：flaky mock 后端概率性失败开关
 * enable(1) 开启：mock 后端约 1% 概率返回 EXEC_ERR_TIMEOUT；
 * enable(0) 关闭（默认）：所有 mock 动作恒返回 EXEC_OK，向后兼容基线。 */
void exec_enable_flaky(int v);

#endif /* EXECUTION_H */