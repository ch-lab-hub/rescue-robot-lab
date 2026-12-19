/*
 * ============================================================================
 * platform_win.c —— 平台抽象层 · Windows 实现
 * ----------------------------------------------------------------------------
 * 对应 platform.h 的三个接口，全部基于 Windows 原生 API：
 *   · platform_init()             占位，恒返回 0（Windows 无额外初始化）；
 *   · platform_delay_ms(int ms)   用 Sleep() 阻塞对应毫秒；
 *   · platform_now_ms()           用 GetTickCount64() 取系统启动毫秒数。
 *
 * ★ 平台专属头文件（windows.h）只允许出现在本文件里；
 *   main.c 及其它业务代码一律 include "platform.h"，不直接碰平台 API。
 * ============================================================================
 */

/* GetTickCount64 需要 Windows Vista 及以上。MinGW 默认目标版本较低，
 * 不显式声明会导致隐式声明警告（返回值被截断为 32 位，且属未定义行为）。 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif

#include <windows.h>       /* Sleep() / GetTickCount64() */
#include <conio.h>         /* _kbhit() / _getch()：控制台非阻塞按键 */

#include "platform.h"

int platform_init(void)
{
    /* Windows 平台：暂无需要初始化的子系统，占位恒成功 */
    return 0;
}

void platform_delay_ms(int ms)
{
    /* ms >= 0：Sleep(0) 表示让出时间片后立即返回，语义与约束一致 */
    Sleep((DWORD)(ms > 0 ? ms : 0));
}

unsigned long long platform_now_ms(void)
{
    /* GetTickCount64 返回 64 位毫秒，单调递增（不随墙钟修改而跳变），
     * 适合测量间隔；在可预见的运行时长内不会回绕。 */
    return (unsigned long long)GetTickCount64();
}

int platform_poll_key(void)
{
    /* _kbhit() 有按键返回非 0（绝不等候），无按键时 _getch() 不会被执行。
     * 有键则 _getch() 立即读走该字符，返回其 ASCII 码；否则返回 -1。 */
    if (!_kbhit())
        return -1;
    return _getch();
}