/*
 * ============================================================================
 * mission.c —— 任务生命周期状态机（实现）
 * ----------------------------------------------------------------------------
 * 依赖：纯 C 标准库（stdio.h / string.h）。
 * 状态只保存在本文件静态变量里，外界通过 mission.h 的 9 个接口访问。
 * 一次进程运行只允许 begin 一次、end 一次；一切迁移规则见各函数注释。
 * ============================================================================
 */

#include <stdio.h>
#include <string.h>

#include "mission.h"
#include "platform.h"       /* platform_now_ms()：mission_elapsed_ms() 用 */

/* ============================ 内部状态 ============================ */
static MissionState g_state = MISSION_IDLE;
static char g_id[16] = "";              /* "M" + 8 位十六进制 + '\0' */
static char g_reason[32] = "";          /* 结束原因（英文 ASCII） */
static unsigned long long g_begin_ms = 0;

/* ============================ 任务开始 ============================ */
int mission_begin(unsigned long long now_ms)
{
    if (g_state != MISSION_IDLE)
        return -1;                       /* 不许重复开始 */

    /* ★ 任务 id 故意按"开机毫秒数 & 0xFFFFFFFF"生成：
     *   每次运行这个值都不同（除非刚开机后的同一毫秒连跑两次）。
     *   作用：区分不同次运行的任务日志。
     *   代价：报告文件不能拿来做逐字节基线 diff，
     *         只能做结构校验（--report-check）。
     *   这是刻意设计，不是缺陷。 */
    sprintf(g_id, "M%08lX", (unsigned long)(now_ms & 0xFFFFFFFFUL));

    g_begin_ms = now_ms;
    g_state = MISSION_RUNNING;
    return 0;
}

/* ============================ 暂停 / 恢复 ============================ */
int mission_pause(void)
{
    if (g_state != MISSION_RUNNING)
        return -1;                       /* 只有 RUNNING 能暂停 */
    g_state = MISSION_PAUSED;
    return 0;
}

int mission_resume(void)
{
    if (g_state != MISSION_PAUSED)
        return -1;                       /* 只有 PAUSED 能恢复 */
    g_state = MISSION_RUNNING;
    return 0;
}

/* ============================ 异常终止 ============================ */
int mission_abort(const char *reason_ascii)
{
    /* 终态（ABORTED / COMPLETED）不可再改 */
    if (g_state == MISSION_ABORTED || g_state == MISSION_COMPLETED)
        return -1;

    if (reason_ascii == NULL || reason_ascii[0] == '\0')
        reason_ascii = "unspecified";

    /* strncpy 限 31 字节，末尾手动置 '\0'，防缓冲溢出 */
    strncpy(g_reason, reason_ascii, sizeof(g_reason) - 1);
    g_reason[sizeof(g_reason) - 1] = '\0';

    g_state = MISSION_ABORTED;
    return 0;
}

/* ============================ 正常完成 ============================ */
int mission_complete(void)
{
    if (g_state != MISSION_RUNNING && g_state != MISSION_PAUSED)
        return -1;
    strcpy(g_reason, "completed");
    g_state = MISSION_COMPLETED;
    return 0;
}

/* ============================ 查询接口 ============================ */
MissionState mission_state(void)
{
    return g_state;
}

const char *mission_state_name(MissionState s)
{
    switch (s) {
    case MISSION_IDLE:      return "IDLE";
    case MISSION_RUNNING:   return "RUNNING";
    case MISSION_PAUSED:    return "PAUSED";
    case MISSION_ABORTED:   return "ABORTED";
    case MISSION_COMPLETED: return "COMPLETED";
    default:                return "UNKNOWN";
    }
}

const char *mission_id(void)
{
    return g_id;
}

const char *mission_end_reason(void)
{
    return g_reason;
}

/* ★ g_begin_ms 的读出端（方案 A）：任务已到终态（ABORTED/COMPLETED）时
 * 返回本次任务毫秒耗时，否则返回 0。只读，不改状态。
 * 说明：g_begin_ms 由 mission_begin() 写入，之前没有读它的地方，
 * "只写不读"是死存储；加本接口让其恢复用途（报告统计任务时长）。
 * 不做"先过一遍终态才返回"的边长处理——因为本函数不负责判断
 * 终态参数，只按要求：终态返回耗时，否则 0。 */
unsigned long long mission_elapsed_ms(void)
{
    if (g_state != MISSION_ABORTED && g_state != MISSION_COMPLETED)
        return 0;
    return platform_now_ms() - g_begin_ms;
}

/* ★ 主循环守卫：
 * 返回 0 仅当已经 ABORTED / COMPLETED；其余情况一律返回 1。
 * 特别地，PAUSED 必须返回 1——
 * 急停之后主循环还得继续转，才能等操作员按 r 恢复；
 * 若 PAUSED 返回 0，主循环当场退出，
 * KEYTEST 第 8 回合「急停后恢复巡航」就测不到，会 FAIL。 */
int mission_should_continue(void)
{
    if (g_state == MISSION_ABORTED || g_state == MISSION_COMPLETED)
        return 0;
    return 1;
}