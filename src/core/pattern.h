#pragma once
// Cavian family pattern model and legacy/VCV-compatible binary codec.
// Portable C++ (no Arduino dependencies) so it can be unit-tested on the host
// and shared with the web/VCV side as the canonical Cavian pattern format.

#include <stddef.h>
#include <stdint.h>

namespace cavian {

constexpr uint8_t kGroups = 8;
constexpr uint8_t kPresets = 8;
constexpr uint8_t kChannels = 8;
constexpr uint8_t kSteps = 8;

constexpr uint8_t kStepOff = 0;
constexpr uint8_t kStepTrigger = 1;
constexpr uint8_t kStepGate = 9;

constexpr uint8_t kPatternFormatVersion = 2;
constexpr size_t kMaxPatternFileBytes = 90112;  // 88 KiB (worst-case sparse file is ~84 KiB)

// One complete Cavian sequencer state: 8 banks x 8 patterns x 8 lanes x 8 steps,
// plus swing/groove, loop arrays, mutes, BPM and transport-related flags.
struct Pattern {
  uint8_t cave[kGroups][kPresets][kChannels][kSteps];
  int8_t swing[kGroups][kPresets][kChannels][kSteps];
  int8_t groove[kGroups][kPresets][kChannels][kSteps];
  uint8_t grooveDisabled[kGroups][kPresets][kChannels][kSteps];  // 1 = groove step disabled
  uint8_t grooveChannel[kGroups][kPresets][kChannels];           // 1 = groove enabled for channel
  uint8_t prob[kGroups][kPresets][kChannels];                    // 0..100 hit chance (100 = always)

  uint8_t groupLoops[kGroups];         // 1 = group included in group loop
  uint8_t presetLoops[kGroups][kPresets];  // 1 = preset included in preset loop
  uint8_t unmuted[kChannels];          // 1 = audible (legacy MUTE_CHANNEL_ARRAY)
  int8_t swingAmount[kChannels];       // global swing per channel (-50..50)

  uint8_t activeGroup;
  uint8_t activePreset;
  uint8_t activeChannel;
  uint16_t bpm;
  uint8_t beatSync;
  uint8_t groupLoopsEnabled;
  uint8_t presetLoopsEnabled;
  uint8_t swingGlobalMode;
  uint8_t stepTypeMode;  // 0 = trigger only, 1 = off -> trigger -> gate

  void reset();
  uint8_t nextStepValue(uint8_t current) const;
  static bool isValidStepValue(uint8_t v) {
    return v == kStepOff || v == kStepTrigger || v == kStepGate;
  }
};

enum class PatternLayout : uint8_t {
  kCanonicalV2 = 0,   // canonical family layout (VCV download-compatible)
  kLegacySavedV2 = 1, // v1.6 saveDataToFileBinary layout
  kVcvUploadV2 = 2    // VCV 2.1 uploadToESP32 layout (extra byte + inverted preset loops)
};

struct DecodeResult {
  bool ok = false;
  PatternLayout layout = PatternLayout::kCanonicalV2;
  size_t bytesConsumed = 0;
};

class ByteSink {
 public:
  virtual ~ByteSink() {}
  virtual bool write(const uint8_t* data, size_t len) = 0;
};

// Writes the canonical layout (the layout VCV Rack's downloadFromESP32 expects,
// with the groove extension appended). Returns bytes written, 0 on sink error.
size_t encodeCanonical(const Pattern& pattern, ByteSink& sink);

// Decodes canonical, legacy-saved or VCV-upload layout. The layout is detected by
// validating the full sparse structure; corrupt input returns ok == false.
DecodeResult decodePattern(const uint8_t* data, size_t len, Pattern& out);

const char* layoutName(PatternLayout layout);

}  // namespace cavian
