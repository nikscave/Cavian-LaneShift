#pragma once
// Minimal Cavian Host (ESP32) live-state client shared by the Rack module and
// host-side tests. No Rack dependencies; uses plain TCP sockets.

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "audio_engine.h"
#include "pattern.h"
#include "track.h"

namespace cavian {

constexpr size_t kEsp32NotesBytes = kGroups * kPresets * kChannels * kSteps;

struct Esp32LiveState {
  Pattern pattern;
  bool hasNotes = false;
  uint8_t notes[kEsp32NotesBytes] = {};
  bool hasVoices = false;
  int voiceIndices[kAudioChannels];  // -1 when unsupported on this build
  bool hasTrack = false;
  Track track;

  Esp32LiveState() {
    for (int c = 0; c < kAudioChannels; c++) voiceIndices[c] = -1;
  }
};

class Esp32Client {
 public:
  explicit Esp32Client(std::string host = "cavian.local", int port = 80);
  void setHost(const std::string& host);
  const std::string& host() const { return host_; }
  int port() const { return port_; }

  // GET /api/status; verifies a Cavian Host and optionally returns its version.
  bool ping(std::string* error = nullptr, std::string* version = nullptr);

  // Loads the live pattern bank + notes matrix + lane voices from the ESP32.
  bool loadLive(Esp32LiveState& out, std::string& error);

  // Pushes a VCV pattern bank + notes matrix + lane voices to the ESP32 live
  // state without changing transport, gates or hosted-audio settings.
  bool saveLive(const Pattern& pattern, const uint8_t* notes, size_t notesLen,
                const AudioVoice* voices, const Track& track, std::string& error);

 private:
  std::string host_;
  int port_;
};

// Helper exposed for tests / diagnostics.
std::string esp32AudioJson(const AudioVoice* voices, uint16_t bpm);
std::string esp32TrackJson(const Track& track);
bool parseEsp32TrackJson(const std::string& json, Track& out);
bool parseJsonStringField(const std::string& json, const std::string& key, std::string& out);
bool parseJsonStringArray(const std::string& json, const std::string& key, std::vector<std::string>& out);

}  // namespace cavian
