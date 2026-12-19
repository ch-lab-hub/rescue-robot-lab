#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
tools/log_bridge.py —— C 端日志 → 浏览器 SSE 实时桥接

原理：C 程序用 --report <path> 把事件实时 fflush 落盘（JSON Lines，
每行一条 JSON）。本脚本轮询该文件的新增行，通过 Server-Sent Events
推给所有已连接的浏览器页面。

纯 Python 3 标准库实现，无任何第三方依赖。
用法：
    python tools/log_bridge.py                 # --log build/run.jsonl --port 8000
    python tools/log_bridge.py --log r.jsonl --port 9000

路由：
    GET /health  → 200，正文 ok
    GET /events  → text/event-stream，持续推送日志新增行
    其它路径     → 404
"""

import argparse
import threading
import time
import os
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

POLL_INTERVAL = 0.2   # 日志轮询间隔（秒）


class LogTailer:
    """跟踪一个 JSON Lines 文件的增量读取。

    - 以 offset 记录已读到的字节位置，只推送新增行；
    - 每 0.2 秒检查一次；
    - 文件不存在就等待（返回空列表）；
    - 若文件大小 < offset，说明 C 程序用 "w" 模式重建了日志，
      把 offset 重置为 0，从头开始读；
    - 从 offset 开始逐行 readline，返回非空行列表。
    """

    def __init__(self, log_path):
        self.log_path = log_path
        self.offset = 0

    def poll_new_lines(self):
        try:
            if not os.path.exists(self.log_path):
                self.offset = 0
                return []

            size = os.path.getsize(self.log_path)
            if size < self.offset:
                # 文件被重写（"w" 模式）→ 回到文件头
                self.offset = 0

            if size == self.offset:
                return []                     # 没有新增内容

            with open(self.log_path, "r", encoding="utf-8", errors="replace") as f:
                f.seek(self.offset)
                lines = []
                while True:
                    line = f.readline()
                    if not line:
                        break
                    line = line.rstrip("\r\n")
                    if line:
                        lines.append(line)
                self.offset = f.tell()

            return lines
        except OSError:
            return []                         # 文件被删/占用等瞬时异常，下次再试


class BridgeHandler(BaseHTTPRequestHandler):
    # ---- 通用响应头（CORS + 长连接 + 不缓存）----
    def _common_headers(self, content_type):
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Cache-Control", "no-cache")
        self.send_header("Connection", "keep-alive")
        self.send_header("Content-Type", content_type)

    def do_GET(self):
        if self.path == "/health":
            body = b"ok"
            self.send_response(200)
            self._common_headers("text/plain; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return

        if self.path == "/events":
            self.send_response(200)
            self._common_headers("text/event-stream; charset=utf-8")
            self.end_headers()
            # ★ 每个连接创建自己的 tailer：独立 offset，从文件头开始读，
            # 会重放历史数据；前端按 seq 去重。绝不共享读取偏移，
            # 否则后到的客户端会拿不到任何行。
            tailer = LogTailer(self.server.log_path)
            try:
                while True:
                    for line in tailer.poll_new_lines():
                        # data: <原样一行> 后面跟一个空行 = 一条 SSE 消息
                        self.wfile.write(("data: %s\n\n" % line).encode("utf-8"))
                        self.wfile.flush()
                    time.sleep(POLL_INTERVAL)
            except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
                pass                          # 客户端断开，结束该连接线程
            return

        body = b"not found"
        self.send_response(404)
        self._common_headers("text/plain; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def handle(self):
        """客户端中途断开（读/写皆可能）→ 静默结束该连接线程。"""
        try:
            super().handle()
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass

    def log_message(self, fmt, *args):        # 静默访问日志，保持终端干净
        pass


def main():
    parser = argparse.ArgumentParser(description="C 端日志 → SSE 实时桥接")
    parser.add_argument("--log", default="build/run.jsonl",
                        help="日志文件路径（默认 build/run.jsonl）")
    parser.add_argument("--port", type=int, default=8000,
                        help="监听端口（默认 8000）")
    args = parser.parse_args()

    server = ThreadingHTTPServer(("127.0.0.1", args.port), BridgeHandler)
    server.log_path = args.log
    print("[bridge] log=%s port=%d" % (args.log, args.port), flush=True)
    print("[bridge] SSE: http://127.0.0.1:%d/events" % args.port, flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\n[bridge] 已停止")
        server.server_close()


if __name__ == "__main__":
    main()