@echo off
rem ===========================================================================
rem build/build.bat —— 与 build/Makefile 等价的构建脚本
rem 本机没有 make/mingw32-make 时使用；用法（在项目根目录执行）：
rem   build\build.bat       等价 make all：编译 rescue_agent.exe + vision_test.exe
rem   build\build.bat test  等价 make test：运行视觉检测单元测试
rem   build\build.bat clean 等价 make clean：删除 build\ 下全部构建产物
rem
rem 所有产物输出到 build\，不污染项目根目录；路径使用相对项目根目录。
rem ===========================================================================
setlocal
cd /d "%~dp0.."

set CFLAGS=-O2 -std=c99 -Wall -Wextra
set LIBS=darknet/libdarknet.a -lgomp -lpthread -lwinmm -lgdi32

rem 平台选择：win = Windows（platform_win.c，默认）；linux = Linux 骨架（platform_linux.c）
rem ★ 本批处理是 Windows-only：Linux 请改用 make PLATFORM=linux
rem   （Microsoft 批处理语法无法表达 Makefile 的 ifeq 分支，不假装支持）。
rem   ★ 提醒：darknet/libdarknet.a 仍是 x86 版，Linux 链接需要先重编 Darknet。
set PLATFORM=win
set PLATFORM_SRC=platform_%PLATFORM%.c

if /I "%~1"=="clean" goto :clean
if /I "%~1"=="test"  goto :test
if "%~1"=="" goto :all
echo 未知目标: %~1 ^(可用: all / clean / test^)
exit /b 1

:all
if not exist build mkdir build
echo [build] 编译主程序 rescue_agent.exe ...
gcc %CFLAGS% main.c perception.c decision.c execution.c control.c mission.c report.c %PLATFORM_SRC% -Idarknet %LIBS% -o build/rescue_agent.exe
if errorlevel 1 exit /b 1
echo [build] 编译视觉测试 vision_test.exe ...
gcc %CFLAGS% vision_test.c perception.c -Idarknet %LIBS% -o build/vision_test.exe
if errorlevel 1 exit /b 1
echo [build] 构建完成
exit /b 0

:test
echo [build] 运行视觉检测单元测试 ...
build\vision_test.exe
exit /b %errorlevel%

:clean
echo [build] 清理 build\ 下全部构建产物（保留 Makefile 与 build.bat） ...
del /Q /F build\rescue_agent.exe build\vision_test.exe 2>NUL
echo [build] 清理完成
exit /b 0