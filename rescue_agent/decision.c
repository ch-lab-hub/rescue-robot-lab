/*
 * ============================================================================
 * decision.c —— 决策模块（实现）
 * ----------------------------------------------------------------------------
 * 作用：这是机器人"大脑"的两大核心逻辑：
 *
 *   (1) find_path_bfs()：BFS（广度优先搜索）寻路。
 *       从起点出发，一层一层地向四个方向（上、右、下、左）扩散，
 *       先到达的点先被检查（先进先出的队列），保证找到的是"最短路径"。
 *       搜索结束后用"回溯法"从终点反推回起点，得到完整路径。
 *       ★ 未知环境探索版：寻路只在"已探索地图"上进行，
 *         未知格子和障碍物都不可通行，模拟真实机器人不敢贸然走进迷雾。
 *
 *   (2) find_nearest_frontier()：前沿探索（本版新增的核心算法）。
 *       从当前位置沿"已探索的可通行格"做 BFS，最先遇到的"前沿格"
 *       就是离机器人最近的未探索区域的入口；
 *       机器人每走到一个前沿，感知模块就会把前方 3 格照亮，
 *       前沿随之不断向外推进，直到整张地图都被探索完毕。
 *
 *   (3) decision_update()：有限状态机（FSM）。
 *       根据"当前状态 + 感知结果"决定下一个状态：
 *         · 待机     → 巡航探索（前沿探索自动开辟新区域）
 *         · 巡航探索 → 发现被困人员 → 前往救援
 *                      / 全图探索完毕 → 自动返航
 *         · 前往救援 → 到达目标点 → 执行救援
 *         · 执行救援 → 救援完毕 → 回到巡航，继续探索剩余区域
 *         · 返航     → 回到起点：若探索未完再次出发；否则任务完成
 *         · 任何时候电量 < 20 → 强制返航（生命优先，放弃任务）
 *
 * ============================================================================
 */

#include <stdio.h>
#include <string.h>        /* 使用 memset */

#include "common.h"
#include "perception.h"
#include "decision.h"
#include "autonomy.h"       /* ★ 阶段一：自主级别与风险阈值常量 */

/* 四方向偏移数组：dx[i], dy[i] 分别表示"右、下、左、上"移动一个单位   */
static const int dx[4] = { 1, 0, -1, 0 };
static const int dy[4] = { 0, 1, 0, -1 };

/* ★ 阶段一：内部实现前置声明（定义在下方，供基线包装函数调用） */
static int bfs_path_internal(Point start, Point goal, Point path[], int max_risk);
static int nearest_frontier_internal(Point start, Point *goal, int max_risk);

/* ============================ BFS 寻路 ==================================
 * 算法流程（用队列实现，保证"谁先被访问谁先扩展" = 最短路径）：
 *   1. 起点的距离标 0，入队；
 *   2. 队头出队，向 4 个方向尝试扩展邻格，首次访问的格子记录"前驱坐标"；
 *   3. 直到终点被访问，或队列清空（无法到达）；
 *   4. 从终点沿"前驱"一路回溯到起点，倒序存入 path[]。

 * 返回路径长度（走过的格子数，不含起点）。找不到返回 0。
 */
int find_path_bfs(Point start, Point goal, Point path[])
{
    return bfs_path_internal(start, goal, path, 0);   /* 基线：无风险约束 */
}

/* ★ 阶段一：风险规避寻路。max_risk <= 0 时退化为普通寻路。 */
int find_path_bfs_safe(Point start, Point goal, Point path[], int max_risk)
{
    return bfs_path_internal(start, goal, path, max_risk);
}

/* BFS 寻路内部实现：max_risk > 0 时，把 risk >= max_risk 的格子
 * 视为不可通行（绕开高风险区）；max_risk <= 0 时不做风险判断。 */
static int bfs_path_internal(Point start, Point goal, Point path[], int max_risk)
{
    /* ★ P0-b 修复：入口校验 start/goal 是否落在
     * [0, MAP_WIDTH) × [0, MAP_HEIGHT) 内。越界坐标一旦被使用，
     * visited[start.y][start.x] 之类将是数组越界写（未定义行为），
     * 这里直接按"无路可走"（return 0）处理。 */
    if (start.x < 0 || start.x >= MAP_WIDTH || start.y < 0 || start.y >= MAP_HEIGHT ||
        goal.x  < 0 || goal.x  >= MAP_WIDTH || goal.y  < 0 || goal.y  >= MAP_HEIGHT)
        return 0;

    /* visited[y][x] = 1 表示这个格子已经被 BFS 访问过（避免重复入队）    */
    static int visited[MAP_HEIGHT][MAP_WIDTH];

    /* 记录每个格子是从哪个格子走过来的，用于最后回溯路径                */
    static Point prev[MAP_HEIGHT][MAP_WIDTH];

    /* 用一维数组模拟一个"环形队列"：队头 head，队尾 tail                  */
    static Point queue[MAP_WIDTH * MAP_HEIGHT];

    int head = 0, tail = 0;        /* 空队列：head == tail               */
    int i;

    /* 判断一个格子能否被 BFS 走出去：
     * 要在图内、不是障碍物、且已经探索过（不能走向未知区域，因为
     * 不知道前方是否有障碍物——真实机器人不可能贸然进入未知地带）、
     * 还没访问过。
     *
     * ★ 未知环境探索版：原来用 is_obstacle() 判断真实地图，
     *   现在改为基于"已探索地图"判断（get_known）。
     *   注意不必排除 VICTIM 格子，救援目标正是 BFS 的终点。       */
#define CAN_GO(nx, ny)                                                    \
    ( (nx) >= 0 && (nx) < MAP_WIDTH  &&                                    \
      (ny) >= 0 && (ny) < MAP_HEIGHT &&                                    \
      get_known(nx, ny) != MAP_OBSTACLE &&                                 \
      get_known(nx, ny) != MAP_UNKNOWN &&                                  \
      (max_risk <= 0 || cell_risk(nx, ny) < max_risk) &&                   \
      !visited[ny][nx] )

    /* ---------- 第一步：初始化 visited 和 prev ---------- */
    memset(visited, 0, sizeof(visited));
    memset(prev, 0, sizeof(prev));       /* 全部清零，安全性兜底 */

    /* ---------- 第二步：起点入队 ---------- */
    visited[start.y][start.x] = 1;
    queue[tail].x = start.x;   queue[tail].y = start.y;
    tail++;

    /* ---------- 第三步：BFS 主循环 ---------- */
    while (head < tail) {
        Point cur = queue[head];          /* 取出队头 */
        head++;

        /* 到达终点，结束搜索（BFS 第一次到达必是最短） */
        if (cur.x == goal.x && cur.y == goal.y)
            break;

        /* 尝试四个方向 */
        for (i = 0; i < 4; i++) {
            int nx = cur.x + dx[i];
            int ny = cur.y + dy[i];

            if (CAN_GO(nx, ny)) {
                visited[ny][nx] = 1;              /* 标记已访问 */
                prev[ny][nx]  = cur;              /* 记录"从哪来" */
                queue[tail].x = nx;  queue[tail].y = ny;
                tail++;                            /* 入队 */
            }
        }
    }

    /* ---------- 第四步：判断是否真的到达终点 ---------- */
    if (!visited[goal.y][goal.x])
        return 0;                      /* 无法到达（被障碍围死） */

    /* ---------- 第五步：从终点回溯出完整路径 ----------
     * 用一个临时数组逆序存放回溯点，最后再正序存入 path[]
     */
    {
        Point temp[MAX_PATH_LEN];
        int  step = 0;

        /* 从终点出发，沿着"前驱"一路走回起点 */
        Point cur = goal;
        while (!(cur.x == start.x && cur.y == start.y)) {
            temp[step].x = cur.x;
            temp[step].y = cur.y;
            step++;
            cur = prev[cur.y][cur.x];     /* 去往它的前驱 */
        }
        /* 此时 temp[] 的方向是【终点 -> ... -> 起点】，需要反转           */
        for (i = 0; i < step; i++) {
            path[i].x = temp[step - 1 - i].x;
            path[i].y = temp[step - 1 - i].y;
        }
        return step;                    /* 返回路径长度（走过的格数）     */
    }
#undef CAN_GO
}

/* ===================== ★ 前沿探索寻路（核心算法） ======================
 * 这是本次"未知环境自主探索版"的关键算法。
 *
 * 【前沿（Frontier）是什么？】
 *   在"已探索地图"上，一块空白格子紧挨着未知格子，这个空白格就叫"前沿"。
 *   把关卡想象成战争迷雾：站在已知地形边界上的格子，就是推进探索的前沿。
 *
 * 【算法流程】
 *   1. 从机器人当前位置开始 BFS（还是只能走已探索的可通行格）；
 *   2. BFS 是按"层"往外扩散的，所以第一个遇到的"前沿格"一定是
 *      离机器人最近的可到达前沿（最短路径意义上的最近）；
 *   3. 把找到的前沿坐标写入 goal，供状态机据此规划路径走过去。
 *
 * 【返回 0 的两种情况】
 *   a. 已探索区域没有前沿了 → 说明整张地图已探索完毕；
 *   b. 前沿被围墙和其他区域隔开、BFS 完全走不过去。
 *   此时该考虑返航或结束任务。
 */
int find_nearest_frontier(Point start, Point *goal)
{
    return nearest_frontier_internal(start, goal, 0);   /* 基线：无风险约束 */
}

/* ★ 阶段一：风险规避前沿探索。max_risk <= 0 时退化为普通前沿探索。 */
int find_nearest_frontier_safe(Point start, Point *goal, int max_risk)
{
    return nearest_frontier_internal(start, goal, max_risk);
}

/* 前沿探索内部实现：max_risk > 0 时，风险 >= max_risk 的前沿格不作为目标。 */
static int nearest_frontier_internal(Point start, Point *goal, int max_risk)
{
    /* 记录某个格子是否已加入队列（避免重复入队） */
    static int visited[MAP_HEIGHT][MAP_WIDTH];

    /* 用一维数组模拟"环形队列"                                        */
    static Point queue[MAP_WIDTH * MAP_HEIGHT];

    /* 四邻域偏移 */
    static const int fdx[4] = { 1, 0, -1, 0 };
    static const int fdy[4] = { 0, 1, 0, -1 };

    int head = 0, tail = 0;      /* 空队列：head == tail */
    int i;

    /* 判断 (x,y) 是否是"前沿格"：
     * 要求该格已探索且为空地、上下左右至少有一个未知格子，
     * 且（当 max_risk > 0 时）风险低于 max_risk。                     */
#define IS_FRONTIER(_x, _y)                                              \
    ( get_known(_x, _y) == MAP_EMPTY &&                                  \
      (max_risk <= 0 || cell_risk(_x, _y) < max_risk) &&                 \
      ( get_known((_x)+1, (_y)) == MAP_UNKNOWN ||                        \
        get_known((_x)-1, (_y)) == MAP_UNKNOWN ||                        \
        get_known((_x), (_y)+1) == MAP_UNKNOWN ||                        \
        get_known((_x), (_y)-1) == MAP_UNKNOWN ) )

    /* 起点本身就可能贴着未知区域，先单独判断（此时前沿就是自己） */
    if (IS_FRONTIER(start.x, start.y)) {
        goal->x = start.x;
        goal->y = start.y;
        return 1;
    }

    /* ---------- 初始化并让起点入队 ---------- */
    memset(visited, 0, sizeof(visited));
    visited[start.y][start.x] = 1;
    queue[tail].x = start.x;
    queue[tail].y = start.y;
    tail++;

    /* ---------- BFS 逐层扩散，找最近的"前沿格" ---------- */
    while (head < tail) {
        Point cur = queue[head];      /* 取出队头 */
        head++;

        /* 检查 4 个方向，把尚未被访问的"已探索可通行格"入队 */
        for (i = 0; i < 4; i++) {
            int nx = cur.x + fdx[i];
            int ny = cur.y + fdy[i];

            /* 必须在地图内、已探索、非障碍、未访问；
             * ★ 阶段一：max_risk > 0 时还要求风险低于 max_risk（绕开高风险）。 */
            if (nx >= 0 && nx < MAP_WIDTH && ny >= 0 && ny < MAP_HEIGHT &&
                get_known(nx, ny) != MAP_OBSTACLE &&
                get_known(nx, ny) != MAP_UNKNOWN &&
                (max_risk <= 0 || cell_risk(nx, ny) < max_risk) &&
                !visited[ny][nx]) {

                visited[ny][nx] = 1;    /* 标记已访问 */

                /* 这一格是"前沿"吗？是的话它离起点最近（BFS 保证） */
                if (IS_FRONTIER(nx, ny)) {
                    goal->x = nx;
                    goal->y = ny;
                    return 1;
                }

                queue[tail].x = nx;     /* 继续入队，等待下一层扩散 */
                queue[tail].y = ny;
                tail++;
            }
        }
    }

    return 0;        /* BFS 结束都没找到前沿：无可探索区域 */
#undef IS_FRONTIER
}

/* ============================ 状态机 ==================================
 * 说明：本函数只负责"决策/切换状态"，具体动作（走一格、抛救援包等）
 *       由 main 主循环根据返回状态去调用执行模块完成。
 */
void decision_update(RescueAgent *agent, int found, Point victim)
{
    decision_update_level(agent, found, victim, AUTONOMY_OFF);
}

/* 找到离 start 最近的安全格（cell_risk < RISK_THRESHOLD），供避险撤离使用。
 * 用普通 BFS 在已探索可通行格上扩散（不把高风险当障碍，因为机器人正
 * 要从危险区逃出去），返回第一个风险低于阈值的格子。 */
static int find_nearest_safe_cell(Point start, Point *out)
{
    static int visited[MAP_HEIGHT][MAP_WIDTH];
    static Point queue[MAP_WIDTH * MAP_HEIGHT];
    int head = 0, tail = 0;
    int i;

    if (cell_risk(start.x, start.y) < RISK_THRESHOLD) {
        out->x = start.x;
        out->y = start.y;
        return 1;
    }
    memset(visited, 0, sizeof(visited));
    visited[start.y][start.x] = 1;
    queue[tail].x = start.x;  queue[tail].y = start.y;
    tail++;
    while (head < tail) {
        Point cur = queue[head];
        head++;
        for (i = 0; i < 4; i++) {
            int nx = cur.x + dx[i];
            int ny = cur.y + dy[i];
            if (nx >= 0 && nx < MAP_WIDTH && ny >= 0 && ny < MAP_HEIGHT &&
                get_known(nx, ny) != MAP_OBSTACLE &&
                get_known(nx, ny) != MAP_UNKNOWN &&
                !visited[ny][nx]) {
                if (cell_risk(nx, ny) < RISK_THRESHOLD) {
                    out->x = nx;
                    out->y = ny;
                    return 1;
                }
                visited[ny][nx] = 1;
                queue[tail].x = nx;
                queue[tail].y = ny;
                tail++;
            }
        }
    }
    return 0;
}

void decision_update_level(RescueAgent *agent, int found, Point victim, int level)
{
    /* ---- 规则 0：电量保护（放在最前面，任何状态都先检查电量）----
     * ★ 人工接管态除外：STATE_MANUAL / STATE_ESTOP 是操作员接管，
     * 自动的电量返航规则不得抢断人工控制（急停/手动期间就是"不听
     * 大脑调度"，只由 main 上报状态），因此这两个状态直接放行。 */
    if (agent->battery < LOW_BATTERY &&
        agent->state != STATE_MANUAL && agent->state != STATE_ESTOP) {
        if (agent->state != STATE_RETURN && agent->state != STATE_DONE) {
            printf("[决策] 电量不足 %d%%，强制中断任务，返航！\n", LOW_BATTERY);
            agent->state = STATE_RETURN;           /* 强制切入返航 */
        }
        /* ★ P0-f 修复：低电量但已回到基地。
         * 规则 0 在电量不足时直接 return，导致"低电量返航、已回到
         * 基地"永远走不到下面 switch 的 STATE_RETURN 分支，状态卡在
         * RETURN、主循环永不退出。这里在 return 前补上终点判定；
         * switch 内原有的 STATE_RETURN 分支（电量充足时的路径）不动。 */
        if (agent->state == STATE_RETURN &&
            agent->pos.x == 0 && agent->pos.y == 0) {
            agent->state = STATE_DONE;
            printf("[决策] 已回基地。剩余电量不足，任务提前结束。\n");
        }
        return;                    /* 已切换到返航，本回合不再做其它决策 */
    }

    /* ---- ★ 阶段一：风险阈值判定与避险撤离（仅 level >= AUTONOMY_RISK）----
     * 优先级低于规则 0（电量保护），高于下面的常规状态迁移：
     *   1) 正在撤离且已抵达安全区 → 清除撤离标志，恢复正常决策；
     *   2) 正在撤离且仍在危险区 → 本回合锁定撤离，不再做其它决策；
     *   3) 当前格风险达到 RISK_EVACUATE → 启动避险撤离（目标=最近安全格）。
     * 级别 0（基线）完全不进入此分支，行为零变化。 */
    if (level >= AUTONOMY_RISK) {
        int cur_risk = cell_risk(agent->pos.x, agent->pos.y);

        /* ★ 阶段一补漏：解除撤离后的重触发冷却，每回合递减一次。
         * 防止"刚解除撤离又立即重新触发撤离"来回震荡。 */
        if (agent->evac_cooldown > 0)
            agent->evac_cooldown--;

        if (agent->evacuating) {
            if (cur_risk < RISK_THRESHOLD) {
                agent->evacuating = 0;      /* 已脱险，恢复正常决策 */
                agent->evac_stuck = 0;      /* 清零不可达计数 */
                printf("[决策] 已撤离到安全区，恢复正常自主决策\n");
            } else {
                if (agent->state != STATE_PATROL)
                    agent->state = STATE_PATROL;   /* 撤离期锁定巡航 */
                return;                     /* 本回合专注撤离 */
            }
        } else if (cur_risk >= RISK_EVACUATE && agent->evac_cooldown == 0) {
            Point safe;
            if (find_nearest_safe_cell(agent->pos, &safe)) {
                agent->evac_target = safe;
            } else {
                agent->evac_target.x = 0;   /* 无安全格可达 → 撤向基地 */
                agent->evac_target.y = 0;
            }
            agent->evacuating = 1;
            agent->evac_stuck = 0;          /* 新一轮撤离，重置不可达计数 */
            agent->state = STATE_PATROL;
            printf("[决策] 当前格风险过高(%d)，启动避险撤离，目标 (%d,%d)\n",
                   cur_risk, agent->evac_target.x, agent->evac_target.y);
            return;
        }
    }

    /* ---- 根据当前状态做状态迁移 ---- */
    switch (agent->state) {

    case STATE_STANDBY:            /* 1. 待机 -->
         * 开机后直接进入巡航搜索状态，开始在基地附近探索环境 */
        agent->state = STATE_PATROL;
        printf("[决策] 自检完成，进入巡航探索模式\n");
        break;

    case STATE_PATROL:             /* 2. 巡航探索 -->
         * 优先做三件事：
         *   a. 一旦发现被困人员，立即切换救援状态；
         *   b. 没有发现被困人员时，继续"前沿探索"推进未知区域；
         *   c. 全图没有前沿（已探索完）且无被困人员 → 自动返航。       */
        if (found) {
            agent->state = STATE_GO_RESCUE;    /* 进入"前往救援" */
            agent->target = victim;            /* 记录目标坐标 */
            printf("[决策] 感知到被困人员 (%d,%d)，进入前往救援状态\n",
                   victim.x, victim.y);
        }
        /* ★ 新增：探索完毕判定 —— 没有前沿了就可以收工返航 */
        else if (!have_unexplored_frontier()) {
            agent->state = STATE_RETURN;
            printf("[决策] 全图探索完毕，没有更多可探索区域，自动返航\n");
        }
        break;

    case STATE_GO_RESCUE:          /* 3. 前往救援 -->
         * 若已到达目标身边，说明移动到位，改为"执行救援" */
        if (agent->pos.x == agent->target.x && agent->pos.y == agent->target.y) {
            agent->state = STATE_RESCUING;
            printf("[决策] 已到达被困人员位置，进入执行救援状态\n");
        }
        break;

    case STATE_RESCUING:           /* 4. 执行救援 -->
         * 本状态停留若干回合让执行模块完成 3 个救援动作；
         * ★ P0-c 修复：救援进度的"单一计数来源"是 agent->rescue_step
         * （main.c 的 STATE_RESCUING 分支负责逐回合执行动作并递增，
         *   3 步做完的当回合由 main.c 完成清格并把获救人数 +1）。
         *
         * 决策层这里只负责一件事：当 agent->rescue_step 已到
         * RESCUE_TOTAL_STEPS（动作全部执行完毕后的下一回合），
         * 把状态切回巡航探索，保证"执行 3 次 → 清格 → 回 PATROL"
         * 每轮救援只发生一次（本函数不再持有任何副本计数）。
         *
         * ★ 未知环境探索版：救援完成后**不再返航**，
         *   而是直接回到巡航探索状态，继续搜索剩余未知区域。
         */
        if (agent->rescue_step >= RESCUE_TOTAL_STEPS) {
            agent->state = STATE_PATROL;   /* 回到探索状态 */
            printf("[决策] 救援任务完成，继续探索剩余区域\n");
        }
        break;

    case STATE_RETURN:             /* 5. 返航 -->
         * 两种情况会进入返航：
         *   a. 电量不足 —— 强制返航（上面的规则 0）；
         *   b. 探索完毕且无被困人员 —— 任务达成，凯旋。
         *
         * 回到起点 (0,0) 后：若探索还没完成或还有被困人员，继续探索；
         * 若任务真正结束，进入最终状态 STATE_DONE。                  */
        if (agent->pos.x == 0 && agent->pos.y == 0) {
            /* 这层保护与规则 0 呼应：电量仍然不足时不允许再出战 */
            if (agent->battery < LOW_BATTERY) {
                agent->state = STATE_DONE;
                printf("[决策] 已回基地。剩余电量不足，任务提前结束。\n");
            }
            /* 探索还有残留区域 / 还有未救被困人员 → 继续 */
            else if (remaining_victims() > 0 || have_unexplored_frontier()) {
                agent->state = STATE_PATROL;
                printf("[决策] 已回基地，还有 %d 名被困人员/未探索区域，"
                       "再次出发\n", remaining_victims());
            } else {
                agent->state = STATE_DONE;           /* 全部搞定了 */
                printf("[决策] 全图探索完毕且无被困人员，任务完成！\n");
            }
        }
        break;

    case STATE_DONE:               /* 6. 任务完成：不再做任何事 */
        break;

    case STATE_MANUAL:             /* 7. 手动：人工接管，决策层什么都不做，
                                    *    状态迁移/跳过由 main 主循环处理 */
        break;

    case STATE_ESTOP:              /* 8. 急停：同上，决策层直接放行，
                                    *    只有操作员按键才能解除 */
        break;

    default:
        break;    /* 防御性代码：未知状态直接忽略，不会崩溃 */
    }
}

/* 状态枚举转字符串，供 main 打印状态名 */
const char *state_name(AgentState s)
{
    switch (s) {
    case STATE_STANDBY:   return "待机";
    case STATE_PATROL:    return "巡航搜索";
    case STATE_GO_RESCUE: return "前往救援";
    case STATE_RESCUING:  return "执行救援";
    case STATE_RETURN:    return "返航";
    case STATE_MANUAL:    return "手动";
    case STATE_ESTOP:     return "急停";
    case STATE_DONE:      return "任务完成";
    default:              return "未知";
    }
}