/*
 * ============================================================================
 * decision.h —— 决策模块（头文件）
 * ----------------------------------------------------------------------------
 * 作用：声明决策模块对外提供的核心能力：
 *   1. find_path_bfs() —— BFS 广度优先搜索寻路，规划从起点到终点的路径；
 *   2. find_nearest_frontier() —— ★新增：前沿探索寻路，找出距离最近的
 *      未探索区域入口，是"未知环境自主探索"的核心算法；
 *   3. decision_update() —— 有限状态机（FSM），根据最新感知结果决定机器人
 *      下一步应该切换成什么状态，也就是机器人的"大脑"。
 * ============================================================================
 */

#ifndef DECISION_H
#define DECISION_H

#include "common.h"

/* BFS 寻路结果的最大路径长度：地图 20*20，最坏情况几乎要走遍所有格子 */
#define MAX_PATH_LEN   (MAP_WIDTH * MAP_HEIGHT)

/* ★ 仿真基线：单个被困人员需要完成的救援动作步数（单一来源常量）。
 * main.c（逐个执行救援动作）与 decision.c（判断何时切回巡航）共用，
 * 取代原先散落在两处的魔法数字 3。 */
#define RESCUE_TOTAL_STEPS 3

/* ---------------- 路径规划 ----------------
 * 输入：start 起点，goal 终点
 * 输出：path 数组（存放整条路径的坐标点，起点在 [0]），它会由调用方传入
 * 返回值：路径点个数（不含起点），找不到路径则返回 0
 *
 * ★ 未知环境探索版：本函数只在"已探索地图"上寻路，
 *   未知格子与障碍物都会被当作不可通行。
 */
int find_path_bfs(Point start, Point goal, Point path[]);

/* ★ 新增：前沿探索寻路（Frontier Exploration）
 * 输入：start —— 机器人当前位置
 * 输出：goal —— 找到的最近前沿格子的坐标
 * 返回值：1 表示找到可到达的前沿；0 表示当前已无法继续探索
 *
 * 算法思想：从起点出发做 BFS，沿途只经过"已探索"的可通行格子，
 * 第一个遇到的"只有已知空地、且邻居里有未知格子"的位置就是最近前沿。
 * 机器人就是要走到这个前沿格，再往前开辟新区域。
 */
int find_nearest_frontier(Point start, Point *goal);

/* ---------------- 状态机 ----------------
 * 输入/输出：agent —— 机器人对象，函数会读取其当前位置、电量，
 *            并结合最新的感知结果（found 表示是否在周围发现被困人员，
 *            victim 是被困人员的坐标）来更新 agent 的 state。
 * 返回值：无
 *
 * ★ 阶段一：decision_update() 保留为"基线兼容包装"，
 *   内部等价于 decision_update_level(..., AUTONOMY_OFF)；
 *   main.c 依据当前自主级别改调 decision_update_level()。
 */
void decision_update(RescueAgent *agent, int found, Point victim);

/* ★ 阶段一：带自主级别的决策函数。
 * level = AUTONOMY_OFF(0)：与 decision_update() 完全一致（基线）；
 * level >= AUTONOMY_RISK(1)：加入风险阈值判定与避险撤离。
 */
void decision_update_level(RescueAgent *agent, int found, Point victim, int level);

/* ★ 阶段一：风险规避寻路。
 * 与 find_path_bfs 相同，但额外把 risk >= max_risk 的格子视为不可通行；
 * max_risk <= 0 时退化为普通寻路（与 find_path_bfs 完全一致）。
 * 用于级别 1 下绕开火源/坍塌等高风险区域。 */
int find_path_bfs_safe(Point start, Point goal, Point path[], int max_risk);

/* ★ 阶段一：风险规避前沿探索。与 find_nearest_frontier 相同，
 * 但不会把 risk >= max_risk 的前沿格作为探索目标。 */
int find_nearest_frontier_safe(Point start, Point *goal, int max_risk);

/* ---------------- 辅助工具 ----------------
 * 获取某个状态的文字名称，方便 main 打印
 */
const char *state_name(AgentState s);

#endif /* DECISION_H */