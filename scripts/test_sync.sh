#!/usr/bin/env bash
# Compile and run the ESP32 live-state client test against a local mock host.
set -euo pipefail
cd "$(dirname "$0")/.."
CXX_BIN="${CXX:-}"
if [ -z "$CXX_BIN" ]; then
  for candidate in g++ c++ /home/nikscave/.local/envs/hardware/bin/g++; do
    if command -v "$candidate" >/dev/null 2>&1 || [ -x "$candidate" ]; then CXX_BIN="$candidate"; break; fi
  done
fi
[ -n "$CXX_BIN" ] || { echo "No C++ compiler found" >&2; exit 1; }
OUT="${TMPDIR:-/tmp}/cavian-laneshift-esp32-client-test"
PORT_FILE="${TMPDIR:-/tmp}/cavian-laneshift-mock-port"
rm -f "$PORT_FILE"
python3 tests/mock_esp32_server.py "$PORT_FILE" &
SERVER_PID=$!
trap 'kill "$SERVER_PID" 2>/dev/null || true; rm -f "$PORT_FILE"' EXIT
for _ in $(seq 1 100); do
  [ -s "$PORT_FILE" ] && break
  sleep 0.05
done
[ -s "$PORT_FILE" ] || { echo "mock ESP32 server did not start" >&2; exit 1; }
PORT="$(cat "$PORT_FILE")"
"$CXX_BIN" -std=c++17 -O2 -Wall -Wextra -Isrc/core \
  tests/esp32_client_test.cpp src/core/esp32_client.cpp src/core/pattern.cpp src/core/audio_engine.cpp \
  -o "$OUT"
"$OUT" "127.0.0.1:$PORT"
