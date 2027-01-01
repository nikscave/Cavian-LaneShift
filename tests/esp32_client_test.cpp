// Host-side tests for the ESP32 live-state client.
// Run through scripts/test_sync.sh (starts tests/mock_esp32_server.py).

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "audio_engine.h"
#include "esp32_client.h"
#include "pattern.h"

using namespace cavian;

namespace {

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
  if (memcmp(a.groove, b.groove, sizeof(a.groove)) != 0) return false;
  if (memcmp(a.grooveDisabled, b.grooveDisabled, sizeof(a.grooveDisabled)) != 0) return false;
  if (memcmp(a.grooveChannel, b.grooveChannel, sizeof(a.grooveChannel)) != 0) return false;
  if (memcmp(a.groupLoops, b.groupLoops, sizeof(a.groupLoops)) != 0) return false;
  if (memcmp(a.presetLoops, b.presetLoops, sizeof(a.presetLoops)) != 0) return false;
  if (memcmp(a.unmuted, b.unmuted, sizeof(a.unmuted)) != 0) return false;
  if (memcmp(a.swingAmount, b.swingAmount, sizeof(a.swingAmount)) != 0) return false;
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  assert(argc >= 2);
  const char* hostSpec = argv[1];
  Esp32Client client(hostSpec);

  std::string err, version;
  assert(client.ping(&err, &version));
  assert(version == "2.0.0-mock");

  Esp32LiveState initial;
  assert(client.loadLive(initial, err));
  assert(initial.pattern.activeGroup == 1 && initial.pattern.activePreset == 2 &&
         initial.pattern.activeChannel == 3 && initial.pattern.bpm == 132);
  assert(initial.pattern.cave[0][0][0][0] == kStepTrigger);
  assert(initial.pattern.cave[1][2][5][7] == kStepGate);
  assert(initial.pattern.cave[7][7][3][2] == kStepTrigger);
  assert(initial.pattern.swing[1][2][5][1] == 12 && initial.pattern.swing[0][0][2][4] == -8);
  assert(initial.pattern.groove[1][2][5][3] == 20);
  assert(initial.pattern.grooveDisabled[1][2][0][1] == 1);
  assert(initial.pattern.grooveChannel[1][2][5] == 1);
  assert(initial.pattern.unmuted[2] == 0 && initial.pattern.unmuted[0] == 1);
  assert(initial.pattern.prob[1][2][0] == 60 && initial.pattern.prob[0][0][0] == 100);
  assert(initial.hasNotes && initial.notes[0] == 48 && initial.notes[7 * 256 + 6 * 64 + 3 * 8 + 5] == 72);
  assert(initial.hasVoices && initial.voiceIndices[0] == (int)AudioVoice::Kick &&
         initial.voiceIndices[1] == (int)AudioVoice::Snare &&
         initial.voiceIndices[2] == (int)AudioVoice::Clap);
  assert(initial.hasTrack && initial.track.count == 2 && !initial.track.enabled &&
         initial.track.loopAll && initial.track.parts[0].group == 0 &&
         initial.track.parts[0].preset == 1 && initial.track.parts[0].repeat == 2 &&
         initial.track.parts[1].group == 2 && initial.track.parts[1].preset == 5 &&
         initial.track.parts[1].repeat == 3);
  printf("esp32 ping + live pattern/notes/voices/track load: OK\n");

  // Mutate and push VCV -> ESP32 live state.
  Pattern send = initial.pattern;
  send.activeGroup = 4;
  send.activePreset = 6;
  send.activeChannel = 2;
  send.bpm = 145;
  send.stepTypeMode = 0;
  send.groupLoops[5] = 1;
  send.groupLoops[0] = 0;
  send.presetLoops[4][6] = 1;
  send.unmuted[0] = 0;
  send.unmuted[7] = 1;
  memset(send.cave, 0, sizeof(send.cave));
  send.cave[4][6][2][1] = kStepGate;
  send.cave[4][6][7][5] = kStepTrigger;
  memset(send.swing, 0, sizeof(send.swing));
  send.swing[4][6][2][1] = -15;
  send.groove[4][6][2][1] = 25;
  send.grooveDisabled[4][6][2][2] = 1;
  send.grooveChannel[4][6][2] = 1;

  uint8_t notes[kEsp32NotesBytes];
  memset(notes, 60, sizeof(notes));
  notes[4 * 256 + 6 * 64 + 2 * 8 + 1] = 67;
  notes[4 * 256 + 6 * 64 + 7 * 8 + 5] = 41;
  const AudioVoice voices[kAudioChannels] = {
      AudioVoice::Sub, AudioVoice::Acid, AudioVoice::Reese, AudioVoice::Pluck,
      AudioVoice::Piano, AudioVoice::Strings, AudioVoice::Choir, AudioVoice::Zap};
  Track sendTrack;
  sendTrack.enabled = true;
  sendTrack.loopAll = false;
  sendTrack.addPart(0, 0, 1);
  sendTrack.addPart(3, 4, 4);
  sendTrack.addPart(7, 7, 2);
  sendTrack.index = 1;
  sendTrack.pass = 2;
  assert(client.saveLive(send, notes, sizeof(notes), voices, sendTrack, err));
  printf("esp32 VCV -> live pattern/notes/voices/track save: OK\n");

  Esp32LiveState pushed;
  assert(client.loadLive(pushed, err));
  assert(samePattern(send, pushed.pattern));
  assert(pushed.pattern.prob[1][2][0] == 60);
  assert(pushed.hasNotes && memcmp(pushed.notes, notes, sizeof(notes)) == 0);
  assert(pushed.hasVoices);
  assert(pushed.voiceIndices[0] == (int)AudioVoice::Sub);
  assert(pushed.voiceIndices[1] == (int)AudioVoice::Acid);
  assert(pushed.voiceIndices[2] == (int)AudioVoice::Reese);
  assert(pushed.voiceIndices[3] == (int)AudioVoice::Pluck);
  assert(pushed.voiceIndices[4] == (int)AudioVoice::Piano);
  assert(pushed.voiceIndices[5] == (int)AudioVoice::Strings);
  assert(pushed.voiceIndices[6] == (int)AudioVoice::Choir);
  assert(pushed.voiceIndices[7] == (int)AudioVoice::Zap);
  assert(pushed.hasTrack && pushed.track.enabled && !pushed.track.loopAll &&
         pushed.track.count == 3 && pushed.track.index == 1 && pushed.track.pass == 2 &&
         pushed.track.parts[0].group == 0 && pushed.track.parts[0].preset == 0 &&
         pushed.track.parts[0].repeat == 1 &&
         pushed.track.parts[1].group == 3 && pushed.track.parts[1].preset == 4 &&
         pushed.track.parts[1].repeat == 4 &&
         pushed.track.parts[2].group == 7 && pushed.track.parts[2].preset == 7 &&
         pushed.track.parts[2].repeat == 2);
  printf("esp32 round-trip pattern/notes/voices/track equality: OK\n");

  // Save the audio JSON helper contract too.
  const std::string aj = esp32AudioJson(voices, send.bpm);
  assert(aj.find("\"bpm\":145") != std::string::npos);
  assert(aj.find("\"voices\":[\"sub\",\"acid\",\"reese\",\"pluck\",\"piano\",\"strings\",\"choir\",\"zap\"]") != std::string::npos);
  std::vector<std::string> parsed;
  assert(parseJsonStringArray(aj, "voices", parsed) && parsed.size() == 8 && parsed[7] == "zap");
  std::string value;
  assert(parseJsonStringField("{\"status\":\"ok\",\"version\":\"2.0.0-mock\"}", "version", value) &&
         value == "2.0.0-mock");

  // An unreachable host must fail cleanly without crashing.
  Esp32Client dead("127.0.0.1:1");
  std::string deadErr;
  assert(!dead.ping(&deadErr));
  assert(!deadErr.empty());

  printf("cavian laneshift esp32 client tests: OK\n");
  return 0;
}
