#include "audio_engine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// Arduino ESP32 builds with -fno-jump-tables globally; the hot per-sample voice
// switch needs a jump table on Xtensa (huge speedup for 8-lane hosted audio).
#pragma GCC optimize ("O2", "jump-tables")

namespace cavian {
namespace {
constexpr float kPi = 3.14159265359f;
constexpr float kTwoPi = 6.28318530718f;

const char* const kVoiceNames[] = {
    "kick", "snare", "ghost", "clap", "rim", "chat", "ohat", "crash", "shaker", "tamb",
    "ride", "hibell", "lobell", "tom", "bongolo", "bongohi", "cowbell", "zap", "sub",
    "acid", "reese", "pluck", "piano", "pianochord", "epiano", "epianochord", "organ",
    "strings", "brass", "choir", "lead", "chord", "riser", "impact", "downlift", "sample"};

__attribute__((always_inline)) inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
__attribute__((always_inline)) inline float fastRecip(float x) {
  union { float f; uint32_t u; } v;
  v.f = x;
  v.u = 0x7EF311C3u - v.u;
  float y = v.f;
  y = y * (2.0f - x * y);
  y = y * (2.0f - x * y);
  return y;
}
// exp(-x) for the tiny decay/sweep exponents used by the engine (x << 0.02).
__attribute__((always_inline)) inline float fastExpNeg(float x) { return 1.0f - x * (1.0f - x * (0.5f - x * 0.16666667f)); }
constexpr float kInvPi = 0.31830988618f;

__attribute__((always_inline)) inline float sine(float phase) {
  // Fast software sine for the real-time audio task (avoids slow libm sinf per sample).
  // Reduce to [0,2pi), then to [-pi,pi], then mirror to [-pi/2,pi/2].
  if (phase >= kTwoPi) phase -= kTwoPi;
  if (phase >= kTwoPi) phase -= kTwoPi;
  if (phase > kPi) phase -= kTwoPi;
  if (phase > 0.5f * kPi) phase = kPi - phase;
  else if (phase < -0.5f * kPi) phase = -kPi - phase;
  const float x2 = phase * phase;
  return phase * (1.0f + x2 * (-1.66666667e-1f + x2 * (8.33333333e-3f + x2 * (-1.98412698e-4f))));
}
__attribute__((always_inline)) inline float saw(float phase) { return phase * kInvPi - 1.0f; }
__attribute__((always_inline)) inline float square(float phase) { return phase < kPi ? 1.0f : -1.0f; }
__attribute__((always_inline)) inline float triangle(float phase) {
  const float p = phase * kInvPi;
  return 1.0f - fabsf(p - 1.0f) * 2.0f;
}
__attribute__((always_inline)) inline void wrap(float& phase) {
  if (phase >= kTwoPi) phase -= kTwoPi;
}
__attribute__((always_inline)) inline bool isNoiseVoice(AudioVoice v) {
  switch (v) {
    case AudioVoice::Snare:
    case AudioVoice::Ghost:
    case AudioVoice::Clap:
    case AudioVoice::ClosedHat:
    case AudioVoice::OpenHat:
    case AudioVoice::Crash:
    case AudioVoice::Shaker:
    case AudioVoice::Tamb:
    case AudioVoice::Ride:
    case AudioVoice::Rim:
    case AudioVoice::Riser:
    case AudioVoice::Downlift:
      return true;
    default:
      return false;
  }
}
}  // namespace

HostAudioConfig defaultHostAudioConfig() {
  HostAudioConfig cfg;
  cfg.enabled = false;
  cfg.soundOn = true;
  cfg.gatesOn = true;
  cfg.stereoBus = false;
  static const AudioVoice kDefaultVoices[kAudioChannels] = {
      AudioVoice::Kick, AudioVoice::Snare, AudioVoice::Clap, AudioVoice::ClosedHat,
      AudioVoice::OpenHat, AudioVoice::Tom, AudioVoice::Cowbell, AudioVoice::Zap};
  for (int c = 0; c < kAudioChannels; c++) {
    cfg.voices[c] = kDefaultVoices[c];
    for (int s = 0; s < kAudioSteps; s++) cfg.notes[c][s] = 60;
  }
  return cfg;
}

const char* audioVoiceName(AudioVoice voice) {
  const uint8_t i = (uint8_t)voice;
  return i < (uint8_t)AudioVoice::Count ? kVoiceNames[i] : "kick";
}

bool parseAudioVoiceName(const char* name, AudioVoice* out) {
  if (!name || !out) return false;
  for (uint8_t i = 0; i < (uint8_t)AudioVoice::Count; i++) {
    if (strcmp(name, kVoiceNames[i]) == 0) {
      *out = (AudioVoice)i;
      return true;
    }
  }
  return false;
}

AudioEngine::AudioEngine() { reset(); }

void AudioEngine::reset() {
  for (int c = 0; c < kAudioChannels; c++) voices_[c] = VoiceState();
  stats_ = AudioEngineStats();
}

void AudioEngine::setSampleRate(uint32_t sampleRate) {
  if (sampleRate < 8000) sampleRate = 8000;
  sampleRate_ = (float)sampleRate;
  invSampleRate_ = 1.0f / sampleRate_;
}

void AudioEngine::silence() {
  for (int c = 0; c < kAudioChannels; c++) voices_[c].active = false;
}

void AudioEngine::setSample(const int8_t* data, uint32_t frames, uint32_t sampleRate) {
  sampleData_ = (data && frames > 0) ? data : nullptr;
  sampleFrames_ = sampleData_ ? frames : 0;
  if (sampleRate < 8000) sampleRate = 8000;
  sampleStep_ = (float)sampleRate * invSampleRate_;
}

static const float kMidiFreqTable[128] = {
    8.1758f, 8.6620f, 9.1770f, 9.7227f, 10.3009f, 10.9134f, 11.5623f, 12.2499f,
    12.9783f, 13.7500f, 14.5676f, 15.4339f, 16.3516f, 17.3239f, 18.3540f, 19.4454f,
    20.6017f, 21.8268f, 23.1247f, 24.4997f, 25.9565f, 27.5000f, 29.1352f, 30.8677f,
    32.7032f, 34.6478f, 36.7081f, 38.8909f, 41.2034f, 43.6535f, 46.2493f, 48.9994f,
    51.9131f, 55.0000f, 58.2705f, 61.7354f, 65.4064f, 69.2957f, 73.4162f, 77.7817f,
    82.4069f, 87.3071f, 92.4986f, 97.9989f, 103.8262f, 110.0000f, 116.5409f, 123.4708f,
    130.8128f, 138.5913f, 146.8324f, 155.5635f, 164.8138f, 174.6141f, 184.9972f, 195.9977f,
    207.6523f, 220.0000f, 233.0819f, 246.9417f, 261.6256f, 277.1826f, 293.6648f, 311.1270f,
    329.6276f, 349.2282f, 369.9944f, 391.9954f, 415.3047f, 440.0000f, 466.1638f, 493.8833f,
    523.2511f, 554.3653f, 587.3295f, 622.2540f, 659.2551f, 698.4565f, 739.9888f, 783.9909f,
    830.6094f, 880.0000f, 932.3275f, 987.7666f, 1046.5023f, 1108.7305f, 1174.6591f, 1244.5079f,
    1318.5102f, 1396.9129f, 1479.9777f, 1567.9817f, 1661.2188f, 1760.0000f, 1864.6550f, 1975.5332f,
    2093.0045f, 2217.4610f, 2349.3181f, 2489.0159f, 2637.0205f, 2793.8259f, 2959.9554f, 3135.9635f,
    3322.4376f, 3520.0000f, 3729.3101f, 3951.0664f, 4186.0090f, 4434.9221f, 4698.6363f, 4978.0317f,
    5274.0409f, 5587.6517f, 5919.9108f, 6271.9270f, 6644.8752f, 7040.0000f, 7458.6202f, 7902.1328f,
    8372.0181f, 8869.8442f, 9397.2726f, 9956.0635f, 10548.0818f, 11175.3034f, 11839.8215f, 12543.8540f,
};

float AudioEngine::midiFreq(uint8_t note) {
  return kMidiFreqTable[note > 127 ? 127 : note];
}

__attribute__((always_inline)) inline float AudioEngine::whiteNoise(VoiceState& v) {
  if (v.noise == 0) v.noise = 0x1234567u;
  v.noise ^= v.noise << 13;
  v.noise ^= v.noise >> 17;
  v.noise ^= v.noise << 5;
  return ((float)(v.noise & 0xFFFFFFu) * (1.0f / 8388607.5f)) - 1.0f;
}

void AudioEngine::configureVoice(VoiceState& v, AudioVoice id, bool gate, uint8_t note, float velocity) {
  const float f = midiFreq(note);
  v.active = true;
  v.id = id;
  v.gate = gate;
  v.note = note;
  v.velocity = clampf(velocity, 0.05f, 1.0f);
  v.freq = f;
  v.env = 0.0f;
  v.t = 0.0f;
  v.stage = EnvStage::Attack;
  v.lp = 0.0f;
  v.hp = 0.0f;
  v.noise = 0x1234567u ^ ((uint32_t)(note + 17) * 2654435761u);
  v.phase[0] = v.phase[1] = v.phase[2] = 0.0f;
  v.inc[0] = v.inc[1] = v.inc[2] = 0.0f;
  v.sweep = 0.0f;
  v.sweepCoef = 0.0f;

  if (id == AudioVoice::Sample) {
    v.samplePos = 0.0f;
    v.duration = 1000.0f;
    v.invDuration = 0.001f;
    v.attackInc = 1.0f;
    v.decayCoef = 1.0f;
    return;
  }

  float attack = 0.003f;
  float dur = gate ? 0.42f : 0.22f;
  float decayK = 6.0f;

  switch (id) {
    case AudioVoice::Kick:
      attack = 0.003f; dur = gate ? 0.44f : 0.22f; decayK = 6.5f;
      v.freq = 45.0f; v.sweep = 115.0f;
      v.sweepCoef = fastExpNeg(invSampleRate_ * (1.0f / 0.045f));
      break;
    case AudioVoice::Snare:
      attack = 0.002f; dur = gate ? 0.27f : 0.15f; decayK = 5.5f;
      v.freq = 185.0f; v.sweep = 95.0f;
      v.sweepCoef = fastExpNeg(invSampleRate_ * (1.0f / 0.035f));
      break;
    case AudioVoice::Ghost:
      attack = 0.002f; dur = gate ? 0.11f : 0.05f; decayK = 7.0f;
      v.freq = 170.0f; v.sweep = 70.0f;
      v.sweepCoef = fastExpNeg(invSampleRate_ * (1.0f / 0.025f));
      break;
    case AudioVoice::Clap:
      attack = 0.002f; dur = gate ? 0.31f : 0.16f; decayK = 5.0f;
      break;
    case AudioVoice::Rim:
      attack = 0.001f; dur = gate ? 0.06f : 0.03f; decayK = 8.0f;
      v.freq = 1880.0f; v.sweep = -600.0f;
      v.sweepCoef = fastExpNeg(invSampleRate_ * (1.0f / 0.012f));
      break;
    case AudioVoice::ClosedHat:
      attack = 0.001f; dur = gate ? 0.16f : 0.045f; decayK = 6.5f;
      break;
    case AudioVoice::OpenHat:
      attack = 0.001f; dur = gate ? 0.52f : 0.26f; decayK = 4.0f;
      break;
    case AudioVoice::Crash:
      attack = 0.004f; dur = gate ? 1.6f : 1.0f; decayK = 3.2f;
      break;
    case AudioVoice::Shaker:
      attack = 0.010f; dur = gate ? 0.16f : 0.07f; decayK = 6.0f;
      break;
    case AudioVoice::Tamb:
      attack = 0.004f; dur = gate ? 0.30f : 0.17f; decayK = 4.5f;
      break;
    case AudioVoice::Ride:
      attack = 0.002f; dur = gate ? 0.36f : 0.20f; decayK = 4.0f;
      break;
    case AudioVoice::HiBell:
      attack = 0.002f; dur = gate ? 0.42f : 0.26f; decayK = 4.0f;
      break;
    case AudioVoice::LoBell:
      attack = 0.002f; dur = gate ? 0.52f : 0.32f; decayK = 4.0f;
      break;
    case AudioVoice::Tom:
      attack = 0.002f; dur = gate ? 0.36f : 0.22f; decayK = 5.0f;
      v.freq = 90.0f; v.sweep = 150.0f;
      v.sweepCoef = fastExpNeg(invSampleRate_ * (1.0f / 0.085f));
      break;
    case AudioVoice::LowBongo:
      attack = 0.002f; dur = gate ? 0.17f : 0.10f; decayK = 6.0f;
      v.freq = 215.0f; v.sweep = 95.0f;
      v.sweepCoef = fastExpNeg(invSampleRate_ * (1.0f / 0.055f));
      break;
    case AudioVoice::HighBongo:
      attack = 0.002f; dur = gate ? 0.13f : 0.075f; decayK = 6.0f;
      v.freq = 640.0f; v.sweep = 200.0f;
      v.sweepCoef = fastExpNeg(invSampleRate_ * (1.0f / 0.04f));
      break;
    case AudioVoice::Cowbell:
      attack = 0.002f; dur = gate ? 0.40f : 0.22f; decayK = 5.0f;
      break;
    case AudioVoice::Zap:
      attack = 0.004f; dur = gate ? 0.32f : 0.16f; decayK = 4.0f;
      v.freq = 220.0f; v.sweep = 1080.0f;
      v.sweepCoef = fastExpNeg(invSampleRate_ * (1.0f / 0.10f));
      break;
    case AudioVoice::Sub:
      attack = 0.006f; dur = gate ? 0.46f : 0.22f; decayK = 4.5f; break;
    case AudioVoice::Acid:
      attack = 0.003f; dur = gate ? 0.34f : 0.20f; decayK = 5.5f; break;
    case AudioVoice::Reese:
      attack = 0.010f; dur = gate ? 0.52f : 0.28f; decayK = 4.5f; break;
    case AudioVoice::Pluck:
      attack = 0.004f; dur = gate ? 0.42f : 0.24f; decayK = 6.0f; break;
    case AudioVoice::Piano:
      attack = 0.004f; dur = gate ? 1.50f : 0.90f; decayK = 4.5f; break;
    case AudioVoice::PianoChord:
      attack = 0.005f; dur = gate ? 0.95f : 0.50f; decayK = 5.0f; break;
    case AudioVoice::EPiano:
      attack = 0.004f; dur = gate ? 1.15f : 0.70f; decayK = 4.5f; break;
    case AudioVoice::EPianoChord:
      attack = 0.005f; dur = gate ? 1.20f : 0.62f; decayK = 4.5f; break;
    case AudioVoice::Organ:
      attack = 0.009f; dur = gate ? 0.85f : 0.40f; decayK = 3.0f; break;
    case AudioVoice::Strings:
      attack = 0.065f; dur = gate ? 1.25f : 0.75f; decayK = 3.0f; break;
    case AudioVoice::Brass:
      attack = 0.018f; dur = gate ? 0.66f : 0.38f; decayK = 4.5f; break;
    case AudioVoice::Choir:
      attack = 0.080f; dur = gate ? 1.35f : 0.80f; decayK = 3.0f; break;
    case AudioVoice::Lead:
      attack = 0.008f; dur = gate ? 0.46f : 0.26f; decayK = 5.0f; break;
    case AudioVoice::Chord:
      attack = 0.012f; dur = gate ? 0.62f : 0.36f; decayK = 4.5f; break;
    case AudioVoice::Riser:
      attack = 0.030f; dur = gate ? 2.40f : 1.30f; decayK = 3.0f; break;
    case AudioVoice::Impact:
      attack = 0.003f; dur = gate ? 1.60f : 1.00f; decayK = 4.0f;
      v.freq = 32.0f; v.sweep = 46.0f;
      v.sweepCoef = fastExpNeg(invSampleRate_ * (1.0f / 0.35f));
      break;
    case AudioVoice::Downlift:
      attack = 0.020f; dur = gate ? 2.00f : 1.20f; decayK = 3.0f; break;
    default:
      break;
  }

  v.duration = dur;
  v.invDuration = fastRecip(dur);
  v.attackInc = invSampleRate_ * fastRecip(attack);
  v.decayCoef = fastExpNeg(decayK * v.invDuration * invSampleRate_);

  // Oscillator increments: [0] root, [1]/[2] partials/chord tones/detunes.
  float mult[3] = {1.0f, 1.0f, 1.0f};
  switch (id) {
    case AudioVoice::HiBell: mult[0] = 1.0f; mult[1] = 2.76f; mult[2] = 5.40f; v.freq = 1320.0f; break;
    case AudioVoice::LoBell: mult[0] = 1.0f; mult[1] = 2.40f; mult[2] = 3.90f; v.freq = 640.0f; break;
    case AudioVoice::Cowbell: mult[0] = 1.0f; mult[1] = 1.504f; mult[2] = 1.0f; v.freq = 562.0f; break;
    case AudioVoice::Sub: mult[0] = 1.0f; mult[1] = 1.0f; mult[2] = 1.0f; break;
    case AudioVoice::Acid: mult[0] = 1.0f; mult[1] = 0.5f; mult[2] = 1.0f; break;
    case AudioVoice::Reese: mult[0] = 0.997f; mult[1] = 1.003f; mult[2] = 0.5f; break;
    case AudioVoice::Pluck: mult[0] = 1.0f; mult[1] = 2.0f; mult[2] = 1.0f; break;
    case AudioVoice::Piano: mult[0] = 1.0f; mult[1] = 2.003f; mult[2] = 3.008f; break;
    case AudioVoice::PianoChord: mult[0] = 1.0f; mult[1] = 1.2599f; mult[2] = 1.4983f; break;
    case AudioVoice::EPiano: mult[0] = 1.0f; mult[1] = 2.0f; mult[2] = 4.01f; break;
    case AudioVoice::EPianoChord: mult[0] = 1.0f; mult[1] = 1.2599f; mult[2] = 1.4983f; break;
    case AudioVoice::Organ: mult[0] = 1.0f; mult[1] = 2.0f; mult[2] = 3.0f; break;
    case AudioVoice::Strings: mult[0] = 0.997f; mult[1] = 1.2599f; mult[2] = 1.4983f; break;
    case AudioVoice::Brass: mult[0] = 1.0f; mult[1] = 1.2599f; mult[2] = 1.4983f; break;
    case AudioVoice::Choir: mult[0] = 1.0f; mult[1] = 1.2599f; mult[2] = 1.4983f; break;
    case AudioVoice::Lead: mult[0] = 1.0f; mult[1] = 1.006f; mult[2] = 1.0f; break;
    case AudioVoice::Chord: mult[0] = 1.0f; mult[1] = 1.2599f; mult[2] = 1.4983f; break;
    default: break;
  }
  for (int i = 0; i < 3; i++) {
    v.inc[i] = kTwoPi * (id == AudioVoice::Kick || id == AudioVoice::Snare ||
                                 id == AudioVoice::Ghost || id == AudioVoice::Rim ||
                                 id == AudioVoice::Tom || id == AudioVoice::LowBongo ||
                                 id == AudioVoice::HighBongo || id == AudioVoice::Zap ||
                                 id == AudioVoice::Impact
                             ? 1.0f : v.freq * mult[i]) * invSampleRate_;
  }
}

void AudioEngine::noteOn(int channel, AudioVoice voice, bool gate, uint8_t midiNote, float velocity) {
  if (channel < 0 || channel >= kAudioChannels) return;
  VoiceState& v = voices_[channel];
  configureVoice(v, voice, gate, midiNote, velocity);
  stats_.lastChannel = (uint8_t)channel;
  stats_.lastVoice = (uint8_t)voice;
  stats_.lastNote = midiNote;
  stats_.lastTriggerFrame = stats_.framesRendered + stats_.triggers * 0;  // frame count snapshot
  stats_.lastTriggerFrame = stats_.framesRendered;
}

void AudioEngine::triggerOne(uint8_t step, int channel, bool gate, uint8_t midiNote, AudioVoice voice) {
  if (channel < 0 || channel >= kAudioChannels) return;
  stats_.lastStep = step;
  noteOn(channel, voice, gate, midiNote, 1.0f);
  stats_.triggers++;
}

uint8_t AudioEngine::triggerStep(uint8_t step, const uint8_t values[kAudioChannels],
                                 const uint8_t unmuted[kAudioChannels], const HostAudioConfig& config) {
  uint8_t mask = 0;
  stats_.lastStep = step;
  for (int c = 0; c < kAudioChannels; c++) {
    if (!unmuted[c]) continue;
    const uint8_t val = values[c];
    if (val != 1 && val != 9) continue;
    triggerOne(step, c, val == 9, config.notes[c][step % kAudioSteps], config.voices[c]);
    mask |= (uint8_t)(1u << c);
  }
  return mask;
}

float AudioEngine::renderVoice(VoiceState& v, float invSampleRate) {
  const AudioVoice id = v.id;
  if (id == AudioVoice::Sample) {
    if (!sampleData_ || sampleFrames_ == 0) {
      v.active = false;
      return 0.0f;
    }
    const uint32_t idx = (uint32_t)v.samplePos;
    if (idx >= sampleFrames_) {
      v.active = false;
      return 0.0f;
    }
    const float a = (float)sampleData_[idx] * (1.0f / 128.0f);
    const float b = (idx + 1 < sampleFrames_) ? (float)sampleData_[idx + 1] * (1.0f / 128.0f) : 0.0f;
    const float frac = v.samplePos - (float)idx;
    const float s = a + (b - a) * frac;
    v.samplePos += sampleStep_;
    if ((uint32_t)v.samplePos >= sampleFrames_) v.active = false;
    return s * 0.85f * v.velocity;
  }
  const float f = v.freq;
  float out = 0.0f;
  bool useNoise = isNoiseVoice(id);

  // Pitch-sweep voices update oscillator 0 before generating the sample.
  if (v.sweepCoef > 0.0f && v.sweep != 0.0f) {
    const float hz = f + v.sweep;
    v.inc[0] = kTwoPi * (hz > 20.0f ? hz : 20.0f) * invSampleRate;
    v.sweep *= v.sweepCoef;
  }

  switch (id) {
    case AudioVoice::Kick: {
      out = sine(v.phase[0]) * 0.95f;
      if (v.t < 0.012f) {
        const float n = whiteNoise(v) * (1.0f - v.t * (1.0f / 0.012f));
        out += n * 0.16f;
      }
      break;
    }
    case AudioVoice::Snare:
      out = whiteNoise(v) * 0.42f + sine(v.phase[0]) * 0.30f;
      v.lp += (out - v.lp) * 0.55f;
      out = v.lp;
      break;
    case AudioVoice::Ghost:
      out = whiteNoise(v) * 0.20f + sine(v.phase[0]) * 0.12f;
      break;
    case AudioVoice::Clap: {
      float env = 1.0f;
      if (v.t > 0.012f) env *= 0.55f;
      if (v.t > 0.026f) env *= 0.55f;
      if (v.t > 0.040f) env *= 0.65f;
      const float n = whiteNoise(v);
      v.lp += (n - v.lp) * 0.35f;
      v.hp = v.lp - v.lp * 0.2f;
      out = (n - v.lp) * 0.55f * env;
      break;
    }
    case AudioVoice::Rim:
      out = sine(v.phase[0]) * 0.24f + whiteNoise(v) * 0.18f;
      break;
    case AudioVoice::ClosedHat: {
      const float n = whiteNoise(v);
      v.lp += (n - v.lp) * 0.30f;
      out = (n - v.lp) * 0.55f;
      break;
    }
    case AudioVoice::OpenHat: {
      const float n = whiteNoise(v);
      v.lp += (n - v.lp) * 0.22f;
      out = (n - v.lp) * 0.55f;
      break;
    }
    case AudioVoice::Crash: {
      const float n = whiteNoise(v);
      v.lp += (n - v.lp) * 0.18f;
      out = (n - v.lp) * 0.45f + triangle(v.phase[0]) * 0.06f;
      break;
    }
    case AudioVoice::Shaker: {
      const float n = whiteNoise(v);
      v.lp += (n - v.lp) * 0.55f;
      out = (n - v.lp) * 0.35f;
      break;
    }
    case AudioVoice::Tamb: {
      const float n = whiteNoise(v);
      v.lp += (n - v.lp) * 0.25f;
      out = (n - v.lp) * 0.42f + triangle(v.phase[0]) * 0.05f;
      break;
    }
    case AudioVoice::Ride: {
      const float n = whiteNoise(v);
      v.lp += (n - v.lp) * 0.20f;
      out = (n - v.lp) * 0.28f + triangle(v.phase[0]) * 0.09f;
      break;
    }
    case AudioVoice::HiBell:
      out = sine(v.phase[0]) * 0.25f + sine(v.phase[1]) * 0.14f + sine(v.phase[2]) * 0.07f;
      break;
    case AudioVoice::LoBell:
      out = triangle(v.phase[0]) * 0.28f + triangle(v.phase[1]) * 0.15f + sine(v.phase[2]) * 0.08f;
      break;
    case AudioVoice::Tom:
      out = sine(v.phase[0]) * 0.75f;
      break;
    case AudioVoice::LowBongo:
      out = sine(v.phase[0]) * 0.52f;
      break;
    case AudioVoice::HighBongo:
      out = sine(v.phase[0]) * 0.46f;
      break;
    case AudioVoice::Cowbell:
      out = (square(v.phase[0]) + square(v.phase[1])) * 0.14f;
      break;
    case AudioVoice::Zap:
      out = saw(v.phase[0]) * 0.30f;
      break;
    case AudioVoice::Sub:
      out = sine(v.phase[0]) * 0.55f + triangle(v.phase[1]) * 0.18f;
      break;
    case AudioVoice::Acid: {
      const float x = saw(v.phase[0]) * 0.36f + square(v.phase[1]) * 0.20f;
      v.lp += (x - v.lp) * (0.16f + (v.gate ? 0.10f : 0.04f));
      out = v.lp * 1.8f;
      break;
    }
    case AudioVoice::Reese: {
      const float x = saw(v.phase[0]) * 0.24f + saw(v.phase[1]) * 0.24f + square(v.phase[2]) * 0.12f;
      v.lp += (x - v.lp) * 0.12f;
      out = v.lp * 1.8f;
      break;
    }
    case AudioVoice::Pluck: {
      const float x = saw(v.phase[0]) * 0.30f + triangle(v.phase[1]) * 0.16f;
      v.lp += (x - v.lp) * 0.35f;
      out = v.lp;
      break;
    }
    case AudioVoice::Piano:
      out = triangle(v.phase[0]) * 0.38f + sine(v.phase[1]) * 0.16f + sine(v.phase[2]) * 0.07f;
      break;
    case AudioVoice::PianoChord:
      out = (triangle(v.phase[0]) + triangle(v.phase[1]) * 0.7f + triangle(v.phase[2]) * 0.6f) * 0.22f +
            sine(v.phase[0] * 2.0f) * 0.06f;
      break;
    case AudioVoice::EPiano:
      out = sine(v.phase[0]) * 0.42f + sine(v.phase[1]) * 0.10f + sine(v.phase[2]) * 0.05f;
      break;
    case AudioVoice::EPianoChord:
      out = (sine(v.phase[0]) + sine(v.phase[1]) * 0.75f + sine(v.phase[2]) * 0.65f) * 0.20f;
      break;
    case AudioVoice::Organ:
      out = sine(v.phase[0]) * 0.36f + sine(v.phase[1]) * 0.20f + sine(v.phase[2]) * 0.10f;
      break;
    case AudioVoice::Strings: {
      const float x = saw(v.phase[0]) * 0.24f + saw(v.phase[1]) * 0.18f + triangle(v.phase[2]) * 0.16f;
      v.lp += (x - v.lp) * 0.22f;
      out = v.lp;
      break;
    }
    case AudioVoice::Brass: {
      const float x = saw(v.phase[0]) * 0.26f + square(v.phase[1]) * 0.12f + saw(v.phase[2]) * 0.12f;
      v.lp += (x - v.lp) * 0.30f;
      out = v.lp;
      break;
    }
    case AudioVoice::Choir: {
      const float x = saw(v.phase[0]) * 0.18f + triangle(v.phase[1]) * 0.16f + sine(v.phase[2]) * 0.12f;
      v.lp += (x - v.lp) * 0.25f;
      out = v.lp;
      break;
    }
    case AudioVoice::Lead: {
      const float x = square(v.phase[0]) * 0.20f + saw(v.phase[1]) * 0.16f;
      v.lp += (x - v.lp) * 0.35f;
      out = v.lp;
      break;
    }
    case AudioVoice::Chord: {
      const float x = (saw(v.phase[0]) + saw(v.phase[1]) * 0.8f + saw(v.phase[2]) * 0.7f) * 0.14f;
      v.lp += (x - v.lp) * 0.30f;
      out = v.lp;
      break;
    }
    case AudioVoice::Riser: {
      const float p = clampf(v.t * v.invDuration, 0.0f, 1.0f);
      const float cutoff = 0.08f + 0.55f * p;
      v.lp += (whiteNoise(v) - v.lp) * cutoff;
      out = v.lp * 0.55f + saw(v.phase[0] + p * kTwoPi) * 0.10f;
      break;
    }
    case AudioVoice::Impact:
      out = sine(v.phase[0]) * 0.65f + whiteNoise(v) * 0.12f;
      break;
    case AudioVoice::Downlift: {
      const float p = clampf(v.t * v.invDuration, 0.0f, 1.0f);
      const float cutoff = 0.55f - 0.47f * p;
      v.lp += (whiteNoise(v) - v.lp) * cutoff;
      out = v.lp * 0.45f + saw(v.phase[0]) * 0.12f;
      break;
    }
    default:
      out = 0.0f;
      break;
  }

  // Oscillator phases.
  v.phase[0] += v.inc[0];
  v.phase[1] += v.inc[1];
  v.phase[2] += v.inc[2];
  wrap(v.phase[0]);
  wrap(v.phase[1]);
  wrap(v.phase[2]);
  (void)useNoise;

  // Envelope: linear attack then exponential decay to silence.
  v.t += invSampleRate;
  if (v.stage == EnvStage::Attack) {
    v.env += v.attackInc;
    if (v.env >= 1.0f) {
      v.env = 1.0f;
      v.stage = EnvStage::Decay;
    }
  } else {
    v.env *= v.decayCoef;
  }
  if (v.t >= v.duration || (v.stage == EnvStage::Decay && v.env < 0.0007f)) {
    v.active = false;
    v.env = 0.0f;
  }
  return out * v.env * v.velocity;
}

void AudioEngine::render(int16_t* stereo, int frames, const HostAudioConfig& config) {
  if (!stereo || frames <= 0) return;
  if (frames > kAudioMaxBlockFrames) frames = kAudioMaxBlockFrames;
  stats_.blocksRendered++;
  float peak = 0.0f;
  for (int i = 0; i < frames; i++) {
    float left = 0.0f;
    float right = 0.0f;
    if (config.enabled && config.soundOn) {
      for (int c = 0; c < kAudioChannels; c++) {
        VoiceState& v = voices_[c];
        if (!v.active) continue;
        const float s = renderVoice(v, invSampleRate_);
        if (config.stereoBus) {
          const float pan = (c & 1) ? 0.38f : 0.62f;
          left += s * pan;
          right += s * (1.0f - pan);
        } else if (c < 4) {
          left += s;
        } else {
          right += s;
        }
      }
    } else {
      // Keep envelopes frozen and output silence when hosted audio is disabled.
      for (int c = 0; c < kAudioChannels; c++) voices_[c].active = false;
    }
    // Headroom 0.55 + soft clip: polynomial approximation of clamp(1.7*x/(1+|x|), -1, 1)
    // (multiplication-only so the realtime task never hits software float divide/libm).
    left *= 0.55f;
    right *= 0.55f;
    float al = fabsf(left);
    if (al > 1.5f) al = 1.5f;
    float yl = al * (1.66811374f + al * (-1.42485773f + al * (0.81356823f + al * (-0.20579050f))));
    if (left < 0.0f) yl = -yl;
    float ar = fabsf(right);
    if (ar > 1.5f) ar = 1.5f;
    float yr = ar * (1.66811374f + ar * (-1.42485773f + ar * (0.81356823f + ar * (-0.20579050f))));
    if (right < 0.0f) yr = -yr;
    const float apl = fabsf(yl);
    const float apr = fabsf(yr);
    const float ap = apl > apr ? apl : apr;
    if (ap > peak) peak = ap;
    stereo[i * 2] = (int16_t)(yl * 26400.0f);
    stereo[i * 2 + 1] = (int16_t)(yr * 26400.0f);
  }
  stats_.framesRendered += (uint32_t)frames;
  stats_.peak = (uint16_t)(peak * 32767.0f);
  uint8_t active = 0;
  for (int c = 0; c < kAudioChannels; c++) {
    if (voices_[c].active) active++;
  }
  stats_.activeVoices = active;
}

}  // namespace cavian
