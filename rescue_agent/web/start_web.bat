@echo off
chcp 65001 >nul
rem ===========================================================================
rem web/start_web.bat —— 一键启动 Web 演示环境（Windows）
rem ---------------------------------------------------------------------------
rem 作用：开两个窗口
rem   1) 静态服务器 5500：把 rescue_agent 当根目录，网页地址 /web/index.html
rem   2) 实时桥接    8000：把 build\run.jsonl 的新增行推成 SSE
rem
rem 用法（在 rescue_agent 目录）：web\start_web.bat
rem
rem 注意：C 程序要另开窗口手动跑，页面才有实时数据：
rem   build\rescue_agent.exe --report build\run.jsonl
rem
rem 用本脚本代替 VSCode Live Server，可避免它监视日志文件导致页面反复刷新。
rem ===========================================================================
setlocal
cd /d "%~dp0.."

echo [web] 启动静态服务器 http://127.0.0.1:5500 ...
start "web-5500" cmd /k python -m http.server 5500

echo [web] 启动实时桥接 http://127.0.0.1:8000/events ...
start "bridge-8000" cmd /k python tools\log_bridge.py --log build\run.jsonl --port 8000

echo.
echo   网页地址：http://127.0.0.1:5500/web/index.html
echo   健康检查：http://127.0.0.1:8000/health
echo.
echo   还需要另开窗口运行 C 程序，页面才会逐秒更新：
echo     build\rescue_agent.exe --report build\run.jsonl
echo.
pause
