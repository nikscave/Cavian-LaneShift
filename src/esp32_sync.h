#pragma once
// Non-blocking ESP32 live sync helper for the Rack module. Network requests run
// on a worker thread; the audio/UI thread polls for completed results.

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/esp32_client.h"
#include "core/track.h"

namespace cavian {

struct Esp32SyncResult {
  enum class Type { None, Ping, Load, Save };
  Type type = Type::None;
  bool ok = false;
  Esp32LiveState state;
  std::string message;
};

class Esp32Sync {
 public:
  Esp32Sync();
  ~Esp32Sync();

  void setHost(const std::string& host);
  std::string host() const;

  void ping();
  void load();
  void save(const Pattern& pattern, const uint8_t* notes, const AudioVoice* voices, const Track& track);

  bool busy() const { return busy_.load(); }
  bool connected() const { return connected_.load(); }
  std::string statusLine() const;

  bool hasResult() const { return resultReady_.load(); }
  bool takeResult(Esp32SyncResult& out);

 private:
  enum class JobType { Ping, Load, Save };
  struct Job {
    JobType type = JobType::Ping;
    Esp32Client client;
    Pattern pattern;
    std::vector<uint8_t> notes;
    AudioVoice voices[kAudioChannels] = {};
    Track track;
  };

  void enqueue(Job&& job);
  void workerLoop();

  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::thread thread_;
  bool stop_ = false;
  bool hasJob_ = false;
  Job job_;

  bool hasResult_ = false;
  Esp32SyncResult result_;
  std::atomic<bool> resultReady_{false};
  std::atomic<bool> busy_{false};
  std::atomic<bool> connected_{false};
  std::string host_;
  std::string message_;
};

}  // namespace cavian
