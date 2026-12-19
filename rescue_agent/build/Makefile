# ============================================================================
# build/Makefile —— 救援机器人仿真基线 · 构建脚本
# ----------------------------------------------------------------------------
# 用法（在项目根目录执行 make / mingw32-make）：
#   make           等价于 make all：编译 rescue_agent.exe + vision_test.exe
#   make test      运行视觉检测单元测试（vision_test）
#   make clean     删除 build/ 下全部构建产物
#
# 说明：
#   · 本机 make 不在 PATH 时可改用 MinGW 自带的 mingw32-make，
#     命令等价；若连 make 都没有，直接运行等价的 build/build.bat。
#   · 所有产物输出到 build/，不污染项目根目录；
#   · 文件路径一律使用正斜杠、均相对于项目根目录，不写死盘符。
# ============================================================================

CC       = gcc
CFLAGS   = -O2 -std=c99 -Wall -Wextra
INCLUDE  = -Idarknet
BUILD    = build

# 平台选择：win = Windows（platform_win.c，默认）；linux = Linux 骨架（platform_linux.c）
PLATFORM ?= win
PLATFORM_SRC = platform_$(PLATFORM).c

# 平台相关的链接库。★ 已知事实：darknet/libdarknet.a 目前仍是 x86 版，
# 本开关只做"链接参数"切换，不承诺 Linux 上能链接成功；真正上树莓派
# （ARM64/Linux）必须先用树莓派交叉工具链重编 Darknet 再换这个 .a。
ifeq ($(PLATFORM),linux)
LIBS = darknet/libdarknet.a -lm -lpthread
else
LIBS = darknet/libdarknet.a -lgomp -lpthread -lwinmm -lgdi32
endif

MAIN_EXE = $(BUILD)/rescue_agent.exe
TEST_EXE = $(BUILD)/vision_test.exe

# 强制 recipe 使用 cmd.exe 执行（Windows 上若 PATH 里有 sh 时不至于误用 sh
# 语法去解析 cmd 风格的 if not exist / del / 2>NUL）
ifdef COMSPEC
SHELL := $(COMSPEC)
endif

# ---------------- 默认目标：全部编译 ----------------
all: $(MAIN_EXE) $(TEST_EXE)

# ---------------- 确保 build/ 目录存在（cmd 语法） ----------------
$(BUILD):
	@if not exist $(BUILD) mkdir $(BUILD)

# ---------------- 主程序 ----------------
$(MAIN_EXE): main.c perception.c decision.c execution.c control.c mission.c report.c $(PLATFORM_SRC) \
             common.h perception.h decision.h execution.h control.h mission.h report.h platform.h | $(BUILD)
	$(CC) $(CFLAGS) main.c perception.c decision.c execution.c control.c mission.c report.c $(PLATFORM_SRC) \
	     $(INCLUDE) $(LIBS) -o $(MAIN_EXE)

# ---------------- 视觉检测测试程序 ----------------
$(TEST_EXE): vision_test.c perception.c common.h perception.h | $(BUILD)
	$(CC) $(CFLAGS) vision_test.c perception.c \
	     $(INCLUDE) $(LIBS) -o $(TEST_EXE)

# ---------------- 测试：运行视觉检测单元测试 ----------------
test: $(TEST_EXE)
	$(TEST_EXE)

# ---------------- 清理（只删产物，保留 Makefile / build.bat 本身） ----------------
# 注意：cmd.exe 的 del 会把 "/" 当作开关前缀，正斜杠路径会报 "Invalid switch"，
# 因此这里的路径必须写反斜杠（仅此一处是交给 cmd 内部命令的例外）。
clean:
	-del /Q /F build\rescue_agent.exe build\vision_test.exe 2>NUL

.PHONY: all clean test