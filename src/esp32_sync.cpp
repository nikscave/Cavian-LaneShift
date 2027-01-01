#include "esp32_sync.h"

#include <sstream>
#include <utility>

namespace cavian {

Esp32Sync::Esp32Sync() : host_("cavian.local") {
  thread_ = std::thread([this]() { workerLoop(); });
}

Esp32Sync::~Esp32Sync() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stop_ = true;
  }
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void Esp32Sync::setHost(const std::string& host) {
  std::lock_guard<std::mutex> lock(mutex_);
  Esp32Client parsed(host);
  host_ = parsed.host();
  if (parsed.port() != 80) host_ += ":" + std::to_string(parsed.port());
  connected_.store(false);
  message_.clear();
}

std::string Esp32Sync::host() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return host_;
}

void Esp32Sync::ping() {
  Job job;
  job.type = JobType::Ping;
  job.client.setHost(host());
  enqueue(std::move(job));
}

void Esp32Sync::load() {
  Job job;
  job.type = JobType::Load;
  job.client.setHost(host());
  enqueue(std::move(job));
}

void Esp32Sync::save(const Pattern& pattern, const uint8_t* notes, const AudioVoice* voices,
                     const Track& track) {
  Job job;
  job.type = JobType::Save;
  job.client.setHost(host());
  job.pattern = pattern;
  if (notes) job.notes.assign(notes, notes + kEsp32NotesBytes);
  for (int c = 0; c < kAudioChannels; c++) job.voices[c] = voices ? voices[c] : AudioVoice::Kick;
  job.track = track;
  enqueue(std::move(job));
}

void Esp32Sync::enqueue(Job&& job) {
  if (busy_.load()) return;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_ || hasJob_ || busy_.load()) return;
    job_ = std::move(job);
    hasJob_ = true;
    busy_.store(true);
  }
  cv_.notify_one();
}

void Esp32Sync::workerLoop() {
  while (true) {
    Job job;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      cv_.wait(lock, [this]() { return stop_ || hasJob_; });
      if (stop_) break;
      job = std::move(job_);
      hasJob_ = false;
    }

    Esp32SyncResult res;
    if (job.type == JobType::Ping) {
      res.type = Esp32SyncResult::Type::Ping;
      std::string err, version;
      res.ok = job.client.ping(&err, &version);
      if (res.ok) {
        res.message = "Module connected · " + job.client.host();
        if (!version.empty()) res.message += " · " + version;
      } else {
        res.message = "Module unavailable · " + (err.empty() ? std::string("not connected") : err);
      }
    } else if (job.type == JobType::Load) {
      res.type = Esp32SyncResult::Type::Load;
      std::string err;
      Esp32LiveState state;
      res.ok = job.client.loadLive(state, err);
      if (res.ok) {
        res.state = std::move(state);
        std::ostringstream msg;
        msg << "Loaded live from module · B" << (int)res.state.pattern.activeGroup + 1 << "·P"
            << (int)res.state.pattern.activePreset + 1 << " · " << res.state.pattern.bpm << " BPM";
        res.message = msg.str();
      } else {
        res.message = "Module load failed · " + err;
      }
    } else if (job.type == JobType::Save) {
      res.type = Esp32SyncResult::Type::Save;
      std::string err;
      const uint8_t* notes = job.notes.size() == kEsp32NotesBytes ? job.notes.data() : nullptr;
      res.ok = notes && job.client.saveLive(job.pattern, notes, job.notes.size(), job.voices, job.track, err);
      if (res.ok) {
        std::ostringstream msg;
        msg << "Sent to module · B" << (int)job.pattern.activeGroup + 1 << "·P"
            << (int)job.pattern.activePreset + 1 << " · " << job.pattern.bpm << " BPM";
        res.message = msg.str();
      } else {
        res.message = "Module send failed · " + err;
      }
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      result_ = std::move(res);
      hasResult_ = true;
      message_ = result_.message;
      connected_.store(result_.ok);
      resultReady_.store(true);
    }
    busy_.store(false);
  }
}

std::string Esp32Sync::statusLine() const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (busy_.load()) return "Module · working…";
  if (!message_.empty()) return message_;
  return "Module · " + host_ + " · not connected";
}

bool Esp32Sync::takeResult(Esp32SyncResult& out) {
  if (!resultReady_.load()) return false;
  std::lock_guard<std::mutex> lock(mutex_);
  if (!hasResult_) return false;
  out = std::move(result_);
  hasResult_ = false;
  resultReady_.store(false);
  return true;
}

}  // namespace cavian
