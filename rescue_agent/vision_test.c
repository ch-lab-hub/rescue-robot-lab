/*
 * ============================================================================
 * vision_test.c —— 单独验证 Darknet 视觉探测接口的独立测试程序
 * ----------------------------------------------------------------------------
 * 作用：不启动整个救援机器人主循环，只单独验证感知模块里新加的
 *       vision_detect_survivor() 这一条接口：
 *         对一张图片做 Darknet(YOLOv3-tiny) 推理，
 *         能识别出画面里有没有 "person" 并给出置信度。
 *
 * 测试用例（图片已放在 data/ 目录下）：
 *   data/person.jpg    —— 真实照片，画面里有人      → 期望返回 1（有人）
 *   data/noperson.jpg  —— 真实照片，画面里没人      → 期望返回 0（无人）
 *   data/obstacle.jpg  —— 真实照片，画面里只有障碍物 → 期望返回 0（无人）
 *
 * 编译并运行（详见 README/交付说明里的编译命令）：
 *   - 在项目根目录执行 vision_test.exe 即可
 * ============================================================================
 */

#include <stdio.h>

#include "perception.h"          /* 包含 vision_detect_survivor 的声明 */

/* 每张测试图片的"预期结果"，用来做自动比对（0=无人，1=有人） */
typedef struct {
    const char *name;            /* 图片路径 */
    int   expect;                /* 期望返回值：1 有人 / 0 无人 */
} TestCase;

int main(void)
{
    /* 三个测试用例：有人 / 无人 / 只有障碍物 */
    TestCase cases[] = {
        { "data/person.jpg",    1 },   /* 应检出 person */
        { "data/noperson.jpg",  0 },   /* 不应检出      */
        { "data/obstacle.jpg",  0 }    /* 不应检出      */
    };
    int n = (int)(sizeof(cases) / sizeof(cases[0]));
    int i;
    int pass_count = 0;          /* 通过的用例数 */
    int fail_count = 0;          /* 失败的用例数 */

    printf("============================================================\n");
    printf("  Darknet 视觉探测接口单独测试（vision_detect_survivor）\n");
    printf("============================================================\n");

    /* 逐个用例做视觉检测 */
    for (i = 0; i < n; i++) {
        float confidence = 0.0f;              /* 接收最高置信度 */
        int   result     = vision_detect_survivor(cases[i].name, &confidence);

        int ok = (result == cases[i].expect); /* 与预期比对 */

        printf("------------------------------------------------------------\n");
        printf("[用例 %d] 图片：%s\n", i + 1, cases[i].name);
        printf("  实际返回：%d（1=检测到人，0=无人）  最高置信度：%.1f%%\n",
               result, confidence * 100.0f);
        printf("  预期结果：%s  -->  %s\n",
               cases[i].expect ? "有人" : "无人",
               ok ? "✓ PASS" : "✗ FAIL");

        if (ok) pass_count++;
        else    fail_count++;
    }

    /* 汇总 */
    printf("============================================================\n");
    printf("  测试结束：共 %d 个用例，通过 %d 个，失败 %d 个\n",
           n, pass_count, fail_count);
    if (fail_count == 0)
        printf("  结论：vision_detect_survivor 全部用例通过！\n");
    else
        printf("  提示：有 %d 个用例未通过，请检查图片内容与模型/阈值。\n",
               fail_count);
    printf("============================================================\n");

    return (fail_count == 0) ? 0 : 1;         /* 返回码供脚本判断 */
}