#include "lane_shift_core.h"

namespace cavian {
namespace {

int nextEnabledPreset(const Pattern& p, uint8_t group, uint8_t after) {
  for (int attempt = 1; attempt <= kPresets; attempt++) {
    const uint8_t cand = (uint8_t)((after + attempt) % kPresets);
    if (p.presetLoops[group][cand]) return cand;
  }
  return -1;
}

int nextEnabledGroup(const Pattern& p, uint8_t after) {
  for (int attempt = 1; attempt <= kGroups; attempt++) {
    const uint8_t cand = (uint8_t)((after + attempt) % kGroups);
    if (p.groupLoops[cand]) return cand;
  }
  return -1;
}

}  // namespace

uint8_t cycleStepValue(uint8_t current, bool triggerAndGate) {
  if (!triggerAndGate) {
    return (current == kStepOff) ? kStepTrigger : kStepOff;
  }
  if (current == kStepOff) return kStepTrigger;
  if (current == kStepTrigger) return kStepGate;
  return kStepOff;
}

void advanceLoop(Pattern& pattern) {
  uint8_t g = pattern.activeGroup % kGroups;
  uint8_t p = pattern.activePreset % kPresets;
  const bool groupOn = pattern.groupLoopsEnabled != 0;
  const bool presetOn = pattern.presetLoopsEnabled != 0;

  if (groupOn && presetOn) {
    const int np = nextEnabledPreset(pattern, g, p);
    bool presetCycleComplete = false;
    if (np >= 0) {
      if ((uint8_t)np <= p) presetCycleComplete = true;
      p = (uint8_t)np;
    }
    if (presetCycleComplete) {
      const int ng = nextEnabledGroup(pattern, g);
      if (ng >= 0) g = (uint8_t)ng;
    }
  } else {
    if (groupOn) {
      const int ng = nextEnabledGroup(pattern, g);
      if (ng >= 0) g = (uint8_t)ng;
    }
    if (presetOn) {
      const int np = nextEnabledPreset(pattern, g, p);
      if (np >= 0) p = (uint8_t)np;
    }
  }
  pattern.activeGroup = g;
  pattern.activePreset = p;
}

bool advanceTrackCycle(Track& track, Pattern& pattern) {
  if (!track.enabled || track.count == 0) return false;
  track.clamp();
  const TrackPart& cur = track.parts[track.index];
  if ((uint16_t)(track.pass + 1) < cur.repeat) {
    track.pass++;
  } else {
    uint16_t next = track.index + 1;
    bool stopAfter = false;
    if (next >= track.count) {
      next = 0;
      if (!track.loopAll) stopAfter = true;
    }
    track.index = next;
    track.pass = 0;
    if (stopAfter) {
      pattern.activeGroup = track.parts[0].group;
      pattern.activePreset = track.parts[0].preset;
      return true;
    }
  }
  const TrackPart& part = track.parts[track.index];
  pattern.activeGroup = part.group;
  pattern.activePreset = part.preset;
  return false;
}

}  // namespace cavian
