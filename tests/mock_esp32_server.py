#!/usr/bin/env python3
"""Tiny mock Cavian Host server for tests/esp32_client_test.cpp."""
import json
import struct
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT_FILE = sys.argv[1]

# Pattern used as the initial live state.
VOICES = ["kick", "snare", "clap", "chat", "ohat", "tom", "cowbell", "zap"]


def encode_pattern():
    b = bytearray()
    b += bytes([2, 1, 2, 3])                    # version, active G2 P3 CH4
    b += struct.pack(">H", 132)                 # bpm
    b.append(1)                                 # beatSync
    b.append(1)                                 # groupLoopsEnabled
    b.append(1)                                 # presetLoopsEnabled
    group_loops = [1, 0, 1, 0, 0, 0, 0, 1]
    b += bytes(group_loops)
    preset_loops = [1 if (g == p) else 0 for g in range(8) for p in range(8)]
    b += bytes(preset_loops)
    unmuted = [1, 1, 0, 1, 1, 1, 1, 1]
    b += bytes(unmuted)
    swing_amount = [0, 15, 0, -10, 0, 0, 0, 0]
    b += bytes((v & 0xFF) for v in swing_amount)
    b.append(0)                                 # swingGlobalMode
    b.append(1)                                 # stepTypeMode: trigger+gate
    cave = [(0, 0, 0, 0, 1), (1, 2, 5, 7, 9), (7, 7, 3, 2, 1)]
    b += struct.pack(">H", len(cave))
    for g, p, c, s, v in cave:
        b += bytes([g, p, c, s, v])
    swing = [(1, 2, 5, 1, 12), (0, 0, 2, 4, -8)]
    b += struct.pack(">H", len(swing))
    for g, p, c, s, v in swing:
        b += bytes([g, p, c, s, v & 0xFF])
    groove = [(1, 2, 5, 3, 20)]
    b += struct.pack(">H", len(groove))
    for g, p, c, s, v in groove:
        b += bytes([g, p, c, s, v & 0xFF])
    disabled = [(1, 2, 0, 1, 1)]
    b += struct.pack(">H", len(disabled))
    for g, p, c, s, v in disabled:
        b += bytes([g, p, c, s, v])
    channels = [(1, 2, 5, 1)]
    b += struct.pack(">H", len(channels))
    for g, p, c, v in channels:
        b += bytes([g, p, c, v])
    prob = [(1, 2, 0, 60)]
    b += struct.pack(">H", len(prob))
    for g, p, c, v in prob:
        b += bytes([g, p, c, v])
    return bytes(b)


STATE = {
    "pattern": encode_pattern(),
    "notes": bytes([60] * 4096),
    "voices": list(VOICES),
    "bpm": 132,
    "audio_posts": [],
    "pattern_puts": 0,
    "notes_puts": 0,
    "track": {
        "enabled": False, "loopAll": True, "index": 0, "pass": 0,
        "count": 2, "configRev": 3,
        "parts": [{"g": 0, "p": 1, "repeat": 2}, {"g": 2, "p": 5, "repeat": 3}],
    },
}
# Make the initial notes distinctive.
notes = bytearray(STATE["notes"])
notes[0] = 48
notes[7 * 256 + 6 * 64 + 3 * 8 + 5] = 72
STATE["notes"] = bytes(notes)


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass

    def _send(self, code, body, content_type="application/json"):
        if isinstance(body, str):
            body = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/api/status":
            self._send(200, json.dumps({"status": "ok", "device": "CAVIAN2", "version": "2.0.0-mock"}))
        elif path == "/api/host/pattern/live":
            self._send(200, STATE["pattern"], "application/octet-stream")
        elif path == "/api/host/notes":
            self._send(200, STATE["notes"], "application/octet-stream")
        elif path == "/api/host/track":
            self._send(200, json.dumps({"ok": True, "track": STATE["track"]}))
        elif path == "/api/host/state":
            self._send(200, json.dumps({
                "ok": True, "type": "host_live_state", "bpm": STATE["bpm"],
                "voices": STATE["voices"],
                "notes": [[60] * 8 for _ in range(8)],
                "track": {"enabled": False, "loopAll": True, "index": 0, "pass": 0, "count": 0},
                "sequencer": {"running": False},
            }))
        else:
            self._send(404, "not found", "text/plain")

    def do_PUT(self):
        n = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(n) if n else b""
        path = self.path.split("?")[0]
        if path == "/api/host/pattern/live":
            STATE["pattern"] = body
            STATE["pattern_puts"] += 1
            self._send(200, json.dumps({"ok": True, "bytes": len(body)}))
        elif path == "/api/host/notes":
            if len(body) != 4096:
                self._send(400, json.dumps({"ok": False, "error": "notes must be 4096 bytes"}))
                return
            STATE["notes"] = body
            STATE["notes_puts"] += 1
            self._send(200, json.dumps({"ok": True, "bytes": len(body)}))
        else:
            self._send(404, "not found", "text/plain")

    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(n) if n else b"{}"
        path = self.path.split("?")[0]
        if path == "/api/host/track":
            try:
                doc = json.loads(body.decode())
            except Exception:
                self._send(400, json.dumps({"ok": False, "error": "bad json"}))
                return
            parts = []
            if isinstance(doc.get("parts"), list):
                for item in doc["parts"]:
                    if not isinstance(item, dict):
                        continue
                    g = int(item.get("g", 0))
                    p = int(item.get("p", 0))
                    rep = max(1, min(999, int(item.get("repeat", 1))))
                    if 0 <= g <= 7 and 0 <= p <= 7:
                        parts.append({"g": g, "p": p, "repeat": rep})
            track = STATE["track"]
            track["parts"] = parts
            track["count"] = len(parts)
            if isinstance(doc.get("enabled"), bool):
                track["enabled"] = bool(doc["enabled"] and parts)
            if isinstance(doc.get("loopAll"), bool):
                track["loopAll"] = bool(doc["loopAll"])
            if parts:
                if isinstance(doc.get("index"), int):
                    track["index"] = max(0, min(len(parts) - 1, doc["index"]))
                if isinstance(doc.get("pass"), int):
                    rep = parts[track["index"]]["repeat"]
                    track["pass"] = max(0, min(rep - 1, doc["pass"]))
                else:
                    track["pass"] = 0
            else:
                track["enabled"] = False
                track["index"] = 0
                track["pass"] = 0
            track["configRev"] += 1
            self._send(200, json.dumps({"ok": True, "track": track}))
        elif path == "/api/host/audio":
            try:
                doc = json.loads(body.decode())
            except Exception:
                self._send(400, json.dumps({"ok": False, "error": "bad json"}))
                return
            STATE["audio_posts"].append(doc)
            if isinstance(doc.get("voices"), list) and len(doc["voices"]) == 8:
                STATE["voices"] = list(doc["voices"])
            if isinstance(doc.get("bpm"), int):
                STATE["bpm"] = doc["bpm"]
            self._send(200, json.dumps({"ok": True, "voices": STATE["voices"], "bpm": STATE["bpm"]}))
        else:
            self._send(404, "not found", "text/plain")


httpd = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
with open(PORT_FILE, "w") as f:
    f.write(str(httpd.server_address[1]))
httpd.serve_forever()
