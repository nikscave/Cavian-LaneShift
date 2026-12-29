// Cavian LaneShift — standalone 8-lane sequencer and synth for VCV Rack.
// Brand: YourModulesMayVary

#include "plugin.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "core/audio_engine.h"
#include "core/lane_shift_core.h"
#include "core/pattern.h"

namespace {

using namespace cavian;

const NVGcolor kInk = nvgRGBA(236, 233, 225, 255);
const NVGcolor kMuted = nvgRGBA(146, 153, 163, 255);
const NVGcolor kAccent = nvgRGBA(215, 242, 74, 255);
const NVGcolor kGate = nvgRGBA(255, 174, 61, 255);
const NVGcolor kAudio = nvgRGBA(102, 179, 255, 255);
const NVGcolor kWell = nvgRGBA(7, 9, 11, 255);
const NVGcolor kOff = nvgRGBA(23, 27, 31, 255);
const NVGcolor kLine = nvgRGBA(42, 49, 56, 255);

constexpr float kGridMm = 9.25f;
constexpr float kGridXmm = 7.0f;
constexpr float kGridYmm = 2.0f;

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

struct CavianLaneShift : Module {
  enum ParamId {
    BPM_PARAM,
    RUN_PARAM,
    GROUP_PARAM,
    PRESET_PARAM,
    CHANNEL_PARAM,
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
    AUDIO_L_OUTPUT,
    AUDIO_R_OUTPUT,
    OUTPUTS_LEN
  };
  enum LightId {
    RUN_LIGHT,
    LIGHTS_LEN
  };

  Pattern pattern;
  AudioEngine audioEngine;
  HostAudioConfig audioConfig;

  dsp::SchmittTrigger runTrigger;
  dsp::SchmittTrigger clockTrigger;
  dsp::SchmittTrigger resetTrigger;

  bool running = false;
  int currentStep = 0;
  uint32_t stepCount = 0;
  double phase = 0.0;
  float masterClockPulse = 0.0f;
  float resetPulse = 0.0f;
  float gatePulse[kAudioChannels] = {};
  bool gateIsTrigger[kAudioChannels] = {};
  float lastSampleRate = 0.0f;

  int lastGroupKnob = -1;
  int lastPresetKnob = -1;
  int lastChannelKnob = -1;

  // Drag-paint state, edited on the UI thread only.
  bool isDragging = false;
  uint8_t dragValue = 0;
  bool dragVisited[kAudioChannels][kSteps] = {};

  CavianLaneShift() {
    config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);

    configParam(BPM_PARAM, 20.f, 600.f, 120.f, "BPM");
    paramQuantities[BPM_PARAM]->snapEnabled = true;

    configButton(RUN_PARAM, "Run / Stop");

    configParam(GROUP_PARAM, 0.f, 7.f, 0.f, "Group (bank)");
    configParam(PRESET_PARAM, 0.f, 7.f, 0.f, "Preset (pattern)");
    configParam(CHANNEL_PARAM, 0.f, 7.f, 0.f, "Active lane");
    for (int i = GROUP_PARAM; i <= CHANNEL_PARAM; i++) {
      paramQuantities[i]->snapEnabled = true;
    }

    configInput(CLK_INPUT, "Clock");
    configInput(RESET_INPUT, "Reset");

    configOutput(CLOCK_OUTPUT, "Master clock");
    configOutput(RESET_OUTPUT, "Reset");
    for (int i = 0; i < kAudioChannels; i++) {
      configOutput(GATE_OUTPUTS + i, string::f("Gate %d", i + 1));
    }
    configOutput(AUDIO_L_OUTPUT, "Audio L");
    configOutput(AUDIO_R_OUTPUT, "Audio R");

    configLight(RUN_LIGHT, "Running");

    pattern.reset();
    audioConfig = defaultHostAudioConfig();
    audioConfig.enabled = true;
    audioConfig.soundOn = true;
    audioConfig.gatesOn = true;
    audioEngine.setSampleRate(44100.f);
    lastSampleRate = 44100.f;
    syncParamsFromPattern();
  }

  void syncParamsFromPattern() {
    params[BPM_PARAM].setValue((float)clamp((int)pattern.bpm, 20, 600));
    params[GROUP_PARAM].setValue((float)pattern.activeGroup);
    params[PRESET_PARAM].setValue((float)pattern.activePreset);
    params[CHANNEL_PARAM].setValue((float)pattern.activeChannel);
    lastGroupKnob = pattern.activeGroup;
    lastPresetKnob = pattern.activePreset;
    lastChannelKnob = pattern.activeChannel;
  }

  void setActiveLane(int channel) {
    if (channel < 0 || channel >= kAudioChannels) return;
    pattern.activeChannel = (uint8_t)channel;
    params[CHANNEL_PARAM].setValue((float)channel);
    lastChannelKnob = channel;
  }

  void gridPress(int channel, int step) {
    if (channel < 0 || channel >= kAudioChannels || step < 0 || step >= kSteps) return;
    setActiveLane(channel);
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
    pattern.cave[pattern.activeGroup][pattern.activePreset][channel][step] = kStepOff;
  }

  void clearGates() {
    for (int c = 0; c < kAudioChannels; c++) {
      outputs[GATE_OUTPUTS + c].setVoltage(0.f);
      gatePulse[c] = 0.f;
      gateIsTrigger[c] = false;
    }
    outputs[CLOCK_OUTPUT].setVoltage(0.f);
    masterClockPulse = 0.f;
  }

  void process(const ProcessArgs& args) override {
    if (args.sampleRate != lastSampleRate) {
      lastSampleRate = args.sampleRate;
      audioEngine.setSampleRate((uint32_t)std::round(args.sampleRate));
    }

    // Knob navigation updates the active pattern view when the user moves a knob.
    const int gKnob = clamp((int)std::lround(params[GROUP_PARAM].getValue()), 0, kGroups - 1);
    const int pKnob = clamp((int)std::lround(params[PRESET_PARAM].getValue()), 0, kPresets - 1);
    const int cKnob = clamp((int)std::lround(params[CHANNEL_PARAM].getValue()), 0, kChannels - 1);
    if (gKnob != lastGroupKnob) {
      pattern.activeGroup = (uint8_t)gKnob;
      lastGroupKnob = gKnob;
    }
    if (pKnob != lastPresetKnob) {
      pattern.activePreset = (uint8_t)pKnob;
      lastPresetKnob = pKnob;
    }
    if (cKnob != lastChannelKnob) {
      pattern.activeChannel = (uint8_t)cKnob;
      lastChannelKnob = cKnob;
    }

    const int bpm = clamp((int)std::lround(params[BPM_PARAM].getValue()), 20, 600);
    pattern.bpm = (uint16_t)bpm;

    if (runTrigger.process(params[RUN_PARAM].getValue())) {
      running = !running;
      if (running) {
        currentStep = -1;
        phase = 0.0;
        stepCount = 0;
      } else {
        audioEngine.silence();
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

    if (!running) {
      for (int c = 0; c < kAudioChannels; c++) outputs[GATE_OUTPUTS + c].setVoltage(0.f);
      outputs[CLOCK_OUTPUT].setVoltage(0.f);
      outputs[AUDIO_L_OUTPUT].setVoltage(0.f);
      outputs[AUDIO_R_OUTPUT].setVoltage(0.f);
      return;
    }

    const bool externalClock = inputs[CLK_INPUT].isConnected();
    bool advance = false;
    if (externalClock) {
      if (clockTrigger.process(inputs[CLK_INPUT].getVoltage())) {
        advance = true;
        phase = 0.0;
      }
    } else {
      const double stepSeconds = 60.0 / (double)std::max(20, bpm) / 4.0;
      phase += (double)args.sampleTime;
      if (phase >= stepSeconds) {
        phase -= stepSeconds;
        if (phase >= stepSeconds) phase = 0.0;  // avoid spiral after a stall
        advance = true;
      }
    }

    if (advance) {
      currentStep = (currentStep + 1) % kSteps;
      if (currentStep == 0) {
        advanceLoop(pattern);
        // Keep the panel knobs in sync with pattern/group loop progression.
        params[GROUP_PARAM].setValue((float)pattern.activeGroup);
        params[PRESET_PARAM].setValue((float)pattern.activePreset);
        lastGroupKnob = pattern.activeGroup;
        lastPresetKnob = pattern.activePreset;
      }

      uint8_t values[kAudioChannels];
      for (int c = 0; c < kAudioChannels; c++) {
        values[c] = pattern.cave[pattern.activeGroup][pattern.activePreset][c][currentStep];
        if (pattern.unmuted[c] && values[c] != kStepOff) {
          outputs[GATE_OUTPUTS + c].setVoltage(10.f);
          gateIsTrigger[c] = (values[c] == kStepTrigger);
          gatePulse[c] = gateIsTrigger[c] ? 0.010f : 0.f;
        } else {
          outputs[GATE_OUTPUTS + c].setVoltage(0.f);
          gateIsTrigger[c] = false;
          gatePulse[c] = 0.f;
        }
      }

      // Hosted audio engine: triggers active unmuted lanes with swing/gate info.
      audioEngine.triggerStep((uint8_t)currentStep, values, pattern.unmuted, audioConfig);

      masterClockPulse = 0.002f;
      outputs[CLOCK_OUTPUT].setVoltage(10.f);
      stepCount++;
    }

    // Trigger pulse shortening (triggers are 10 ms; gates stay high until next step).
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

    int16_t stereo[2] = {0, 0};
    audioEngine.render(stereo, 1, audioConfig);
    outputs[AUDIO_L_OUTPUT].setVoltage((float)stereo[0] * (5.0f / 32768.0f));
    outputs[AUDIO_R_OUTPUT].setVoltage((float)stereo[1] * (5.0f / 32768.0f));
  }

  json_t* dataToJson() override {
    json_t* rootJ = json_object();
    json_object_set_new(rootJ, "format", json_string("cavian-pattern-v2"));

    VecSink sink;
    if (encodeCanonical(pattern, sink) > 0) {
      const std::string hex = bytesToHex(sink.bytes);
      json_object_set_new(rootJ, "patternHex", json_string(hex.c_str()));
    }

    json_t* voicesJ = json_array();
    for (int c = 0; c < kAudioChannels; c++) {
      json_array_append_new(voicesJ, json_string(audioVoiceName(audioConfig.voices[c])));
    }
    json_object_set_new(rootJ, "voices", voicesJ);

    json_t* notesJ = json_array();
    for (int c = 0; c < kAudioChannels; c++) {
      json_t* rowJ = json_array();
      for (int s = 0; s < kAudioSteps; s++) {
        json_array_append_new(rowJ, json_integer(audioConfig.notes[c][s]));
      }
      json_array_append_new(notesJ, rowJ);
    }
    json_object_set_new(rootJ, "notes", notesJ);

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
    json_t* notesJ = json_object_get(rootJ, "notes");
    if (notesJ && json_is_array(notesJ)) {
      for (int c = 0; c < kAudioChannels; c++) {
        json_t* rowJ = json_array_get(notesJ, c);
        if (!rowJ || !json_is_array(rowJ)) continue;
        for (int s = 0; s < kAudioSteps; s++) {
          json_t* n = json_array_get(rowJ, s);
          if (n && json_is_integer(n)) {
            audioConfig.notes[c][s] = (uint8_t)clamp((int)json_integer_value(n), 0, 127);
          }
        }
      }
    }

    // Transport starts paused like the hardware; pattern/params are restored.
    running = false;
    currentStep = -1;
    phase = 0.0;
    stepCount = 0;
    clearGates();
    audioEngine.silence();
    audioConfig.enabled = true;
    audioConfig.soundOn = true;
    syncParamsFromPattern();
  }
};

// ---------------------------------------------------------------------------
// UI widgets
// ---------------------------------------------------------------------------

struct LaneShiftDisplay : Widget {
  CavianLaneShift* module = nullptr;

  void draw(const DrawArgs& args) override {
    if (!module) return;
    const float w = box.size.x;
    const float h = box.size.y;
    nvgBeginPath(args.vg);
    nvgRoundedRect(args.vg, 0, 0, w, h, 4.f);
    nvgFillColor(args.vg, kWell);
    nvgFill(args.vg);
    nvgStrokeColor(args.vg, kLine);
    nvgStrokeWidth(args.vg, 1.f);
    nvgStroke(args.vg);

    nvgFontFaceId(args.vg, APP->window->uiFont->handle);
    nvgTextAlign(args.vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);

    const Pattern& p = module->pattern;

    nvgFontSize(args.vg, 13.f);
    nvgFillColor(args.vg, module->running ? kAccent : kMuted);
    nvgText(args.vg, 10.f, h * 0.24f, module->running ? "RUN" : "STOP", nullptr);

    nvgFillColor(args.vg, kMuted);
    nvgText(args.vg, w - 10.f - 62.f, h * 0.24f, string::f("%d BPM", p.bpm).c_str(), nullptr);

    nvgFontSize(args.vg, 11.f);
    nvgFillColor(args.vg, kInk);
    const std::string pos = string::f("G%d  P%d  CH%d", p.activeGroup + 1, p.activePreset + 1,
                                      p.activeChannel + 1);
    nvgText(args.vg, 10.f, h * 0.51f, pos.c_str(), nullptr);

    nvgFillColor(args.vg, kMuted);
    const std::string stepText = string::f("STEP %d/8", ((module->currentStep % kSteps) + kSteps) % kSteps + 1);
    nvgText(args.vg, 10.f, h * 0.75f, stepText.c_str(), nullptr);

    nvgFillColor(args.vg, kMuted);
    nvgText(args.vg, 10.f, h * 0.93f, "YOURMODULESMAYVARY", nullptr);
  }
};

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
    if (!module) return;
    const Pattern& p = module->pattern;
    const float cell = mm2px(kGridMm);
    const float x0 = mm2px(kGridXmm);
    const float y0 = mm2px(kGridYmm);
    const int activeStep = ((module->currentStep % kSteps) + kSteps) % kSteps;

    nvgFontFaceId(args.vg, APP->window->uiFont->handle);
    nvgFontSize(args.vg, 10.f);
    nvgTextAlign(args.vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);

    for (int r = 0; r < kAudioChannels; r++) {
      nvgFillColor(args.vg, (r == p.activeChannel) ? kAccent : kMuted);
      const std::string label = string::f("CH%d", r + 1);
      nvgText(args.vg, x0 - 5.f, y0 + r * cell + cell * 0.5f + 1.f, label.c_str(), nullptr);
    }

    for (int r = 0; r < kAudioChannels; r++) {
      for (int s = 0; s < kSteps; s++) {
        const float x = x0 + s * cell;
        const float y = y0 + r * cell;
        const float pad = 2.2f;
        const uint8_t value = p.cave[p.activeGroup][p.activePreset][r][s];

        NVGcolor fill = kOff;
        if (value == kStepTrigger) fill = nvgRGBA(236, 231, 220, 255);
        else if (value == kStepGate) fill = kGate;

        nvgBeginPath(args.vg);
        nvgRoundedRect(args.vg, x + pad, y + pad, cell - pad * 2, cell - pad * 2, 2.4f);
        nvgFillColor(args.vg, fill);
        nvgFill(args.vg);

        if (value == kStepOff) {
          nvgStrokeColor(args.vg, kLine);
          nvgStrokeWidth(args.vg, 1.f);
          nvgStroke(args.vg);
        }

        if (module->running && s == activeStep) {
          nvgBeginPath(args.vg);
          nvgRoundedRect(args.vg, x + pad - 1.f, y + pad - 1.f, cell - pad * 2 + 2.f, cell - pad * 2 + 2.f, 3.f);
          nvgStrokeColor(args.vg, kAccent);
          nvgStrokeWidth(args.vg, 1.6f);
          nvgStroke(args.vg);
        }

        if (r == p.activeChannel && value == kStepGate) {
          nvgBeginPath(args.vg);
          nvgCircle(args.vg, x + cell * 0.5f, y + cell * 0.5f, 2.4f);
          nvgFillColor(args.vg, nvgRGBA(42, 24, 2, 180));
          nvgFill(args.vg);
        }
      }
    }
  }
};

}  // namespace

struct CavianLaneShiftWidget : ModuleWidget {
  CavianLaneShiftWidget(CavianLaneShift* module) {
    setModule(module);
    setPanel(createPanel(asset::plugin(pluginInstance, "res/CavianLaneShift.svg")));

    // Main 8x8 grid (rows = lanes/channels, columns = steps).
    StepGrid* grid = new StepGrid();
    grid->module = module;
    grid->box.pos = mm2px(Vec(6.f, 20.f));
    grid->box.size = mm2px(Vec(82.f, 80.f));
    addChild(grid);

    const float cell = mm2px(kGridMm);
    const float gridX = mm2px(kGridXmm);
    const float gridY = mm2px(kGridYmm);
    for (int r = 0; r < kAudioChannels; r++) {
      for (int s = 0; s < kSteps; s++) {
        StepCell* hit = new StepCell();
        hit->module = module;
        hit->row = r;
        hit->col = s;
        hit->box.pos = Vec(gridX + s * cell, gridY + r * cell);
        hit->box.size = Vec(cell, cell);
        grid->addChild(hit);
      }
    }

    // Top controls.
    addParam(createParamCentered<RoundBigBlackKnob>(mm2px(Vec(104.f, 35.f)), module, CavianLaneShift::BPM_PARAM));
    addParam(createParamCentered<TL1105>(mm2px(Vec(130.f, 35.f)), module, CavianLaneShift::RUN_PARAM));
    addChild(createLightCentered<SmallLight<GreenLight>>(mm2px(Vec(145.f, 35.f)), module, CavianLaneShift::RUN_LIGHT));

    addParam(createParamCentered<RoundBlackSnapKnob>(mm2px(Vec(103.f, 58.f)), module, CavianLaneShift::GROUP_PARAM));
    addParam(createParamCentered<RoundBlackSnapKnob>(mm2px(Vec(126.f, 58.f)), module, CavianLaneShift::PRESET_PARAM));
    addParam(createParamCentered<RoundBlackSnapKnob>(mm2px(Vec(149.f, 58.f)), module, CavianLaneShift::CHANNEL_PARAM));

    LaneShiftDisplay* display = new LaneShiftDisplay();
    display->module = module;
    display->box.pos = mm2px(Vec(93.5f, 71.f));
    display->box.size = mm2px(Vec(72.5f, 24.f));
    addChild(display);

    // Inputs: reset and clock.
    addInput(createInputCentered<PJ301MPort>(mm2px(Vec(11.f, 114.f)), module, CavianLaneShift::RESET_INPUT));
    addInput(createInputCentered<PJ301MPort>(mm2px(Vec(22.5f, 114.f)), module, CavianLaneShift::CLK_INPUT));

    // Outputs: clock, reset, 8 gates, stereo audio.
    addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(34.f, 114.f)), module, CavianLaneShift::CLOCK_OUTPUT));
    addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(45.5f, 114.f)), module, CavianLaneShift::RESET_OUTPUT));
    for (int i = 0; i < kAudioChannels; i++) {
      addOutput(createOutputCentered<PJ301MPort>(
          mm2px(Vec(57.f + i * 11.5f, 114.f)), module, CavianLaneShift::GATE_OUTPUTS + i));
    }
    addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(149.f, 114.f)), module, CavianLaneShift::AUDIO_L_OUTPUT));
    addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(160.5f, 114.f)), module, CavianLaneShift::AUDIO_R_OUTPUT));

    // Screws.
    addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
    addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
    addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
    addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
  }

  void appendContextMenu(ui::Menu* menu) override {
    CavianLaneShift* module = dynamic_cast<CavianLaneShift*>(this->module);
    if (!module) return;

    menu->addChild(new MenuSeparator());
    menu->addChild(createMenuLabel("Cavian LaneShift · YourModulesMayVary"));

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
