/*
 * ============================================================================
 * perception.c —— 感知模块（实现）
 * ----------------------------------------------------------------------------
 * 作用：用一张二维数组模拟"救援现场地图"，并实现机器人感知环境的接口。
 *
 * 这里把真实世界中的"传感器"（比如超声波测距、生命探测仪、电量计）
 * 全部简化为对同一张二维地图的读取操作：
 *   - map[][] 是静态变量，其它模块拿不到（信息隐藏），只能通过函数访问；
 *   - 以后换真实地图，只需要改 map_init() 或者换成读数据文件的代码。
 *
 * 地图规定：
 *   0 = 空地      （MAP_EMPTY，可通行）
 *   1 = 障碍物    （MAP_OBSTACLE，不可通行）
 *   2 = 被困人员  （MAP_VICTIM，是救援目标）
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>        /* 使用 memset 初始化地图 */
#include <time.h>

#include "common.h"
#include "perception.h"
#include "autonomy.h"       /* ★ 阶段一：风险阈值与灾害影响参数常量 */

/* ★ 随机地图开关：1=每次 map_init 随机摆墙；0=固定两堵墙（默认，向后兼容） */
static int g_random_map = 0;

void perception_enable_random(int v) { g_random_map = v ? 1 : 0; }
int  perception_is_random(void)     { return g_random_map; }

/* ==================== ★ 本次升级：引入 Darknet 视觉检测 ====================
 * darknet.h 是 pjreddie 原版 Darknet 的对外 API 头文件，
 * 我们只用其中的公共接口（加载网络、推理、取检测框、非极大值抑制），
 * 具体实现都在 libdarknet.a 静态库里，不需要修改 Darknet 源码。
 */
#include "darknet/darknet.h"

/* 视觉检测用到的全局状态（文件私有 static 变量，保持"信息隐藏"）：
 *   g_vision_net   —— 加载好的 YOLOv3-tiny 网络，懒加载：
 *                     第一次调用 vision_detect_survivor 时加载一次，
 *                     之后所有回合复用，避免重复读模型文件。        */
static network *g_vision_net      = NULL;   /* Darknet 网络对象 */
static int      g_vision_ready    = 0;      /* 1=已成功加载；0=未加载/加载失败 */
static int      g_person_class_id = -1;     /* "person"在 coco.names 中的索引 */

/* ★ 视觉探测去重表：g_scene_checked[y][x] == 1 表示 (x,y) 位置
 * 的现场图片已经做过一次视觉检测（无论有人/无人）。
 * 用途：
 *   1) 防止同一张图片被反复推理，浪费 CPU；
 *   2) 被困人员被救援、地图格子恢复空地后，不会因为图片里
 *      仍然有"人"而陷入"发现→救援→又发现"的死循环。         */
static char g_scene_checked[MAP_HEIGHT][MAP_WIDTH];

/* ============================ 模拟地图（静态变量） ========================
 * 用 static 修饰即"文件私有"，外部看不见我这个地图数组，必须调用本文件
 * 提供的函数才能间接访问 —— 这是模块化编程里的"信息隐藏"思想。
 */
static int map[MAP_HEIGHT][MAP_WIDTH];   /* 行是 y，列是 x —— 真实环境地图 */

/* ★ 未知环境探索版新增：已探索地图（智能体"记忆"中的地图）
 * 一开始整张地图都是 MAP_UNKNOWN（-1，代表机器人还没探测过）；
 * 机器人每走一格，就把周围 3 格探测到的真实内容"抄写"到这张表里。
 * BFS 寻路、前沿探索、探索进度统计全部基于这张"已知地图"，
 * 模拟真实机器人在未知废墟里一边走一边构建环境地图的过程。        */
static int known[MAP_HEIGHT][MAP_WIDTH];   /* 行是 y，列是 x —— 已探索地图 */

/* ★ 阶段一：风险地图（每格风险强度 0~100，0=安全）
 * 由灾情注入写入、随回合衰减；供决策层做风险规避（绕开高风险、避险撤离）。 */
static int risk[MAP_HEIGHT][MAP_WIDTH];   /* 行是 y，列是 x —— 风险地图 */

/* 模拟电量：一个全局变量，模拟机器人的电池剩余量（仅本项目用 static）   */
static int g_battery = MAX_BATTERY;

/* ============================ 地图初始化 ================================ */
void map_init(void)
{
    int x, y, w;
    int num_walls, wy, wx_start, wlen, gap;

    /* 先把地图全部铺成空地。
     * ★ 不用 memset(map, MAP_EMPTY, ...) 是因为 memset 按**字节**填充，
     * 而 map 是 int 数组；如果以后 MAP_EMPTY 不是 0（int 的 0 碰巧
     * 每个字节都是 0），memset 会把每个 int 填成 0x01010101 而不是 1。
     * 和下面 known[][] 的初始化保持一致，统一用双重循环赋值。 */
    for (y = 0; y < MAP_HEIGHT; y++)
        for (x = 0; x < MAP_WIDTH; x++)
            map[y][x] = MAP_EMPTY;

    /* ★ 未知环境探索版：先把"已探索地图"全部置为 UNKNOWN（未知）。   */
    for (y = 0; y < MAP_HEIGHT; y++)
        for (x = 0; x < MAP_WIDTH; x++)
            known[y][x] = MAP_UNKNOWN;

    /* ★ 阶段一：清空风险地图（重新初始化后所有格子风险归零） */
    risk_map_init();

    /* ---- 摆放几堵"墙"（故意留出缺口，方便观察 BFS 绕路效果）----  */
    if (g_random_map) {
        /* ★ 随机地图模式：srand(time(NULL)) 只在本进程首次 map_init 调一次，
         * 后续 map_init（如 fsm_test 里的每个 case）复用同一随机种子，
         * 避免反复 srand(time(NULL)) 在同一秒内拿到相同种子。 */
        static int seeded = 0;
        if (!seeded) { srand((unsigned)time(NULL)); seeded = 1; }

        /* 2~5 堵墙，每堵墙一行，y ∈ [1, 18]（放宽，覆盖到起点附近）；
         * x_start ∈ [1, 15]，墙长 [3, 8]，中间留一个缺口。
         * 墙摆完后强制保护关键格子 → 不会出现机器人被完全堵死的情况。 */
        num_walls = 2 + rand() % 4;
        for (w = 0; w < num_walls; w++) {
            wy = 1 + rand() % (MAP_HEIGHT - 2);          /* y ∈ [1, 18] */
            wx_start = 1 + rand() % (MAP_WIDTH - 4);     /* x_start ∈ [1, 15] */
            wlen = 3 + rand() % 6;                         /* len ∈ [3, 8] */
            if (wx_start + wlen > MAP_WIDTH - 1)               /* 别超出右边界 */
                wlen = MAP_WIDTH - 1 - wx_start;
            if (wlen < 3) continue;                           /* 太短就跳过这堵 */
            gap = wx_start + 1 + rand() % (wlen - 2);     /* 缺口在中间，不堵两端 */
            /* C89/C90: 变量声明提前 */
            x = wx_start;
            while (x < wx_start + wlen) {
                if (x != gap) map[wy][x] = MAP_OBSTACLE;
                x++;
            }
        }
        /* ★ 安全保护：强制关键格子为空地，确保：
         *   a) 机器人起点 (0,0) 和返航目标 (0,0) 永远可通行
         *   b) 视觉探测的被困人员可能位置 (1,0) 不会被墙堵死
         *   c) 右下角 (19,19) 也留一格，防止两堵墙把地图切成左右两半 */
        map[0][0] = MAP_EMPTY;
        map[0][1] = MAP_EMPTY;
        map[MAP_HEIGHT - 1][MAP_WIDTH - 1] = MAP_EMPTY;
    } else {
        /* 默认固定两堵墙（向后兼容 selftest / 基线输出）：
         * 第一面墙 y=3，x=4~16 全堵；第二面墙 y=10，x=2~16 留 x=7 缺口 */
        for (x = 4; x <= 16; x++)
            map[3][x] = MAP_OBSTACLE;
        for (x = 2; x <= 16; x++) {
            if (x != 7)
                map[10][x] = MAP_OBSTACLE;
        }
    }

    /* ---- ★ 本次升级：不再在"真实地图"上预置被困人员 -------
     * 被困人员现在由 Darknet 视觉检测动态发现：
     * 机器人每走到一个格子，就对现场照片(data/scene_x_y.jpg)做推理，
     * 一旦从图片里识别出"person"，才把该格标记为被困人员。      */

    /* 重置电量（便于反复重新初始化） */
    g_battery = MAX_BATTERY;

    /* 重置视觉去重表（重新初始化后，所有格子都可再次视觉确认）     */
    memset(g_scene_checked, 0, sizeof(g_scene_checked));

    printf("[感知] 地图初始化完成：障碍物已摆放，被困人员由视觉检测动态发现\n");
}

/* ============================ 地图读取 ================================== */
int map_get(int x, int y)
{
    /* 越界保护：地图外的格子一律视作不可通行（返回障碍物）            */
    if (x < 0 || x >= MAP_WIDTH || y < 0 || y >= MAP_HEIGHT)
        return MAP_OBSTACLE;
    return map[y][x];        /* 注意：地图用 map[行][列] 即 map[y][x] */
}

/* 判断坐标是否在地图范围内 */
int is_valid_position(int x, int y)
{
    return (x >= 0 && x < MAP_WIDTH && y >= 0 && y < MAP_HEIGHT);
}

/* 判断是否是障碍物（不可通行） */
int is_obstacle(int x, int y)
{
    return map_get(x, y) == MAP_OBSTACLE;
}

/* ==================== ★ 辅助函数：查找 "person" 类别索引 ==================
 * 读取 coco.names，逐行比对找到 "person" 这一类别名，
 * 返回它在类别列表里的下标（YOLO 输出数组 prob[] 就按下标索引）。
 * 找不到时返回 -1（调用方会把"任何类别都不满足阈值"当作无人处理）。
 */
static int vision_find_person_class(const char *names_file)
{
    FILE *fp;
    char  line[128];
    int   idx = 0;

    fp = fopen(names_file, "r");
    if (fp == NULL) {
        printf("[视觉] 无法打开类别文件：%s\n", names_file);
        return -1;
    }

    /* 逐行读取类别名，每行就是一个类别，行号就是类别下标（从 0 开始） */
    while (fgets(line, sizeof(line), fp) != NULL) {
        /* 去掉行尾的换行符/回车符，防止 "person\n" 比不中 */
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';

        if (strcmp(line, "person") == 0) {   /* 找到了 "person" 类别 */
            fclose(fp);
            return idx;                      /* 返回它的索引 */
        }
        idx++;
    }
    fclose(fp);
    return -1;                               /* 类别文件里没有 person */
}

/* ==================== ★ Darknet 视觉探测（核心新功能） ===================
 * 用 YOLOv3-tiny 对指定图片做目标检测，判断画面里是否有 "person"。
 *
 * 完整流程（一次调用）：
 *   懒加载模型 → 读图片 → letterbox 缩放 → 网络推理 →
 *   提取候选检测框 → 非极大值抑制(NMS) 去重 → 统计 person 置信度 → 释放资源
 *
 * 设计要点：
 *   1) 模型只加载一次（static 变量缓存），主循环反复调用零额外 IO；
 *   2) 全程只用 pjreddie 原版 Darknet 的公开 API，不改 Darknet 源码；
 *   3) 无论推理成功与否，所有申请的内存都会释放，绝不泄漏。
 */
int vision_detect_survivor(const char *image_path, float *out_confidence)
{
    int        i;               /* 循环变量 */
    int        numboxes = 0;    /* Darknet 返回的候选检测框数量 */
    float      person_conf = 0.0f;  /* "person"类别的最高置信度 */
    image      original;        /* 原始图片（保持原尺寸） */
    image      resized;         /* 缩放后的网络输入图 */
    detection *dets = NULL;     /* 检测框数组 */
    int        net_w, net_h;    /* 网络输入尺寸 */
    int        classes;         /* 检测层输出的类别数 */

    /* 输出参数先归零，防止调用方读到未初始化的垃圾值 */
    if (out_confidence != NULL)
        *out_confidence = 0.0f;

    /* ---- 第 1 步：懒加载模型（只在第一次调用时执行） ---- */
    if (!g_vision_ready) {
        char *cfg_file  = "darknet/yolov3-tiny.cfg";
        char *wgt_file  = "darknet/yolov3-tiny.weights";

        g_vision_net = load_network(cfg_file, wgt_file, 0);
        if (g_vision_net == NULL) {
            printf("[视觉] 加载 YOLOv3-tiny 失败！请确认 darknet/%s 与 darknet/%s 存在\n",
                   cfg_file, wgt_file);
            return 0;          /* 加载失败：本次探测按"无人"处理 */
        }
        /* 从 coco.names 里找到 "person" 的类别索引（用于取置信度） */
        g_person_class_id = vision_find_person_class("darknet/coco.names");
        g_vision_ready = 1;    /* 标记已加载，之后所有回合不再重复读模型 */
        printf("[视觉] YOLOv3-tiny 模型已加载：输入 %dx%d，person 类别索引 %d\n",
               g_vision_net->w, g_vision_net->h, g_person_class_id);
    }

    /* ---- 第 2 步：读取图片（w=0,h=0 表示保持原始尺寸） ---- */
    original = load_image_color((char *)image_path, 0, 0);
    if (original.data == NULL || original.w <= 0 || original.h <= 0) {
        printf("[视觉] 打开图片失败：%s\n", image_path);
        return 0;              /* 图片不存在/损坏：按"无人"处理 */
    }

    /* ---- 第 3 步：缩放到网络输入尺寸 ----
     * letterbox_image 会在不破坏宽高比的前提下四周补灰边，
     * 保证画面不变形、检测精度不受影响。 */
    net_w = g_vision_net->w;
    net_h = g_vision_net->h;
    resized = letterbox_image(original, net_w, net_h);

    /* ---- 第 4 步：前向推理，得到网络的原始输出 ---- */
    network_predict(g_vision_net, resized.data);

    /* ---- 第 5 步：筛选出置信度高于阈值的候选检测框 ----
     * get_network_boxes(net, 原图宽, 原图高, 阈值, 层级阈值,
     *                   map=NULL, relative=1 返回相对坐标, 框数)  */
    classes = g_vision_net->layers[g_vision_net->n - 1].classes;
    dets = get_network_boxes(g_vision_net, original.w, original.h,
                             VISION_CONF_THRESHOLD, 0.5f, NULL, 1, &numboxes);

    /* ---- 第 6 步：非极大值抑制（NMS） ----
     * 同一目标会输出好几个重叠框，NMS 按 IoU 阈值(0.45)合并去重。 */
    if (dets != NULL && numboxes > 0)
        do_nms_sort(dets, numboxes, classes, 0.45f);

    /* ---- 第 7 步：遍历去重后的框，统计 person 最高置信度 ----
     * ★ P0-a 修复：g_person_class_id 是 coco.names 中 person 的索引，
     * 正常情况下为 0（非负）。但若类别文件缺失/损坏导致索引未找到
     * （-1），dets[i].prob[负数] 是越界访问（未定义行为），
     * 必须禁止；此时按"未检出"处理，且只打印一次警告避免刷屏。 */
    if (g_person_class_id < 0) {
        static int warned = 0;         /* 只警告一次 */
        if (!warned) {
            warned = 1;
            printf("[视觉] 警告：coco.names 中未找到 person 类别，"
                   "后续检测将一律按未检出处理\n");
        }
    } else {
        for (i = 0; i < numboxes; i++) {
            if (dets[i].prob != NULL &&
                dets[i].prob[g_person_class_id] > person_conf) {
                person_conf = dets[i].prob[g_person_class_id];
            }
        }
    }

    /* ---- 第 8 步：释放所有动态分配的资源 ---- */
    if (dets != NULL)
        free_detections(dets, numboxes);
    free_image(original);
    free_image(resized);

    /* ---- 第 9 步：返回结果 ---- */
    if (out_confidence != NULL)
        *out_confidence = person_conf;      /* 把最高置信度带回给调用方 */

    if (person_conf >= VISION_CONF_THRESHOLD) {
        printf("[视觉] %s：检测到 person，最高置信度 %.1f%%\n",
               image_path, person_conf * 100.0f);
        return 1;                           /* 检测到符合阈值的人 */
    }
    /* ★ 未检测到不打印：selftest 100+ 回合每次都有"未检测"，
     * 全部打印会淹没真正有意义的日志。只在检测到时输出。 */
    return 0;                               /* 无人 / 阈值不达标 */
}

/* ===================== 感知：搜索周围被困人员 ============================
 * "周围 3 格范围"定义：以机器人为中心，4 个方向的曼哈顿距离 <= 3。
 * 即横着最多差 3 格、竖着最多差 3 格，十字形范围（不含障碍墙内的人）。
 * 返回 1 表示找到了，并把坐标写到 victim 中。
 *
 * ★ 未知环境探索版：本函数在扫描被困人员之前，
 *   会先把周围 3 格探测到的"真实地图"内容刷新进"已探索地图"。
 */
int detect_victim(const RescueAgent *agent, Point *victim)
{
    int dx, dy;              /* 相对机器人的偏移量 */

    /* ---- ★ 第 1 步：更新已探索地图 -------------------------------
     * 相当于真实机器人的环境感知：每到一个新位置，传感器扫描周围 3 格，
     * 把真实环境（空地/障碍/被困人员）"抄写"到自己的内存地图 known[][]。
     */
    for (dy = -3; dy <= 3; dy++) {
        for (dx = -3; dx <= 3; dx++) {
            /* 仍是曼哈顿距离 <= 3 的菱形范围（与下面扫描一致） */
            if (dx + dy > 3 || dx - dy > 3 || -dx + dy > 3 || -dx - dy > 3)
                continue;

            int nx = agent->pos.x + dx;      /* 探测格子的绝对坐标 */
            int ny = agent->pos.y + dy;

            /* 关键：把真实地图的值写入已探索地图（越界格忽略） */
            if (nx >= 0 && nx < MAP_WIDTH && ny >= 0 && ny < MAP_HEIGHT)
                known[ny][nx] = map[ny][nx];
        }
    }

    /* ---- ★ 第 2 步：视觉动态探测被困人员（本版本的核心替换）----
     * 以前这里是在"模拟地图"上直接查预置的数据（假探测），
     * 现在改成：对机器人当前格子对应的"现场照片"做 Darknet 推理，
     * 照片命名约定为 data/scene_<x>_<y>.jpg（例如 data/scene_5_3.jpg）。
     *
     * 逻辑说明：
     *   a) 如果该位置没有对应的照片文件，则跳过视觉探测；
     *   b) 已经检测过的位置写入去重表 g_scene_checked，不再重复推理；
     *   c) 检测到 person 且该格还不是被困人员 → 标记为被困人员并上报。
     */
    {
        char img_path[128];
        FILE *fp;

        /* 组装该位置的现场照片文件名：data/scene_<x>_<y>.jpg */
        snprintf(img_path, sizeof(img_path),
                 "data/scene_%d_%d.jpg", agent->pos.x, agent->pos.y);

        /* 去重表为 0（还没检测过）才做视觉推理 */
        if (!g_scene_checked[agent->pos.y][agent->pos.x]) {

            /* 先确认照片文件真的存在（不存在就跳过，不浪费推理） */
            fp = fopen(img_path, "rb");
            if (fp != NULL) {
                fclose(fp);

                /* 执行 Darknet 视觉检测（模型懒加载 + 单张推理） */
                float conf = 0.0f;
                int hit = vision_detect_survivor(img_path, &conf);

                /* 该位置无论如何都算"已检测过"，避免反复推理 */
                g_scene_checked[agent->pos.y][agent->pos.x] = 1;

                if (hit) {
                    /* 检测到人：把该格标记为被困人员（真实地图+已探索地图）*/
                    printf("[感知] ★ 视觉确认！(%d,%d) 处有被困人员，"
                           "置信度 %.1f%%\n",
                           agent->pos.x, agent->pos.y, conf * 100.0f);

                    if (map[agent->pos.y][agent->pos.x] != MAP_VICTIM)
                        map[agent->pos.y][agent->pos.x] = MAP_VICTIM;
                    if (known[agent->pos.y][agent->pos.x] != MAP_VICTIM)
                        known[agent->pos.y][agent->pos.x] = MAP_VICTIM;

                    /* ★ 关键架构适配（decision/execution 零改动）：
                     * 被困人员就在机器人**当前格**，本回合**不上报**
                     * 这个坐标。原因：
                     *   决策模块进入"前往救援"后会立刻调 BFS 寻路，
                     *   若目标==机器人当前位置，BFS(起点==终点) 返回 0，
                     *   会被误判为"无路可走"而强制返航。
                     * 正确做法：先把该格记忆进地图（上面已标记），
                     * 等机器人自然走过去之后，下一步"周围格扫描"会
                     * 再次发现它（距离 1 格必在 3 格感知范围内），再走
                     * 标准的"发现→前往→救援"流程，干净且不重复。  */
                }
            }
        }
    }

    /* ---- 第 3 步：在真实地图中搜索被困人员 ---- */
    for (dy = -3; dy <= 3; dy++) {
        for (dx = -3; dx <= 3; dx++) {
            /* 只考虑曼哈顿距离 <= 3 的格子，过滤掉对角线远处的大方块角 */
            if (dx + dy > 3 || dx - dy > 3 || -dx + dy > 3 || -dx - dy > 3)
                continue;              /* 曼哈顿距离超过 3 的跳过 */

            int nx = agent->pos.x + dx;  /* 目标格子的绝对坐标 */
            int ny = agent->pos.y + dy;

            /* ★ 关键架构适配：跳过机器人"脚下"的格子。
             * 若脚下是被视觉刚标记的被困人员格，这里上报同样会
             * 造成"目标==当前格 → BFS 返回 0 → 误判无路可走"的问题；
             * 跳过之后，机器人一旦挪开一格，下一回合就能重新发现它。 */
            if (nx == agent->pos.x && ny == agent->pos.y)
                continue;

            if (map_get(nx, ny) == MAP_VICTIM) {   /* 这格有人！ */
                victim->x = nx;                    /* 把坐标带出去 */
                victim->y = ny;
                return 1;                          /* 发现目标 */
            }
        }
    }
    return 0;                /* 周围没发现被困人员 */
}

/* ============================ 电量模拟 ================================== */
int get_battery_remaining(void)
{
    return g_battery;        /* 当前电量直接读全局变量 */
}

/* 每移动一格耗电：电量 -1，但不允许减成负数 */
void consume_battery(void)
{
    if (g_battery > 0)
        g_battery--;        /* 模拟电机转动一格消耗 1 单位电能 */
}

/* 标记被困人员已被救援：把该格从 MAP_VICTIM 恢复成空地             */
void victim_rescued(Point p)
{
    if (map_get(p.x, p.y) == MAP_VICTIM) {
        map[p.y][p.x] = MAP_EMPTY;
        /* ★ 未知环境探索版：已探索地图也要同步把这个格子改成空地 */
        if (p.x >= 0 && p.x < MAP_WIDTH && p.y >= 0 && p.y < MAP_HEIGHT)
            known[p.y][p.x] = MAP_EMPTY;
        /* ★ Darknet 视觉版：同步把该位置的"视觉去重表"标记为已检测。
         * 这样被救走之后，即使现场照片里仍然有人，
         * 也不会再次触发"发现→救援→又发现"的死循环。        */
        g_scene_checked[p.y][p.x] = 1;
        printf("[感知] 被困人员 (%d,%d) 救援完成，标记该位置为空地\n",
               p.x, p.y);
    }
}

/* 统计真实地图上还有多少名被困人员还没被救走                     */
int remaining_victims(void)
{
    int x, y;
    int count = 0;

    for (y = 0; y < MAP_HEIGHT; y++)
        for (x = 0; x < MAP_WIDTH; x++)
            if (map[y][x] == MAP_VICTIM)
                count++;

    return count;
}

/* ============================ ★ 已探索地图接口 ==========================
 * 以下是本次"未知环境自主探索版"新增的感知接口，
 * 全部围绕"已探索地图 known[][]"工作，供决策模块调用。
 */

/* 读取已探索地图中 (x, y) 的内容；
 * 越界按障碍物处理（边界外不可通行）。                              */
int get_known(int x, int y)
{
    if (x < 0 || x >= MAP_WIDTH || y < 0 || y >= MAP_HEIGHT)
        return MAP_OBSTACLE;          /* 地图外一律视作障碍 */
    return known[y][x];
}

/* 统计"已探索地图"中已明确的格子数量，返回占全图比例的百分数    */
int get_explored_percent(void)
{
    int x, y;
    int known_count = 0;
    int total = MAP_WIDTH * MAP_HEIGHT;

    for (y = 0; y < MAP_HEIGHT; y++)
        for (x = 0; x < MAP_WIDTH; x++)
            if (known[y][x] != MAP_UNKNOWN)
                known_count++;        /* 只要不是"未知"，就算已探索 */

    return known_count * 100 / total;   /* 整数除法得到百分数 */
}

/* 检查全图是否还存在"前沿"格子。
 * 前沿的定义：已知是空地，且 4 邻域中还有 (至少) 一个未知格子。
 * 只要还有前沿，说明还有区域可以继续探索。                        */
int have_unexplored_frontier(void)
{
    /* 四邻域偏移：右、下、左、上 */
    static const int fdx[4] = { 1, 0, -1, 0 };
    static const int fdy[4] = { 0, 1, 0, -1 };
    int x, y, i;

    for (y = 0; y < MAP_HEIGHT; y++) {
        for (x = 0; x < MAP_WIDTH; x++) {

            /* 只有"已知为空地"的格子才可能是前沿 */
            if (known[y][x] != MAP_EMPTY)
                continue;

            /* 依次看它的上下左右四个邻居 */
            for (i = 0; i < 4; i++) {
                int nx = x + fdx[i];
                int ny = y + fdy[i];

                /* 邻居若是未知格子，说明这里就是探索的边界"前沿" */
                if (get_known(nx, ny) == MAP_UNKNOWN)
                    return 1;          /* 只要发现一个就够 */
            }
        }
    }
    return 0;                          /* 全部探索完毕 */
}

/* ============================ ★ 阶段一：风险地图 ==========================
 * 风险地图是一张与地图同尺寸的整数表，值域 0~100：
 *   0 = 安全；数值越大越危险。
 * 三个来源：
 *   1) 灾情注入（hazard_inject_*）把灾害影响半径内的格子风险抬高；
 *   2) 风险衰减（risk_decay）每回合让非零风险格缓慢回落；
 *   3) map_init() 时统一清零。
 * 决策层据此在"级别 1"下做风险规避：绕开高风险格、必要时避险撤离。
 */

void risk_map_init(void)
{
    int x, y;
    for (y = 0; y < MAP_HEIGHT; y++)
        for (x = 0; x < MAP_WIDTH; x++)
            risk[y][x] = 0;
}

int cell_risk(int x, int y)
{
    if (x < 0 || x >= MAP_WIDTH || y < 0 || y >= MAP_HEIGHT)
        return 0;                     /* 越界视作安全（0 风险） */
    return risk[y][x];
}

/* 以 center 为中心、radius 为影响半径、intensity 为中心强度，
 * 把周边格子风险按曼哈顿距离线性衰减地抬升（封顶 100）。 */
static void hazard_apply(Point center, int radius, int intensity)
{
    int dx, dy;
    for (dy = -radius; dy <= radius; dy++) {
        for (dx = -radius; dx <= radius; dx++) {
            int adx, ady, d, nx, ny, add, nv;

            adx = dx < 0 ? -dx : dx;
            ady = dy < 0 ? -dy : dy;
            d = adx + ady;                    /* 曼哈顿距离 */
            if (d > radius)
                continue;

            nx = center.x + dx;
            ny = center.y + dy;
            if (nx < 0 || nx >= MAP_WIDTH || ny < 0 || ny >= MAP_HEIGHT)
                continue;

            add = intensity - (intensity * d) / (radius + 1);   /* 距离越远越弱 */
            nv  = risk[ny][nx] + add;
            if (nv > 100) nv = 100;          /* 封顶 100 */
            if (nv < 0)    nv = 0;
            risk[ny][nx] = nv;
        }
    }
}

void hazard_inject_fire(Point center)
{
    hazard_apply(center, HAZARD_RADIUS_FIRE, HAZARD_INTENSITY_FIRE);
}

void hazard_inject_collapse(Point center)
{
    hazard_apply(center, HAZARD_RADIUS_COLLAPSE, HAZARD_INTENSITY_COLLAPSE);
}

void hazard_inject_aftershock(Point center)
{
    hazard_apply(center, HAZARD_RADIUS_AFTERSHOCK, HAZARD_INTENSITY_AFTERSHOCK);
}

void risk_decay(void)
{
    int x, y;
    for (y = 0; y < MAP_HEIGHT; y++)
        for (x = 0; x < MAP_WIDTH; x++) {
            if (risk[y][x] > 0) {
                risk[y][x] -= RISK_DECAY_STEP;
                if (risk[y][x] < 0)
                    risk[y][x] = 0;
            }
        }
}