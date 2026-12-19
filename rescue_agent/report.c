/*
 * ============================================================================
 * report.c —— 任务日志（JSON Lines）模块（实现）
 * ----------------------------------------------------------------------------
 * 依赖：纯 C 标准库（stdio.h / string.h）+ platform.h（时间戳）+ mission.h
 *       （任务 id）。不引入任何第三方 json/regex 库。
 *
 * 行格式（字段顺序固定，不许调换，不许加字段）：
 *   {"seq":1,"t_ms":1234,"round":0,"type":"mission_start","mission":"M1A2B3C4D","payload":{}}
 *
 * ★ payload 字符白名单的设计原因（必须在代码里写清楚）：
 *   本文只允许 payload 的每个字节落在
 *     a-zA-Z / 0-9 / { } [ ] " : , _ - . / 空格
 *   这组 ASCII 集合里。拒绝一切 >0x7F 的中文字节、反斜杠 \、单引号 '、
 *   制表符、换行。
 *   好处：完全不需要写 JSON 转义器——没有反斜杠、没有中文、没有需要
 *   转义的引号嵌套，一个 for 循环就能保证输出永远是合法单行 JSON。
 *   代价："原因"这类文字内容只能用英文枚举（battery_empty /
 *   low_battery / completed / operator_quit / loop_end）。这是刻意取舍。
 * ============================================================================
 */

/* ★ 老版本 MinGW（tdm64-gcc 4.9.2）的 -Wformat 默认按 MSVCRT 的格式表
 * 检查，不认识 C99 的 %llu（只认 %I64u），会误报 warning；而运行时
 * TDM 的 stdio 实际支持 %llu。这里在 include 头文件之前定义
 * __USE_MINGW_ANSI_STDIO，让 gcc 改用 C99 格式表检查，%llu 合法，
 * 消除误报。这是纯编译期开关，不改任何运行行为。 */
#if defined(__MINGW32__) || defined(__MINGW64__)
#define __USE_MINGW_ANSI_STDIO 1
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "report.h"
#include "mission.h"
#include "platform.h"       /* platform_now_ms() */

/* ============================ 静态状态 ============================ */
static FILE *g_fp = NULL;           /* NULL = 不落盘，只计数 */
static int  g_seq = 0;              /* 写入序号，从 1 开始 */
static int  g_count = 0;            /* 成功 emit 条数 */

/* 事件类型白名单：★ 阶段一由 9 类扩为 11 类（新增灾情注入/风险告警）。
 * 原有 9 类顺序与内容保持不变，仅追加两项。 */
#define REPORT_TYPE_COUNT 11

static const char *k_types[REPORT_TYPE_COUNT] = {
    "mission_start",
    "state_change",
    "victim_found",
    "victim_rescued",
    "estop",
    "manual_enter",
    "manual_exit",
    "mission_end",
    "telemetry",
    "hazard_inject",
    "risk_alert"
};

/* ============================ 内部小工具 ============================ */

/* payload 单字节是否落在白名单 ASCII 集合内 */
static int payload_char_ok(char c)
{
    unsigned char u = (unsigned char)c;
    if ((u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') ||
        (u >= '0' && u <= '9'))
        return 1;
    switch (c) {
    case '{': case '}': case '[': case ']': case '"':
    case ':': case ',': case '_': case '-': case '.': case ' ':
        return 1;
    default:
        return 0;
    }
}

/* type 是否命中 9 个白名单之一 */
static int type_in_whitelist(const char *type)
{
    int i;
    for (i = 0; i < REPORT_TYPE_COUNT; i++)
        if (strcmp(type, k_types[i]) == 0)
            return 1;
    return 0;
}

/* 从一行 JSON 中取某个字段的整数值：
 *   "xxx":123 → 返回 123；找不到返回 -1。
 * needle 需带前导引号与冒号，如 "\"seq\":"。
 * 用 strtoll：t_ms 是 64 位毫秒值，Windows 上 long 只有 32 位会溢出。 */
static long long field_get_int(const char *line, const char *needle)
{
    const char *p = strstr(line, needle);
    if (p == NULL)
        return -1;
    p += strlen(needle);             /* 跳过 "xxx": */
    while (*p == ' ')                /* 容忍空格 */
        p++;
    return strtoll(p, NULL, 10);
}

/* 从一行 JSON 中取 type 字段的字符串值（不含引号）。
 * 找不到或值超过 buf 长度返回 -1。 */
static int field_get_type(const char *line, char *buf, int bufsz)
{
    const char need[] = "\"type\":\"";
    const char *p = strstr(line, need);
    int n = 0;
    if (p == NULL)
        return -1;
    p += sizeof(need) - 1;
    while (n < bufsz - 1 && *p != '\0' && *p != '"') {
        buf[n++] = *p++;
    }
    if (*p != '"')                   /* 没遇到收尾引号 → 异常 */
        return -1;
    buf[n] = '\0';
    return 0;
}

/* ============================ 初始化 / 关闭 ============================ */

int report_init(const char *path_or_null)
{
    g_fp = NULL;
    g_seq = 0;
    g_count = 0;

    if (path_or_null == NULL)
        return 0;                     /* NULL：不落盘，只计数 */

    /* ★ 必须是 "w" 不是 "a"：
     * 重跑会覆盖旧文件，否则追加出重复 seq=1，校验必挂。 */
    g_fp = fopen(path_or_null, "w");
    if (g_fp == NULL) {
        fprintf(stderr, "[上报] 无法打开报告文件，任务日志将不落盘\n");
        return -1;
    }
    fprintf(stderr, "[上报] 任务日志已开启：%s\n", path_or_null);
    return 0;
}

void report_shutdown(void)
{
    if (g_fp != NULL) {
        fflush(g_fp);
        fclose(g_fp);
        g_fp = NULL;
    }
}

/* ============================ 写入（emit） ============================ */

int report_emit(const char *type, int round, const char *payload_json)
{
    int i;

    /* a) type 必须在 9 个白名单里 */
    if (type == NULL || !type_in_whitelist(type))
        return -1;

    /* b) payload 非 NULL、非空、'{' 开头 '}' 结尾 */
    if (payload_json == NULL || payload_json[0] == '\0' ||
        payload_json[0] != '{' ||
        payload_json[strlen(payload_json) - 1] != '}')
        return -1;

    /* c) payload 每个字节必须在白名单 ASCII 集合内 */
    for (i = 0; payload_json[i] != '\0'; i++)
        if (!payload_char_ok(payload_json[i]))
            return -1;

    /* d) g_fp 为 NULL：只计数不写文件（默认模式零副作用） */
    if (g_fp == NULL) {
        g_seq++;
        g_count++;
        return 0;
    }

    /* e) 写一行，行尾只一个 '\n'（不要 '\r\n'） */
    g_seq++;
    if (fprintf(g_fp,
                "{\"seq\":%d,\"t_ms\":%llu,\"round\":%d,"
                "\"type\":\"%s\",\"mission\":\"%s\",\"payload\":%s}\n",
                g_seq,
                (unsigned long long)platform_now_ms(),
                round,
                type,
                mission_id(),
                payload_json) < 0) {
        return -1;
    }
    if (fflush(g_fp) != 0) {
        return -1;
    }
    g_count++;
    return 0;
}

/* ============================ 结构校验（--report-check） ============================ */

/* ★ 这是"结构校验"，不是完整 JSON 解析器。
 * 它保证的是一行一条、字段齐、seq 连续、t_ms 单调、首尾事件正确，
 * 不做嵌套对象/数组的深度解析。对项目够用，不追求完备——
 * 换成第三方库反而违反"纯 C 无依赖"的约束。 */
#define LINE_BUF 512

int report_verify(const char *path)
{
    FILE *fp;
    char line[LINE_BUF];
    int  lineno = 0;               /* 当前行号（1 起） */
    int  records = 0;              /* 有效记录数 */
    long long prev_t_ms = -1;      /* 上一行 t_ms（第一行前为 -1） */
    long long expect_seq = 1;      /* seq 应为值（连续递增） */
    int  n_start = 0;              /* mission_start 出现次数 */
    long long start_seq = -1;      /* 那条 mission_start 的 seq（首条算数） */
    long start_lineno = -1;
    int  n_end = 0;                /* mission_end 出现次数 */
    long end_lineno = -1;
    int  last_is_end = 0;          /* 最后一行是否是 mission_end */

    fp = fopen(path, "r");
    if (fp == NULL) {
        printf("REPORTCHECK FAIL line=0 reason=cannot_open\n");
        return 1;
    }

    while (fgets(line, sizeof(line), fp) != NULL) {
        int len;
        char type[16];
        long long seq, t_ms;
        int is_end;

        lineno++;
        len = (int)strlen(line);
        /* 去行尾 \n 与 \r（Windows 文本可能是 \r\n） */
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';

        /* ★ 空行跳过：空行不是记录，不该误报 bad_braces。
         * lineno 已 ++，后续报错行号仍然准确；
         * 若跳过后一条记录都没有（records==0），
         * 仍会走到函数末尾的 empty_file 分支。 */
        if (len == 0)
            continue;

        /* ★ a) 括号数量必须相等（先数后判）：只查首字符 '{'/末字符 '}'
         * 会被"截断外层 }"骗过——比如一行里多一个 '{' 少一个 '}'，
         * 首尾看着对也没用。这里逐字节数 { 与 }，数量不等即 bad_braces。 */
        {
            int nb = 0, ne = 0, k;
            for (k = 0; k < len; k++) {
                if (line[k] == '{') nb++;
                else if (line[k] == '}') ne++;
            }
            if (line[0] != '{' || line[len - 1] != '}' || nb != ne) {
                printf("REPORTCHECK FAIL line=%d reason=bad_braces\n", lineno);
                fclose(fp);
                return 1;
            }
        }

        /* b) 4 个关键字段必须都在 */
        if (strstr(line, "\"seq\":") == NULL ||
            strstr(line, "\"t_ms\":") == NULL ||
            strstr(line, "\"round\":") == NULL ||
            strstr(line, "\"type\":") == NULL) {
            printf("REPORTCHECK FAIL line=%d reason=missing_field\n", lineno);
            fclose(fp);
            return 1;
        }

        /* c) seq 连续递增 */
        seq = field_get_int(line, "\"seq\":");
        if (seq != expect_seq) {
            printf("REPORTCHECK FAIL line=%d reason=seq_not_increasing\n",
                   lineno);
            fclose(fp);
            return 1;
        }
        expect_seq++;

        /* d) t_ms 单调不减 */
        t_ms = field_get_int(line, "\"t_ms\":");
        if (t_ms < prev_t_ms) {
            printf("REPORTCHECK FAIL line=%d reason=t_ms_decreasing\n",
                   lineno);
            fclose(fp);
            return 1;
        }
        prev_t_ms = t_ms;

        /* e) type 必须在白名单 */
        if (field_get_type(line, type, sizeof(type)) != 0 ||
            !type_in_whitelist(type)) {
            printf("REPORTCHECK FAIL line=%d reason=bad_type\n", lineno);
            fclose(fp);
            return 1;
        }

        /* f/g 的状态跟踪 */
        is_end = (strcmp(type, "mission_end") == 0);
        if (strcmp(type, "mission_start") == 0) {
            n_start++;
            if (n_start == 1) {
                start_seq = seq;
                start_lineno = lineno;
            }
        }
        if (is_end) {
            n_end++;
            end_lineno = lineno;
        }
        last_is_end = is_end;      /* 最后一行是否 end，随循环更新 */

        records++;
    }
    fclose(fp);

    /* 空文件 */
    if (records == 0) {
        printf("REPORTCHECK FAIL line=0 reason=empty_file\n");
        return 1;
    }

    /* f) 恰 1 条 mission_start，且其 seq 必须是 1（首条） */
    if (n_start == 0) {
        printf("REPORTCHECK FAIL line=%d reason=start_not_first\n",
               lineno);
        return 1;
    }
    if (n_start > 1) {
        printf("REPORTCHECK FAIL line=0 reason=too_many_start\n");
        return 1;
    }
    if (start_seq != 1) {
        printf("REPORTCHECK FAIL line=%ld reason=start_not_first\n",
               start_lineno);
        return 1;
    }

    /* g) 恰 1 条 mission_end，且必须是最后一行 */
    if (n_end == 0) {
        printf("REPORTCHECK FAIL line=%d reason=end_not_last\n", lineno);
        return 1;
    }
    if (n_end > 1) {
        printf("REPORTCHECK FAIL line=0 reason=too_many_end\n");
        return 1;
    }
    if (!last_is_end) {
        printf("REPORTCHECK FAIL line=%ld reason=end_not_last\n",
               end_lineno);
        return 1;
    }

    printf("REPORTCHECK PASS records=%d\n", records);
    return 0;
}

/* ============================ 计数 ============================ */
int report_count(void)
{
    return g_count;
}