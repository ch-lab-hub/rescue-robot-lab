/*
 * ============================================================================
 * execution.c —— 执行层（Execution HAL，硬件抽象层）实现
 * ----------------------------------------------------------------------------
 * 作用：执行层的一切动作都统一走"后端回调"，目前内置 mock 后端
 *       （exec_backend_mock），把每个动作 printf 成一行模拟文字。
 *
 * 设计：
 *   · 内部状态 g_backend 指向当前后端（默认 mock），g_ready 标记
 *     是否已完成 exec_init。
 *   · 动作函数是"统一套路"：没初始化 → EXEC_ERR_STATE 不打印；
 *     初始化后 → 调后端回调，只有返回 EXEC_OK 才打印原模拟文案，
 *     失败则原样返回错误码不打印。
 *   · exec_init / exec_shutdown 全程不打印（防止破坏基线输出）。
 *
 * 接真硬件：实现 ExecBackend 的 8 个函数指针（另有 1 个 name 字段）
 *          （见 execution.h），exec_set_backend(&你的后端) 挂载，main.c 不用改。
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>

#include "common.h"
#include "execution.h"
#include "decision.h"       /* 使用 state_name() 打印状态名 */

/* ★ 仿真增强：flaky mock 后端概率性失败开关
 * 1=开启 mock 后端约 1% 概率返回 EXEC_ERR_TIMEOUT；0=关闭（默认，恒 EXEC_OK）。
 * 用来提前验证决策层遇到动作失败后的重试/降级逻辑。 */
static int g_flaky = 0;
void exec_enable_flaky(int v) { g_flaky = v ? 1 : 0; }

/* flaky 辅助：有 1% 概率返回 EXEC_ERR_TIMEOUT，其余返回 EXEC_OK */
static int flaky_ok(void)
{
    if (g_flaky && (rand() % 100) == 0)
        return EXEC_ERR_TIMEOUT;
    return EXEC_OK;
}

/* ============================ mock 后端 ============================
 * 默认后端：所有动作都"成功"（返回 EXEC_OK），不打印任何内容。
 * 模拟文案由上方 7 个动作函数统一打印（见"统一套路"），
 * 这样真实后端只负责硬件行为、文案永远留在执行层出口，
 * 基线文案（demo_output.txt 逐字节匹配依据）不会被后端改动波及。
 * =================================================================== */
static int mock_init(void) { return EXEC_OK; }
static void mock_shutdown(void) {}
static int mock_move(void) { return flaky_ok(); }
static int mock_stop(void) { return flaky_ok(); }
static int mock_detector(void) { return flaky_ok(); }
static int mock_throw_package(void) { return flaky_ok(); }
static int mock_alarm(void) { return flaky_ok(); }
static int mock_estop(void) { return EXEC_OK; }

static const ExecBackend exec_backend_mock = {
    "mock",
    mock_init,
    mock_shutdown,
    mock_move,
    mock_stop,
    mock_detector,
    mock_throw_package,
    mock_alarm,
    mock_estop
};

/* ============================ 内部状态 ============================ */
static const ExecBackend *g_backend = &exec_backend_mock;  /* 当前后端 */
static int g_ready = 0;                                     /* 是否已 init */

/* ============================ 生命周期 ============================ */
int exec_init(void)
{
    /* 全程不打印。后端 init 指针可为 NULL（视为成功）。 */
    int rc = EXEC_OK;
    if (g_backend->init != NULL)
        rc = g_backend->init();
    if (rc == EXEC_OK)
        g_ready = 1;
    return rc;
}

void exec_shutdown(void)
{
    /* 全程不打印（这是基线保护铁律：shutdown 绝不能碰 stdout）。 */
    g_ready = 0;
    if (g_backend->shutdown != NULL)
        g_backend->shutdown();
}

int exec_estop(void)
{
    /* 硬件级急停：即使未初始化（g_ready==0）也必须执行。
     * 回调可为 NULL（视为成功）。
     * 按返回值分岔打印：
     *   成功 → 打印已断电文案；失败 → 打印"请立即人工断电"，
     *   避免真机上急停失败却误导操作员以为已断电。
     * 注意：mock 后端恒返回 EXEC_OK，只有成功分支会走到，人工急停路径
     * 输出不变；--selftest 永不触发，不进入 demo_output.txt 基线。 */
    int rc = EXEC_OK;
    if (g_backend->estop != NULL)
        rc = g_backend->estop();
    if (rc == EXEC_OK)
        printf("[执行] 硬件急停：电机断电 + 抱闸锁死\n");
    else
        printf("[执行] 急停失败（%s）：请立即人工断电！\n",
               exec_result_name(rc));
    return rc;
}

/* ============================ 7 个动作（统一套路） ============================
 * 统一套路：
 *   1) g_ready==0        → return EXEC_ERR_STATE（不打印）；
 *   2) rc = 回调(NULL→EXEC_OK)；
 *   3) rc==EXEC_OK 才打印原模拟文案，然后 return；
 *   4) rc!=EXEC_OK       → return rc（不打印）。
 * mock 后端下行为与旧的纯 printf 版本完全一致。
 * ========================================================================== */
int action_move(void)
{
    if (!g_ready)
        return EXEC_ERR_STATE;
    int rc = g_backend->move ? g_backend->move() : EXEC_OK;
    if (rc != EXEC_OK)
        return rc;
    printf("[执行] 前进一格.....");
    return EXEC_OK;
}

int action_stop(void)
{
    if (!g_ready)
        return EXEC_ERR_STATE;
    int rc = g_backend->stop ? g_backend->stop() : EXEC_OK;
    if (rc != EXEC_OK)
        return rc;
    printf("[执行] 停止运动........");
    return EXEC_OK;
}

int action_detector(void)
{
    if (!g_ready)
        return EXEC_ERR_STATE;
    int rc = g_backend->detector ? g_backend->detector() : EXEC_OK;
    if (rc != EXEC_OK)
        return rc;
    printf("[执行] 启动生命探测仪：扫描生命体征............");
    return EXEC_OK;
}

int action_throw_package(void)
{
    if (!g_ready)
        return EXEC_ERR_STATE;
    int rc = g_backend->throw_package ? g_backend->throw_package() : EXEC_OK;
    if (rc != EXEC_OK)
        return rc;
    printf("[执行] 抛投救援包：投送饮用水与急救物资..........");
    return EXEC_OK;
}

int action_alarm(void)
{
    if (!g_ready)
        return EXEC_ERR_STATE;
    int rc = g_backend->alarm ? g_backend->alarm() : EXEC_OK;
    if (rc != EXEC_OK)
        return rc;
    printf("[执行] 启动声光报警：红灯闪烁 + 蜂鸣器响..........");
    return EXEC_OK;
}

/* ============================ 信息上报 ============================ */
int report_victim(Point p)
{
    if (!g_ready)
        return EXEC_ERR_STATE;
    printf("[上报] 发现被困人员！位置 = (%d, %d)\n", p.x, p.y);
    return EXEC_OK;
}

int report_status(const RescueAgent *a)
{
    if (!g_ready)
        return EXEC_ERR_STATE;
    printf("[上报] 状态：%s | 位置：(%d, %d) | 电量：%d\n",
           state_name(a->state), a->pos.x, a->pos.y, a->battery);
    return EXEC_OK;
}

/* ============================ 后端挂载 ============================ */
int exec_set_backend(const ExecBackend *b)
{
    /* 传 NULL 恢复 mock。切换前后都保持生命周期一致：
     * 原先已 init → 先 shutdown 旧后端，再 init 新后端。 */
    const ExecBackend *nb = b ? b : &exec_backend_mock;
    int was_ready = g_ready;

    if (was_ready) {
        g_ready = 0;
        if (g_backend->shutdown != NULL)
            g_backend->shutdown();
    }

    g_backend = nb;

    if (was_ready) {
        int rc = EXEC_OK;
        if (g_backend->init != NULL)
            rc = g_backend->init();
        if (rc == EXEC_OK) {
            g_ready = 1;
            return EXEC_OK;
        }
        return rc;
    }
    return EXEC_OK;
}

const char *exec_backend_name(void)
{
    return g_backend->name;
}

/* ============================ 诊断 ============================ */
const char *exec_result_name(int r)
{
    switch (r) {
    case EXEC_OK:          return "OK";
    case EXEC_ERR_PARAM:   return "ERR_PARAM";
    case EXEC_ERR_STATE:   return "ERR_STATE";
    case EXEC_ERR_IO:      return "ERR_IO";
    case EXEC_ERR_TIMEOUT: return "ERR_TIMEOUT";
    case EXEC_ERR_ESTOP:   return "ERR_ESTOP";
    default:               return "ERR_UNKNOWN";
    }
}

int exec_is_ready(void)
{
    return g_ready;
}