/*
 * ============================================================================
 * perception.h —— 感知模块（头文件）
 * ----------------------------------------------------------------------------
 * 作用：向其它模块**声明**感知模块对外提供的函数。
 *
 * 在 C 语言里，头文件只负责"告诉别人这个模块有什么函数"，具体怎么实现
 * 放在 perception.c 里。这样 main.c 只需包含本头文件就能调用感知函数，
 * 便于以后把 perception.c 整体替换成真实传感器驱动而不影响其它模块。
 *
 * ★ 本次升级（未知环境自主探索版）：
 *   新增一张"已探索地图 known[][]"，机器人一开始对全图一无所知，
 *   每回合只把"自己周围 3 格"的探测结果写入已知地图，逐步建立对环境的认知。
 * ============================================================================
 */

#ifndef PERCEPTION_H
#define PERCEPTION_H

#include "common.h"        /* 需要用到 Point、MAP_WIDTH 等公共定义 */

/* ★ 新增：地图格子"未知状态"标记
 * 真实格子值只有 0 空地 / 1 障碍 / 2 被困人员，用 -1 表示"还没探测过" */
#define MAP_UNKNOWN (-1)

/* ==================== ★ 本次升级：Darknet 视觉检测接口 ====================
 * 用 Darknet（YOLOv3-tiny）对指定图片做目标检测，识别是否出现 "person"，
 * 以"真实图像推理"取代原来的"地图哈希模拟探测"，作为被困人员探测的新实现。
 */
#define VISION_CONF_THRESHOLD 0.5f   /* 默认置信度阈值：50%，可自行调整 */

/*
 * 输入：image_path —— 待检测照片的路径（例如 "data/person.jpg"）
 * 输入：out_confidence —— 输出参数，用于带回"person"类别的最高置信度(0~1)，
 *                         可为 NULL（不关心置信度时）
 * 返回：1 = 检测到符合阈值的人；0 = 无人 / 图片不存在 / 模型未就绪
 *
 * 说明：函数内部会按需懒加载 Darknet 网络（首次调用时加载一次，之后复用），
 *       因此主循环反复调用也不会重复加载模型，性能开销只有单张推理。
 */
int vision_detect_survivor(const char *image_path, float *out_confidence);

/* 初始化模拟地图：往地图上摆放障碍物和被困人员 */
void map_init(void);

/* 查询 (x, y) 处(真实地图)是什么：返回 MAP_EMPTY / MAP_OBSTACLE / MAP_VICTIM */
int  map_get(int x, int y);

/* 判断 (x, y) 是否在地图范围内（防止越界）                              */
int is_valid_position(int x, int y);

/* 判断某个坐标是否是障碍物（不能通行）                                  */
int is_obstacle(int x, int y);

/* 感知：在 agent 周围 3 格范围内搜索被困人员，
 *       若发现则把坐标写入 victim 参数并返回 1，否则返回 0             */
int detect_victim(const RescueAgent *agent, Point *victim);

/* 感知：读取当前剩余电量（每次移动一格会扣 1 电量）                     */
int get_battery_remaining(void);

/* 感知：移动一格（模拟耗电），每次调用电量 -1                          */
void consume_battery(void);

/* 感知/反馈：标记某位置被困人员已被成功救援（格子由 2 改回 0）         */
void victim_rescued(Point p);

/* 感知：统计(真实)地图上还剩下多少名被困人员（用于判断任务是否完成）  */
int remaining_victims(void);

/* ============================ ★ 新增接口 ============================
 * 这群函数是本次"未知环境自主探索版"升级的核心，
 * 它们都围绕"已探索地图 known[][]"工作，供决策模块读取和计算。
 */

/* 读取"已探索地图"中 (x, y) 的内容：
 * 返回 MAP_UNKNOWN 表示机器人还没探测过这里；否则返回真实格子值       */
int get_known(int x, int y);

/* 计算并返回"已探索格子"占全图的比例（百分数 0~100）。
 * 用于在控制台直观展示探索进度                                        */
int get_explored_percent(void);

/* 检查全图是否还存在"前沿"格子：
 * 前沿 = 已知是空地、且 4 邻域里还有未知格子。
 * 有前沿说明还能继续探索；没有前沿说明可到达区域已全部探明            */
int have_unexplored_frontier(void);

/* ★ 仿真增强：随机地图开关
 * enable(1) 开启：map_init() 每次用 srand(time(NULL)) 随机摆 2~4 堵墙；
 * enable(0) 关闭（默认）：保持固定两堵墙，向后兼容 selftest / 基线输出。
 * is_random() 查询当前开关状态。 */
void perception_enable_random(int v);
int  perception_is_random(void);

/* ============================ ★ 阶段一：风险地图 ============================
 * 风险地图 risk[][] 记录每个格子的"风险强度"(0~100，0=安全)，
 * 由灾情注入写入、随回合衰减。供决策层做风险规避：
 *   - 路径规划绕开高风险格（risk >= RISK_THRESHOLD 视为不可通行）；
 *   - 当前格风险达到 RISK_EVACUATE 时触发避险撤离。
 * 阈值常量定义在 autonomy.h。
 */
void risk_map_init(void);          /* 清空风险地图（map_init 时自动调用） */
int  cell_risk(int x, int y);      /* 读取 (x,y) 风险强度（越界返回 0） */

void hazard_inject_fire(Point center);       /* 火源注入 */
void hazard_inject_collapse(Point center);   /* 坍塌注入 */
void hazard_inject_aftershock(Point center); /* 余震注入 */

void risk_decay(void);             /* 每回合风险衰减 */

#endif /* PERCEPTION_H */