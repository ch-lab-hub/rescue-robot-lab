/*
 * ============================================================================
 * mission.h —— 任务生命周期状态机（头文件）
 * ----------------------------------------------------------------------------
 * 作用：描述"一次任务"从开始到结束的完整生命周期，并向报告模块
 * (report.c) 提供任务 id、当前阶段、结束原因等元数据。
 *
 * 与 AgentState 的区别（重要，别混）：
 *   AgentState   = 机器人此刻在干什么（巡航/救援/返航/急停...）
 *   MissionState = 这次任务整体处于什么阶段（进行中/暂停/结束...）
 * 一次任务只会经历一次 begin、一次 end —— 也就是进程的一次运行。
 * ============================================================================
 */

#ifndef MISSION_H
#define MISSION_H

/* ============================ 任务状态枚举 ============================
 * 状态迁移限制（由 mission.c 强制）：
 *   IDLE → RUNNING           只允许由 mission_begin() 触发，且只能一次
 *   RUNNING → PAUSED         只能由 mission_pause() 触发
 *   PAUSED  → RUNNING        只能由 mission_resume() 触发
 *   (任意非终态) → ABORTED    由 mission_abort() 触发（终态不可逆）
 *   RUNNING/PAUSED → COMPLETED 由 mission_complete() 触发
 * IDLE/RUNNING/PAUSED/ABORTED/COMPLETED 取值固定，顺序不许改。 */
typedef enum {
    MISSION_IDLE      = 0,   /* 尚未开始（进程刚起来） */
    MISSION_RUNNING   = 1,   /* 任务进行中 */
    MISSION_PAUSED    = 2,   /* 暂停（急停/人工接管时） */
    MISSION_ABORTED   = 3,   /* 非正常结束（没救完就退出） */
    MISSION_COMPLETED = 4    /* 正常完成（救完所有被困人员） */
} MissionState;

/* 开始任务：记录起始毫秒时间并生成任务 id。
 * now_ms 为单调时钟毫秒数（platform_now_ms()）。
 * 返回 0 = 成功；若当前状态不是 IDLE（重复开始）返回 -1。
 * 副作用：状态置 RUNNING，生成 g_id/g_begin_ms。 */
int  mission_begin(unsigned long long now_ms);

/* 暂停任务（RUNNING -> PAUSED）。急停/人工接管时调用。
 * 返回 0 = 成功；其它状态返回 -1 且不改状态。
 * 注意：暂停后主循环仍应继续（见 mission_should_continue）。 */
int  mission_pause(void);

/* 恢复任务（PAUSED -> RUNNING）。操作员按 r/a 恢复时调用。
 * 返回 0 = 成功；其它状态返回 -1 且不改状态。 */
int  mission_resume(void);

/* 异常终止任务：任一状态 -> ABORTED（终态 ABORTED/COMPLETED 除外）。
 * reason_ascii 为英文结束原因（限 ASCII，供 JSON 落盘）；NULL/空串用
 * "unspecified"。返回 0 = 成功；终态返回 -1。 */
int  mission_abort(const char *reason_ascii);

/* 正常完成任务：RUNNING/PAUSED -> COMPLETED；其它状态返回 -1。
 * 副 作用：结束原因记为 "completed"。 */
int  mission_complete(void);

/* 查询当前任务状态。 */
MissionState mission_state(void);

/* MissionState 枚举 -> 英文名（"IDLE"/"RUNNING"/"PAUSED"/"ABORTED"/
 * "COMPLETED"），非法值返回 "UNKNOWN"。 */
const char *mission_state_name(MissionState s);

/* 本任务 id："M" + 8 位十六进制（ASCII），未开始时返回 ""。 */
const char *mission_id(void);

/* 结束原因（英文 ASCII）：未结束时返回 ""。 */
const char *mission_end_reason(void);

/* 任务已终止（ABORTED / COMPLETED）时返回本次任务毫秒耗时
 * （platform_now_ms() - 开始毫秒）；任务尚未开始或仍在进行返回 0。
 * 只读接口，不改任何状态。 */
unsigned long long mission_elapsed_ms(void);

/* 主循环是否应继续：返回 0 仅当已 ABORTED / COMPLETED；
 * IDLE / RUNNING / PAUSED 一律返回 1。
 * ★ PAUSED 必须返回 1：急停后主循环要继续转，等操作员按 r 恢复，
 *   否则 KEYTEST 第 8 回合"急停后恢复巡航"永远测不到。 */
int  mission_should_continue(void);

#endif /* MISSION_H */