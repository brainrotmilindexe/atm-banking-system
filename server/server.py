#!/usr/bin/env python3
"""Transport bridge for ATM SYSTEM.

This server does no banking work. It serves the static interface and forwards
JSON requests to the C engine (bin/atm_api) over a private line protocol.
All validation, balances and limits stay inside the C code.
"""
import json
import os
import subprocess
import sys
import threading
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEB = os.path.join(ROOT, "web")
BIN = os.path.join(ROOT, "bin", "atm_api")
DATA = os.environ.get("ATM_DATA_DIR", os.path.join(ROOT, "data"))
PORT = int(os.environ.get("PORT", "3000"))
SEP = "\x1f"


class Engine:
    """One long-lived C process. Sessions live in its memory."""

    def __init__(self):
        self.proc = None
        self.lock = threading.Lock()
        self.start()

    def start(self):
        env = dict(os.environ)
        env["ATM_DATA_DIR"] = DATA
        self.proc = subprocess.Popen(
            [BIN],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            env=env,
            text=True,
            encoding="utf-8",
            bufsize=1,
        )

    def request(self, token, command, args):
        with self.lock:
            for attempt in (0, 1):
                try:
                    if self.proc is None or self.proc.poll() is not None:
                        self.start()
                    line = SEP.join([token, command] + [str(a) for a in args]) + "\n"
                    self.proc.stdin.write(line)
                    self.proc.stdin.flush()
                    raw = self.proc.stdout.readline()
                    if raw:
                        return raw.strip()
                except (BrokenPipeError, OSError):
                    pass
                # Engine stopped: restart once and retry the request.
                try:
                    if self.proc:
                        self.proc.kill()
                except OSError:
                    pass
                self.proc = None
            return None


engine = Engine()


class Handler(SimpleHTTPRequestHandler):
    server_version = "ATM/1.0"

    def log_message(self, fmt, *args):
        sys.stderr.write("[web] " + (fmt % args) + "\n")

    def end_headers(self):
        # The interface needs no third-party content and must not be framed.
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("X-Frame-Options", "DENY")
        self.send_header("Referrer-Policy", "no-referrer")
        super().end_headers()

    def _json(self, status, payload):
        body = json.dumps(payload).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path.split("?")[0] == "/api/health":
            alive = engine.proc is not None and engine.proc.poll() is None
            self._json(200, {"ok": True, "engine": "running" if alive else "restarting",
                             "engine_binary": os.path.relpath(BIN, ROOT)})
            return
        if self.path in ("/", "/index.html"):
            self.path = "/index.html"
        super().do_GET()

    def do_POST(self):
        if self.path.split("?")[0] != "/api":
            self._json(404, {"ok": False, "error": "Not found."})
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            length = 0
        if length <= 0 or length > 65536:
            self._json(400, {"ok": False, "error": "Empty or oversized request."})
            return
        try:
            payload = json.loads(self.rfile.read(length).decode("utf-8"))
        except (ValueError, UnicodeDecodeError):
            self._json(400, {"ok": False, "error": "Invalid JSON body."})
            return

        token = payload.get("token") or ""
        command = payload.get("command") or ""
        args = payload.get("args") or []
        if not isinstance(token, str) or not isinstance(command, str) or not isinstance(args, list):
            self._json(400, {"ok": False, "error": "Invalid request shape."})
            return
        if any(not isinstance(a, str) for a in args):
            self._json(400, {"ok": False, "error": "Arguments must be strings."})
            return
        if SEP in token or SEP in command or any(SEP in a for a in args):
            self._json(400, {"ok": False, "error": "Invalid characters in request."})
            return
        if len(command) > 32 or len(args) > 8 or any(len(a) > 600 for a in args):
            self._json(400, {"ok": False, "error": "Request is too long."})
            return

        raw = engine.request(token, command, args)
        if raw is None:
            self._json(502, {"ok": False, "error": "The C banking engine did not answer."})
            return
        try:
            data = json.loads(raw)
        except ValueError:
            self._json(502, {"ok": False, "error": "The C engine returned an invalid response."})
            return
        self._json(200, data)


def main():
    if not os.path.exists(BIN):
        print("Build the engine first: make", file=sys.stderr)
        return 1
    os.makedirs(DATA, exist_ok=True)
    handler = partial(Handler, directory=WEB)
    httpd = ThreadingHTTPServer(("0.0.0.0", PORT), handler)
    print(f"ATM SYSTEM serving http://localhost:{PORT}  (engine: {BIN})", flush=True)
    print(f"Data directory: {DATA}", flush=True)
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        print("\nStopping.", flush=True)
    finally:
        httpd.server_close()
        if engine.proc:
            engine.proc.terminate()
    return 0


if __name__ == "__main__":
    sys.exit(main())
