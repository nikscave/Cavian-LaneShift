#pragma once
// Device-compatible Track model: ordered Bank·Pattern parts with repeat counts.

#include <stdint.h>

namespace cavian {

constexpr uint8_t kMaxTrackParts = 64;
constexpr uint16_t kMaxTrackRepeat = 999;

struct TrackPart {
  uint8_t group = 0;
  uint8_t preset = 0;
  uint16_t repeat = 1;
};

struct Track {
  bool enabled = false;
  bool loopAll = true;
  uint16_t index = 0;
  uint16_t pass = 0;
  uint16_t count = 0;
  uint32_t configRev = 0;
  TrackPart parts[kMaxTrackParts];

  void clear() {
    enabled = false;
    loopAll = true;
    index = 0;
    pass = 0;
    count = 0;
    configRev = 0;
  }

  bool addPart(uint8_t group, uint8_t preset, uint16_t repeat = 1) {
    if (count >= kMaxTrackParts) return false;
    TrackPart& part = parts[count++];
    part.group = group % 8;
    part.preset = preset % 8;
    part.repeat = repeat < 1 ? 1 : (repeat > kMaxTrackRepeat ? kMaxTrackRepeat : repeat);
    return true;
  }

  void clamp() {
    if (count > kMaxTrackParts) count = kMaxTrackParts;
    for (uint16_t i = 0; i < count; i++) {
      TrackPart& part = parts[i];
      part.group %= 8;
      part.preset %= 8;
      if (part.repeat < 1) part.repeat = 1;
      if (part.repeat > kMaxTrackRepeat) part.repeat = kMaxTrackRepeat;
    }
    if (count == 0) {
      enabled = false;
      index = 0;
      pass = 0;
      return;
    }
    if (index >= count) index = 0;
    const uint16_t repeat = parts[index].repeat;
    if (pass >= repeat) pass = repeat - 1;
  }
};

}  // namespace cavian
