#pragma once
// Portable real-time synth / mixer for Cavian Host's hosted audio output.
//
// This file has no Arduino or FreeRTOS dependencies so the exact same renderer
// can be compiled on the host for offline tests (tests/audio_engine_test.cpp)
// and on the ESP32 for the PCM5102A I2S task.

#include <stdint.h>

namespace cavian {

constexpr int kAudioChannels = 8;
constexpr int kAudioSteps = 8;
constexpr int kAudioMaxBlockFrames = 256;

// Names/order mirror the 35 Studio lab voice ids in studio.html.
enum class AudioVoice : uint8_t {
  Kick = 0,
  Snare,
  Ghost,
  Clap,
  Rim,
  ClosedHat,
  OpenHat,
  Crash,
  Shaker,
  Tamb,
  Ride,
  HiBell,
  LoBell,
  Tom,
  LowBongo,
  HighBongo,
  Cowbell,
  Zap,
  Sub,
  Acid,
  Reese,
  Pluck,
  Piano,
  PianoChord,
  EPiano,
  EPianoChord,
  Organ,
  Strings,
  Brass,
  Choir,
  Lead,
  Chord,
  Riser,
  Impact,
  Downlift,
  Sample,
  Count
};

struct HostAudioConfig {
  bool enabled = false;     // hosted engine has been configured by the UI
  bool soundOn = true;      // output deck: sound bus enabled
  bool gatesOn = true;      // output deck: 74HC595 gate outputs enabled
  bool stereoBus = false;   // legacy flag; kept for API compatibility
  // Per-lane send levels to two output buses (Out 1 / Out 2), 0..1.
  // Defaults mirror the hardware split: CH1-4 -> Out 1, CH5-8 -> Out 2.
  float send1[kAudioChannels] = {};
  float send2[kAudioChannels] = {};
  AudioVoice voices[kAudioChannels];
  uint8_t notes[kAudioChannels][kAudioSteps];
  char sampleId[24] = {};   // active LittleFS custom sample id (empty = none)
  uint32_t sampleFrames = 0;
  uint32_t sampleRate = 0;
};

// Default same voice map as the Studio's opening house kit / first 8 voices.
HostAudioConfig defaultHostAudioConfig();
const char* audioVoiceName(AudioVoice voice);
bool parseAudioVoiceName(const char* name, AudioVoice* out);

struct AudioEngineStats {
  uint32_t blocksRendered = 0;
  uint32_t framesRendered = 0;
  uint32_t triggers = 0;
  uint16_t peak = 0;             // absolute peak of last block (0..32767)
  uint8_t activeVoices = 0;
  uint8_t lastStep = 0;
  uint8_t lastChannel = 0;
  uint8_t lastVoice = 0;
  uint16_t lastNote = 0;
  uint32_t lastTriggerFrame = 0;
};

class AudioEngine {
 public:
  AudioEngine();

  void reset();
  void setSampleRate(uint32_t sampleRate);

  // Starts one monophonic lane voice (retriggers any voice already on that lane).
  void noteOn(int channel, AudioVoice voice, bool gate, uint8_t midiNote, float velocity = 1.0f);

  // Applies a sequencer step: triggers active/unmuted lanes whose value is 1 or 9.
  // Returns a bit mask of channels that were triggered.
  uint8_t triggerStep(uint8_t step, const uint8_t values[kAudioChannels],
                      const uint8_t unmuted[kAudioChannels], const HostAudioConfig& config);

  // Triggers one lane (used by the I2S task when swing/groove offsets are applied).
  void triggerOne(uint8_t step, int channel, bool gate, uint8_t midiNote, AudioVoice voice);

  // Renders interleaved stereo int16 samples: [L0,R0,L1,R1,...].
  void render(int16_t* stereo, int frames, const HostAudioConfig& config);

  void silence();
  // Active one-shot custom sample: signed 8-bit mono PCM at sampleRate.
  void setSample(const int8_t* data, uint32_t frames, uint32_t sampleRate);
  AudioEngineStats stats() const { return stats_; }

 private:
  enum class EnvStage : uint8_t { Idle = 0, Attack, Decay };

  struct VoiceState {
    bool active = false;
    AudioVoice id = AudioVoice::Kick;
    bool gate = false;
    uint8_t note = 60;
    float freq = 440.0f;
    float velocity = 1.0f;
    float phase[3] = {0.0f, 0.0f, 0.0f};
    float inc[3] = {0.0f, 0.0f, 0.0f};
    float env = 0.0f;
    float attackInc = 0.01f;
    float decayCoef = 0.999f;
    float t = 0.0f;         // seconds since note-on
    float duration = 0.25f; // nominal voice duration (seconds)
    float invDuration = 4.0f; // precomputed 1/duration for realtime envelope/sweep math
    float sweep = 0.0f;     // generic pitch/filter sweep state
    float sweepCoef = 0.99f;
    float samplePos = 0.0f; // cursor into active custom sample
    float lp = 0.0f;        // one-pole state
    float hp = 0.0f;
    uint32_t noise = 0x1234567u;
    EnvStage stage = EnvStage::Idle;
  };

  static float midiFreq(uint8_t note);
  void configureVoice(VoiceState& v, AudioVoice id, bool gate, uint8_t note, float velocity);
  float renderVoice(VoiceState& v, float invSampleRate);
  static float whiteNoise(VoiceState& v);

  VoiceState voices_[kAudioChannels];
  const int8_t* sampleData_ = nullptr;
  uint32_t sampleFrames_ = 0;
  float sampleStep_ = 1.0f;
  float sampleRate_ = 44100.0f;
  float invSampleRate_ = 1.0f / 44100.0f;
  AudioEngineStats stats_;
};

}  // namespace cavian
