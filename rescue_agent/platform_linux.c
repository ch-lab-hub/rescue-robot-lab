/*
 * ============================================================================
 * platform_linux.c —— 平台抽象层 · Linux 实现（骨架）
 * ----------------------------------------------------------------------------
 * ★ 当前仅在 Windows 上开发验证，本文件【未在 Linux 上验证】。
 *   面向目标硬件树莓派 4B（Linux + 履带底盘），结构上与 platform_win.c
 *   一一对应，接口签名完全一致，仅实现体换成 POSIX/GLibc 调用。
 *
 *   · platform_init()             占位，恒返回 0；
 *   · platform_delay_ms(int ms)   用 nanosleep() 阻塞对应毫秒（比 usleep
 *                                 更符合 C99/POSIX.1-2008，精度同为纳秒级）；
 *   · platform_now_ms()           用 clock_gettime(CLOCK_MONOTONIC)
 *                                 取单调时钟毫秒数。
 *
 * ★ 平台专属头文件只允许出现在本文件里。
 * ============================================================================
 */

/* 暴露 POSIX.1-2008 接口：nanosleep() / clock_gettime() 需要该特性宏，
 * GLibc 默认不声明这些符号，缺了会在编译期报隐式声明（属于未定义行为）。 */
#define _POSIX_C_SOURCE 200809L

#include <time.h>          /* nanosleep() / clock_gettime()          */
#include <termios.h>       /* tcgetattr() / tcsetattr()：终端非阻塞  */
#include <unistd.h>        /* STDIN_FILENO / read()                 */
#include <stdlib.h>        /* atexit()：退出时恢复终端               */

#include "platform.h"

/* 保存程序启动前的终端原始属性，退出时原样恢复（含 canonical/echo）。 */
static struct termios g_saved_termios;
static int g_termios_saved = 0;

/* atexit 注册的清理回调：把终端恢复为 platform_init() 之前的状态。 */
static void platform_linux_restore_terminal(void)
{
    if (g_termios_saved)
        tcsetattr(STDIN_FILENO, TCSANOW, &g_saved_termios);
}

int platform_init(void)
{
    /* ★ 未在 Linux 验证：把 stdin 切到"非规范模式 + 关回显"，让
     * platform_poll_key() 可以 VMIN=0/VTIME=0 非阻塞读键而不是
     * 一行等回车；同时注册 atexit，保证无论因何退出终端都被恢复。 */
    if (tcgetattr(STDIN_FILENO, &g_saved_termios) == 0) {
        struct termios raw = g_saved_termios;

        raw.c_lflag &= ~(ICANON | ECHO);      /* 关规范模式与回显 */
        raw.c_cc[VMIN]  = 0;                  /* 无数据立即返回 */
        raw.c_cc[VTIME] = 0;                  /* 不等待 */

        if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) {
            g_termios_saved = 1;
            atexit(platform_linux_restore_terminal);
        }
    }
    /* ★ 未在 Linux 验证：即便终端配置失败也不阻断启动，仅按键失效 */
    return 0;
}

void platform_delay_ms(int ms)
{
    if (ms <= 0)
        return;                        /* 0/负延时：立即返回 */

    struct timespec req;
    req.tv_sec  = ms / 1000;           /* 毫秒 → 秒部分 */
    req.tv_nsec = (long)(ms % 1000) * 1000000L;   /* 毫秒余数 → 纳秒 */

    nanosleep(&req, NULL);             /* GLibc 下签名与 POSIX 一致 */
}

unsigned long long platform_now_ms(void)
{
    /* CLOCK_MONOTONIC：不受系统时间调整影响，适合测量间隔 */
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull +
           (unsigned long long)ts.tv_nsec / 1000000ull;
}

int platform_poll_key(void)
{
    /* VMIN=0/VTIME=0 下 read() 永不阻塞：有数据读出一个字节，
     * 没数据立即返回 0（当作 -1 无按键）；失败也按无按键处理。 */
    char buf = 0;
    ssize_t n = read(STDIN_FILENO, &buf, 1);
    if (n == 1)
        return (int)(unsigned char)buf;
    return -1;
}