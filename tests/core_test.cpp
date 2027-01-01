// Host-side tests for the portable Cavian LaneShift core.
// Build/run with scripts/test_core.sh.

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "audio_engine.h"
#include "lane_shift_core.h"
#include "pattern.h"

using namespace cavian;

namespace {

class VecSink : public ByteSink {
 public:
  std::vector<uint8_t> bytes;
  bool write(const uint8_t* data, size_t len) override {
    bytes.insert(bytes.end(), data, data + len);
    return true;
  }
};

bool samePattern(const Pattern& a, const Pattern& b) {
  if (a.activeGroup != b.activeGroup || a.activePreset != b.activePreset ||
      a.activeChannel != b.activeChannel)
    return false;
  if (a.bpm != b.bpm || a.beatSync != b.beatSync ||
      a.groupLoopsEnabled != b.groupLoopsEnabled ||
      a.presetLoopsEnabled != b.presetLoopsEnabled ||
      a.swingGlobalMode != b.swingGlobalMode || a.stepTypeMode != b.stepTypeMode)
    return false;
  if (memcmp(a.cave, b.cave, sizeof(a.cave)) != 0) return false;
  if (memcmp(a.swing, b.swing, sizeof(a.swing)) != 0) return false;
  if (memcmp(a.groove, b.groove, sizeof(b.groove)) != 0) return false;
  if (memcmp(a.grooveDisabled, b.grooveDisabled, sizeof(b.grooveDisabled)) != 0) return false;
  if (memcmp(a.grooveChannel, b.grooveChannel, sizeof(b.grooveChannel)) != 0) return false;
  if (memcmp(a.prob, b.prob, sizeof(a.prob)) != 0) return false;
  if (memcmp(a.groupLoops, b.groupLoops, sizeof(a.groupLoops)) != 0) return false;
  if (memcmp(a.presetLoops, b.presetLoops, sizeof(a.presetLoops)) != 0) return false;
  if (memcmp(a.unmuted, b.unmuted, sizeof(a.unmuted)) != 0) return false;
  if (memcmp(a.swingAmount, b.swingAmount, sizeof(a.swingAmount)) != 0) return false;
  return true;
}

Pattern samplePattern() {
  Pattern p;
  p.reset();
  p.activeGroup = 2;
  p.activePreset = 5;
  p.activeChannel = 3;
  p.bpm = 137;
  p.beatSync = 1;
  p.groupLoopsEnabled = 1;
  p.presetLoopsEnabled = 1;
  p.swingGlobalMode = 0;
  p.stepTypeMode = 1;
  p.groupLoops[0] = 1;
  p.groupLoops[3] = 1;
  p.groupLoops[7] = 1;
  p.presetLoops[2][0] = 0;
  p.presetLoops[2][4] = 1;
  p.presetLoops[2][5] = 0;
  p.unmuted[1] = 0;
  p.swingAmount[1] = 15;
  p.swingAmount[4] = -10;
  p.cave[0][0][0][0] = kStepTrigger;
  p.cave[0][0][0][3] = kStepGate;
  p.cave[2][5][7][7] = kStepGate;
  p.cave[7][7][3][1] = kStepTrigger;
  p.swing[2][5][0][2] = 12;
  p.swing[0][0][4][6] = -9;
  p.groove[2][5][1][1] = 20;
  p.grooveDisabled[2][5][0][2] = 1;
  p.grooveChannel[2][5][1] = 1;
  p.prob[2][5][0] = 60;
  p.prob[2][5][3] = 25;
  return p;
}

void testPatternRoundTrip() {
  Pattern src = samplePattern();
  VecSink sink;
  const size_t written = encodeCanonical(src, sink);
  assert(written > 111 && written == sink.bytes.size());

  const std::vector<uint8_t>& b = sink.bytes;
  assert(b[0] == 2);
  assert(b[1] == 2 && b[2] == 5 && b[3] == 3);
  assert(b[4] == 0 && b[5] == 137);
  assert(b[6] == 1 && b[7] == 1 && b[8] == 1);
  assert(b[97] == 0 && b[98] == 1);

  Pattern decoded;
  const DecodeResult res = decodePattern(b.data(), b.size(), decoded);
  assert(res.ok);
  assert(res.layout == PatternLayout::kCanonicalV2);
  assert(res.bytesConsumed == b.size());
  assert(samePattern(src, decoded));
  printf("pattern canonical round-trip: OK (%u bytes)\n", (unsigned)b.size());
}

void testEmptyCanonicalSize() {
  Pattern empty;
  empty.reset();
  VecSink sink;
  const size_t written = encodeCanonical(empty, sink);
  assert(written == 109);  // 99-byte fixed header + five empty sparse section counts
  const DecodeResult res = decodePattern(sink.bytes.data(), sink.bytes.size(), empty);
  assert(res.ok && res.layout == PatternLayout::kCanonicalV2);
  printf("empty canonical size: OK (%u bytes)\n", (unsigned)written);
}

void testCorruptionRejected() {
  Pattern src = samplePattern();
  VecSink sink;
  encodeCanonical(src, sink);
  sink.bytes.push_back(0);
  Pattern out;
  const DecodeResult res = decodePattern(sink.bytes.data(), sink.bytes.size(), out);
  assert(!res.ok);
  printf("trailing garbage rejection: OK\n");
}

bool readFixture(const char* path, std::vector<uint8_t>& out) {
  FILE* f = fopen(path, "rb");
  if (!f) return false;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  out.resize((size_t)(n > 0 ? n : 0));
  const bool ok = n <= 0 || fread(out.data(), 1, (size_t)n, f) == (size_t)n;
  fclose(f);
  return ok;
}

void testLegacyFixture() {
  std::vector<uint8_t> raw;
  assert(readFixture("tests/fixtures/seq_999_legacy_v2.bin", raw));
  Pattern legacy;
  const DecodeResult res = decodePattern(raw.data(), raw.size(), legacy);
  assert(res.ok);
  assert(res.layout == PatternLayout::kLegacySavedV2);
  assert(legacy.stepTypeMode == 1);
  assert(legacy.bpm > 0);

  // Re-encode as canonical and confirm the canonical round-trip preserves it.
  VecSink sink;
  assert(encodeCanonical(legacy, sink) > 0);
  Pattern canonical;
  const DecodeResult res2 = decodePattern(sink.bytes.data(), sink.bytes.size(), canonical);
  assert(res2.ok && res2.layout == PatternLayout::kCanonicalV2);
  assert(samePattern(legacy, canonical));
  printf("legacy fixture decode + canonical upgrade: OK (%u -> %u bytes)\n",
         (unsigned)raw.size(), (unsigned)sink.bytes.size());
}

void testStepCycle() {
  assert(cycleStepValue(kStepOff, false) == kStepTrigger);
  assert(cycleStepValue(kStepTrigger, false) == kStepOff);
  assert(cycleStepValue(kStepGate, false) == kStepOff);
  assert(cycleStepValue(kStepOff, true) == kStepTrigger);
  assert(cycleStepValue(kStepTrigger, true) == kStepGate);
  assert(cycleStepValue(kStepGate, true) == kStepOff);
  printf("step cycle: OK\n");
}

void testLoopProgression() {
  Pattern p;
  p.reset();
  memset(p.presetLoops, 0, sizeof(p.presetLoops));
  memset(p.groupLoops, 0, sizeof(p.groupLoops));
  p.activeGroup = 0;
  p.activePreset = 0;
  p.groupLoopsEnabled = 0;
  p.presetLoopsEnabled = 1;
  p.presetLoops[0][2] = 1;
  advanceLoop(p);
  assert(p.activePreset == 2 && p.activeGroup == 0);
  advanceLoop(p);
  assert(p.activePreset == 2 && p.activeGroup == 0);  // single enabled preset wraps onto itself

  // Coordinated group+preset: finish presets in group before moving group.
  Pattern q;
  q.reset();
  memset(q.presetLoops, 0, sizeof(q.presetLoops));
  memset(q.groupLoops, 0, sizeof(q.groupLoops));
  q.activeGroup = 0;
  q.activePreset = 0;
  q.groupLoops[0] = 1;
  q.groupLoops[1] = 1;
  q.presetLoops[0][1] = 1;
  q.presetLoops[1][0] = 1;
  q.groupLoopsEnabled = 1;
  q.presetLoopsEnabled = 1;
  advanceLoop(q);
  assert(q.activeGroup == 0 && q.activePreset == 1);
  advanceLoop(q);
  assert(q.activeGroup == 1 && q.activePreset == 1);  // preset wrapped, group advances
  advanceLoop(q);
  assert(q.activeGroup == 0 && q.activePreset == 0);  // wraps to next enabled group (0)
  printf("loop progression: OK\n");
}

void testTrackAdvance() {
  Pattern p;
  p.reset();
  Track t;
  t.enabled = true;
  t.loopAll = false;
  t.addPart(0, 0, 2);
  t.addPart(3, 4, 1);
  assert(t.count == 2);
  assert(!advanceTrackCycle(t, p));  // part 0 pass 0 -> pass 1
  assert(t.index == 0 && t.pass == 1 && p.activeGroup == 0 && p.activePreset == 0);
  assert(!advanceTrackCycle(t, p));  // part 0 finished -> part 1
  assert(t.index == 1 && t.pass == 0 && p.activeGroup == 3 && p.activePreset == 4);
  assert(advanceTrackCycle(t, p));   // part 1 finished, stop after rewinding
  assert(t.index == 0 && t.pass == 0 && p.activeGroup == 0 && p.activePreset == 0);
  // Loop-all wraps without stopping.
  t.loopAll = true;
  t.index = 1;
  t.pass = 0;
  assert(!advanceTrackCycle(t, p));
  assert(t.index == 0 && t.pass == 0);
  // Disabled track is a no-op for the caller's loop path.
  t.enabled = false;
  assert(!advanceTrackCycle(t, p));
  printf("track advance: OK\n");
}

void testSendRouting() {
  HostAudioConfig cfg = defaultHostAudioConfig();
  assert(cfg.send1[0] > 0.79f && cfg.send2[0] == 0.f);
  assert(cfg.send1[4] == 0.f && cfg.send2[4] > 0.79f);

  uint8_t values[8] = {kStepTrigger, 0, 0, 0, 0, 0, 0, 0};
  uint8_t unmuted[8] = {1, 1, 1, 1, 1, 1, 1, 1};

  AudioEngine leftOnly;
  leftOnly.setSampleRate(48000);
  cfg.enabled = true;
  cfg.soundOn = true;
  for (int c = 0; c < 8; c++) { cfg.send1[c] = (c == 0) ? 1.f : 0.f; cfg.send2[c] = 0.f; }
  leftOnly.triggerOne(0, 0, false, 60, AudioVoice::Kick);
  std::vector<int16_t> buf(512 * 2);
  for (int b = 0; b < 4; b++) leftOnly.render(buf.data(), 128, cfg);
  int peakL = 0, peakR = 0;
  for (int i = 0; i < 512; i++) {
    peakL = std::max(peakL, std::abs((int)buf[i * 2]));
    peakR = std::max(peakR, std::abs((int)buf[i * 2 + 1]));
  }
  assert(peakL > 100 && peakR == 0);

  AudioEngine rightOnly;
  rightOnly.setSampleRate(48000);
  for (int c = 0; c < 8; c++) { cfg.send1[c] = 0.f; cfg.send2[c] = (c == 0) ? 1.f : 0.f; }
  rightOnly.triggerOne(0, 0, false, 60, AudioVoice::Kick);
  std::fill(buf.begin(), buf.end(), 0);
  for (int b = 0; b < 4; b++) rightOnly.render(buf.data(), 128, cfg);
  peakL = peakR = 0;
  for (int i = 0; i < 512; i++) {
    peakL = std::max(peakL, std::abs((int)buf[i * 2]));
    peakR = std::max(peakR, std::abs((int)buf[i * 2 + 1]));
  }
  assert(peakL == 0 && peakR > 100);
  (void)values; (void)unmuted;
  printf("audio send routing: OK (L=%d, R=%d)\n", peakL, peakR);
}

void testAudioEngine() {
  AudioEngine engine;
  engine.setSampleRate(48000);
  HostAudioConfig cfg = defaultHostAudioConfig();
  cfg.enabled = true;
  cfg.soundOn = true;
  cfg.voices[0] = AudioVoice::Kick;
  cfg.voices[1] = AudioVoice::Snare;
  cfg.notes[0][0] = 60;
  cfg.notes[1][0] = 64;

  uint8_t values[8] = {kStepTrigger, kStepGate, 0, 0, 0, 0, 0, 0};
  uint8_t unmuted[8] = {1, 1, 1, 1, 1, 1, 1, 1};
  const uint8_t mask = engine.triggerStep(0, values, unmuted, cfg);
  assert(mask == 0x03);

  std::vector<int16_t> audio(512 * 2);
  for (int block = 0; block < 4; block++) {
    engine.render(audio.data(), 128, cfg);
  }
  int peak = 0;
  for (int16_t s : audio) {
    const int a = s < 0 ? -(int)s : s;
    if (a > peak) peak = a;
  }
  assert(peak > 100);
  const AudioEngineStats stats = engine.stats();
  assert(stats.triggers == 2);
  assert(stats.framesRendered == 512);
  assert(stats.activeVoices >= 1);

  // Muted lanes must not trigger.
  engine.silence();
  unmuted[0] = 0;
  unmuted[1] = 0;
  assert(engine.triggerStep(0, values, unmuted, cfg) == 0);
  printf("audio engine: OK (peak=%d, frames=%u)\n", peak, (unsigned)stats.framesRendered);
}

}  // namespace

int main() {
  testPatternRoundTrip();
  testEmptyCanonicalSize();
  testCorruptionRejected();
  testLegacyFixture();
  testStepCycle();
  testLoopProgression();
  testTrackAdvance();
  testSendRouting();
  testAudioEngine();
  printf("cavian laneshift core tests: OK\n");
  return 0;
}
