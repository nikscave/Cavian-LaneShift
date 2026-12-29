#!/usr/bin/env bash
# Build and run the portable LaneShift core tests without VCV Rack.
set -euo pipefail
cd "$(dirname "$0")/.."
CXX_BIN="${CXX:-/home/nikscave/.local/envs/hardware/bin/g++}"
[ -x "$CXX_BIN" ] || CXX_BIN="$(command -v g++ || command -v c++)"
OUT="${TMPDIR:-/tmp}/cavian-laneshift-core-test"
"$CXX_BIN" -std=c++17 -O2 -Wall -Wextra -Isrc/core \
  tests/core_test.cpp src/core/pattern.cpp src/core/audio_engine.cpp src/core/lane_shift_core.cpp \
  -o "$OUT"
"$OUT"
