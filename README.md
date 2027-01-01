# Cavian LaneShift

**A full 8-lane sequencer and synth for VCV Rack by [YourModulesMayVary](https://instagram.com/yourmodulesmayvary).**

A native **24 HP** VCV Rack module based on the ESP32 LaneShift hardware. It runs standalone with its own clock, pattern memory, 8 gate/trigger outputs, master clock, reset and two routable audio buses, and uses the same `cavian-pattern-v2` format as the ESP32 and browser Studio. Bidirectional **module live sync** loads the module from the board or sends the module state to the board from the right-click menu.

## Status: 2.4.2 — Module labels (2.4.1: Legato Hold/Gate outputs · 2.4.0: Track playback, swing/groove timing & full module live sync)

> Builds on 2.3.0 bidirectional live sync and the 2.2.1 Bank · Pattern matrix / hardware L3 redesign.

> VCV Rack requires a plugin's version major to match the Rack ABI major, so builds use `2.x` versioning.

### What is in this build

- **24 HP dense panel** (`121.92 × 128.5 mm`) with all lettering drawn at runtime via NanoVG, so labels render correctly in Rack at every zoom.
- **LaneShift-native Bank · Pattern selector:** the legacy Group/Preset knobs are gone. A compact **BANK · PATTERN** pill shows `B1 · P1` with a mini 8×8 matrix icon and opens a Bank → Pattern menu; a full 8×8 Pattern Matrix popup is available in the preview.
- **Hardware L3 design language:** Barlow Condensed SemiBold labels, IBM Plex Mono telemetry, two-bar wordmark, connected pill labels with pointer halos, color-coded metal jack nuts (clock in coral, reset in yellow, clock out cyan, reset out green, gates amber, OUT 1 lime, OUT 2 blue), branded dark knobs, a custom illuminated Run button/LED, dark slot screws and the LaneShift twin-trace braid between sequencer and lane editor — no stock Rack controls.
- **Track playback (right-click → TRACK · BANK·PATTERN SEQUENCE):**
  - Add the current Bank·Pattern as a part, edit repeat counts (`×1–×999`), move parts up/down or remove them; choose **loop from start** or **stop** after the last part.
  - Matches the ESP32 `TrackState` semantics: passes increment at 8-step boundaries, active Bank·Pattern follows the current part, and a Stop Track stops cleanly before firing the next step. The status strip shows `TRK part/count ×repeat p/pass`.
  - Track configuration and position are saved in the Rack patch JSON. Selecting a Bank·Pattern manually leaves Track mode.
  - Live sync carries `/api/host/track` both ways; sending from VCV updates the ESP32 Track when the VCV Track has parts (an empty VCV Track does not wipe a device Track).
- **Swing & groove timing:** per-step swing, global swing and groove range randomisation now delay lane triggers/gates/audio like the ESP32 (up to +50% of a step; negative offsets clamp to the grid). Hit-chance rolls remain shared across gate and audio triggering.
- **Bidirectional module live sync (right-click → MODULE LINK):**
  - **Load live from module** pulls the device’s live canonical pattern bank (all 64 patterns, swing, groove, loop flags, mutes, BPM, step type and active selection), the full 4 KB per-pattern notes matrix, lane voices and the current Track into VCV.
  - **Send to module** pushes the VCV pattern bank, notes matrix, voices and BPM (and Track parts when configured) to the device’s live state without changing transport, gate/sound outputs, Aura or FX settings.
  - **Connect / test** probes `/api/status`; the host defaults to `cavian.local` (mDNS) and can be changed to an IP or hostname in the menu. The host is saved per patch.
  - Requests run on a background worker thread, so HTTP never blocks the audio renderer. A small `ESP` indicator beside the status line shows offline / working / connected state.
  - ESP32 voices are mapped by name; voices not yet in the VCV engine stay on the module’s current voice. Hit-chance (probability) patterns are decoded, preserved and rolled during VCV playback.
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

- **Sets stay in Studio** — Sets are a library of full saved Tracks with different banks, tempos and voices; Rack patches already act as session-level saves, so duplicating Sets inside VCV would add complexity without much benefit.
- FX buses, per-pattern voice assignments, sample loader, snapshot/pattern library UI.

## Build

Requires the VCV Rack 2 SDK.

```sh
curl -fL -H "User-Agent: GitHubActions" \
  https://vcvrack.com/downloads/Rack-SDK-2.6.6-lin-x64.zip -o Rack-SDK.zip
unzip Rack-SDK.zip
make dist RACK_DIR=Rack-SDK
```

The plugin archive is written to `dist/CavianLaneShift-<version>-<arch>.vcvplugin`.

Pushing a `v*` tag builds all four platforms and publishes a GitHub release with the `.vcvplugin` files.

### Core tests (no Rack needed)

```sh
scripts/test_core.sh
```

Covers canonical pattern encode/decode round-trips (including hit-chance extension), legacy fixture decode, corruption rejection, loop and Track progression, step cycling, send-bus routing and the portable audio engine.

```sh
scripts/test_sync.sh
```

Runs the ESP32 live-state HTTP client against a local mock Cavian Host: `/api/status` ping, load live pattern + notes + voices + Track, send VCV → ESP32 live, and full round-trip equality (including canonical probability extension and Track parts).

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
src/core/track.h            device-compatible Track parts/state
src/core/esp32_client.*     blocking ESP32 host API client (pattern/notes/voices/Track live sync)
src/esp32_sync.*            background worker + status/result queue for Rack
res/CavianLaneShift.svg     24 HP panel (shapes only; text is runtime NanoVG)
scripts/make_panel.py       panel SVG generator
scripts/test_core.sh        host core tests
tests/core_test.cpp         core test suite
tests/fixtures/             real legacy pattern fixture
docs/                       interactive preview site
```

## License

GPL-3.0-or-later. See `LICENSE`.
