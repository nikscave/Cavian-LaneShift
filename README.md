# Cavian LaneShift

**A full 8-lane sequencer and synth for VCV Rack by [YourModulesMayVary](https://instagram.com/yourmodulesmayvary).**

A native **24 HP** VCV Rack module based on the ESP32 LaneShift hardware. It runs standalone with its own clock, pattern memory, 8 gate/trigger outputs, master clock, reset and two routable audio buses, and uses the same `cavian-pattern-v2` format as the ESP32 and browser Studio. Live ESP32/Studio sync is planned (see Coming next).

## Status: 2.2.1 — Bank · Pattern matrix, hardware L3 typography & custom jacks

> VCV Rack requires a plugin's version major to match the Rack ABI major, so builds use `2.x` versioning.

### What is in this build

- **24 HP dense panel** (`121.92 × 128.5 mm`) with all lettering drawn at runtime via NanoVG, so labels render correctly in Rack at every zoom.
- **LaneShift-native Bank · Pattern selector:** the legacy Group/Preset knobs are gone. A compact **BANK · PATTERN** pill shows `B1 · P1` with a mini 8×8 matrix icon and opens a Bank → Pattern menu; a full 8×8 Pattern Matrix popup is available in the preview.
- **Hardware L3 design language:** Barlow Condensed SemiBold labels, IBM Plex Mono telemetry, two-bar wordmark, connected pill labels with pointer halos, color-coded metal jack nuts (clock in coral, reset in yellow, clock out cyan, reset out green, gates amber, OUT 1 lime, OUT 2 blue), branded dark knobs, a custom illuminated Run button/LED, dark slot screws and the LaneShift twin-trace braid between sequencer and lane editor — no stock Rack controls.
- **8 banks × 8 patterns × 8 lanes × 8 steps** canonical `cavian-pattern-v2` model shared with the ESP32 firmware.
- **Editable lane sounds**
  - click a lane in the gutter to select it;
  - **VOICE** opens a grouped menu of all 35 voices (Drums / Synth / FX);
  - **MUTE** and **AUDITION** work directly from the panel;
  - **NOTE** strip gives eight vertical per-step pitch sliders (C2–C6, MIDI 36–84); click or drag to set the selected lane's note per step.
- **Two independent output buses — OUT 1 / OUT 2**
  - every lane has **SEND 1** and **SEND 2** level controls (right-click resets to hardware split defaults);
  - defaults match the ESP32 split routing: CH1–4 → OUT 1, CH5–8 → OUT 2;
  - output meters show both buses in real time.
- **Sequencer:** 8×8 drag-paint grid (click cycles Off → Trigger → Gate, right-click clears), lane gutter with per-lane mute, active-lane row highlight, playhead outline, live status strip showing transport, BPM, bank/pattern/lane, selected note, voice and send levels.
- **Transport:** internal 20–600 BPM clock or external clock input, run/stop, reset input/output, 8 gate/trigger outputs (10 ms triggers, held gates), 2 ms master clock output.
- **Shared portable audio engine:** 35 voices plus an engine sample voice (sample loader planned), 8 lanes, per-step notes, trigger/gate envelopes, soft-clipped dual buses.
- **Persistence:** canonical pattern, per-pattern notes, voice map and send levels saved in the Rack patch JSON.
- **Module-browser preview:** widgets draw a static preview state when no module is present so the plugin tile looks like the real panel.

### Install (VCV Rack 2)

Download the matching `.vcvplugin` from [GitHub Releases](https://github.com/nikscave/Cavian-LaneShift/releases/latest), quit Rack, copy the file (do not unzip) into your Rack 2 user plugin folder, and restart Rack.

- Windows: `%LOCALAPPDATA%\Rack2\plugins-win-x64\`
- macOS Apple Silicon: `~/Library/Application Support/Rack2/plugins-mac-arm64/`
- macOS Intel: `~/Library/Application Support/Rack2/plugins-mac-x64/`
- Linux: `~/.local/share/Rack2/plugins-lin-x64/`

Look for **LaneShift** under **YourModulesMayVary** in the module browser.

### Interactive preview

<https://nikscave.github.io/Cavian-LaneShift/>

### Coming next

- FX buses, per-pattern voice assignments, sample loader, snapshot/pattern library UI.
- ESP32 library sync and loopback bridge so the public Studio can save directly into the running VCV module.

## Build

Requires the VCV Rack 2 SDK.

```sh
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

Covers canonical pattern encode/decode round-trips, legacy fixture decode, corruption rejection, loop progression, step cycling, send-bus routing and the portable audio engine.

Panel assets are generated with `scripts/make_panel.py` (shapes + braid) and `scripts/make_assets.py` (jacks, knobs, button, screws). Fonts in `res/fonts/` are Barlow Condensed, IBM Plex Mono and Barlow under the SIL Open Font License.

## Brand

**YourModulesMayVary** is the company behind Cavian LaneShift.

- Instagram: [@yourmodulesmayvary](https://instagram.com/yourmodulesmayvary)
- Public LaneShift site + ESP32 hardware: <https://nikscave.github.io/mycavian/>

## Layout

```
plugin.json                 VCV Rack plugin manifest (slug CavianLaneShift)
src/CavianLaneShift.cpp     module + 24 HP NanoVG UI
src/plugin.cpp/.hpp         Rack plugin registration
src/core/pattern.*          portable canonical cavian-pattern-v2 codec
src/core/audio_engine.*     portable 35-voice / dual-bus audio engine
src/core/lane_shift_core.*  portable step cycle + loop progression
res/CavianLaneShift.svg     24 HP panel (shapes only; text is runtime NanoVG)
scripts/make_panel.py       panel SVG generator
scripts/test_core.sh        host core tests
tests/core_test.cpp         core test suite
tests/fixtures/             real legacy pattern fixture
docs/                       interactive preview site
```

## License

GPL-3.0-or-later. See `LICENSE`.
