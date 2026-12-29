# Cavian LaneShift

**A full 8-lane sequencer + synth for VCV Rack — by [YourModulesMayVary](https://instagram.com/yourmodulesmayvary).**

The ESP32 LaneShift module, reborn as a native VCV Rack module. Runs completely standalone with its own clock, pattern memory, 8 gate/trigger outputs, master clock, reset and stereo audio — and shares its patterns with the ESP32 and the browser Studio.

## Status: 2.0.0 preview scaffold

> VCV Rack requires a plugin's version major to match the Rack ABI major, so preview builds use `2.x` versioning.

This first repository pass establishes the new plugin identity and a working standalone Rack module:

- **Plugin slug:** `CavianLaneShift` (brand `YourModulesMayVary`)
- Full 8 banks × 8 patterns × 8 lanes × 8 steps canonical pattern model (`cavian-pattern-v2`), using the same portable codec as the ESP32 firmware.
- Standalone transport: internal 20–600 BPM 16th-note clock or external clock input, run/stop, reset input, 20 ms reset output.
- **8 gate/trigger outputs** (trigger = 10 ms pulse, gate = held for the step), **master clock** (2 ms pulse), **reset out**.
- **Stereo audio outputs** driven by the shared portable 35-voice engine (8 lane voices, per-lane notes, trigger/gate envelope handling).
- Interactive 8×8 drag-paint grid: click to cycle Off → Trigger → Gate, right-click to clear; drag across pads to paint.
- Group / preset / lane navigation knobs with snap positions, run light, BPM knob, and a status display.
- Patch persistence via canonical hex pattern + voice map + notes in the Rack patch JSON.

### Coming next

- Full local pattern/snapshot/sample library (`.cavian-pattern`, `.cavian-snapshot.json`, custom WAV samples) with import/export.
- Studio parity: route, actions, fills, per-step swing/groove, lane mutes UI, voice/note editors, FX buses/pump.
- ESP32 sync worker (library/slot/snapshot/sample transfer) and local loopback host bridge so the public Studio can save directly into the running VCV module.
- Panel polish and expanded performance UI.

## Brand

**YourModulesMayVary** is the company behind Cavian LaneShift.

- Instagram: [@yourmodulesmayvary](https://instagram.com/yourmodulesmayvary)
- Public LaneShift site: <https://nikscave.github.io/mycavian/>

## Build

Requires the VCV Rack 2 SDK. No extra dependencies beyond the SDK and Rack's normal build toolchain.

```sh
# download Rack SDK 2.6.6 (linux-x64 shown)
curl -fL -H "User-Agent: GitHubActions" \
  https://vcvrack.com/downloads/Rack-SDK-2.6.6-lin-x64.zip -o Rack-SDK.zip
unzip Rack-SDK.zip

make dist RACK_DIR=Rack-SDK
```

The plugin archive is written to `dist/CavianLaneShift-<version>-<arch>.vcvplugin`.

### Core tests (no Rack needed)

```sh
scripts/test_core.sh
```

Covers canonical pattern encode/decode round-trips, legacy fixture decode, corruption rejection, loop progression, step cycling, and the portable audio engine.

## Layout

```
plugin.json                 VCV Rack plugin manifest (slug CavianLaneShift)
src/CavianLaneShift.cpp     module + widgets (grid, display, transport, audio)
src/plugin.cpp/.hpp         Rack plugin registration
src/core/pattern.*          portable canonical cavian-pattern-v2 codec
src/core/audio_engine.*     portable 35-voice 8-lane audio engine
src/core/lane_shift_core.*  portable step cycle + loop progression
res/CavianLaneShift.svg     34 HP panel
scripts/make_panel.py       panel SVG generator
scripts/test_core.sh        host core tests
tests/core_test.cpp         core test suite
tests/fixtures/             real legacy pattern fixture
```

## License

GPL-3.0-or-later. See `LICENSE`.
