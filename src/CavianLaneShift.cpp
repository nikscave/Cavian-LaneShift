// Cavian LaneShift — standalone 8-lane sequencer and synth for VCV Rack.
// Brand: YourModulesMayVary
//
// 24 HP rework: dense sequencer grid + lane sound editor + dual output buses.
// All panel lettering is drawn with NanoVG (Rack's SVG renderer ignores <text>).

#include "plugin.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/audio_engine.h"
#include "core/lane_shift_core.h"
#include "core/pattern.h"
#include "core/track.h"
#include "esp32_sync.h"

namespace {

using namespace cavian;

const NVGcolor kInk = nvgRGBA(236, 233, 225, 255);
const NVGcolor kMuted = nvgRGBA(146, 153, 163, 255);
const NVGcolor kDim = nvgRGBA(100, 110, 120, 255);
const NVGcolor kAccent = nvgRGBA(215, 242, 74, 255);
const NVGcolor kGate = nvgRGBA(255, 174, 61, 255);
const NVGcolor kAudio = nvgRGBA(102, 179, 255, 255);
const NVGcolor kDanger = nvgRGBA(255, 100, 100, 255);
const NVGcolor kRose = nvgRGBA(255, 107, 122, 255);
const NVGcolor kYellow = nvgRGBA(242, 230, 90, 255);
const NVGcolor kCyan = nvgRGBA(79, 228, 255, 255);
const NVGcolor kGreen = nvgRGBA(95, 224, 123, 255);
const NVGcolor kWell = nvgRGBA(7, 9, 11, 255);
const NVGcolor kOff = nvgRGBA(23, 27, 31, 255);
const NVGcolor kLine = nvgRGBA(42, 49, 56, 255);

// Layout in mm on the 24 HP (121.92 x 128.5 mm) panel.
constexpr float kPanelW = 121.92f;
constexpr float kPanelH = 128.5f;

constexpr float kGutterX = 4.8f;
constexpr float kGridX = 18.0f;
constexpr float kGridY = 23.7f;
constexpr float kCell = 8.0f;

constexpr float kStatusX = 4.6f;
constexpr float kStatusY = 89.7f;
constexpr float kStatusW = 78.2f;
constexpr float kStatusH = 6.5f;

constexpr float kVoiceX = 86.2f;
constexpr float kVoiceY = 23.8f;
constexpr float kVoiceW = 31.5f;
constexpr float kVoiceH = 8.0f;
constexpr float kBtnY = 32.8f;
constexpr float kMuteX = 86.2f;
constexpr float kAuditionX = 102.3f;
constexpr float kBtnW = 15.4f;
constexpr float kBtnH = 7.2f;

constexpr float kNoteX = 86.2f;
constexpr float kNoteY = 43.2f;
constexpr float kNoteW = 31.5f;
constexpr float kNoteH = 22.0f;

constexpr float kSend1X = 86.0f;
constexpr float kSend2X = 102.5f;
constexpr float kSendY = 65.8f;
constexpr float kSendW = 15.5f;
constexpr float kSendH = 16.0f;

constexpr float kMeterX = 86.2f;
constexpr float kMeterY = 87.4f;
constexpr float kMeterW = 31.5f;
constexpr float kMeterH = 8.2f;

constexpr int kNoteMin = 36;
constexpr int kNoteMax = 84;

float mm(float value) {
  return mm2px(Vec(value, 0.f)).x;
}

Vec mmv(float x, float y) {
  return mm2px(Vec(x, y));
}

const char* voiceDisplayName(AudioVoice voice) {
  static const char* kNames[] = {
      "Kick", "Snare", "Ghost Snare", "Clap", "Rimshot", "Closed Hat", "Open Hat", "Crash",
      "Shaker", "Tambourine", "Ride", "Hi Bell", "Lo Bell", "Tom", "Low Bongo", "High Bongo",
      "Cowbell", "Zap", "Sub Bass", "Acid Bass", "Reese Bass", "Pluck", "Piano", "Piano Chords",
      "EPiano", "EPiano Chords", "Organ", "Strings", "Brass", "Choir", "Lead", "Chord",
      "Riser", "Impact", "Downlifter", "Custom Sample"};
  const int i = (int)voice;
  return (i >= 0 && i < (int)(sizeof(kNames) / sizeof(kNames[0]))) ? kNames[i] : "Kick";
}

std::string noteName(int midi) {
  static const char* kNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  if (midi < 0) midi = 0;
  if (midi > 127) midi = 127;
  return std::string(kNames[midi % 12]) + std::to_string(midi / 12 - 1);
}

enum class Face { Cond, Mono, Sans };

std::shared_ptr<window::Font> faceFont(Face face) {
  const char* path = "res/fonts/BarlowCondensed-SemiBold.ttf";
  if (face == Face::Mono) path = "res/fonts/IBMPlexMono-SemiBold.ttf";
  else if (face == Face::Sans) path = "res/fonts/Barlow-SemiBold.ttf";
  std::shared_ptr<window::Font> f = APP->window->loadFont(asset::plugin(pluginInstance, path));
  if (!f) f = APP->window->uiFont;
  return f;
}

void drawText(NVGcontext* vg, Face face, float xmm, float ymm, const std::string& text, float px,
              NVGcolor color, int align) {
  auto f = faceFont(face);
  nvgFontFaceId(vg, f->handle);
  nvgFontSize(vg, px);
  nvgFillColor(vg, color);
  nvgTextAlign(vg, align | NVG_ALIGN_MIDDLE);
  nvgText(vg, mm(xmm), mm(ymm), text.c_str(), nullptr);
}

void drawPill(NVGcontext* vg, float xmm, float ymm, float wmm, float hmm,
              const std::string& text, float px, NVGcolor ink, NVGcolor border) {
  const float w = mm(wmm);
  const float h = mm(hmm);
  const float x = mm(xmm) - w * 0.5f;
  const float y = mm(ymm) - h * 0.5f;
  nvgBeginPath(vg);
  nvgRoundedRect(vg, x, y, w, h, h * 0.36f);
  nvgFillColor(vg, nvgRGBA(8, 12, 15, 220));
  nvgFill(vg);
  nvgStrokeColor(vg, border);
  nvgStrokeWidth(vg, 0.8f);
  nvgStroke(vg);
  auto f = faceFont(Face::Cond);
  nvgFontFaceId(vg, f->handle);
  nvgFontSize(vg, px);
  nvgFillColor(vg, ink);
  nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
  nvgText(vg, mm(xmm), mm(ymm) - 0.2f, text.c_str(), nullptr);
}

class VecSink : public ByteSink {
 public:
  std::vector<uint8_t> bytes;
  bool write(const uint8_t* data, size_t len) override {
    bytes.insert(bytes.end(), data, data + len);
    return true;
  }
};

std::string bytesToHex(const std::vector<uint8_t>& bytes) {
  static const char* kHex = "0123456789abcdef";
  std::string out;
  out.reserve(bytes.size() * 2);
  for (uint8_t b : bytes) {
    out.push_back(kHex[(b >> 4) & 0xF]);
    out.push_back(kHex[b & 0xF]);
  }
  return out;
}

bool hexToBytes(const std::string& hex, std::vector<uint8_t>& out) {
  if (hex.size() % 2 != 0) return false;
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  out.clear();
  out.reserve(hex.size() / 2);
  for (size_t i = 0; i < hex.size(); i += 2) {
    const int hi = nibble(hex[i]);
    const int lo = nibble(hex[i + 1]);
    if (hi < 0 || lo < 0) return false;
    out.push_back((uint8_t)((hi << 4) | lo));
  }
  return true;
}

// ---------------------------------------------------------------------------
// Custom Rack components (branded knobs, jacks, run button, screws)
// ---------------------------------------------------------------------------

struct CavianKnobBig : app::SvgKnob {
  CavianKnobBig() {
    minAngle = -0.83 * M_PI;
    maxAngle = 0.83 * M_PI;
    setSvg(Svg::load(asset::plugin(pluginInstance, "res/knobs/knob-big.svg")));
  }
};

struct CavianKnobSnap : app::SvgKnob {
  CavianKnobSnap() {
    minAngle = -0.83 * M_PI;
    maxAngle = 0.83 * M_PI;
    snap = true;
    setSvg(Svg::load(asset::plugin(pluginInstance, "res/knobs/knob-small.svg")));
  }
};

struct RunButton : app::SvgSwitch {
  RunButton() {
    momentary = true;
    addFrame(Svg::load(asset::plugin(pluginInstance, "res/buttons/run-0.svg")));
    addFrame(Svg::load(asset::plugin(pluginInstance, "res/buttons/run-1.svg")));
  }
};

struct CavianScrew : app::SvgScrew {
  CavianScrew() {
    setSvg(Svg::load(asset::plugin(pluginInstance, "res/screws/screw.svg")));
  }
};

struct GatePort : app::SvgPort {
  GatePort() { setSvg(Svg::load(asset::plugin(pluginInstance, "res/ports/gate.svg"))); }
};
struct Out1Port : app::SvgPort {
  Out1Port() { setSvg(Svg::load(asset::plugin(pluginInstance, "res/ports/out1.svg"))); }
};
struct Out2Port : app::SvgPort {
  Out2Port() { setSvg(Svg::load(asset::plugin(pluginInstance, "res/ports/out2.svg"))); }
};
struct ClockInPort : app::SvgPort {
  ClockInPort() { setSvg(Svg::load(asset::plugin(pluginInstance, "res/ports/clock-in.svg"))); }
};
struct ClockOutPort : app::SvgPort {
  ClockOutPort() { setSvg(Svg::load(asset::plugin(pluginInstance, "res/ports/clock-out.svg"))); }
};
struct ResetInPort : app::SvgPort {
  ResetInPort() { setSvg(Svg::load(asset::plugin(pluginInstance, "res/ports/reset-in.svg"))); }
};
struct ResetOutPort : app::SvgPort {
  ResetOutPort() { setSvg(Svg::load(asset::plugin(pluginInstance, "res/ports/reset-out.svg"))); }
};

struct CavianLaneShift : Module {
  enum ParamId {
    BPM_PARAM,
    RUN_PARAM,
    PARAMS_LEN
  };
  enum InputId {
    CLK_INPUT,
    RESET_INPUT,
    INPUTS_LEN
  };
  enum OutputId {
    CLOCK_OUTPUT,
    RESET_OUTPUT,
    ENUMS(GATE_OUTPUTS, kAudioChannels),
    OUT1_OUTPUT,
    OUT2_OUTPUT,
    OUTPUTS_LEN
  };
  enum LightId {
    RUN_LIGHT,
    LIGHTS_LEN
  };

  Pattern pattern;
  Track track;
  uint8_t patternNotes[kGroups][kPresets][kChannels][kSteps];
  AudioEngine audioEngine;
  HostAudioConfig audioConfig;
  Esp32Sync esp32Sync;
  std::string esp32Host = "cavian.local";

  dsp::SchmittTrigger runTrigger;
  dsp::SchmittTrigger clockTrigger;
  dsp::SchmittTrigger resetTrigger;

  bool running = false;
  int currentStep = 0;
  int noteEditStep = 0;
  uint32_t stepCount = 0;
  uint32_t probRng = 0x9E3779B9u;
  uint32_t grooveRng = 0x7F4A7C15u;
  double phase = 0.0;
  float masterClockPulse = 0.0f;
  float resetPulse = 0.0f;
  float gatePulse[kAudioChannels] = {};
  bool gateIsTrigger[kAudioChannels] = {};
  bool gateHold[kAudioChannels] = {};  // Hold/Gate output currently sustained high
  float lastSampleRate = 0.0f;

  // UI meters (written by audio thread, read by meter widget).
  float meterL = 0.f;
  float meterR = 0.f;

  // Grid drag state (UI thread).
  bool isDragging = false;
  uint8_t dragValue = 0;
  bool dragVisited[kAudioChannels][kSteps] = {};

  struct DelayedLaneFire {
    bool active = false;
    bool gate = false;
    uint8_t step = 0;
    uint8_t note = 60;
    float delay = 0.f;
  };
  DelayedLaneFire delayedFire[kAudioChannels];

  CavianLaneShift() {
    config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);

    configParam(BPM_PARAM, 20.f, 600.f, 120.f, "BPM");
    paramQuantities[BPM_PARAM]->snapEnabled = true;

    configButton(RUN_PARAM, "Run / Stop");

    configInput(CLK_INPUT, "Clock");
    configInput(RESET_INPUT, "Reset");

    configOutput(CLOCK_OUTPUT, "Master clock");
    configOutput(RESET_OUTPUT, "Reset");
    for (int i = 0; i < kAudioChannels; i++) {
      configOutput(GATE_OUTPUTS + i, string::f("Gate %d", i + 1));
    }
    configOutput(OUT1_OUTPUT, "Out 1");
    configOutput(OUT2_OUTPUT, "Out 2");

    configLight(RUN_LIGHT, "Running");

    pattern.reset();
    track.clear();
    // VCV default: when Group loops is enabled, include all 8 banks (the
    // shared hardware defaults only mark banks 1-2 to preserve legacy files).
    for (int g = 0; g < kGroups; g++) pattern.groupLoops[g] = 1;
    for (int g = 0; g < kGroups; g++)
      for (int p = 0; p < kPresets; p++)
        for (int c = 0; c < kChannels; c++)
          for (int s = 0; s < kSteps; s++) patternNotes[g][p][c][s] = 60;

    audioConfig = defaultHostAudioConfig();
    audioConfig.enabled = true;
    audioConfig.soundOn = true;
    audioConfig.gatesOn = true;
    audioEngine.setSampleRate(44100.f);
    lastSampleRate = 44100.f;
    syncParamsFromPattern();
    esp32Sync.setHost(esp32Host);
  }

  void syncParamsFromPattern() {
    params[BPM_PARAM].setValue((float)clamp((int)pattern.bpm, 20, 600));
  }

  void setEsp32Host(const std::string& raw) {
    std::string s = raw;
    while (!s.empty() && std::isspace((unsigned char)s.front())) s.erase(s.begin());
    while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
    if (s.empty()) s = "cavian.local";
    Esp32Client client(s);
    esp32Host = client.host();
    if (client.port() != 80) esp32Host += ":" + std::to_string(client.port());
    esp32Sync.setHost(esp32Host);
  }

  void esp32Connect() { esp32Sync.ping(); }
  void esp32LoadLive() { esp32Sync.load(); }
  void esp32SendLive() {
    esp32Sync.save(pattern, reinterpret_cast<const uint8_t*>(patternNotes), audioConfig.voices, track);
  }

  void applyEsp32Result() {
    if (!esp32Sync.hasResult()) return;
    Esp32SyncResult res;
    if (!esp32Sync.takeResult(res)) return;
    if (res.type == Esp32SyncResult::Type::Load && res.ok) {
      pattern = res.state.pattern;
      if (res.state.hasNotes) {
        size_t ni = 0;
        for (int g = 0; g < kGroups; g++)
          for (int p = 0; p < kPresets; p++)
            for (int c = 0; c < kChannels; c++)
              for (int st = 0; st < kSteps; st++)
                patternNotes[g][p][c][st] =
                    (uint8_t)clamp((int)res.state.notes[ni++], kNoteMin, kNoteMax);
      }
      if (res.state.hasVoices) {
        for (int c = 0; c < kAudioChannels; c++) {
          const int vi = res.state.voiceIndices[c];
          if (vi >= 0 && vi < (int)AudioVoice::Count) audioConfig.voices[c] = (AudioVoice)vi;
        }
      }
      if (res.state.hasTrack) {
        track = res.state.track;
        track.clamp();
      }
      if (track.enabled && track.count > 0) {
        syncActiveToTrack();
        clearPendingFires();
      }
      syncParamsFromPattern();
      noteEditStep = clamp(noteEditStep, 0, kSteps - 1);
    }
    if (res.ok) INFO("Module sync: %s", res.message.c_str());
    else WARN("Module sync: %s", res.message.c_str());
  }

  void syncActiveToTrack() {
    if (!track.enabled || track.count == 0) return;
    track.clamp();
    const TrackPart& part = track.parts[track.index];
    pattern.activeGroup = part.group;
    pattern.activePreset = part.preset;
  }

  void trackAddCurrent() {
    if (track.count >= kMaxTrackParts) return;
    track.addPart(pattern.activeGroup, pattern.activePreset, 1);
    if (track.count == 1) {
      track.enabled = true;
      track.index = 0;
      track.pass = 0;
    }
    track.clamp();
    if (track.enabled) syncActiveToTrack();
  }

  void trackToggle(bool on) {
    if (!on) {
      track.enabled = false;
      return;
    }
    if (track.count == 0) return;
    track.enabled = true;
    track.index = 0;
    track.pass = 0;
    track.clamp();
    syncActiveToTrack();
    clearPendingFires();
  }

  void trackRemove(int i) {
    if (i < 0 || i >= track.count) return;
    for (int j = i; j + 1 < track.count; j++) track.parts[j] = track.parts[j + 1];
    track.count--;
    if (track.count == 0) {
      track.enabled = false;
      track.index = 0;
      track.pass = 0;
      return;
    }
    if (i < track.index) track.index--;
    else if (track.index >= track.count) track.index = track.count - 1;
    track.pass = 0;
    track.clamp();
    syncActiveToTrack();
  }

  void trackMove(int i, int dir) {
    const int j = i + dir;
    if (i < 0 || i >= track.count || j < 0 || j >= track.count) return;
    std::swap(track.parts[i], track.parts[j]);
    if (track.index == i) track.index = j;
    else if (track.index == j) track.index = i;
    syncActiveToTrack();
  }

  void trackAdjustRepeat(int i, int delta) {
    if (i < 0 || i >= track.count) return;
    TrackPart& part = track.parts[i];
    const int rep = clamp((int)part.repeat + delta, 1, (int)kMaxTrackRepeat);
    part.repeat = (uint16_t)rep;
    if (track.index == i && track.pass >= part.repeat) track.pass = part.repeat - 1;
  }

  void trackClear() {
    track.clear();
    clearPendingFires();
  }

  // Advances at an 8-step boundary. Returns true when a non-looping Track
  // finished and the transport should stop without firing the next step.
  bool advancePlaybackCycle() {
    if (track.enabled && track.count > 0) return advanceTrackCycle(track, pattern);
    advanceLoop(pattern);
    return false;
  }

  void selectPattern(int bank, int preset) {
    if (track.enabled) track.enabled = false;
    pattern.activeGroup = (uint8_t)clamp(bank, 0, kGroups - 1);
    pattern.activePreset = (uint8_t)clamp(preset, 0, kPresets - 1);
  }

  void setActiveLane(int channel) {
    if (channel < 0 || channel >= kAudioChannels) return;
    pattern.activeChannel = (uint8_t)channel;
  }

  void toggleMute(int channel) {
    if (channel < 0 || channel >= kAudioChannels) return;
    pattern.unmuted[channel] = pattern.unmuted[channel] ? 0 : 1;
  }

  uint8_t getNote(int channel, int step) const {
    if (channel < 0 || channel >= kAudioChannels || step < 0 || step >= kSteps) return 60;
    return patternNotes[pattern.activeGroup][pattern.activePreset][channel][step];
  }

  void setNote(int channel, int step, int note) {
    if (channel < 0 || channel >= kAudioChannels || step < 0 || step >= kSteps) return;
    note = clamp(note, kNoteMin, kNoteMax);
    patternNotes[pattern.activeGroup][pattern.activePreset][channel][step] = (uint8_t)note;
  }

  void auditionLane() {
    const int ch = pattern.activeChannel;
    audioConfig.enabled = true;
    audioConfig.soundOn = true;
    audioEngine.triggerOne((uint8_t)noteEditStep, ch, false, getNote(ch, noteEditStep),
                           audioConfig.voices[ch]);
  }

  void setSend(int channel, int which, float value) {
    if (channel < 0 || channel >= kAudioChannels) return;
    value = clamp(value, 0.f, 1.f);
    if (which == 0) audioConfig.send1[channel] = value;
    else audioConfig.send2[channel] = value;
  }

  float getSend(int channel, int which) const {
    if (channel < 0 || channel >= kAudioChannels) return 0.f;
    return which == 0 ? audioConfig.send1[channel] : audioConfig.send2[channel];
  }

  void gridPress(int channel, int step) {
    if (channel < 0 || channel >= kAudioChannels || step < 0 || step >= kSteps) return;
    setActiveLane(channel);
    noteEditStep = step;
    uint8_t& cell = pattern.cave[pattern.activeGroup][pattern.activePreset][channel][step];
    dragValue = cycleStepValue(cell, pattern.stepTypeMode != 0);
    cell = dragValue;
    memset(dragVisited, 0, sizeof(dragVisited));
    dragVisited[channel][step] = true;
    isDragging = true;
  }

  void gridHover(int channel, int step) {
    if (!isDragging) return;
    if (channel < 0 || channel >= kAudioChannels || step < 0 || step >= kSteps) return;
    if (dragVisited[channel][step]) return;
    pattern.cave[pattern.activeGroup][pattern.activePreset][channel][step] = dragValue;
    dragVisited[channel][step] = true;
  }

  void gridRightClick(int channel, int step) {
    if (channel < 0 || channel >= kAudioChannels || step < 0 || step >= kSteps) return;
    setActiveLane(channel);
    noteEditStep = step;
    pattern.cave[pattern.activeGroup][pattern.activePreset][channel][step] = kStepOff;
  }

  void clearPendingFires() {
    for (int c = 0; c < kAudioChannels; c++) delayedFire[c] = DelayedLaneFire();
  }

  void triggerLaneNow(int c, bool gate, uint8_t step, uint8_t note) {
    outputs[GATE_OUTPUTS + c].setVoltage(10.f);
    gateIsTrigger[c] = !gate;
    gateHold[c] = gate;
    gatePulse[c] = gate ? 0.f : 0.010f;
    audioEngine.triggerOne(step, c, gate, note, audioConfig.voices[c]);
  }

  void clearGates() {
    clearPendingFires();
    for (int c = 0; c < kAudioChannels; c++) {
      outputs[GATE_OUTPUTS + c].setVoltage(0.f);
      gatePulse[c] = 0.f;
      gateIsTrigger[c] = false;
      gateHold[c] = false;
    }
    outputs[CLOCK_OUTPUT].setVoltage(0.f);
    masterClockPulse = 0.f;
  }

  void process(const ProcessArgs& args) override {
    applyEsp32Result();
    if (args.sampleRate != lastSampleRate) {
      lastSampleRate = args.sampleRate;
      audioEngine.setSampleRate((uint32_t)std::round(args.sampleRate));
    }

    const int bpm = clamp((int)std::lround(params[BPM_PARAM].getValue()), 20, 600);
    pattern.bpm = (uint16_t)bpm;

    if (runTrigger.process(params[RUN_PARAM].getValue())) {
      running = !running;
      if (running) {
        currentStep = -1;
        phase = 0.0;
        stepCount = 0;
        if (track.enabled && track.count > 0) syncActiveToTrack();
      } else {
        // Let audio release tails ring while stopped (render still runs).
        clearGates();
      }
    }
    lights[RUN_LIGHT].setBrightness(running ? 1.f : 0.f);

    // Reset input: restart at step 0 and emit a 20 ms reset output pulse.
    if (resetTrigger.process(inputs[RESET_INPUT].getVoltage())) {
      currentStep = -1;
      phase = 0.0;
      stepCount = 0;
      clearGates();
      resetPulse = 0.020f;
    }
    if (resetPulse > 0.f) {
      outputs[RESET_OUTPUT].setVoltage(10.f);
      resetPulse -= args.sampleTime;
      if (resetPulse <= 0.f) {
        resetPulse = 0.f;
        outputs[RESET_OUTPUT].setVoltage(0.f);
      }
    } else {
      outputs[RESET_OUTPUT].setVoltage(0.f);
    }

    const double stepSeconds = 60.0 / (double)std::max(20, bpm) / 4.0;
    if (!running) {
      for (int c = 0; c < kAudioChannels; c++) {
        outputs[GATE_OUTPUTS + c].setVoltage(0.f);
        gatePulse[c] = 0.f;
        gateIsTrigger[c] = false;
        gateHold[c] = false;
        delayedFire[c] = DelayedLaneFire();
      }
      outputs[CLOCK_OUTPUT].setVoltage(0.f);
      masterClockPulse = 0.f;
    } else {
      const bool externalClock = inputs[CLK_INPUT].isConnected();
      bool advance = false;
      if (externalClock) {
        if (clockTrigger.process(inputs[CLK_INPUT].getVoltage())) {
          advance = true;
          phase = 0.0;
        }
      } else {
        phase += (double)args.sampleTime;
        if (phase >= stepSeconds) {
          phase -= stepSeconds;
          if (phase >= stepSeconds) phase = 0.0;
          advance = true;
        }
      }

      if (advance) {
        currentStep = (currentStep + 1) % kSteps;
        bool stopAtEnd = false;
        if (currentStep == 0 && stepCount > 0) {
          stopAtEnd = advancePlaybackCycle();
        }
        if (stopAtEnd) {
          running = false;
          currentStep = -1;
          phase = 0.0;
          stepCount = 0;
          clearGates();
        } else {
          // Fresh step: clear the delayed-fire queue from the previous step.
          clearPendingFires();
          const int g = pattern.activeGroup;
          const int pr = pattern.activePreset;
          for (int c = 0; c < kAudioChannels; c++) {
            uint8_t value = pattern.cave[g][pr][c][currentStep];
            if (value != kStepOff && pattern.unmuted[c]) {
              const uint8_t chance = std::min<uint8_t>(100, pattern.prob[g][pr][c]);
              if (chance == 0) {
                value = kStepOff;
              } else if (chance < 100) {
                probRng ^= probRng << 13;
                probRng ^= probRng >> 17;
                probRng ^= probRng << 5;
                if ((probRng % 100u) >= chance) value = kStepOff;
              }
            }
            if (!pattern.unmuted[c] || value == kStepOff) {
              outputs[GATE_OUTPUTS + c].setVoltage(0.f);
              gateIsTrigger[c] = false;
              gatePulse[c] = 0.f;
              gateHold[c] = false;
              continue;
            }

            int swingPct = pattern.swingGlobalMode
                               ? (int)pattern.swingAmount[c]
                               : (int)pattern.swing[g][pr][c][currentStep];
            if (pattern.grooveChannel[g][pr][c]) {
              const int groove = (int)pattern.groove[g][pr][c][currentStep];
              const int lo = std::min(swingPct, groove);
              const int hi = std::max(swingPct, groove);
              if (hi > lo) {
                grooveRng ^= grooveRng << 13;
                grooveRng ^= grooveRng >> 17;
                grooveRng ^= grooveRng << 5;
                swingPct = lo + (int)(grooveRng % (uint32_t)(hi - lo + 1));
              }
            }
            swingPct = clamp(swingPct, -50, 50);
            const bool gate = value == kStepGate;
            const bool keepHeldGate = gate && gateHold[c];
            const uint8_t note = getNote(c, currentStep);
            const double offsetSeconds = ((double)swingPct / 100.0) * stepSeconds;
            if (offsetSeconds <= 0.0) {
              triggerLaneNow(c, gate, (uint8_t)currentStep, note);
            } else {
              DelayedLaneFire& fire = delayedFire[c];
              fire.active = true;
              fire.gate = gate;
              fire.step = (uint8_t)currentStep;
              fire.note = note;
              fire.delay = (float)offsetSeconds;
              if (!keepHeldGate) {
                // Release only when the previous step was not already holding
                // this lane. Consecutive Hold steps stay continuously high.
                outputs[GATE_OUTPUTS + c].setVoltage(0.f);
                gateIsTrigger[c] = false;
                gatePulse[c] = 0.f;
                gateHold[c] = false;
              }
            }
          }

          masterClockPulse = 0.002f;
          outputs[CLOCK_OUTPUT].setVoltage(10.f);
          stepCount++;
        }
      }

      // Positive swing/groove offsets: trigger each lane at its scheduled time.
      for (int c = 0; c < kAudioChannels; c++) {
        DelayedLaneFire& fire = delayedFire[c];
        if (!fire.active) continue;
        fire.delay -= args.sampleTime;
        if (fire.delay <= 0.f) {
          const DelayedLaneFire due = fire;
          fire = DelayedLaneFire();
          triggerLaneNow(c, due.gate, due.step, due.note);
        }
      }

      for (int c = 0; c < kAudioChannels; c++) {
        if (gatePulse[c] > 0.f) {
          gatePulse[c] -= args.sampleTime;
          if (gatePulse[c] <= 0.f) {
            gatePulse[c] = 0.f;
            if (gateIsTrigger[c]) {
              outputs[GATE_OUTPUTS + c].setVoltage(0.f);
              gateIsTrigger[c] = false;
            }
          }
        }
      }

      if (masterClockPulse > 0.f) {
        masterClockPulse -= args.sampleTime;
        if (masterClockPulse <= 0.f) {
          masterClockPulse = 0.f;
          outputs[CLOCK_OUTPUT].setVoltage(0.f);
        }
      }
    }

    // Audio render runs even while stopped so Audition and release tails work.
    audioConfig.enabled = true;
    audioConfig.soundOn = true;
    int16_t stereo[2] = {0, 0};
    audioEngine.render(stereo, 1, audioConfig);
    const float l = (float)stereo[0] / 32768.f;
    const float r = (float)stereo[1] / 32768.f;
    outputs[OUT1_OUTPUT].setVoltage(l * 5.f);
    outputs[OUT2_OUTPUT].setVoltage(r * 5.f);
    meterL = std::max(std::fabs(l), meterL * 0.92f);
    meterR = std::max(std::fabs(r), meterR * 0.92f);
  }

  json_t* dataToJson() override {
    json_t* rootJ = json_object();
    json_object_set_new(rootJ, "format", json_string("cavian-pattern-v2"));

    VecSink sink;
    if (encodeCanonical(pattern, sink) > 0) {
      const std::string hex = bytesToHex(sink.bytes);
      json_object_set_new(rootJ, "patternHex", json_string(hex.c_str()));
    }

    std::vector<uint8_t> noteBytes(kGroups * kPresets * kChannels * kSteps);
    size_t ni = 0;
    for (int g = 0; g < kGroups; g++)
      for (int p = 0; p < kPresets; p++)
        for (int c = 0; c < kChannels; c++)
          for (int s = 0; s < kSteps; s++) noteBytes[ni++] = patternNotes[g][p][c][s];
    json_object_set_new(rootJ, "notesHex", json_string(bytesToHex(noteBytes).c_str()));

    json_t* voicesJ = json_array();
    for (int c = 0; c < kAudioChannels; c++) {
      json_array_append_new(voicesJ, json_string(audioVoiceName(audioConfig.voices[c])));
    }
    json_object_set_new(rootJ, "voices", voicesJ);

    json_t* send1J = json_array();
    json_t* send2J = json_array();
    for (int c = 0; c < kAudioChannels; c++) {
      json_array_append_new(send1J, json_real(audioConfig.send1[c]));
      json_array_append_new(send2J, json_real(audioConfig.send2[c]));
    }
    json_object_set_new(rootJ, "send1", send1J);
    json_object_set_new(rootJ, "send2", send2J);
    json_object_set_new(rootJ, "esp32Host", json_string(esp32Host.c_str()));

    json_object_set_new(rootJ, "trackEnabled", json_boolean(track.enabled));
    json_object_set_new(rootJ, "trackLoopAll", json_boolean(track.loopAll));
    json_object_set_new(rootJ, "trackIndex", json_integer(track.index));
    json_object_set_new(rootJ, "trackPass", json_integer(track.pass));
    json_t* trackPartsJ = json_array();
    for (uint16_t i = 0; i < track.count; i++) {
      json_t* partJ = json_object();
      json_object_set_new(partJ, "g", json_integer(track.parts[i].group));
      json_object_set_new(partJ, "p", json_integer(track.parts[i].preset));
      json_object_set_new(partJ, "repeat", json_integer(track.parts[i].repeat));
      json_array_append_new(trackPartsJ, partJ);
    }
    json_object_set_new(rootJ, "trackParts", trackPartsJ);
    return rootJ;
  }

  void dataFromJson(json_t* rootJ) override {
    json_t* patternJ = json_object_get(rootJ, "patternHex");
    if (patternJ && json_is_string(patternJ)) {
      std::vector<uint8_t> bytes;
      if (hexToBytes(json_string_value(patternJ), bytes)) {
        Pattern loaded;
        const DecodeResult res = decodePattern(bytes.data(), bytes.size(), loaded);
        if (res.ok) pattern = loaded;
      }
    }

    for (int g = 0; g < kGroups; g++)
      for (int p = 0; p < kPresets; p++)
        for (int c = 0; c < kChannels; c++)
          for (int s = 0; s < kSteps; s++) patternNotes[g][p][c][s] = 60;

    bool notesLoaded = false;
    json_t* notesJ = json_object_get(rootJ, "notesHex");
    if (notesJ && json_is_string(notesJ)) {
      std::vector<uint8_t> bytes;
      if (hexToBytes(json_string_value(notesJ), bytes) &&
          bytes.size() == kGroups * kPresets * kChannels * kSteps) {
        size_t ni = 0;
        for (int g = 0; g < kGroups; g++)
          for (int p = 0; p < kPresets; p++)
            for (int c = 0; c < kChannels; c++)
              for (int s = 0; s < kSteps; s++)
                patternNotes[g][p][c][s] = (uint8_t)clamp((int)bytes[ni++], kNoteMin, kNoteMax);
        notesLoaded = true;
      }
    }

    // v2.0/v2.1 patches saved an 8x8 "notes" array instead of notesHex.
    // Migrate it by copying those lane notes into every bank/pattern.
    if (!notesLoaded) {
      json_t* legacy = json_object_get(rootJ, "notes");
      if (legacy && json_is_array(legacy)) {
        uint8_t legacyNotes[kChannels][kSteps];
        for (int c = 0; c < kChannels; c++)
          for (int s = 0; s < kSteps; s++) legacyNotes[c][s] = 60;
        for (int c = 0; c < kAudioChannels; c++) {
          json_t* row = json_array_get(legacy, c);
          if (!row || !json_is_array(row)) continue;
          for (int s = 0; s < kSteps; s++) {
            json_t* v = json_array_get(row, s);
            if (v && json_is_integer(v)) {
              legacyNotes[c][s] = (uint8_t)clamp((int)json_integer_value(v), kNoteMin, kNoteMax);
            }
          }
        }
        for (int g = 0; g < kGroups; g++)
          for (int p = 0; p < kPresets; p++)
            for (int c = 0; c < kChannels; c++)
              for (int s = 0; s < kSteps; s++)
                patternNotes[g][p][c][s] = legacyNotes[c][s];
      }
    }

    json_t* voicesJ = json_object_get(rootJ, "voices");
    if (voicesJ && json_is_array(voicesJ)) {
      for (int c = 0; c < kAudioChannels; c++) {
        json_t* v = json_array_get(voicesJ, c);
        if (v && json_is_string(v)) {
          AudioVoice voice;
          if (parseAudioVoiceName(json_string_value(v), &voice)) audioConfig.voices[c] = voice;
        }
      }
    }

    // Sends: fall back to the default split routing if absent.
    HostAudioConfig defaults = defaultHostAudioConfig();
    for (int c = 0; c < kAudioChannels; c++) {
      audioConfig.send1[c] = defaults.send1[c];
      audioConfig.send2[c] = defaults.send2[c];
    }
    json_t* s1 = json_object_get(rootJ, "send1");
    json_t* s2 = json_object_get(rootJ, "send2");
    if (s1 && json_is_array(s1)) {
      for (int c = 0; c < kAudioChannels; c++) {
        json_t* v = json_array_get(s1, c);
        if (v && json_is_number(v)) audioConfig.send1[c] = clamp((float)json_number_value(v), 0.f, 1.f);
      }
    }
    if (s2 && json_is_array(s2)) {
      for (int c = 0; c < kAudioChannels; c++) {
        json_t* v = json_array_get(s2, c);
        if (v && json_is_number(v)) audioConfig.send2[c] = clamp((float)json_number_value(v), 0.f, 1.f);
      }
    }

    json_t* hostJ = json_object_get(rootJ, "esp32Host");
    if (hostJ && json_is_string(hostJ)) setEsp32Host(json_string_value(hostJ));
    else setEsp32Host("cavian.local");

    track.clear();
    json_t* tEnabledJ = json_object_get(rootJ, "trackEnabled");
    json_t* tLoopAllJ = json_object_get(rootJ, "trackLoopAll");
    json_t* tIndexJ = json_object_get(rootJ, "trackIndex");
    json_t* tPassJ = json_object_get(rootJ, "trackPass");
    if (tEnabledJ && json_is_boolean(tEnabledJ)) track.enabled = json_boolean_value(tEnabledJ);
    if (tLoopAllJ && json_is_boolean(tLoopAllJ)) track.loopAll = json_boolean_value(tLoopAllJ);
    if (tIndexJ && json_is_integer(tIndexJ)) track.index = (uint16_t)clamp((int)json_integer_value(tIndexJ), 0, 65535);
    if (tPassJ && json_is_integer(tPassJ)) track.pass = (uint16_t)clamp((int)json_integer_value(tPassJ), 0, 65535);
    json_t* partsJ = json_object_get(rootJ, "trackParts");
    if (partsJ && json_is_array(partsJ)) {
      const size_t n = std::min<size_t>(kMaxTrackParts, json_array_size(partsJ));
      for (size_t i = 0; i < n; i++) {
        json_t* partJ = json_array_get(partsJ, i);
        if (!partJ || !json_is_object(partJ)) continue;
        json_t* gJ = json_object_get(partJ, "g");
        json_t* pJ = json_object_get(partJ, "p");
        json_t* rJ = json_object_get(partJ, "repeat");
        TrackPart part;
        const int gv = gJ && json_is_integer(gJ) ? (int)json_integer_value(gJ) : 0;
        const int pv = pJ && json_is_integer(pJ) ? (int)json_integer_value(pJ) : 0;
        part.group = (uint8_t)(((gv % kGroups) + kGroups) % kGroups);
        part.preset = (uint8_t)(((pv % kPresets) + kPresets) % kPresets);
        part.repeat = (uint16_t)clamp(rJ && json_is_integer(rJ) ? (int)json_integer_value(rJ) : 1, 1, (int)kMaxTrackRepeat);
        track.parts[track.count++] = part;
      }
    }
    track.clamp();
    if (track.enabled && track.count > 0) {
      pattern.activeGroup = track.parts[track.index].group;
      pattern.activePreset = track.parts[track.index].preset;
    }

    // Transport starts paused; pattern and params are restored.
    running = false;
    currentStep = -1;
    noteEditStep = 0;
    phase = 0.0;
    stepCount = 0;
    clearGates();
    audioEngine.silence();
    audioConfig.enabled = true;
    audioConfig.soundOn = true;
    syncParamsFromPattern();
  }
};

struct StatusLed : Widget {
  CavianLaneShift* module = nullptr;
  void draw(const DrawArgs& args) override {
    const bool on = module && module->running;
    const float cx = box.size.x * 0.5f;
    const float cy = box.size.y * 0.5f;
    const float r = mm(0.95f);
    if (on) {
      nvgBeginPath(args.vg);
      nvgCircle(args.vg, cx, cy, r * 2.1f);
      nvgFillColor(args.vg, nvgRGBA(215, 242, 74, 40));
      nvgFill(args.vg);
    }
    nvgBeginPath(args.vg);
    nvgCircle(args.vg, cx, cy, r);
    nvgFillColor(args.vg, on ? kAccent : nvgRGBA(40, 48, 29, 255));
    nvgFill(args.vg);
    nvgStrokeColor(args.vg, on ? nvgRGBA(241, 255, 157, 255) : nvgRGBA(69, 82, 49, 255));
    nvgStrokeWidth(args.vg, 1.f);
    nvgStroke(args.vg);
  }
};

struct PatternSelector : Widget {
  CavianLaneShift* module = nullptr;

  void onButton(const event::Button& e) override {
    if (!module) return;
    if (e.action != GLFW_PRESS || e.button != GLFW_MOUSE_BUTTON_LEFT) return;
    e.consume(this);
    CavianLaneShift* m = module;
    ui::Menu* menu = createMenu();
    menu->addChild(createMenuLabel("BANK · PATTERN"));
    for (int b = 0; b < kGroups; b++) {
      const bool currentBank = (m->pattern.activeGroup == b);
      menu->addChild(createSubmenuItem(string::f("Bank %d", b + 1), currentBank ? "*" : "",
                                       [=](ui::Menu* sub) {
        for (int p = 0; p < kPresets; p++) {
          const bool current = currentBank && (m->pattern.activePreset == p);
          sub->addChild(createMenuItem(string::f("Pattern %d  ·  B%d·P%d", p + 1, b + 1, p + 1),
                                       current ? "*" : "", [=]() {
            m->selectPattern(b, p);
          }));
        }
      }));
    }
  }

  void draw(const DrawArgs& args) override {
    const float w = box.size.x;
    const float h = box.size.y;
    const float wm = w / mm(1.f);
    const float hm = h / mm(1.f);

    nvgBeginPath(args.vg);
    nvgRoundedRect(args.vg, 0, 0, w, h, mm(1.1f));
    nvgFillColor(args.vg, nvgRGBA(19, 25, 30, 255));
    nvgFill(args.vg);
    nvgStrokeColor(args.vg, kLine);
    nvgStrokeWidth(args.vg, 1.f);
    nvgStroke(args.vg);

    const int bank = module ? module->pattern.activeGroup : 0;
    const int pat = module ? module->pattern.activePreset : 0;

    // Mini 8x8 bank/pattern matrix icon.
    const float ix = mm(1.5f);
    const float iy = h * 0.5f - mm(1.8f);
    const float total = mm(3.6f);
    const float pitch = total / 8.f;
    const float cell = pitch * 0.68f;
    for (int b = 0; b < 8; b++) {
      for (int p = 0; p < 8; p++) {
        nvgBeginPath(args.vg);
        nvgRoundedRect(args.vg, ix + p * pitch, iy + b * pitch, cell, cell, 0.5f);
        const bool sel = (b == bank && p == pat);
        nvgFillColor(args.vg, sel ? kAccent : nvgRGBA(82, 94, 104, 130));
        nvgFill(args.vg);
      }
    }

    drawText(args.vg, Face::Mono, 5.9f, 1.6f, "BANK · PATTERN", 5.2f, kMuted, NVG_ALIGN_LEFT);
    drawText(args.vg, Face::Cond, 5.9f, hm * 0.67f, string::f("B%d · P%d", bank + 1, pat + 1),
             12.0f, kInk, NVG_ALIGN_LEFT);

    // Chevron.
    const float ax = mm(wm - 2.2f);
    const float ay = h * 0.5f;
    nvgBeginPath(args.vg);
    nvgMoveTo(args.vg, ax - mm(0.8f), ay - mm(0.35f));
    nvgLineTo(args.vg, ax, ay + mm(0.55f));
    nvgLineTo(args.vg, ax + mm(0.8f), ay - mm(0.35f));
    nvgStrokeColor(args.vg, kAccent);
    nvgStrokeWidth(args.vg, 1.4f);
    nvgStroke(args.vg);
  }
};

// ---------------------------------------------------------------------------
// Panel labels (NanoVG; Rack's SVG renderer does not render <text>)
// ---------------------------------------------------------------------------

struct PanelLabels : Widget {
  void draw(const DrawArgs& args) override {
    // Hardware-style two-bar mark + condensed wordmark.
    nvgBeginPath(args.vg);
    nvgRoundedRect(args.vg, mm(10.6f), mm(1.7f), mm(6.2f), mm(1.05f), 1.5f);
    nvgFillColor(args.vg, kAccent);
    nvgFill(args.vg);
    nvgBeginPath(args.vg);
    nvgRoundedRect(args.vg, mm(10.6f), mm(3.05f), mm(3.7f), mm(1.05f), 1.5f);
    nvgFillColor(args.vg, kInk);
    nvgFill(args.vg);

    drawText(args.vg, Face::Cond, 10.5f, 6.45f, "CAVIAN", 14.0f, kInk, NVG_ALIGN_LEFT);
    drawText(args.vg, Face::Cond, 28.6f, 6.45f, "LANESHIFT", 14.0f, kAccent, NVG_ALIGN_LEFT);
    drawText(args.vg, Face::Mono, 109.0f, 3.6f, "YOURMODULESMAYVARY", 5.6f, kMuted, NVG_ALIGN_RIGHT);
    drawText(args.vg, Face::Mono, 109.0f, 6.3f, "@yourmodulesmayvary", 5.0f, kMuted, NVG_ALIGN_RIGHT);

    // Header control labels.
    drawText(args.vg, Face::Cond, 58.0f, 18.4f, "BPM", 6.5f, kMuted, NVG_ALIGN_CENTER);
    drawText(args.vg, Face::Cond, 75.2f, 18.4f, "RUN", 6.5f, kMuted, NVG_ALIGN_CENTER);

    // Sequencer header / step numbers.
    drawText(args.vg, Face::Cond, 4.8f, 21.3f, "SEQ", 6.2f, kMuted, NVG_ALIGN_LEFT);
    for (int s = 0; s < kSteps; s++) {
      drawText(args.vg, Face::Mono, kGridX + (s + 0.5f) * kCell, 21.3f, std::to_string(s + 1),
               5.4f, kMuted, NVG_ALIGN_CENTER);
    }
    drawText(args.vg, Face::Cond, 86.2f, 21.3f, "LANE EDIT", 6.2f, kMuted, NVG_ALIGN_LEFT);

    // Hardware-style connected pill labels + color-coded jacks.
    static const char* kRow1[] = {"CLK IN", "RESET IN", "CLK OUT", "RESET OUT", "OUT 1", "OUT 2"};
    static const float kRow1X[] = {11.0f, 31.0f, 51.0f, 71.0f, 91.0f, 111.0f};
    const NVGcolor kRow1Col[] = {kRose, kYellow, kCyan, kGreen, kAccent, kAudio};
    for (int i = 0; i < 6; i++) {
      NVGcolor border = kRow1Col[i];
      border.a = 0.75f;
      drawPill(args.vg, kRow1X[i], 101.8f, 11.2f, 3.0f, kRow1[i], 6.8f, kRow1Col[i], border);
    }
    for (int i = 0; i < 8; i++) {
      NVGcolor border = kGate;
      border.a = 0.78f;
      drawPill(args.vg, 12.0f + 13.6f * i, 114.5f, 8.2f, 2.8f, string::f("GATE %d", i + 1),
               6.0f, kGate, border);
    }
  }
};

// ---------------------------------------------------------------------------
// Sequencer grid + lane gutter
// ---------------------------------------------------------------------------

struct StepCell : Widget {
  CavianLaneShift* module = nullptr;
  int row = 0;
  int col = 0;

  void onButton(const event::Button& e) override {
    if (!module) return;
    if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_RIGHT) {
      module->gridRightClick(row, col);
      e.consume(this);
      return;
    }
    if (e.action != GLFW_PRESS || e.button != GLFW_MOUSE_BUTTON_LEFT) {
      Widget::onButton(e);
      return;
    }
    module->gridPress(row, col);
    APP->event->setDraggedWidget(this, GLFW_MOUSE_BUTTON_LEFT);
    e.consume(this);
  }

  void onDragHover(const event::DragHover& e) override {
    if (!module) return;
    module->gridHover(row, col);
    e.consume(this);
  }

  void onDragEnd(const event::DragEnd& e) override {
    if (!module) return;
    module->isDragging = false;
    memset(module->dragVisited, 0, sizeof(module->dragVisited));
    e.consume(this);
  }
};

struct StepGrid : Widget {
  CavianLaneShift* module = nullptr;

  void draw(const DrawArgs& args) override {
    static const uint8_t kPreview[8][8] = {
        {1, 0, 0, 0, 1, 0, 0, 0},
        {0, 0, 1, 0, 0, 0, 1, 0},
        {0, 0, 0, 0, 0, 0, 1, 0},
        {1, 0, 1, 0, 1, 0, 1, 0},
        {0, 0, 9, 0, 0, 0, 9, 0},
        {0, 0, 0, 0, 0, 0, 0, 1},
        {0, 0, 0, 9, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 1, 0, 0}};
    const int activeChannel = module ? module->pattern.activeChannel : 0;
    const float cell = mm(kCell);
    const int activeStep = module ? (((module->currentStep % kSteps) + kSteps) % kSteps) : -1;

    nvgBeginPath(args.vg);
    nvgRect(args.vg, 0, activeChannel * cell, box.size.x, cell);
    nvgFillColor(args.vg, nvgRGBA(215, 242, 74, 14));
    nvgFill(args.vg);

    for (int r = 0; r < kAudioChannels; r++) {
      for (int s = 0; s < kSteps; s++) {
        const float x = s * cell;
        const float y = r * cell;
        const float pad = 2.0f;
        const uint8_t value = module
                                  ? module->pattern.cave[module->pattern.activeGroup]
                                                    [module->pattern.activePreset][r][s]
                                  : kPreview[r][s];
        const bool unmuted = module ? module->pattern.unmuted[r] != 0 : true;

        NVGcolor fill = kOff;
        if (!unmuted) fill = nvgRGBA(18, 20, 22, 255);
        else if (value == kStepTrigger) fill = nvgRGBA(236, 231, 220, 255);
        else if (value == kStepGate) fill = kGate;

        nvgBeginPath(args.vg);
        nvgRoundedRect(args.vg, x + pad, y + pad, cell - pad * 2, cell - pad * 2, 2.1f);
        nvgFillColor(args.vg, fill);
        nvgFill(args.vg);

        if (value == kStepOff) {
          nvgStrokeColor(args.vg, kLine);
          nvgStrokeWidth(args.vg, 1.f);
          nvgStroke(args.vg);
        }
        if (module && module->running && s == activeStep) {
          nvgBeginPath(args.vg);
          nvgRoundedRect(args.vg, x + pad - 1.f, y + pad - 1.f, cell - pad * 2 + 2.f,
                         cell - pad * 2 + 2.f, 3.f);
          nvgStrokeColor(args.vg, kAccent);
          nvgStrokeWidth(args.vg, 1.5f);
          nvgStroke(args.vg);
        }
        if (r == activeChannel && value == kStepGate) {
          nvgBeginPath(args.vg);
          nvgCircle(args.vg, x + cell * 0.5f, y + cell * 0.5f, 2.2f);
          nvgFillColor(args.vg, nvgRGBA(42, 24, 2, 180));
          nvgFill(args.vg);
        }
      }
    }
  }
};

struct LaneGutter : Widget {
  CavianLaneShift* module = nullptr;
  int lane = 0;

  void onButton(const event::Button& e) override {
    if (!module) return;
    if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT) {
      const float muteX = box.size.x - mm(3.2f);
      if (e.pos.x >= muteX) {
        module->toggleMute(lane);
      } else {
        module->setActiveLane(lane);
      }
      e.consume(this);
      return;
    }
    if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_RIGHT) {
      module->toggleMute(lane);
      e.consume(this);
      return;
    }
    Widget::onButton(e);
  }

  void draw(const DrawArgs& args) override {
    const bool active = module ? (module->pattern.activeChannel == lane) : (lane == 0);
    const bool muted = module ? !module->pattern.unmuted[lane] : false;
    const float w = box.size.x;
    const float h = box.size.y;

    if (active) {
      nvgBeginPath(args.vg);
      nvgRoundedRect(args.vg, 0.8f, 1.2f, w - 1.6f, h - 2.4f, 2.2f);
      nvgFillColor(args.vg, nvgRGBA(215, 242, 74, 24));
      nvgFill(args.vg);
      nvgStrokeColor(args.vg, nvgRGBA(215, 242, 74, 150));
      nvgStrokeWidth(args.vg, 1.f);
      nvgStroke(args.vg);
    }

    drawText(args.vg, Face::Cond, 2.2f, h / mm(1.f) * 0.5f, string::f("CH%d", lane + 1), 9.5f,
             muted ? kDim : (active ? kAccent : kInk), NVG_ALIGN_LEFT);

    // Mute button.
    const float mx = w - mm(2.2f);
    const float my = h * 0.5f;
    nvgBeginPath(args.vg);
    nvgCircle(args.vg, mx, my, 2.5f);
    nvgFillColor(args.vg, muted ? nvgRGBA(255, 100, 100, 55) : nvgRGBA(255, 255, 255, 10));
    nvgFill(args.vg);
    nvgStrokeColor(args.vg, muted ? kDanger : kLine);
    nvgStrokeWidth(args.vg, 1.f);
    nvgStroke(args.vg);
    if (muted) {
      nvgBeginPath(args.vg);
      nvgMoveTo(args.vg, mx - 1.3f, my - 1.3f);
      nvgLineTo(args.vg, mx + 1.3f, my + 1.3f);
      nvgStrokeColor(args.vg, kDanger);
      nvgStrokeWidth(args.vg, 1.2f);
      nvgStroke(args.vg);
    }
  }
};

// ---------------------------------------------------------------------------
// Main status display (under the grid)
// ---------------------------------------------------------------------------

struct MainStatus : Widget {
  CavianLaneShift* module = nullptr;

  void draw(const DrawArgs& args) override {
    std::string line1, line2;
    bool running = false;
    if (module) {
      const Pattern& p = module->pattern;
      const int ch = p.activeChannel;
      const int step = module->noteEditStep;
      running = module->running;
      line1 = string::f("%s  %d BPM  B%d·P%d  CH%d", running ? "RUN" : "STOP", p.bpm,
                        p.activeGroup + 1, p.activePreset + 1, ch + 1);
      if (module->track.enabled && module->track.count > 0) {
        const int ti = clamp((int)module->track.index, 0, (int)module->track.count - 1);
        const int rep = std::max(1, (int)module->track.parts[ti].repeat);
        const int pp = clamp((int)module->track.pass + 1, 1, rep);
        line1 += string::f("  TRK %d/%d×%d p%d/%d", ti + 1, (int)module->track.count, rep, pp, rep);
      }
      line2 = string::f("STEP %d/8  %s  %s  S1 %d  S2 %d", step + 1,
                        noteName(module->getNote(ch, step)).c_str(),
                        voiceDisplayName(module->audioConfig.voices[ch]),
                        (int)std::lround(module->audioConfig.send1[ch] * 100.f),
                        (int)std::lround(module->audioConfig.send2[ch] * 100.f));
    } else {
      line1 = "STOP  124 BPM  B1·P1  CH1";
      line2 = "STEP 1/8  C4  Kick  S1 80  S2 0";
    }
    const float wmm = box.size.x / mm(1.f);
    const float hmm = box.size.y / mm(1.f);
    drawText(args.vg, Face::Mono, 1.6f, hmm * 0.30f, line1, 6.8f,
             running ? kAccent : kMuted, NVG_ALIGN_LEFT);
    drawText(args.vg, Face::Mono, 1.6f, hmm * 0.72f, line2, 6.4f, kInk, NVG_ALIGN_LEFT);
    const bool busy = module && module->esp32Sync.busy();
    const bool linked = module && module->esp32Sync.connected();
    const NVGcolor linkColor = busy ? kGate : (linked ? kGreen : kDim);
    drawText(args.vg, Face::Mono, wmm - 1.6f, hmm * 0.30f, "ESP", 5.2f, linkColor, NVG_ALIGN_RIGHT);
    nvgBeginPath(args.vg);
    nvgCircle(args.vg, mm(wmm - 8.1f), mm(hmm * 0.30f), mm(0.55f));
    nvgFillColor(args.vg, linkColor);
    nvgFill(args.vg);
  }
};

// ---------------------------------------------------------------------------
// Lane editor widgets
// ---------------------------------------------------------------------------

struct VoiceButton : Widget {
  CavianLaneShift* module = nullptr;

  void onButton(const event::Button& e) override {
    if (!module) return;
    if (e.action != GLFW_PRESS || e.button != GLFW_MOUSE_BUTTON_LEFT) return;
    e.consume(this);

    const int lane = module->pattern.activeChannel;
    CavianLaneShift* m = module;
    ui::Menu* menu = createMenu();
    menu->addChild(createMenuLabel(string::f("Lane %d voice", lane + 1)));

    auto addGroup = [&](const char* title, int lo, int hi) {
      menu->addChild(createSubmenuItem(title, "", [=](ui::Menu* sub) {
        for (int i = lo; i <= hi; i++) {
          const AudioVoice v = (AudioVoice)i;
          const bool current = (m->audioConfig.voices[lane] == v);
          sub->addChild(createMenuItem(voiceDisplayName(v), current ? "*" : "", [=]() {
            m->audioConfig.voices[lane] = v;
          }));
        }
      }));
    };
    addGroup("Drums", 0, 17);
    addGroup("Synth / Keys / Bass", 18, 31);
    addGroup("FX", 32, 34);
  }

  void draw(const DrawArgs& args) override {
    const float w = box.size.x;
    const float h = box.size.y;
    nvgBeginPath(args.vg);
    nvgRoundedRect(args.vg, 0, 0, w, h, 3.f);
    nvgFillColor(args.vg, nvgRGBA(26, 33, 39, 255));
    nvgFill(args.vg);
    nvgStrokeColor(args.vg, kLine);
    nvgStrokeWidth(args.vg, 1.f);
    nvgStroke(args.vg);

    std::string label = "Kick";
    if (module) {
      const int ch = module->pattern.activeChannel;
      label = voiceDisplayName(module->audioConfig.voices[ch]);
    }
    nvgFillColor(args.vg, kInk);
    auto vf = faceFont(Face::Cond);
    nvgFontFaceId(args.vg, vf->handle);
    nvgFontSize(args.vg, 11.5f);
    nvgTextAlign(args.vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgText(args.vg, 5.f, h * 0.5f, label.c_str(), nullptr);

    // Chevron (drawn as paths; avoids relying on a Unicode glyph in Rack's UI font).
    const float ax = w - mm(2.3f);
    const float ay = h * 0.5f - mm(0.5f);
    nvgBeginPath(args.vg);
    nvgMoveTo(args.vg, ax - mm(0.9f), ay - mm(0.45f));
    nvgLineTo(args.vg, ax, ay + mm(0.55f));
    nvgLineTo(args.vg, ax + mm(0.9f), ay - mm(0.45f));
    nvgStrokeColor(args.vg, kAccent);
    nvgStrokeWidth(args.vg, 1.5f);
    nvgStroke(args.vg);
  }
};

struct LaneActionButton : Widget {
  CavianLaneShift* module = nullptr;
  int kind = 0;  // 0 = mute, 1 = audition

  void onButton(const event::Button& e) override {
    if (!module) return;
    if (e.action != GLFW_PRESS || e.button != GLFW_MOUSE_BUTTON_LEFT) return;
    if (kind == 0) module->toggleMute(module->pattern.activeChannel);
    else module->auditionLane();
    e.consume(this);
  }

  void draw(const DrawArgs& args) override {
    const float w = box.size.x;
    const float h = box.size.y;
    const bool muted = kind == 0 && module && !module->pattern.unmuted[module->pattern.activeChannel];
    nvgBeginPath(args.vg);
    nvgRoundedRect(args.vg, 0, 0, w, h, 2.8f);
    nvgFillColor(args.vg, muted ? nvgRGBA(255, 100, 100, 38) : nvgRGBA(24, 31, 36, 255));
    nvgFill(args.vg);
    nvgStrokeColor(args.vg, muted ? kDanger : kLine);
    nvgStrokeWidth(args.vg, 1.f);
    nvgStroke(args.vg);

    const char* label = kind == 0 ? (muted ? "MUTED" : "MUTE") : "AUDITION";
    drawText(args.vg, Face::Cond, w / mm(1.f) * 0.5f, h / mm(1.f) * 0.5f, label, 8.0f,
             muted ? kDanger : kInk, NVG_ALIGN_CENTER);
  }
};

struct PitchStrip : Widget {
  CavianLaneShift* module = nullptr;
  float dragAccum = 0.f;

  float barTop() const { return mm(4.8f); }
  float barBottom() const { return box.size.y - mm(0.8f); }
  float cellW() const { return box.size.x / (float)kSteps; }

  void onButton(const event::Button& e) override {
    if (!module) return;
    if (e.action != GLFW_PRESS || e.button != GLFW_MOUSE_BUTTON_LEFT) return;
    const int step = clamp((int)(e.pos.x / cellW()), 0, kSteps - 1);
    module->noteEditStep = step;
    const float top = barTop();
    const float bottom = barBottom();
    const float t = 1.f - clamp((e.pos.y - top) / std::max(1.f, bottom - top), 0.f, 1.f);
    const int note = kNoteMin + (int)std::lround(t * (kNoteMax - kNoteMin));
    module->setNote(module->pattern.activeChannel, step, note);
    dragAccum = 0.f;
    APP->event->setDraggedWidget(this, GLFW_MOUSE_BUTTON_LEFT);
    e.consume(this);
  }

  void onDragMove(const event::DragMove& e) override {
    if (!module) return;
    dragAccum += e.mouseDelta.y;
    const float pxPerStep = 4.f;
    while (dragAccum >= pxPerStep) {
      const int ch = module->pattern.activeChannel;
      module->setNote(ch, module->noteEditStep,
                      (int)module->getNote(ch, module->noteEditStep) - 1);
      dragAccum -= pxPerStep;
    }
    while (dragAccum <= -pxPerStep) {
      const int ch = module->pattern.activeChannel;
      module->setNote(ch, module->noteEditStep,
                      (int)module->getNote(ch, module->noteEditStep) + 1);
      dragAccum += pxPerStep;
    }
    e.consume(this);
  }

  void onDragEnd(const event::DragEnd& e) override {
    dragAccum = 0.f;
    e.consume(this);
  }

  void draw(const DrawArgs& args) override {
    static const int kPreviewNotes[8] = {60, 60, 64, 60, 67, 60, 64, 60};
    const int ch = module ? module->pattern.activeChannel : 0;
    const int editStep = module ? module->noteEditStep : 0;
    const float w = box.size.x;

    drawText(args.vg, Face::Cond, 1.4f, 2.3f, "NOTE", 7.0f, kAccent, NVG_ALIGN_LEFT);
    const std::string curNote = module ? noteName(module->getNote(ch, editStep))
                                       : noteName(kPreviewNotes[editStep]);
    drawText(args.vg, Face::Mono, w / mm(1.f) - 1.4f, 2.3f, curNote, 6.0f, kInk, NVG_ALIGN_RIGHT);

    const float top = barTop();
    const float bottom = barBottom();
    const float cw = cellW();
    const float gap = std::max(2.f, cw * 0.14f);
    for (int s = 0; s < kSteps; s++) {
      const float x = s * cw + gap * 0.5f;
      const float bw = cw - gap;
      nvgBeginPath(args.vg);
      nvgRoundedRect(args.vg, x, top, bw, bottom - top, 1.8f);
      nvgFillColor(args.vg, nvgRGBA(15, 20, 24, 255));
      nvgFill(args.vg);
      if (s == editStep) {
        nvgStrokeColor(args.vg, kAccent);
        nvgStrokeWidth(args.vg, 1.1f);
        nvgStroke(args.vg);
      } else {
        nvgStrokeColor(args.vg, nvgRGBA(42, 49, 56, 255));
        nvgStrokeWidth(args.vg, 0.8f);
        nvgStroke(args.vg);
      }

      const int note = module ? module->getNote(ch, s) : kPreviewNotes[s];
      const float t = (float)(note - kNoteMin) / (float)(kNoteMax - kNoteMin);
      const float fillH = std::max(2.f, (bottom - top) * t);
      nvgBeginPath(args.vg);
      nvgRoundedRect(args.vg, x + 0.7f, bottom - fillH, bw - 1.4f, fillH - 0.3f, 1.5f);
      nvgFillColor(args.vg, s == editStep ? kAccent : nvgRGBA(102, 179, 255, 170));
      nvgFill(args.vg);
    }
  }
};

struct SendKnob : Widget {
  CavianLaneShift* module = nullptr;
  int which = 0;  // 0 = send 1, 1 = send 2

  void onButton(const event::Button& e) override {
    if (!module) return;
    if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_RIGHT) {
      // Reset to hardware-style split default for this lane.
      const int ch = module->pattern.activeChannel;
      module->setSend(ch, 0, ch < 4 ? 0.8f : 0.f);
      module->setSend(ch, 1, ch >= 4 ? 0.8f : 0.f);
      e.consume(this);
      return;
    }
    if (e.action != GLFW_PRESS || e.button != GLFW_MOUSE_BUTTON_LEFT) return;
    APP->event->setDraggedWidget(this, GLFW_MOUSE_BUTTON_LEFT);
    e.consume(this);
  }

  void onDragMove(const event::DragMove& e) override {
    if (!module) return;
    const int ch = module->pattern.activeChannel;
    const float delta = -e.mouseDelta.y * 0.006f;
    module->setSend(ch, which, module->getSend(ch, which) + delta);
    e.consume(this);
  }

  void draw(const DrawArgs& args) override {
    const int ch = module ? module->pattern.activeChannel : 0;
    float value = 0.f;
    if (module) value = module->getSend(ch, which);
    else value = (which == 0) ? 0.8f : 0.f;
    const float w = box.size.x;
    const float h = box.size.y;

    drawText(args.vg, Face::Cond, w / mm(1.f) * 0.5f, 1.7f, which == 0 ? "SEND 1" : "SEND 2", 6.4f,
             which == 0 ? kAccent : kAudio, NVG_ALIGN_CENTER);

    const float cx = w * 0.5f;
    const float cy = h * 0.50f;
    const float radius = mm(2.7f);
    nvgBeginPath(args.vg);
    nvgCircle(args.vg, cx, cy, radius);
    nvgFillColor(args.vg, nvgRGBA(7, 9, 11, 255));
    nvgFill(args.vg);
    nvgStrokeColor(args.vg, kLine);
    nvgStrokeWidth(args.vg, 1.2f);
    nvgStroke(args.vg);

    // Arc value ring.
    const float a0 = -2.35619f;  // -135 deg
    const float a1 = a0 + 4.71239f * value;
    nvgBeginPath(args.vg);
    nvgArc(args.vg, cx, cy, radius - mm(0.55f), a0, a1, NVG_CW);
    nvgStrokeColor(args.vg, which == 0 ? kAccent : kAudio);
    nvgStrokeWidth(args.vg, 2.2f);
    nvgStroke(args.vg);

    // Pointer.
    nvgBeginPath(args.vg);
    nvgCircle(args.vg, cx, cy, mm(0.8f));
    nvgFillColor(args.vg, kInk);
    nvgFill(args.vg);
    const float ang = a0 + 4.71239f * value;
    nvgBeginPath(args.vg);
    nvgMoveTo(args.vg, cx + std::cos(ang) * mm(0.8f), cy + std::sin(ang) * mm(0.8f));
    nvgLineTo(args.vg, cx + std::cos(ang) * (radius - mm(0.7f)),
              cy + std::sin(ang) * (radius - mm(0.7f)));
    nvgStrokeColor(args.vg, kInk);
    nvgStrokeWidth(args.vg, 1.5f);
    nvgStroke(args.vg);

    drawText(args.vg, Face::Mono, w / mm(1.f) * 0.5f, h / mm(1.f) - 1.8f,
             string::f("%d%%", (int)std::lround(value * 100.f)), 5.8f, kInk, NVG_ALIGN_CENTER);
  }
};

struct OutputMeter : Widget {
  CavianLaneShift* module = nullptr;

  void draw(const DrawArgs& args) override {
    const float wMm = box.size.x / mm(1.f);
    const float labelW = 8.2f;
    const float barX = mm(labelW);
    const float barW = box.size.x - barX - mm(0.6f);
    const float rowY[2] = {2.2f, 6.0f};

    auto row = [&](int i, const char* label, float level, NVGcolor color) {
      drawText(args.vg, Face::Mono, 0.8f, rowY[i], label, 4.8f, kMuted, NVG_ALIGN_LEFT);
      const float yPx = mm(rowY[i]);
      const float barH = mm(1.8f);
      nvgBeginPath(args.vg);
      nvgRoundedRect(args.vg, barX, yPx - barH * 0.5f, barW, barH, 1.2f);
      nvgFillColor(args.vg, nvgRGBA(14, 18, 22, 255));
      nvgFill(args.vg);
      const float fillW = barW * clamp(std::sqrt(level) * 1.25f, 0.f, 1.f);
      if (fillW > 0.5f) {
        nvgBeginPath(args.vg);
        nvgRoundedRect(args.vg, barX, yPx - barH * 0.5f, fillW, barH, 1.2f);
        nvgFillColor(args.vg, color);
        nvgFill(args.vg);
      }
    };
    row(0, "OUT 1", module ? module->meterL : 0.f, kAccent);
    row(1, "OUT 2", module ? module->meterR : 0.f, kAudio);
    (void)wMm;
  }
};

}  // namespace

struct Esp32HostField : ui::TextField {
  CavianLaneShift* module = nullptr;
  explicit Esp32HostField(CavianLaneShift* m) : module(m) {
    text = module ? module->esp32Host : "cavian.local";
    placeholder = "cavian.local or IP";
    box.size.x = 220.f;
  }
  void onAction(const event::Action& e) override {
    if (!module) return;
    module->setEsp32Host(text);
    module->esp32Connect();
    ui::MenuOverlay* overlay = getAncestorOfType<ui::MenuOverlay>();
    if (overlay) overlay->requestDelete();
  }
};

struct SetEsp32HostMenuItem : ui::MenuItem {
  CavianLaneShift* module = nullptr;
  explicit SetEsp32HostMenuItem(CavianLaneShift* m) : module(m) {
    text = "Set module host...";
  }
  void onAction(const event::Action& e) override {
    if (!module) return;
    ui::Menu* menu = createMenu();
    menu->addChild(createMenuLabel("Module host (hostname or IP)"));
    Esp32HostField* field = new Esp32HostField(module);
    menu->addChild(field);
    menu->addChild(createMenuLabel("Press Enter to save and connect"));
    APP->event->setSelectedWidget(field);
    field->selectAll();
  }
};

struct CavianLaneShiftWidget : ModuleWidget {
  CavianLaneShiftWidget(CavianLaneShift* module) {
    setModule(module);
    setPanel(createPanel(asset::plugin(pluginInstance, "res/CavianLaneShift.svg")));

    PanelLabels* labels = new PanelLabels();
    labels->box.pos = Vec(0, 0);
    labels->box.size = box.size;
    addChild(labels);

    // 8x8 sequencer grid.
    StepGrid* grid = new StepGrid();
    grid->module = module;
    grid->box.pos = mmv(kGridX, kGridY);
    grid->box.size = Vec(mm(kCell * kSteps), mm(kCell * kSteps));
    addChild(grid);

    const float cell = mm(kCell);
    for (int r = 0; r < kAudioChannels; r++) {
      LaneGutter* gutter = new LaneGutter();
      gutter->module = module;
      gutter->lane = r;
      gutter->box.pos = mmv(kGutterX, kGridY + r * kCell);
      gutter->box.size = Vec(mm(12.4f), mm(kCell));
      addChild(gutter);

      for (int s = 0; s < kSteps; s++) {
        StepCell* hit = new StepCell();
        hit->module = module;
        hit->row = r;
        hit->col = s;
        hit->box.pos = Vec(s * cell, r * cell);
        hit->box.size = Vec(cell, cell);
        grid->addChild(hit);
      }
    }

    MainStatus* status = new MainStatus();
    status->module = module;
    status->box.pos = mmv(kStatusX, kStatusY);
    status->box.size = Vec(mm(kStatusW), mm(kStatusH));
    addChild(status);

    // Header: BPM, run, navigation — custom branded controls.
    addParam(createParamCentered<CavianKnobBig>(mmv(58.f, 11.6f), module, CavianLaneShift::BPM_PARAM));
    addParam(createParamCentered<RunButton>(mmv(72.f, 11.6f), module, CavianLaneShift::RUN_PARAM));
    StatusLed* led = new StatusLed();
    led->module = module;
    led->box.size = mmv(3.2f, 3.2f);
    led->box.pos = mmv(78.f, 11.6f).minus(led->box.size.div(2));
    addChild(led);

    PatternSelector* selector = new PatternSelector();
    selector->module = module;
    selector->box.pos = mmv(85.2f, 7.8f);
    selector->box.size = Vec(mm(31.7f), mm(9.2f));
    addChild(selector);

    // Lane editor.
    VoiceButton* voice = new VoiceButton();
    voice->module = module;
    voice->box.pos = mmv(kVoiceX, kVoiceY);
    voice->box.size = Vec(mm(kVoiceW), mm(kVoiceH));
    addChild(voice);

    LaneActionButton* mute = new LaneActionButton();
    mute->module = module;
    mute->kind = 0;
    mute->box.pos = mmv(kMuteX, kBtnY);
    mute->box.size = Vec(mm(kBtnW), mm(kBtnH));
    addChild(mute);

    LaneActionButton* audition = new LaneActionButton();
    audition->module = module;
    audition->kind = 1;
    audition->box.pos = mmv(kAuditionX, kBtnY);
    audition->box.size = Vec(mm(kBtnW), mm(kBtnH));
    addChild(audition);

    PitchStrip* notes = new PitchStrip();
    notes->module = module;
    notes->box.pos = mmv(kNoteX, kNoteY);
    notes->box.size = Vec(mm(kNoteW), mm(kNoteH));
    addChild(notes);

    SendKnob* send1 = new SendKnob();
    send1->module = module;
    send1->which = 0;
    send1->box.pos = mmv(kSend1X, kSendY);
    send1->box.size = Vec(mm(kSendW), mm(kSendH));
    addChild(send1);

    SendKnob* send2 = new SendKnob();
    send2->module = module;
    send2->which = 1;
    send2->box.pos = mmv(kSend2X, kSendY);
    send2->box.size = Vec(mm(kSendW), mm(kSendH));
    addChild(send2);

    OutputMeter* meter = new OutputMeter();
    meter->module = module;
    meter->box.pos = mmv(kMeterX, kMeterY);
    meter->box.size = Vec(mm(kMeterW), mm(kMeterH));
    addChild(meter);

    // Patch bay: row 1 (color-coded custom jacks).
    addInput(createInputCentered<ClockInPort>(mmv(11.f, 108.f), module, CavianLaneShift::CLK_INPUT));
    addInput(createInputCentered<ResetInPort>(mmv(31.f, 108.f), module, CavianLaneShift::RESET_INPUT));
    addOutput(createOutputCentered<ClockOutPort>(mmv(51.f, 108.f), module, CavianLaneShift::CLOCK_OUTPUT));
    addOutput(createOutputCentered<ResetOutPort>(mmv(71.f, 108.f), module, CavianLaneShift::RESET_OUTPUT));
    addOutput(createOutputCentered<Out1Port>(mmv(91.f, 108.f), module, CavianLaneShift::OUT1_OUTPUT));
    addOutput(createOutputCentered<Out2Port>(mmv(111.f, 108.f), module, CavianLaneShift::OUT2_OUTPUT));

    // Patch bay: row 2 (8 gate/trigger outputs — amber nuts).
    for (int i = 0; i < kAudioChannels; i++) {
      addOutput(createOutputCentered<GatePort>(
          mmv(12.f + i * 13.6f, 121.2f), module, CavianLaneShift::GATE_OUTPUTS + i));
    }

    // Custom dark screws.
    addChild(createWidget<CavianScrew>(Vec(RACK_GRID_WIDTH, 0)));
    addChild(createWidget<CavianScrew>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
    addChild(createWidget<CavianScrew>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
    addChild(createWidget<CavianScrew>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
  }

  void appendContextMenu(ui::Menu* menu) override {
    CavianLaneShift* module = dynamic_cast<CavianLaneShift*>(this->module);
    if (!module) return;

    menu->addChild(new MenuSeparator());
    menu->addChild(createMenuLabel("Cavian LaneShift · YourModulesMayVary"));
    menu->addChild(createMenuLabel("Pads: click Off→Trig→Gate · drag paint · right-click clear"));
    menu->addChild(createMenuLabel("Gutter: click lane to select · right edge/right-click mutes"));
    menu->addChild(createMenuLabel("NOTE bars: drag ↑↓ · SEND: drag, right-click resets"));

    menu->addChild(new MenuSeparator());
    menu->addChild(createMenuLabel("TRACK · BANK·PATTERN SEQUENCE"));
    {
      const bool hasTrack = module->track.count > 0;
      const bool trackOn = module->track.enabled;
      ui::MenuItem* playTrackItem = createCheckMenuItem("Play Track", "", [=]() {
        return module->track.enabled;
      }, [=]() {
        module->trackToggle(!module->track.enabled);
      });
      playTrackItem->disabled = !hasTrack;
      menu->addChild(playTrackItem);
      menu->addChild(createMenuItem("Add current B·P to Track", "", [=]() { module->trackAddCurrent(); }));
      menu->addChild(createCheckMenuItem("After last part: loop", "", [=]() {
        return module->track.loopAll;
      }, [=]() {
        module->track.loopAll = true;
      }));
      menu->addChild(createCheckMenuItem("After last part: stop", "", [=]() {
        return !module->track.loopAll;
      }, [=]() {
        module->track.loopAll = false;
      }));
      if (hasTrack) {
        menu->addChild(createMenuLabel(string::f("Track: %d part%s%s", (int)module->track.count,
                                                 module->track.count == 1 ? "" : "s",
                                                 trackOn ? "" : " (off)")));
        menu->addChild(createSubmenuItem("Edit Track parts", "", [=](ui::Menu* sub) {
          for (int i = 0; i < (int)module->track.count; i++) {
            const TrackPart part = module->track.parts[i];
            sub->addChild(createSubmenuItem(string::f("%d. B%d·P%d ×%d", i + 1, part.group + 1,
                                                      part.preset + 1, part.repeat),
                                            "", [=](ui::Menu* sub2) {
              sub2->addChild(createMenuItem("Repeat +1", "", [=]() { module->trackAdjustRepeat(i, 1); }));
              sub2->addChild(createMenuItem("Repeat -1", "", [=]() { module->trackAdjustRepeat(i, -1); }));
              sub2->addChild(createMenuItem("Move up", "", [=]() { module->trackMove(i, -1); }));
              sub2->addChild(createMenuItem("Move down", "", [=]() { module->trackMove(i, 1); }));
              sub2->addChild(new MenuSeparator());
              sub2->addChild(createMenuItem("Remove part", "", [=]() { module->trackRemove(i); }));
            }));
          }
        }));
        menu->addChild(createMenuItem("Clear Track", "", [=]() { module->trackClear(); }));
      }
    }

    menu->addChild(new MenuSeparator());
    menu->addChild(createMenuLabel("MODULE LINK"));
    menu->addChild(createMenuLabel(module->esp32Sync.statusLine()));
    menu->addChild(createMenuLabel("Host: " + module->esp32Host));
    {
      const bool busy = module->esp32Sync.busy();
      ui::MenuItem* connectItem = createMenuItem("Connect / test", "", [=]() { module->esp32Connect(); });
      connectItem->disabled = busy;
      menu->addChild(connectItem);
      ui::MenuItem* loadItem = createMenuItem("Load live from module", "", [=]() { module->esp32LoadLive(); });
      loadItem->disabled = busy;
      menu->addChild(loadItem);
      ui::MenuItem* sendItem = createMenuItem("Send to module", "", [=]() { module->esp32SendLive(); });
      sendItem->disabled = busy;
      menu->addChild(sendItem);
    }
    menu->addChild(new SetEsp32HostMenuItem(module));
    {
      ui::MenuItem* defaultHost = createMenuItem("Use cavian.local", "", [=]() {
        module->setEsp32Host("cavian.local");
        module->esp32Connect();
      });
      defaultHost->disabled = module->esp32Sync.busy() || module->esp32Host == "cavian.local";
      menu->addChild(defaultHost);
    }

    menu->addChild(createCheckMenuItem("Step click: trigger only", "", [=]() {
      return module->pattern.stepTypeMode == 0;
    }, [=]() {
      module->pattern.stepTypeMode = 0;
    }));
    menu->addChild(createCheckMenuItem("Step click: trigger + gate", "", [=]() {
      return module->pattern.stepTypeMode != 0;
    }, [=]() {
      module->pattern.stepTypeMode = 1;
    }));

    menu->addChild(createCheckMenuItem("Group loops", "", [=]() {
      return module->pattern.groupLoopsEnabled != 0;
    }, [=]() {
      module->pattern.groupLoopsEnabled ^= 1;
    }));
    menu->addChild(createSubmenuItem("Group loop members", "", [=](ui::Menu* sub) {
      for (int b = 0; b < kGroups; b++) {
        sub->addChild(createCheckMenuItem(string::f("Bank %d", b + 1), "", [=]() {
          return module->pattern.groupLoops[b] != 0;
        }, [=]() {
          module->pattern.groupLoops[b] ^= 1;
        }));
      }
    }));
    menu->addChild(createCheckMenuItem("Preset loops", "", [=]() {
      return module->pattern.presetLoopsEnabled != 0;
    }, [=]() {
      module->pattern.presetLoopsEnabled ^= 1;
    }));

    menu->addChild(new MenuSeparator());
    menu->addChild(createMenuItem("Clear current pattern", "", [=]() {
      memset(module->pattern.cave[module->pattern.activeGroup][module->pattern.activePreset], 0,
             sizeof(module->pattern.cave[0][0]));
    }));
    menu->addChild(createMenuItem("Randomize current pattern (25%)", "", [=]() {
      auto& cave = module->pattern.cave[module->pattern.activeGroup][module->pattern.activePreset];
      for (int c = 0; c < kChannels; c++)
        for (int s = 0; s < kSteps; s++)
          cave[c][s] = (random::uniform() < 0.25f) ? kStepTrigger : kStepOff;
    }));
    menu->addChild(createMenuItem("Randomize current pattern (50%)", "", [=]() {
      auto& cave = module->pattern.cave[module->pattern.activeGroup][module->pattern.activePreset];
      for (int c = 0; c < kChannels; c++)
        for (int s = 0; s < kSteps; s++)
          cave[c][s] = (random::uniform() < 0.50f) ? kStepTrigger : kStepOff;
    }));
    menu->addChild(createMenuItem("Reset current lane sends", "", [=]() {
      const int ch = module->pattern.activeChannel;
      module->setSend(ch, 0, ch < 4 ? 0.8f : 0.f);
      module->setSend(ch, 1, ch >= 4 ? 0.8f : 0.f);
    }));

    menu->addChild(new MenuSeparator());
    menu->addChild(createMenuItem("Reset transport and pattern", "", [=]() {
      module->running = false;
      module->currentStep = -1;
      module->phase = 0.0;
      module->stepCount = 0;
      module->pattern.reset();
      module->audioEngine.silence();
      module->clearGates();
      module->syncParamsFromPattern();
    }));
  }
};

Model* modelCavianLaneShift = createModel<CavianLaneShift, CavianLaneShiftWidget>("CavianLaneShift");
