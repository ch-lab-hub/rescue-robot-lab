/*
 * ============================================================================
 * report.h —— 任务日志（JSON Lines）模块（头文件）
 * ----------------------------------------------------------------------------
 * 作用：把主循环里的重要事件以"一行一条 JSON"的形式落盘（或只计数），
 * 并提供 --report-check 自校验用的结构校验入口。
 *
 * 行格式（字段顺序固定，不许调换，不许加字段）：
 *   {"seq":1,"t_ms":1234,"round":0,"type":"mission_start","mission":"M1A2B3C4D","payload":{}}
 *
 * 默认（report_init(NULL)）零副作用：不落盘、只计数，
 * 保证不带 --report 运行时程序行为与基线 100% 一致。
 * ============================================================================
 */

#ifndef REPORT_H
#define REPORT_H

/* 初始化报告模块。
 * path_or_null 为 NULL → 不落盘，只计数（默认模式零副作用），返回 0；
 * 否则以写模式（"w"，不是 "a"）打开 path —— 重跑会覆盖，不会追加
 * 出重复 seq。打开失败 → 返回 -1，并在 stderr 提示；成功 → stderr
 * 提示"任务日志已开启"。全程不碰 stdout。 */
int  report_init(const char *path_or_null);

/* 关闭报告模块：若已打开文件则 fflush + fclose，并置内部指针 NULL。
 * 不打印任何内容。 */
void report_shutdown(void);

/* 写入（或计数）一条事件记录。
 * type        事件类型，必须命中 11 个白名单：mission_start /
 *             state_change / victim_found / victim_rescued / estop /
 *             manual_enter / manual_exit / mission_end / telemetry /
 *             hazard_inject / risk_alert；
 * round       当前回合号（mission_start 用 0）；
 * payload_json 负载 JSON 原文，必须为 '{' 开头 '}' 结尾、且每个字节
 *             落在白名单 ASCII 集合内（见 report.c 注释）。
 * 返回：0 = 成功（g_fp 为 NULL 时只计数不落盘也算 0）；-1 = 校验不过
 *      或写入失败（不写文件）。 */
int  report_emit(const char *type, int round, const char *payload_json);

/* 结构校验：逐行扫描 path 指向的 .jsonl 文件，验证：
 *   行首 '{' 行尾 '}'；4 个关键字段齐全；seq 从 1 连续递增；
 *   t_ms 单调不减；type 在白名单；恰 1 条 mission_start 且 seq=1 居首；
 *   恰 1 条 mission_end 且为最后一行。
 * 全部通过 → printf("REPORTCHECK PASS records=%d\n", n) 返回 0；
 * 任一不过 → printf("REPORTCHECK FAIL line=%d reason=%s\n", ...) 返回 1。
 * （只有这两行进 stdout，其它一切提示进 stderr。） */
int  report_verify(const char *path);

/* 已记录（成功 emit）的条数；g_fp 为 NULL 时同样成立。 */
int  report_count(void);

#endif /* REPORT_H */