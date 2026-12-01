"""Local browser interface for the Heaplab C++ collector. Python standard library only."""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import webbrowser
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parent
ENGINE = ROOT / "build" / ("heaplab.exe" if os.name == "nt" else "heaplab")
SOURCES = [ROOT / "src/main.cpp", ROOT / "include/heaplab.hpp"]
ASSETS = {"/": ("index.html", "text/html"), "/lab.css": ("lab.css", "text/css"),
          "/lab.js": ("lab.js", "text/javascript")}


def build():
    if ENGINE.exists() and all(p.stat().st_mtime <= ENGINE.stat().st_mtime for p in SOURCES):
        return
    compiler = shutil.which(os.getenv("CXX", "g++")) or shutil.which("clang++")
    if not compiler:
        raise RuntimeError("Install a C++14 compiler (g++ or clang++) and put it on PATH.")
    ENGINE.parent.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=ENGINE.parent) as temporary:
        output = Path(temporary) / ENGINE.name
        flags = ["-static"] if os.name == "nt" and "g++" in Path(compiler).name else []
        subprocess.run([compiler, "-std=c++14", "-O2", "-Wall", "-Wextra", "-pedantic",
                        *flags, "-I", str(ROOT / "include"), str(SOURCES[0]), "-o", str(output)],
                       check=True)
        os.replace(output, ENGINE)


def native(*args, data=""):
    result = subprocess.run([str(ENGINE), *args], input=data, capture_output=True,
                            text=True, check=True, timeout=90)
    return json.loads(result.stdout)


def trace(payload):
    if not isinstance(payload, dict):
        raise ValueError("Expected a graph")
    n, roots, edges, order = (payload.get(k) for k in ("nodes", "roots", "edges", "order"))
    if type(n) is not int or not 0 <= n <= 64 or order not in ("dfs", "bfs"):
        raise ValueError("Use 0–64 objects and DFS or BFS")
    def valid_id(i):
        return type(i) is int and 1 <= i <= n
    if not isinstance(roots, list) or not all(map(valid_id, roots)) or len(set(roots)) != len(roots):
        raise ValueError("Invalid root list")
    if not isinstance(edges, list) or len(edges) > 4096 or not all(
            isinstance(e, list) and len(e) == 2 and all(map(valid_id, e)) for e in edges):
        raise ValueError("Invalid reference list")
    words = [n, len(roots), len(edges), *roots, *(i for pair in edges for i in pair)]
    return native("trace", order, data=" ".join(map(str, words)))


class Handler(BaseHTTPRequestHandler):
    def reply(self, status, body, mime="application/json"):
        self.send_response(status)
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        asset = ASSETS.get(self.path)
        if asset:
            name, mime = asset
            self.reply(200, (ROOT / "web" / name).read_bytes(), mime)
        else:
            self.send_error(404)

    def do_POST(self):
        origin = self.headers.get("Origin")
        if origin and origin != f"http://127.0.0.1:{self.server.server_port}":
            self.send_error(403)
            return
        if self.headers.get_content_type() != "application/json":
            self.send_error(415)
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
            if not 0 < length <= 65536:
                raise ValueError("Invalid request size")
            body = json.loads(self.rfile.read(length))
            if self.path == "/api/trace":
                result = trace(body)
            elif self.path == "/api/bench":
                result = native("bench")
            else:
                self.send_error(404)
                return
            self.reply(200, json.dumps(result).encode())
        except (ValueError, TypeError) as exc:
            self.reply(400, json.dumps({"error": str(exc)}).encode())
        except (subprocess.SubprocessError, OSError):
            self.reply(HTTPStatus.INTERNAL_SERVER_ERROR, b'{"error":"C++ engine failed to finish"}')


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=0, help="0 selects an available local port")
    parser.add_argument("--no-browser", action="store_true")
    parser.add_argument("--build-only", action="store_true")
    options = parser.parse_args()
    try:
        build()
        if not options.build_only:
            with ThreadingHTTPServer(("127.0.0.1", options.port), Handler) as server:
                url = f"http://127.0.0.1:{server.server_port}"
                print(f"Heaplab is ready at {url}\nPress Ctrl+C to stop.", flush=True)
                if not options.no_browser:
                    threading.Timer(0.25, webbrowser.open, args=(url,)).start()
                server.serve_forever()
    except KeyboardInterrupt:
        pass
    except (RuntimeError, OSError, subprocess.SubprocessError) as exc:
        sys.exit(str(exc))
