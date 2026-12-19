/*
 * ============================================================================
 * control.c —— 人工干预控制模块（实现）
 * ----------------------------------------------------------------------------
 * 把"操作员按键/脚本"翻译成结构化命令（Command）：
 *   s → 急停 ESTOP / r → 恢复自动 RESUME / m → 手动 MANUAL
 *   a → 自动 AUTO / q → 退出 QUIT / 其它或无键 → CMD_NONE
 *
 * 底层按键读取一律走 platform_poll_key()（非阻塞），本模块不接触
 * 任何平台 API；--keys 脚本解析仅使用标准库（C99），不加第三方依赖。
 * ============================================================================
 */

#include <stdio.h>        /* sscanf() / snprintf() */
#include <string.h>       /* strtok()              */

#include "common.h"       /* AgentState            */
#include "control.h"
#include "platform.h"     /* platform_poll_key()   */

/* ---- --keys 脚本条目缓冲 ---- */
#define SCRIPT_MAX_ENTRIES 32          /* 脚本最多 32 条 */
#define SCRIPT_NAME_LEN    16          /* %15s + 结尾 '\0' */

typedef struct {
    int  round;                        /* 注入回合号（>=1） */
    char key;                          /* 命令按键 s/r/m/a/q */
    char expected[SCRIPT_NAME_LEN];    /* 期望英文状态名 */
} ScriptEntry;

static ScriptEntry g_entries[SCRIPT_MAX_ENTRIES];
static int g_count = 0;                /* 已加载的有效条目数 */
static int g_cursor = 0;               /* 下一个待命中的游标 */
static char g_last_expected[SCRIPT_NAME_LEN] = "";  /* 最近命中条目的期望名 */

/* ---- 按键字符 → Command（内部辅助） ---- */
static Command key_to_command(char c)
{
    switch (c) {
    case 's': return CMD_ESTOP;
    case 'r': return CMD_RESUME;
    case 'm': return CMD_MANUAL;
    case 'a': return CMD_AUTO;
    case 'q': return CMD_QUIT;
    default:  return CMD_NONE;
    }
}

/* ---- 非阻塞轮询一个操作员命令 ---- */
Command control_poll(void)
{
    /* platform_poll_key()：有键返回键码（可能为任意 int），无键返回 -1；
     * key_to_command 对 -1 及无关字符一律落到 default → CMD_NONE */
    int k = platform_poll_key();
    return key_to_command((char)k);
}

/* ---- Command → 中文显示名 ---- */
const char *control_name(Command c)
{
    switch (c) {
    case CMD_NONE:   return "无";
    case CMD_ESTOP:  return "急停";
    case CMD_RESUME: return "恢复自动";
    case CMD_MANUAL: return "手动";
    case CMD_AUTO:   return "自动";
    case CMD_QUIT:   return "退出";
    default:         return "未知";
    }
}

/* ---- AgentState → 英文大写标识（KEYTEST 断言用） ---- */
const char *control_state_en(AgentState s)
{
    switch (s) {
    case STATE_STANDBY:   return "STANDBY";
    case STATE_PATROL:    return "PATROL";
    case STATE_GO_RESCUE: return "GO_RESCUE";
    case STATE_RESCUING:  return "RESCUING";
    case STATE_RETURN:    return "RETURN";
    case STATE_MANUAL:    return "MANUAL";
    case STATE_ESTOP:     return "ESTOP";
    case STATE_DONE:      return "DONE";
    default:              return "UNKNOWN";
    }
}

/* ---- --keys 脚本解析 ---- */
int control_load_script(const char *script)
{
    /* 每加载一份脚本都先复位所有状态 */
    g_count = 0;
    g_cursor = 0;
    g_last_expected[0] = '\0';

    if (script == NULL || script[0] == '\0')
        return 0;

    /* strtok 会改写原串，先拷贝到本地缓冲再切分（纯 C99 栈缓冲） */
    char buf[2048];
    if (snprintf(buf, sizeof(buf), "%s", script) >= (int)sizeof(buf))
        return 0;                        /* 脚本超长：整体作废 */

    char *tok = strtok(buf, ",");
    while (tok != NULL && g_count < SCRIPT_MAX_ENTRIES) {
        /* 先按逗号切分，逐条独立解析 "%d:%c>%15s"
         * （若不对条目先切分，%15s 会把逗号后的内容一并读入） */
        int round;
        char key, name[SCRIPT_NAME_LEN];
        if (sscanf(tok, "%d:%c>%15s", &round, &key, name) == 3) {
            /* 三种无效情况：回合号<1、按键不在 s/r/m/a/q、期望名为空 */
            if (round >= 1 && key_to_command(key) != CMD_NONE &&
                name[0] != '\0') {
                g_entries[g_count].round = round;
                g_entries[g_count].key   = key;
                snprintf(g_entries[g_count].expected,
                         sizeof(g_entries[g_count].expected), "%s", name);
                g_count++;
            }
        }
        tok = strtok(NULL, ",");
    }
    return g_count;                        /* 返回有效条数，0 表示无有效条目 */
}

/* ---- 脚本模式是否激活：已加载有效条目即激活 ---- */
int control_script_active(void)
{
    return g_count > 0;
}

/* ---- 按当前回合取应注入的脚本命令 ---- */
Command control_script_cmd(int round)
{
    /* 游标只前进：跳过所有回合号小于当前回合的条目 */
    while (g_cursor < g_count && g_entries[g_cursor].round < round)
        g_cursor++;

    /* 回合号精确命中：暴露期望名、取命令、推进游标 */
    if (g_cursor < g_count && g_entries[g_cursor].round == round) {
        snprintf(g_last_expected, sizeof(g_last_expected), "%s",
                 g_entries[g_cursor].expected);
        Command cmd = key_to_command(g_entries[g_cursor].key);
        g_cursor++;
        return cmd;
    }
    return CMD_NONE;
}

/* ---- 最近命中条目的期望英文状态名（未命中返回 ""） ---- */
const char *control_script_expected(void)
{
    return g_last_expected;
}