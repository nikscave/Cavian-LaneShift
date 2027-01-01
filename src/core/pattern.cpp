#include "pattern.h"

#include <string.h>

namespace cavian {
namespace {

constexpr uint8_t kLegacyTriggerGateMode = 1;

struct Reader {
  const uint8_t* data;
  size_t size;
  size_t pos;
  bool ok;

  Reader(const uint8_t* d, size_t n) : data(d), size(n), pos(0), ok(true) {}
  size_t remaining() const { return ok && pos <= size ? size - pos : 0; }
  bool need(size_t n) {
    if (!ok || remaining() < n) {
      ok = false;
      return false;
    }
    return true;
  }
  uint8_t u8() {
    if (!need(1)) return 0;
    return data[pos++];
  }
  uint16_t u16be() {
    if (!need(2)) return 0;
    uint16_t hi = data[pos++];
    uint16_t lo = data[pos++];
    return (uint16_t)((hi << 8) | lo);
  }
};

class Writer {
 public:
  explicit Writer(ByteSink& sink) : sink_(sink) {}
  bool bytes(const uint8_t* data, size_t len) {
    if (!ok_) return false;
    if (!sink_.write(data, len)) {
      ok_ = false;
      return false;
    }
    count_ += len;
    return true;
  }
  bool u8(uint8_t value) { return bytes(&value, 1); }
  bool u16be(uint16_t value) {
    uint8_t b[2] = {(uint8_t)(value >> 8), (uint8_t)(value & 0xff)};
    return bytes(b, 2);
  }
  bool ok() const { return ok_; }
  size_t count() const { return count_; }

 private:
  ByteSink& sink_;
  bool ok_ = true;
  size_t count_ = 0;
};

bool readSparseFixed5(Reader& r, uint16_t count, uint8_t* gridFlat, int valueKind) {
  // valueKind: 0 = cave (0/1/9), 1 = signed swing/groove, 2 = disabled marker
  for (uint16_t i = 0; i < count; i++) {
    if (!r.need(5)) return false;
    uint8_t g = r.data[r.pos];
    uint8_t p = r.data[r.pos + 1];
    uint8_t c = r.data[r.pos + 2];
    uint8_t s = r.data[r.pos + 3];
    uint8_t raw = r.data[r.pos + 4];
    r.pos += 5;
    if (g >= kGroups || p >= kPresets || c >= kChannels || s >= kSteps) return false;
    if (valueKind == 0 && !Pattern::isValidStepValue(raw)) return false;
    size_t idx = (((size_t)g * kPresets + p) * kChannels + c) * kSteps + s;
    if (valueKind == 0) gridFlat[idx] = raw;
    else if (valueKind == 1) gridFlat[idx] = (uint8_t)(int8_t)raw;
    else gridFlat[idx] = 1;
  }
  return true;
}

bool readSections(Reader& r, Pattern& out, bool requireGroove) {
  constexpr uint16_t kMaxCells = kGroups * kPresets * kChannels * kSteps;
  uint16_t caveCount = r.u16be();
  if (!r.ok || caveCount > kMaxCells || caveCount > r.remaining() / 5) return false;
  if (!readSparseFixed5(r, caveCount, &out.cave[0][0][0][0], 0)) return false;

  uint16_t swingCount = r.u16be();
  if (!r.ok || swingCount > kMaxCells || swingCount > r.remaining() / 5) return false;
  if (!readSparseFixed5(r, swingCount, (uint8_t*)&out.swing[0][0][0][0], 1)) return false;

  bool haveGroove = false;
  if (requireGroove || r.remaining() > 0) {
    uint16_t grooveCount = r.u16be();
    if (!r.ok || grooveCount > kMaxCells || grooveCount > r.remaining() / 5) return false;
    if (!readSparseFixed5(r, grooveCount, (uint8_t*)&out.groove[0][0][0][0], 1)) return false;
    haveGroove = true;
  }
  if (haveGroove && (requireGroove || r.remaining() > 0)) {
    uint16_t disabledCount = r.u16be();
    if (!r.ok || disabledCount > kMaxCells || disabledCount > r.remaining() / 5) return false;
    if (!readSparseFixed5(r, disabledCount, &out.grooveDisabled[0][0][0][0], 2)) return false;
  }
  // Optional family extension: groove channel enable records (4 bytes each).
  if (r.remaining() > 0) {
    uint16_t channelCount = r.u16be();
    if (!r.ok || channelCount > r.remaining() / 4 || channelCount > kGroups * kPresets * kChannels) return false;
    for (uint16_t i = 0; i < channelCount; i++) {
      if (!r.need(4)) return false;
      uint8_t g = r.data[r.pos];
      uint8_t p = r.data[r.pos + 1];
      uint8_t c = r.data[r.pos + 2];
      uint8_t v = r.data[r.pos + 3];
      r.pos += 4;
      if (g >= kGroups || p >= kPresets || c >= kChannels) return false;
      out.grooveChannel[g][p][c] = (v != 0) ? 1 : 0;
    }
  }
  // Optional family extension: per-pattern per-channel hit probability (4 bytes each).
  if (r.remaining() > 0) {
    uint16_t probCount = r.u16be();
    if (!r.ok || probCount > r.remaining() / 4 || probCount > kGroups * kPresets * kChannels) return false;
    for (uint16_t i = 0; i < probCount; i++) {
      if (!r.need(4)) return false;
      uint8_t g = r.data[r.pos];
      uint8_t p = r.data[r.pos + 1];
      uint8_t c = r.data[r.pos + 2];
      uint8_t v = r.data[r.pos + 3];
      r.pos += 4;
      if (g >= kGroups || p >= kPresets || c >= kChannels || v > 100) return false;
      out.prob[g][p][c] = v;
    }
  }
  return r.remaining() == 0;
}

bool parseHeaderCommon(Reader& r, Pattern& out) {
  // Reads bytes 0..8 (everything up to the loop arrays).
  uint8_t version = r.u8();
  if (version != kPatternFormatVersion) return false;
  uint8_t group = r.u8(), preset = r.u8(), channel = r.u8();
  uint16_t bpm = r.u16be();
  uint8_t beatSync = r.u8();
  uint8_t groupLoopsEn = r.u8();
  uint8_t presetLoopsEn = r.u8();
  if (!r.ok || group >= kGroups || preset >= kPresets || channel >= kChannels) return false;
  if (bpm == 0 || bpm > 2000) return false;
  out.activeGroup = group;
  out.activePreset = preset;
  out.activeChannel = channel;
  out.bpm = bpm;
  out.beatSync = beatSync ? 1 : 0;
  out.groupLoopsEnabled = groupLoopsEn ? 1 : 0;
  out.presetLoopsEnabled = presetLoopsEn ? 1 : 0;
  return true;
}

bool parseCanonical(const uint8_t* data, size_t len, Pattern& p) {
  if (len < 101) return false;
  Reader r(data, len);
  p.reset();
  if (!parseHeaderCommon(r, p)) return false;
  for (int i = 0; i < 8; i++) p.groupLoops[i] = r.u8() ? 1 : 0;
  for (int g = 0; g < 8; g++)
    for (int pr = 0; pr < 8; pr++) p.presetLoops[g][pr] = r.u8() ? 1 : 0;
  for (int i = 0; i < 8; i++) p.unmuted[i] = r.u8() ? 1 : 0;
  for (int i = 0; i < 8; i++) p.swingAmount[i] = (int8_t)r.u8();
  p.swingGlobalMode = r.u8() ? 1 : 0;
  uint8_t stm = r.u8();
  if (stm > 1) return false;
  p.stepTypeMode = stm;
  if (!r.ok || !readSections(r, p, /*requireGroove=*/true)) return false;
  return r.pos == len;
}

bool parseLegacySaved(const uint8_t* data, size_t len, Pattern& p) {
  if (len < 100) return false;
  Reader r(data, len);
  p.reset();
  if (!parseHeaderCommon(r, p)) return false;
  for (int i = 0; i < 8; i++) p.groupLoops[i] = r.u8() ? 1 : 0;
  for (int g = 0; g < 8; g++)
    for (int pr = 0; pr < 8; pr++) p.presetLoops[g][pr] = r.u8() ? 1 : 0;
  for (int i = 0; i < 8; i++) p.unmuted[i] = r.u8() ? 1 : 0;
  for (int i = 0; i < 8; i++) p.swingAmount[i] = (int8_t)r.u8();
  p.swingGlobalMode = r.u8() ? 1 : 0;
  p.stepTypeMode = kLegacyTriggerGateMode;  // legacy firmware always sent step types (trigger + gate)
  if (!r.ok || !readSections(r, p, /*requireGroove=*/true)) return false;
  return r.pos == len;
}

bool parseVcvUpload(const uint8_t* data, size_t len, Pattern& p) {
  if (len < 102) return false;
  Reader r(data, len);
  p.reset();
  if (!parseHeaderCommon(r, p)) return false;
  (void)r.u8();  // VCV 2.1 uploads one extra byte (presetLoopCycleComplete) before the loop arrays
  for (int i = 0; i < 8; i++) p.groupLoops[i] = r.u8() ? 1 : 0;
  for (int g = 0; g < 8; g++)
    for (int pr = 0; pr < 8; pr++) {
      uint8_t b = r.u8();
      // VCV writes presetLoopArray[i][j] ? 0 : 1 (inverted relative to the family bool).
      p.presetLoops[g][pr] = (b == 0) ? 1 : 0;
    }
  for (int i = 0; i < 8; i++) p.unmuted[i] = r.u8() ? 1 : 0;
  for (int i = 0; i < 8; i++) p.swingAmount[i] = (int8_t)r.u8();
  p.swingGlobalMode = r.u8() ? 1 : 0;
  uint8_t stm = r.u8();
  if (stm > 1) return false;
  p.stepTypeMode = stm;
  if (!r.ok) return false;
  if (!readSections(r, p, /*requireGroove=*/false)) return false;
  return r.pos == len;
}

}  // namespace

void Pattern::reset() {
  memset(this, 0, sizeof(*this));
  for (int g = 0; g < kGroups; g++)
    for (int p = 0; p < kPresets; p++)
      for (int c = 0; c < kChannels; c++) prob[g][p][c] = 100;
  groupLoops[0] = 1;
  groupLoops[1] = 1;
  for (int g = 0; g < kGroups; g++)
    for (int p = 0; p < kPresets; p++) presetLoops[g][p] = 1;
  for (int c = 0; c < kChannels; c++) unmuted[c] = 1;
  bpm = 120;
  stepTypeMode = kLegacyTriggerGateMode;
}

uint8_t Pattern::nextStepValue(uint8_t current) const {
  if (current == kStepOff) return kStepTrigger;
  if (current == kStepTrigger) return stepTypeMode ? kStepGate : kStepOff;
  return kStepOff;
}

size_t encodeCanonical(const Pattern& p, ByteSink& sink) {
  Writer w(sink);
  uint8_t header[101];
  size_t h = 0;
  header[h++] = kPatternFormatVersion;
  header[h++] = p.activeGroup;
  header[h++] = p.activePreset;
  header[h++] = p.activeChannel;
  header[h++] = (uint8_t)((p.bpm >> 8) & 0xff);
  header[h++] = (uint8_t)(p.bpm & 0xff);
  header[h++] = p.beatSync ? 1 : 0;
  header[h++] = p.groupLoopsEnabled ? 1 : 0;
  header[h++] = p.presetLoopsEnabled ? 1 : 0;
  for (int i = 0; i < 8; i++) header[h++] = p.groupLoops[i] ? 1 : 0;
  for (int g = 0; g < 8; g++)
    for (int pr = 0; pr < 8; pr++) header[h++] = p.presetLoops[g][pr] ? 1 : 0;
  for (int i = 0; i < 8; i++) header[h++] = p.unmuted[i] ? 1 : 0;
  for (int i = 0; i < 8; i++) header[h++] = (uint8_t)p.swingAmount[i];
  header[h++] = p.swingGlobalMode ? 1 : 0;
  header[h++] = p.stepTypeMode ? 1 : 0;
  if (!w.bytes(header, h)) return 0;

  uint16_t nCave = 0, nSwing = 0, nGroove = 0, nDisabled = 0, nGrooveCh = 0;
  for (int g = 0; g < 8; g++)
    for (int pr = 0; pr < 8; pr++)
      for (int c = 0; c < 8; c++) {
        if (p.grooveChannel[g][pr][c]) nGrooveCh++;
        for (int s = 0; s < 8; s++) {
          if (p.cave[g][pr][c][s] != kStepOff) nCave++;
          if (p.swing[g][pr][c][s] != 0) nSwing++;
          if (p.groove[g][pr][c][s] != 0) nGroove++;
          if (p.grooveDisabled[g][pr][c][s]) nDisabled++;
        }
      }

  if (!w.u16be(nCave)) return 0;
  for (int g = 0; g < 8; g++)
    for (int pr = 0; pr < 8; pr++)
      for (int c = 0; c < 8; c++)
        for (int s = 0; s < 8; s++) {
          uint8_t v = p.cave[g][pr][c][s];
          if (v != kStepOff) {
            uint8_t rec[5] = {(uint8_t)g, (uint8_t)pr, (uint8_t)c, (uint8_t)s, v};
            if (!w.bytes(rec, 5)) return 0;
          }
        }

  if (!w.u16be(nSwing)) return 0;
  for (int g = 0; g < 8; g++)
    for (int pr = 0; pr < 8; pr++)
      for (int c = 0; c < 8; c++)
        for (int s = 0; s < 8; s++) {
          int8_t v = p.swing[g][pr][c][s];
          if (v != 0) {
            uint8_t rec[5] = {(uint8_t)g, (uint8_t)pr, (uint8_t)c, (uint8_t)s, (uint8_t)v};
            if (!w.bytes(rec, 5)) return 0;
          }
        }

  if (!w.u16be(nGroove)) return 0;
  for (int g = 0; g < 8; g++)
    for (int pr = 0; pr < 8; pr++)
      for (int c = 0; c < 8; c++)
        for (int s = 0; s < 8; s++) {
          int8_t v = p.groove[g][pr][c][s];
          if (v != 0) {
            uint8_t rec[5] = {(uint8_t)g, (uint8_t)pr, (uint8_t)c, (uint8_t)s, (uint8_t)v};
            if (!w.bytes(rec, 5)) return 0;
          }
        }

  if (!w.u16be(nDisabled)) return 0;
  for (int g = 0; g < 8; g++)
    for (int pr = 0; pr < 8; pr++)
      for (int c = 0; c < 8; c++)
        for (int s = 0; s < 8; s++) {
          if (p.grooveDisabled[g][pr][c][s]) {
            uint8_t rec[5] = {(uint8_t)g, (uint8_t)pr, (uint8_t)c, (uint8_t)s, 0};
            if (!w.bytes(rec, 5)) return 0;
          }
        }

  // Family extension (ignored by legacy VCV download): groove channel enables.
  if (!w.u16be(nGrooveCh)) return 0;
  for (int g = 0; g < 8; g++)
    for (int pr = 0; pr < 8; pr++)
      for (int c = 0; c < 8; c++) {
        if (p.grooveChannel[g][pr][c]) {
          uint8_t rec[4] = {(uint8_t)g, (uint8_t)pr, (uint8_t)c, 1};
          if (!w.bytes(rec, 4)) return 0;
        }
      }

  uint16_t nProb = 0;
  for (int g = 0; g < 8; g++)
    for (int pr = 0; pr < 8; pr++)
      for (int c = 0; c < 8; c++)
        if (p.prob[g][pr][c] != 100) nProb++;
  if (nProb > 0) {
    if (!w.u16be(nProb)) return 0;
    for (int g = 0; g < 8; g++)
      for (int pr = 0; pr < 8; pr++)
        for (int c = 0; c < 8; c++) {
          if (p.prob[g][pr][c] != 100) {
            uint8_t rec[4] = {(uint8_t)g, (uint8_t)pr, (uint8_t)c, p.prob[g][pr][c]};
            if (!w.bytes(rec, 4)) return 0;
          }
        }
  }

  return w.ok() ? w.count() : 0;
}

DecodeResult decodePattern(const uint8_t* data, size_t len, Pattern& out) {
  DecodeResult res;
  if (!data || len == 0 || len > kMaxPatternFileBytes) return res;

  if (parseCanonical(data, len, out)) {
    res.ok = true;
    res.layout = PatternLayout::kCanonicalV2;
    res.bytesConsumed = len;
    return res;
  }
  if (parseLegacySaved(data, len, out)) {
    res.ok = true;
    res.layout = PatternLayout::kLegacySavedV2;
    res.bytesConsumed = len;
    return res;
  }
  if (parseVcvUpload(data, len, out)) {
    res.ok = true;
    res.layout = PatternLayout::kVcvUploadV2;
    res.bytesConsumed = len;
    return res;
  }
  return res;
}

const char* layoutName(PatternLayout layout) {
  switch (layout) {
    case PatternLayout::kCanonicalV2: return "canonical-v2";
    case PatternLayout::kLegacySavedV2: return "legacy-saved-v2";
    case PatternLayout::kVcvUploadV2: return "vcv-upload-v2";
  }
  return "unknown";
}

}  // namespace cavian
