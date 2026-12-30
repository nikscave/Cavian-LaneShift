#!/usr/bin/env bash
# Build and run the portable LaneShift core tests without VCV Rack.
set -euo pipefail
cd "$(dirname "$0")/.."
CXX_BIN="${CXX:-}"
if [ -z "$CXX_BIN" ]; then
  for candidate in g++ c++ /home/nikscave/.local/envs/hardware/bin/g++; do
    if command -v "$candidate" >/dev/null 2>&1 || [ -x "$candidate" ]; then CXX_BIN="$candidate"; break; fi
  done
fi
[ -n "$CXX_BIN" ] || { echo "No C++ compiler found" >&2; exit 1; }
OUT="${TMPDIR:-/tmp}/cavian-laneshift-core-test"
"$CXX_BIN" -std=c++17 -O2 -Wall -Wextra -Isrc/core \
  tests/core_test.cpp src/core/pattern.cpp src/core/audio_engine.cpp src/core/lane_shift_core.cpp \
  -o "$OUT"
"$OUT"
