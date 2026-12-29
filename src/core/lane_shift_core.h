#pragma once
// Shared portable musical model helpers for Cavian LaneShift (VCV Rack) and
// Cavian Host (ESP32). No Rack or Arduino dependencies.

#include "pattern.h"

namespace cavian {

// Cycles a step value according to the current step-type mode.
// triggerAndGate == false: off -> trigger -> off
// triggerAndGate == true:  off -> trigger -> gate -> off
uint8_t cycleStepValue(uint8_t current, bool triggerAndGate);

// Advances the pattern's active group/preset after a full 8-step pass,
// matching the ESP32 PatternStore::cycleComplete() semantics.
void advanceLoop(Pattern& pattern);

}  // namespace cavian
