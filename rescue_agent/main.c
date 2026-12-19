/*
 * ============================================================================
 * main.c —— 主程序入口（智能体主循环）
 * ----------------------------------------------------------------------------
 * 作用：把"感知 → 决策 → 执行"三个模块串起来，形成自动闭环：
 *
 *     ┌─────────┐   ┌─────────┐   ┌─────────┐
 *     │ 感知环境 │ → │ 更新决策 │ → │ 执行动作 │ → (回到感知)
 *     └─────────┘   └─────────┘   └─────────┘
 *
 * ★ 未知环境探索版：
 *   · 感知 = 探测周围 3 格并写入"已探索地图"；
 *   · 决策 = 状态机 + BFS，巡航时用"前沿探索"自行开辟新区域；
 *   · 执行 = 沿路径移动一格 / 施救，动作与原版完全一致。
 *
 * 每轮循环做的事：
 *   1. 感知：探测周围环境、更新已探索地图、检查被困人员与电量；
 *   2. 决策：调用状态机 decision_update() 决定下一个状态；
 *   3. 执行：按状态执行对应的动作（移动、救援、上报等）；
 *   4. 打印：每一轮在控制台输出 位置/状态/电量/探索进度。
 * ============================================================================
 */

#if defined(__MINGW32__) || defined(__MINGW64__)
#define __USE_MINGW_ANSI_STDIO 1
#endif

#include <stdio.h>
#include <stdlib.h>         /* atoi()：解析 --autonomy <n> 级别参数 */
#include <string.h>         /* strcmp()：解析命令行参数 */

#include "platform.h"       /* ★ 平台隔离：平台专属头文件已收进 platform 层 */

#include "common.h"
#include "perception.h"
#include "decision.h"
#include "execution.h"
#include "control.h"        /* ★ 人工干预：命令轮询 / --keys 脚本注入 */
#include "mission.h"        /* ★ 任务生命周期状态机（mission_start/end） */
#include "report.h"         /* ★ 任务日志（JSON Lines）：--report / --report-check */
#include "autonomy.h"       /* ★ 阶段一：自主级别与风险阈值常量 */

/* 每条指令运行间隔（毫秒）。
 * 默认 1000ms = 每秒一格，方便观察；
 * 若想加快演示，可用 -DSIM_DELAY_MS=50 重新编译 */
#ifndef SIM_DELAY_MS
#define SIM_DELAY_MS 1000
#endif

/* ★ 仿真基线 --selftest 自检模式标志：
 * = 1 时主循环跳过平台延时（零等待），主流程不带停顿地跑完整个，
 * 最后打印一行机器可解析的 SELFTEST 结果并以退出码报告
 * （0=通过；1=超过1000回合或状态非法）。正常模式输出不受影响。 */
static int g_selftest = 0;

/* ★ 人工干预 --keys 脚本模式标志：
 * = 1 时每回合开头由 control_script_cmd() 注入命令并断言状态名，
 * 全部通过打印 KEYTEST PASS 并返回 0；任一不符打印 KEYTEST FAIL
 * 并返回 1。该模式同样跳过平台延时（确定性验证）。 */
static int g_keytest = 0;

/* ★ --hal-test 执行层自检模式标志：
 * = 1 时在 argv 解析完、打印横幅之前直接跑一遍执行层动作，
 * 全部 EXEC_OK 则打印 HALTEST PASS 并 return 0，否则 FAIL 并 return 1。
 * 该模式不进主循环，与 --selftest / --keys 互不干扰。 */
static int g_hal_test = 0;

/* ★ --fsm-test 状态机自检模式标志：
 * = 1 时在 argv 解析完、打印横幅之前直接构造 7 个场景调用
 * decision_update() 逐条断言状态迁移，全部通过打印 FSMTEST PASS
 * 并 return 0，任一不符打印 FSMTEST FAIL case=N ...并 return 1。
 * 该模式不进主循环，与 --selftest / --keys / --hal-test 互不干扰。 */
static int g_fsm_test = 0;

/* ★ --random 随机地图开关：1=开启随机地图；0=默认固定两堵墙（向后兼容） */
static int g_random_map = 0;

/* ★ --flaky 概率性失败开关：1=mock 后端约 1% 概率失败；0=默认恒成功 */
static int g_flaky_exec = 0;

/* ★ 硬件 watchdog：连续 5 回合位置未变化 → 触发自动 ESTOP
 * 真实硬件上防止"以为在走实际没走"的位置漂移 */
#define WATCHDOG_STUCK_LIMIT 5
static Point g_watchdog_last = {-1, -1};
static int   g_watchdog_stuck = 0;

/* ★ 连续移动失败计数：step_along 内累计，
 * 连续 ≥3 次移动失败触发硬件级安全急停并切入急停状态。 */
static int g_move_fail = 0;

/* ★ 当前回合号镜像：main 的 local round_num 每回合同步到这里，
 * 供 step_along 这类 main 作用域之外的上报点落盘 --report 事件用。 */
static int g_round_num = 0;

/* ★ 任务日志 --report / --report-check 模式参数：
 * g_report_path = --report 指定的日志文件路径（NULL = 不落盘）；
 * g_check_path  = --report-check 指定要校验的文件路径；
 * g_quit_operator = 1 表示操作员按 q 主动退出（用于任务结束原因判定）。 */
static const char *g_report_path = NULL;
static const char *g_check_path  = NULL;
static int g_quit_operator = 0;

/* ★ 阶段一：自主级别与灾情演示开关。
 * g_autonomy_level = 0（AUTONOMY_OFF，默认，行为与改造前一致）；
 *                    1（AUTONOMY_RISK，风险进入决策）；
 * g_hazard_demo    = 1 表示 --hazard-demo 开启灾情注入演示（需配合级别 1）。
 * autonomy_level() / autonomy_set_level() 是 autonomy.h 声明的接口，
 * 实现放在 main.c（唯一入口，避免新增 .c 编译单元）。 */
static int g_autonomy_level = AUTONOMY_OFF;
static int g_hazard_demo   = 0;

int autonomy_level(void)
{
    return g_autonomy_level;
}

void autonomy_set_level(int level)
{
    g_autonomy_level = level;
}

/* ======================= 执行动作失败检查 =======================
 * 包装执行层动作：动作返回 EXEC_OK 之外的错误码时，打印一行警告
 * （包含动作名与错误码名），但不改变控制流 —— 失败照样走原来路径。
 * 只用于"非致命"动作（探测/抛投/报警/上报），移动失败特殊处理。 */
static void exec_check(const char *what, int rc)
{
    if (rc != EXEC_OK)
        printf("[执行] 警告：%s 失败（%s）\n", what, exec_result_name(rc));
}

/* ======================= Web 实时遥测 =======================
 * 每回合把机器人的当前状态快照写入日志（type=telemetry），
 * 供 --report 模式下的 Web 仪表盘实时对接。
 * 只拼 payload + report_emit，不碰 stdout，默认（无 --report）
 * 零副作用（report_emit 在 g_fp==NULL 时只计数）。 */
static void report_telemetry(const RescueAgent *agent, int round)
{
    char pl[224];
    if (g_autonomy_level >= AUTONOMY_RISK) {
        /* ★ 阶段一（级别 1）：遥测额外携带当前格风险值，供前端展示。 */
        snprintf(pl, sizeof(pl),
                 "{\"battery\":%d,\"x\":%d,\"y\":%d,\"explored\":%d,"
                 "\"remaining\":%d,\"state\":\"%s\",\"risk\":%d}",
                 agent->battery, agent->pos.x, agent->pos.y,
                 get_explored_percent(), remaining_victims(),
                 control_state_en(agent->state),
                 cell_risk(agent->pos.x, agent->pos.y));
    } else {
        /* 级别 0：保持基线遥测字段与顺序逐字节一致，不加 risk。 */
        snprintf(pl, sizeof(pl),
                 "{\"battery\":%d,\"x\":%d,\"y\":%d,\"explored\":%d,"
                 "\"remaining\":%d,\"state\":\"%s\"}",
                 agent->battery, agent->pos.x, agent->pos.y,
                 get_explored_percent(), remaining_victims(),
                 control_state_en(agent->state));
    }
    report_emit("telemetry", round, pl);
}

/* ======================= 沿路径走一步 =======================
 * 根据 BFS 算出的路径，让机器人每次移动一格，并更新 agent.pos。
 * path 存的是整条路径上(不含起点)的所有格子；
 * idx 是"下一个要走到哪一格"的下标指针，每走一格外加。
 * 返回 1 表示成功走了这一步；0 表示路径已走完
 */
static int step_along(RescueAgent *agent, Point path[], int *idx, int total)
{
    if (*idx >= total)            /* 路径走完了 */
        return 0;

    /* 执行模块：发出"前进"动作，并检查是否真的走成了 */
    int rc = action_move();
    if (rc != EXEC_OK) {
        /* 移动失败：累计失败次数，警告；
         * 连续 3 次失败触发硬件级安全急停并切入急停状态。 */
        g_move_fail++;
        exec_check("移动", rc);
        if (g_move_fail >= 3) {
            printf("[执行] 连续 3 次移动失败，触发安全急停\n");
            int rc_est = exec_estop();
            (void)rc_est;
            agent->state = STATE_ESTOP;
            report_emit("estop", g_round_num, "{\"reason\":\"move_fail\"}");
            mission_pause();
        }
        return 0;                 /* 本回合没走动，路径下标不推进 */
    }
    g_move_fail = 0;              /* 移动成功：清零连续失败计数 */

    printf("(目标 (%d,%d))\n",
           path[*idx].x, path[*idx].y);

    /* 走到路径的下一格 */
    agent->pos = path[*idx];
    (*idx)++;

    /* 模拟耗电：每移动一格电量 -1 */
    consume_battery();
    agent->battery = get_battery_remaining();

    return 1;                     /* 成功走了一步 */
}

/* ======================= --fsm-test 状态机自检辅助 =======================
 * 构造单个场景：重置地图 → 设定智能体 → 调用 decision_update → 断言期望状态。
 * probe=1 时先在地图 (0,0) 探测一次，把起点周围 3 格照亮，
 * 让"已探索为空地"的格子与仍然未知的格子相邻 → 制造出前沿；
 * probe=0 时保持 map_init 后的全未知（等效于"全图已知且无前沿"）。
 * 断言通过返回 1；不符则打印 FSMTEST FAIL 并返回 0。 */
static int fsm_case(int no, int battery, int x, int y, AgentState st,
                    int probe, AgentState expect)
{
    RescueAgent agent;
    Point victim;

    victim.x = 0;   victim.y = 0;

    map_init();                              /* 每个场景前重置 known/map */
    if (probe) {                             /* 探测照亮，制造前沿 */
        agent.pos.x = 0;
        agent.pos.y = 0;
        (void)detect_victim(&agent, &victim);
    }

    agent.pos.x = x;   agent.pos.y = y;
    agent.battery = battery;
    agent.state = st;
    agent.target.x = 0;   agent.target.y = 0;
    agent.rescue_step = 0;

    decision_update(&agent, 0, victim);
    if (agent.state != expect) {
        printf("FSMTEST FAIL case=%d expected=%s got=%s\n",
               no, state_name(expect), state_name(agent.state));
        return 0;
    }
    return 1;
}

/* ============================ 主函数 ================================== */
int main(int argc, char *argv[])
{
    /* ★ 命令行解析：遍历 argv，支持任意顺序、任意数量：
     *   --selftest        自检模式（无参数）
     *   --keys <script>  KEYTEST 按键脚本模式（带一个参数）
     *   --hal-test       执行层 HAL 自测模式（无参数）
     *   --report <path>  任务日志落盘路径（带一个参数）
     *   --report-check <path> 只校验 <path> 的 JSON Lines 结构（带一个参数）
     * 未知参数一律忽略，保证正常模式的既有行为不变。 */
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--selftest") == 0) {
            g_selftest = 1;
        } else if (strcmp(argv[i], "--keys") == 0 && i + 1 < argc) {
            control_load_script(argv[i + 1]);   /* 载入按键脚本 */
            g_keytest = 1;
            i++;                                 /* 跳过脚本参数本身 */
        } else if (strcmp(argv[i], "--hal-test") == 0) {
            g_hal_test = 1;
        } else if (strcmp(argv[i], "--fsm-test") == 0) {
            g_fsm_test = 1;
        } else if (strcmp(argv[i], "--report") == 0 && i + 1 < argc) {
            g_report_path = argv[i + 1];
            i++;                                 /* 跳过脚本参数本身 */
        } else if (strcmp(argv[i], "--report-check") == 0 && i + 1 < argc) {
            g_check_path = argv[i + 1];
            i++;                                 /* 跳过脚本参数本身 */
        } else if (strcmp(argv[i], "--random") == 0) {
            g_random_map = 1;
        } else if (strcmp(argv[i], "--flaky") == 0) {
            g_flaky_exec = 1;
        } else if (strcmp(argv[i], "--autonomy") == 0 && i + 1 < argc) {
            /* ★ 阶段一：--autonomy <n> 设置自主级别（0~3，本阶段只实现 1） */
            g_autonomy_level = atoi(argv[i + 1]);
            if (g_autonomy_level < AUTONOMY_OFF) g_autonomy_level = AUTONOMY_OFF;
            if (g_autonomy_level > AUTONOMY_ARCH) g_autonomy_level = AUTONOMY_ARCH;
            i++;                                 /* 跳过级别参数本身 */
        } else if (strcmp(argv[i], "--hazard-demo") == 0) {
            /* ★ 阶段一：灾情注入演示开关 */
            g_hazard_demo = 1;
        } else {
            /* 未知参数：忽略 */
        }
    }

    /* ★ --report-check：只校验指定文件，不进主循环、不打印横幅。
     * 必须在打印横幅之前 return，否则 REPORTCHECK 那行前面会多出
     * 横幅，脚本不好解析。 */
    if (g_check_path != NULL)
        return report_verify(g_check_path);

    /* ★ --hal-test 执行层自测：在横幅之前直接跑一遍动作序列。
     * 全部 EXEC_OK → HALTEST PASS；任一失败 → HALTEST FAIL 返回 1。
     * 不进主循环，与 --selftest / --keys 互不干扰。 */
    if (g_hal_test) {
        /* ★ 收尾轮：HAL 自测必须先初始化平台，否则第 5 步换真后端后
         * HAL 自测会在未初始化的平台上跑。platform_init() 不打印，
         * HALTEST 输出行数与内容不变。 */
        if (platform_init() != 0) {
            printf("HALTEST FAIL reason=platform_init\n");
            return 1;
        }
        int rc_init = exec_init();
        int rc_mv    = action_move();          printf("\n");
        int rc_st    = action_stop();          printf("\n");
        int rc_det   = action_detector();      printf("\n");
        int rc_thr   = action_throw_package(); printf("\n");
        int rc_alm   = action_alarm();         printf("\n");
        int rc_est   = exec_estop();
        exec_shutdown();
        if (rc_init == EXEC_OK && rc_mv == EXEC_OK && rc_st == EXEC_OK &&
            rc_det == EXEC_OK && rc_thr == EXEC_OK && rc_alm == EXEC_OK &&
            rc_est == EXEC_OK) {
            printf("HALTEST PASS actions=5 init=0 estop=0\n");
            return 0;
        }
        printf("HALTEST FAIL init=%d move=%d stop=%d det=%d thr=%d alm=%d estop=%d\n",
               rc_init, rc_mv, rc_st, rc_det, rc_thr, rc_alm, rc_est);
        return 1;
    }

    /* ★ --fsm-test 状态机自检：不进主循环，在横幅前直接构造 7 个场景
     * 调用 decision_update() 逐条断言状态迁移（每条断言前 map_init()
     * 重置地图，避免场景间互相污染）。
     * 全部通过打印 FSMTEST PASS 并 return 0；任一不符在 fsm_case 里
     * 打印 FSMTEST FAIL case=N expected=X got=Y，最后 return 1。 */
    if (g_fsm_test) {
        int all_ok = 1;

        all_ok &= fsm_case(1,  5, 0, 0, STATE_RETURN,  0, STATE_DONE);
        all_ok &= fsm_case(2, 50, 0, 0, STATE_RETURN,  0, STATE_DONE);
        all_ok &= fsm_case(3, 50, 0, 0, STATE_RETURN,  1, STATE_PATROL);
        all_ok &= fsm_case(4, 50, 5, 5, STATE_RETURN,  0, STATE_RETURN);
        all_ok &= fsm_case(5, 15, 5, 5, STATE_PATROL,  0, STATE_RETURN);
        all_ok &= fsm_case(6, 15, 5, 5, STATE_ESTOP,   0, STATE_ESTOP);
        all_ok &= fsm_case(7, 50, 0, 0, STATE_STANDBY, 0, STATE_PATROL);

        if (all_ok) {
            printf("FSMTEST PASS cases=7\n");
            return 0;
        }
        return 1;
    }

    printf("=====================================================\n");
    printf("  救援机器人 AI 智能体 —— 控制台最小验证版\n");
    printf("=====================================================\n\n");

    /* ---- 0. 初始化平台子系统 ---- */
    if (platform_init() != 0) {
        fprintf(stderr, "[系统] 平台初始化失败\n");
        return 1;
    }

    /* ---- 0.5 初始化执行层（HAL） ---- */
    if (exec_init() != EXEC_OK) {
        fprintf(stderr, "[系统] 执行层初始化失败\n");
        return 1;
    }

    /* ---- 0.6 任务生命周期 + 任务日志（--report 可选） ----
     * mission_begin 必须先于任何事件上报；report_emit 只在
     * --report 指定路径时才落盘，默认只计数、零副作用。 */
    mission_begin(platform_now_ms());
    int rc_report = report_init(g_report_path);
    (void)rc_report;
    report_emit("mission_start", 0, "{}");

    /* ---- 1. 初始化感知（地图） ---- */
    perception_enable_random(g_random_map);     /* ★ 随机地图开关 */
    exec_enable_flaky(g_flaky_exec);             /* ★ 概率性失败开关 */
    map_init();

    /* ---- 2. 初始化机器人 ---- */
    RescueAgent agent;
    agent.pos.x    = 0;                  /* 初始位置 (0,0)，地图左上角 */
    agent.pos.y    = 0;
    agent.battery  = MAX_BATTERY;        /* 满电量 100 */
    agent.state    = STATE_STANDBY;      /* 先进入"待机"，开机自检 */
    agent.target.x = 0;   agent.target.y = 0;   /* 目标暂为空 */
    agent.rescue_step = 0;               /* ★ 仿真基线：救援计步清零 */

    /* ★ 阶段一：风险规避字段初始化（级别 0 下不被读写，纯防御性清零） */
    agent.evacuating  = 0;
    agent.evac_target.x = 0;   agent.evac_target.y = 0;
    agent.target_score = 0;

    /* ★ 阶段一补漏：防避险死锁字段初始化（级别 0 下不被读写） */
    agent.evac_stuck    = 0;
    agent.evac_cooldown = 0;

    /* ---- ★ 阶段一：灾情注入演示（需 --hazard-demo 且 --autonomy >= 1）----
     * 注入三处固定灾害并各写一条 hazard_inject 事件；级别 0 或未开
     * --hazard-demo 时整段跳过，保证默认行为与基线逐字节一致。 */
    if (g_hazard_demo && g_autonomy_level >= AUTONOMY_RISK) {
        Point h;
        char pl_h[64];

        h.x = 10; h.y = 10;
        hazard_inject_fire(h);
        sprintf(pl_h, "{\"type\":\"fire\",\"x\":%d,\"y\":%d}", h.x, h.y);
        report_emit("hazard_inject", 0, pl_h);

        h.x = 5; h.y = 14;
        hazard_inject_collapse(h);
        sprintf(pl_h, "{\"type\":\"collapse\",\"x\":%d,\"y\":%d}", h.x, h.y);
        report_emit("hazard_inject", 0, pl_h);

        h.x = 14; h.y = 5;
        hazard_inject_aftershock(h);
        sprintf(pl_h, "{\"type\":\"aftershock\",\"x\":%d,\"y\":%d}", h.x, h.y);
        report_emit("hazard_inject", 0, pl_h);

        printf("[灾情] 已注入演示灾害：火源(10,10)、坍塌(5,14)、余震(14,5)\n");
    }

    /* 任务相关变量 */
    Point path[MAX_PATH_LEN];   /* 存放 BFS 规划的路径 */
    int  path_len  = 0;         /* 路径(不含起点)的长度 */
    int  path_idx  = 0;         /* 下一步要走的格在 path 中的下标 */
    int  round_num = 0;         /* 记录运行回合数 */
    int  rescued   = 0;         /* 已获救的人数 */

    /* ★ 仿真基线 P0-c：救援 3 步计数已统一收敛到 agent->rescue_step
     * （单一来源，字段见 common.h），main 不再另设 rescue_steps /
     * rescue_finished 副本；RESCUE_TOTAL_STEPS 常量统一定义于
     * decision.h，两个模块共用。 */

    printf("[系统] 机器人开机，自检中...\n");
    decision_update_level(&agent, 0, agent.target, g_autonomy_level);   /* 待机 → 巡航 */
    exec_check("上报状态", report_status(&agent));
    report_telemetry(&agent, 0);
    printf("\n");

    /* ---- 3. 智能体主循环 -------------------------------------------
     * 循环条件分析：任务完成(STATE_DONE)后主动退出；
     * 再加一条保险：电量耗尽也退出，防止死循环。
     * ★ 任务守卫：mission_should_continue() 在 RUNNING / PAUSED 下
     *  都返回 1，只有 ABORTED / COMPLETED 才返回 0；而这两个终态只会
     *  在 run_finished 里设置，所以进入循环后它恒为 1，
     *  本改动的运行行为与原来完全一致。 */
    while (mission_should_continue() &&
           agent.state != STATE_DONE && agent.battery > 0) {

        round_num++;                 /* 回合计数 */
        g_round_num = round_num;     /* 同步给全局，供 step_along 等上报点使用 */
        printf("========== 第 %d 回合 ==========\n", round_num);

        /* ★ 阶段一：风险衰减（每回合一次；级别 0 时风险图全 0，无副作用） */
        risk_decay();

        /* ★ 阶段一：灾情演示 —— 第 3 回合在机器人脚下注入一次坍塌，
         * 模拟突发二次灾害，触发避险撤离（用于演示 risk_alert 事件）。
         * 级别 0 或未开 --hazard-demo 时整段跳过。 */
        if (g_hazard_demo && g_autonomy_level >= AUTONOMY_RISK && round_num == 3) {
            Point hq = agent.pos;
            char pl_h[64];
            hazard_inject_collapse(hq);
            sprintf(pl_h, "{\"type\":\"collapse\",\"x\":%d,\"y\":%d}", hq.x, hq.y);
            report_emit("hazard_inject", round_num, pl_h);
            printf("[灾情] 第 %d 回合突发坍塌，中心 (%d,%d)！\n",
                   round_num, hq.x, hq.y);
        }

        /* ★ 仿真基线（自检模式防护）：
         * 超过 1000 回合，或状态值非法（超出枚举范围）→ 判失败退出。 */
        if (g_selftest &&
            (round_num > 1000 ||
             (agent.state < STATE_STANDBY || agent.state > STATE_DONE))) {
            printf("SELFTEST FAIL rounds=%d rescued=%d battery=%d "
                   "(异常：超过1000回合或非法状态=%d)\n",
                   round_num, rescued, get_battery_remaining(),
                   (int)agent.state);
            return 1;
        }

        /* ---------------- 第零步：操作员命令轮询与应用 ----------------
         * 每回合开头（感知之前）先处理人工干预：
         *   s → 急停；r/m 恢复命令统一切巡航；a → 自动巡航；
         *   m → 手动；q → 退出运行。
         *
         * --keys 脚本模式：由 control_script_cmd() 按回合注入命令，
         * 注入后立即断言状态与脚本期望一致（KEYTEST）。
         * 正常情况下（非自检/非脚本）才读真实键盘，保持基线输出不变。*/
        Command cmd = CMD_NONE;
        if (control_script_active())
            cmd = control_script_cmd(round_num);
        else if (!g_selftest && !g_keytest)
            cmd = control_poll();

        switch (cmd) {
        case CMD_ESTOP:
            agent.state = STATE_ESTOP;
            printf("[控制] 收到命令：%s → 切换为急停\n", control_name(cmd));
            int rc_est = exec_estop();     /* ★ 硬件级急停：断电 + 抱闸 */
            (void)rc_est;
            mission_pause();             /* ★ 任务进入暂停（等待恢复） */
            report_emit("estop", round_num, "{\"reason\":\"operator\"}");
            break;
        case CMD_RESUME:
        case CMD_AUTO:
            agent.state = STATE_PATROL;
            printf("[控制] 收到命令：%s → 切换为巡航搜索\n", control_name(cmd));
            mission_resume();            /* ★ 若不是 PAUSED 会返回 -1，忽略即可 */
            report_emit("manual_exit", round_num, "{}");
            break;
        case CMD_MANUAL:
            agent.state = STATE_MANUAL;
            printf("[控制] 收到命令：%s → 切换为手动\n", control_name(cmd));
            report_emit("manual_enter", round_num, "{}");
            break;
        case CMD_QUIT:
            printf("[控制] 收到命令：%s，退出运行\n", control_name(cmd));
            g_quit_operator = 1;                 /* ★ 任务结束原因：操作员退出 */
            goto run_finished;                 /* 直接跳到运行结束总结 */
        default:
            break;                             /* CMD_NONE：无命令，正常自动运行 */
        }

        /* ★ KEYTEST 断言：脚本注入命令后，状态必须与 ">" 后期望一致 */
        if (cmd != CMD_NONE && g_keytest) {
            const char *got = control_state_en(agent.state);
            const char *exp = control_script_expected();
            if (strcmp(got, exp) != 0) {
                printf("KEYTEST FAIL round=%d expected=%s got=%s\n",
                       round_num, exp, got);
                return 1;
            }
            printf("KEYTEST round=%d 状态=%s 与期望一致\n", round_num, got);
        }

        /* ★ 急停 / 手动态：跳过感知/决策/执行，只上报当前状态 */
        if (agent.state == STATE_ESTOP || agent.state == STATE_MANUAL) {
            exec_check("上报状态", report_status(&agent));
            report_telemetry(&agent, round_num);
            printf("\n");
            if (!g_selftest && !g_keytest) platform_delay_ms(SIM_DELAY_MS);
            continue;
        }

        /* ---------------- 第一步：感知 ---------------- */
        Point victim;                /* 如果发现被困人员，它的坐标 */
        int found = detect_victim(&agent, &victim);   /* 检测周围 3 格 */

        if (found) {
            exec_check("上报被困人员", report_victim(victim));   /* 上报被困人员位置 */
            char pl_find[64];
            sprintf(pl_find, "{\"x\":%d,\"y\":%d}", victim.x, victim.y);
            report_emit("victim_found", round_num, pl_find);
        }

        agent.battery = get_battery_remaining();     /* 读取当前电量 */

        /* ---------------- 第二步：决策 ---------------- */
        AgentState prev_state = agent.state;        /* 决策前的状态(用于判断刚切换入何状态) */
        int prev_evac = agent.evacuating;           /* 决策前是否已在撤离 */
        decision_update_level(&agent, found, victim, g_autonomy_level);
        AgentState cur_state  = agent.state;        /* 决策后的最新状态 */

        /* ★ 阶段一：撤离标志 0→1 跳变 = 本回合刚触发避险撤离，写 risk_alert。
         * 级别 0 下 evacuating 恒为 0，此处不会产生任何事件/输出。 */
        if (!prev_evac && agent.evacuating) {
            char pl_risk[64];
            sprintf(pl_risk, "{\"x\":%d,\"y\":%d}", agent.pos.x, agent.pos.y);
            report_emit("risk_alert", round_num, pl_risk);
        }

        /* ★ 未知环境探索版：状态一旦切换，就要作废上一条路径。
         * 否则上一条路径还留着"剩余步数"会误导新状态下的移动。   */
        if (cur_state != prev_state) {
            char pl_state[128];
            /* ★ 必须在清 path_len 之前上报切换事件，
             * 清完就没有"切换"这个语义上下文了。 */
            sprintf(pl_state, "{\"from\":\"%s\",\"to\":\"%s\"}",
                    control_state_en(prev_state), control_state_en(cur_state));
            report_emit("state_change", round_num, pl_state);
            path_len = 0;
            path_idx = 0;
        }

        /* ---------------- 第三步：执行 ---------------- */
        switch (cur_state) {

        case STATE_PATROL:      /* 巡航探索：向最近前沿推进 */
            /* 还没有路径就现走一条：先找最近前沿，再规划过去       */
            if (path_len == 0 || path_idx >= path_len) {
                if (g_autonomy_level >= AUTONOMY_RISK) {
                    /* ★ 阶段一（级别 1）：避险撤离优先；否则前沿探索
                     * 时绕开高风险格（risk >= RISK_THRESHOLD 不通行）。 */
                    if (agent.evacuating) {
                        /* 撤离：逃往最近安全格。逃命路径用普通 BFS，
                         * 允许短暂穿过风险区（正在逃离，性命优先）。 */
                        path_len = find_path_bfs(agent.pos, agent.evac_target,
                                                 path);
                        path_idx = 0;
                        if (path_len == 0) {
                            printf("[决策] 避险撤离：无安全路径可达，原地待命\n");
                            /* ★ 阶段一补漏：撤离目标连续不可达超过
                             * EVAC_STUCK_LIMIT 回合 → 解除撤离、恢复正常
                             * 决策，并补一条 risk_alert 说明原因，避免
                             * "无安全格 / 回基地被封死"导致永久锁定撤离。 */
                            agent.evac_stuck++;
                            if (agent.evac_stuck >= EVAC_STUCK_LIMIT) {
                                agent.evacuating = 0;
                                agent.evac_stuck = 0;
                                agent.evac_cooldown = EVAC_COOLDOWN;
                                {
                                    char pl_stuck[80];
                                    snprintf(pl_stuck, sizeof(pl_stuck),
                                             "{\"reason\":\"evac_unreachable\","
                                             "\"x\":%d,\"y\":%d}",
                                             agent.pos.x, agent.pos.y);
                                    report_emit("risk_alert", round_num,
                                                pl_stuck);
                                }
                                printf("[决策] 撤离目标连续不可达，解除撤离，"
                                       "恢复正常决策\n");
                            }
                        } else {
                            agent.evac_stuck = 0;   /* 路径可达：清零计数 */
                            printf("[决策] 避险撤离：目标 (%d,%d)，路径 %d 步\n",
                                   agent.evac_target.x, agent.evac_target.y,
                                   path_len);
                        }
                    } else if (find_nearest_frontier_safe(agent.pos,
                                                          &agent.target,
                                                          RISK_THRESHOLD)) {
                        path_len = find_path_bfs_safe(agent.pos, agent.target,
                                                      path, RISK_THRESHOLD);
                        path_idx = 0;
                        printf("[决策] 前沿探索(避险)：目标 (%d,%d)，路径 %d 步\n",
                               agent.target.x, agent.target.y, path_len);
                    } else {
                        path_len = 0;
                    }
                } else {
                    /* 级别 0：基线逻辑，与改造前逐字节一致 */
                    if (find_nearest_frontier(agent.pos, &agent.target)) {
                        /* 前沿探索：重新规划一条前往该前沿的路径       */
                        path_len = find_path_bfs(agent.pos, agent.target, path);
                        path_idx = 0;
                    } else {
                        /* 能走到这里说明决策稍有延迟，下一步会切返航 */
                        path_len = 0;
                    }
                    printf("[决策] 前沿探索：目标 (%d,%d)，路径 %d 步\n",
                           agent.target.x, agent.target.y, path_len);
                }
            }
            if (path_len > 0)
                step_along(&agent, path, &path_idx, path_len);
            break;

        case STATE_GO_RESCUE:   /* 前往救援：沿 BFS 最短路径走向目标 */
            /* 路径未规划好时，调用 BFS 规划一次 */
            if (path_len == 0 || path_idx >= path_len) {
                if (g_autonomy_level >= AUTONOMY_RISK)
                    path_len = find_path_bfs_safe(agent.pos, agent.target,
                                                  path, RISK_THRESHOLD);
                else
                    path_len = find_path_bfs(agent.pos, agent.target, path);
                path_idx = 0;
                if (path_len == 0) {                 /* 无路可走 */
                    printf("[决策] 警告：无法找到前往目标的路径！\n");
                    /* 直接强制切入返航，作为安全兜底 */
                    cur_state = STATE_RETURN;
                    agent.state = STATE_RETURN;
                    break;
                }
                printf("[决策] BFS 寻路成功：从(%d,%d)出发共 %d 步\n",
                       agent.pos.x, agent.pos.y, path_len);
            }
            step_along(&agent, path, &path_idx, path_len);
            break;

        case STATE_RESCUING:    /* 执行救援：按顺序完成 3 个救援动作 */
            /* ★ 仿真基线 P0-c：救援 3 步计数的"单一来源"就是
             * agent->rescue_step（定义见 common.h），这里只负责：
             *   进入状态时清零 → 每回合执行一个动作并递增 →
             *   第 3 步做完的当回合恰好收尾一次（获救+1、清格）。
             * decision.c 在下一回合看到计数已满即把状态切回巡航探索，
             * 因此"执行 3 次 → 清格 → 回 PATROL"每轮救援只发生一次，
             * 不再存在第二套并存计数。 */
            if (prev_state != STATE_RESCUING)
                agent.rescue_step = 0;             /* 刚进入：计步清零 */
            if (agent.rescue_step < RESCUE_TOTAL_STEPS) {
                agent.rescue_step++;
                switch (agent.rescue_step) {
                case 1:  exec_check("生命探测", action_detector());        break; /* 第 1 步：生命探测 */
                case 2:  exec_check("抛投救援包", action_throw_package()); break; /* 第 2 步：抛救援包 */
                case 3:  exec_check("声光报警", action_alarm());         break; /* 第 3 步：声光报警 */
                }
                printf("\n");
                /* 第 3 步做完的当回合：收尾恰好执行一次，不会重复 */
                if (agent.rescue_step == RESCUE_TOTAL_STEPS) {
                    rescued++;                     /* 获救人数 +1 */
                    printf("[系统] 第 %d 名被困人员救援完成！\n", rescued);
                    victim_rescued(agent.pos);     /* 把该格从地图上清除 */
                    {
                        char pl_res[88];
                        sprintf(pl_res, "{\"x\":%d,\"y\":%d,\"index\":%d}",
                                agent.pos.x, agent.pos.y, rescued);
                        report_emit("victim_rescued", round_num, pl_res);
                    }
                }
            }
            break;

        case STATE_RETURN:      /* 返航：BFS 寻路回基地 (0,0) */
            if (path_len == 0 || path_idx >= path_len) {
                Point home;                 /* 基地坐标（左上角原点） */
                home.x = 0;  home.y = 0;
                if (g_autonomy_level >= AUTONOMY_RISK)
                    path_len = find_path_bfs_safe(agent.pos, home, path,
                                                  RISK_THRESHOLD);
                else
                    path_len = find_path_bfs(agent.pos, home, path);
                path_idx = 0;
            }
            step_along(&agent, path, &path_idx, path_len);   /* 走一格 */
            break;

        case STATE_DONE:        /* 任务完成：什么都不做 */
            break;

        case STATE_STANDBY:     /* 待机（理应不会走到，安全兜底） */
            printf("[执行] 待机中...\n");
            break;

        case STATE_MANUAL:      /* 手动：已在上方跳过，永不进入此分支 */
            break;

        case STATE_ESTOP:       /* 急停：同上 */
            break;
        }

        /* ---------------- 第四步：本回合结束后上报状态 ---------------- */
        exec_check("上报状态", report_status(&agent));
        report_telemetry(&agent, round_num);

        /* ★ 未知环境探索版：额外打印当前已探索地图的比例，直观看到进度 */
        printf("[探索] 已探索比例：%d%%  |  剩余被困人员：%d 名%s\n",
               get_explored_percent(), remaining_victims(),
               have_unexplored_frontier() ? "  |  还有未知区域待探索" : "");

        printf("\n");
        if (!g_selftest && !g_keytest)
            platform_delay_ms(SIM_DELAY_MS);     /* 每回合停顿一档 */

        /* ★ 硬件 watchdog：连续 WATCHDOG_STUCK_LIMIT 回合位置未变化 → 自动 ESTOP
         * 检测"以为在走实际没走"的位置漂移 / 轮子打滑 / 电机堵转等。
         * 急停状态本身也跳过主循环自动运行（上面的 ESTOP 分支会 continue），
         * 所以一旦触发就是安全兜底。 */
        if (agent.state != STATE_ESTOP && agent.state != STATE_MANUAL &&
            agent.state != STATE_DONE) {
            if (agent.pos.x == g_watchdog_last.x &&
                agent.pos.y == g_watchdog_last.y) {
                g_watchdog_stuck++;
                if (g_watchdog_stuck >= WATCHDOG_STUCK_LIMIT) {
                    printf("[安全 watchdog] 连续 %d 回合未移动！疑似卡住，触发安全急停\n",
                           g_watchdog_stuck);
                    int rc_est = exec_estop();
                    (void)rc_est;
                    agent.state = STATE_ESTOP;
                    report_emit("estop", round_num,
                                "{\"reason\":\"watchdog_stuck\"}");
                    mission_pause();
                }
            } else {
                g_watchdog_stuck = 0;
            }
        }
        g_watchdog_last = agent.pos;
    }

run_finished:                    /* ★ CMD_QUIT 直接跳到此处，跳过主循环 */

    exec_shutdown();             /* ★ 释放执行层（HAL）后端资源，不打印 */

    /* ★ 任务生命周期的收尾：先定终态 → 再写 mission_end → 最后关闭报告。
     * 顺序不能反，反了最后一条 mission_end 记录会丢失。 */
    if (g_quit_operator)
        mission_abort("operator_quit");
    else if (agent.battery <= 0)
        mission_abort("battery_empty");
    else if (agent.battery < LOW_BATTERY)
        mission_abort("low_battery");
    else if (rescued > 0 && remaining_victims() == 0)
        mission_complete();
    else
        mission_abort("loop_end");

    {
        char pl_end[256];
        snprintf(pl_end, sizeof(pl_end),
                 "{\"state\":\"%s\",\"reason\":\"%s\",\"rescued\":%d,"
                 "\"rounds\":%d,\"elapsed_ms\":%llu}",
                 mission_state_name(mission_state()),
                 mission_end_reason(),
                 rescued, round_num,
                 mission_elapsed_ms());
        report_emit("mission_end", round_num, pl_end);
    }
    report_shutdown();          /* ★ 必须在 mission_end 之后 */

    /* ---- 4. 运行结束，总结 ---- */
    printf("=====================================================\n");
    printf("  模拟运行结束\n");
    printf("  运行回合  ：%d\n", round_num);
    printf("  成功获救  ：%d 人\n", rescued);
    if (agent.battery <= 0)
        printf("  退出原因  ：电量耗尽\n");
    else
        printf("  退出原因  ：任务完成/按状态机正常结束\n");
    printf("  最终电量  ：%d\n", agent.battery);
    printf("=====================================================\n");

    /* ★ 测试模式：打印一行机器可解析的结果。
     *  --keys 脚本模式 → KEYTEST PASS（任一断言不符时前面已 FAIL 返回）；
     *  --selftest      → SELFTEST PASS；
     *  正常结束（STATE_DONE 或电量耗尽）→ 退出码 0。 */
    if (g_keytest)
        printf("KEYTEST PASS rounds=%d rescued=%d battery=%d\n",
               round_num, rescued, get_battery_remaining());
    else if (g_selftest)
        printf("SELFTEST PASS rounds=%d rescued=%d battery=%d\n",
               round_num, rescued, get_battery_remaining());

    return 0;
}