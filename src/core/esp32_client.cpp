#include "esp32_client.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sstream>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#ifndef SHUT_RDWR
#define SHUT_RDWR SD_BOTH
#endif
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace cavian {
namespace {

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#ifdef _WIN32
using Socket = SOCKET;
const Socket kInvalidSocket = INVALID_SOCKET;
void closeSocket(Socket s) { closesocket(s); }
int lastSocketError() { return WSAGetLastError(); }
bool wouldBlockError(int err) { return err == WSAEWOULDBLOCK || err == WSAEINPROGRESS; }
bool interruptedError(int err) { return err == WSAEINTR; }
void ensureWinsock() {
  static struct Init {
    WSADATA data;
    Init() { WSAStartup(MAKEWORD(2, 2), &data); }
  } init;
  (void)init;
}
#else
using Socket = int;
const Socket kInvalidSocket = -1;
void closeSocket(Socket s) { close(s); }
int lastSocketError() { return errno; }
bool wouldBlockError(int err) { return err == EWOULDBLOCK || err == EAGAIN || err == EINPROGRESS; }
bool interruptedError(int err) { return err == EINTR; }
void ensureWinsock() {}
#endif

constexpr int kTimeoutSeconds = 4;

struct HttpResponse {
  int status = 0;
  std::vector<uint8_t> body;
};

void splitHostSpec(const std::string& raw, std::string& host, int& port) {
  std::string s = raw;
  while (!s.empty() && std::isspace((unsigned char)s[0])) s.erase(s.begin());
  while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
  if (s.rfind("http://", 0) == 0) s.erase(0, 7);
  if (s.rfind("https://", 0) == 0) s.erase(0, 8);
  while (!s.empty() && s.back() == '/') s.pop_back();
  port = 80;
  const size_t colon = s.rfind(':');
  if (colon != std::string::npos && colon + 1 < s.size()) {
    bool digits = true;
    for (size_t i = colon + 1; i < s.size(); i++) {
      if (!std::isdigit((unsigned char)s[i])) { digits = false; break; }
    }
    if (digits) {
      const int p = std::atoi(s.c_str() + colon + 1);
      if (p > 0 && p <= 65535) {
        port = p;
        s.resize(colon);
      }
    }
  }
  host = s.empty() ? "cavian.local" : s;
}

bool setNonBlocking(Socket s, bool nonblocking) {
#ifdef _WIN32
  u_long mode = nonblocking ? 1 : 0;
  return ioctlsocket(s, FIONBIO, &mode) == 0;
#else
  int flags = fcntl(s, F_GETFL, 0);
  if (flags < 0) return false;
  if (nonblocking) flags |= O_NONBLOCK;
  else flags &= ~O_NONBLOCK;
  return fcntl(s, F_SETFL, flags) == 0;
#endif
}

void setSocketTimeouts(Socket s, int seconds) {
#ifdef _WIN32
  DWORD tv = (DWORD)seconds * 1000;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof(tv));
#else
  struct timeval tv;
  tv.tv_sec = seconds;
  tv.tv_usec = 0;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
}

Socket connectWithTimeout(const std::string& host, int port, std::string& error) {
  ensureWinsock();
  struct addrinfo hints;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  struct addrinfo* result = nullptr;
  const std::string portStr = std::to_string(port);
  const int gai = getaddrinfo(host.c_str(), portStr.c_str(), &hints, &result);
  if (gai != 0 || !result) {
    error = "could not resolve " + host;
    return kInvalidSocket;
  }
  Socket connected = kInvalidSocket;
  for (struct addrinfo* ai = result; ai && connected == kInvalidSocket; ai = ai->ai_next) {
    Socket s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (s == kInvalidSocket) continue;
    if (!setNonBlocking(s, true)) {
      closeSocket(s);
      continue;
    }
    int rc = 0;
    bool ok = false;
    rc = connect(s, ai->ai_addr, (int)ai->ai_addrlen);
    if (rc == 0) {
      ok = true;
    } else {
      const int err = lastSocketError();
      if (wouldBlockError(err)) {
        fd_set wfds;
        fd_set efds;
        FD_ZERO(&wfds);
        FD_ZERO(&efds);
        FD_SET(s, &wfds);
        FD_SET(s, &efds);
        struct timeval tv;
        tv.tv_sec = kTimeoutSeconds;
        tv.tv_usec = 0;
#ifdef _WIN32
        const int sel = select(0, nullptr, &wfds, &efds, &tv);
#else
        const int sel = select(s + 1, nullptr, &wfds, &efds, &tv);
#endif
        if (sel > 0 && FD_ISSET(s, &wfds)) {
          int soError = 0;
#ifdef _WIN32
          int len = sizeof(soError);
#else
          socklen_t len = sizeof(soError);
#endif
          getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&soError, &len);
          ok = (soError == 0);
        }
      }
    }
    if (ok) {
      setNonBlocking(s, false);
      setSocketTimeouts(s, kTimeoutSeconds);
      connected = s;
    } else {
      closeSocket(s);
    }
  }
  freeaddrinfo(result);
  if (connected == kInvalidSocket) error = "could not connect to " + host;
  return connected;
}

bool sendAll(Socket s, const uint8_t* data, size_t len) {
  size_t sent = 0;
  while (sent < len) {
    const size_t chunk = std::min<size_t>(len - sent, 16384);
    const char* ptr = (const char*)data + sent;
#ifdef _WIN32
    const int n = send(s, ptr, (int)chunk, 0);
#else
    const ssize_t n = send(s, ptr, chunk, MSG_NOSIGNAL);
#endif
    if (n > 0) {
      sent += (size_t)n;
      continue;
    }
    const int err = lastSocketError();
    if (interruptedError(err)) continue;
    return false;
  }
  return true;
}

size_t findHeaderEnd(const std::vector<uint8_t>& raw) {
  if (raw.size() < 4) return std::string::npos;
  for (size_t i = 0; i + 3 < raw.size(); i++) {
    if (raw[i] == '\r' && raw[i + 1] == '\n' && raw[i + 2] == '\r' && raw[i + 3] == '\n') return i;
  }
  return std::string::npos;
}

long long responseContentLength(const std::vector<uint8_t>& raw, size_t headerEnd) {
  std::string headers((const char*)raw.data(), headerEnd);
  std::istringstream stream(headers);
  std::string line;
  std::getline(stream, line);  // status line
  while (std::getline(stream, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    std::string key = line.substr(0, colon);
    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    if (key == "content-length") {
      const std::string value = line.substr(colon + 1);
      try {
        return std::stoll(value);
      } catch (...) {
        return -1;
      }
    }
  }
  return -1;
}

bool httpRequest(const std::string& host, int port, const std::string& method, const std::string& path,
                 const uint8_t* body, size_t bodyLen, const std::string& contentType,
                 HttpResponse& response, std::string& error) {
  response.status = 0;
  response.body.clear();
  std::string connectError;
  Socket s = connectWithTimeout(host, port, connectError);
  if (s == kInvalidSocket) {
    error = connectError.empty() ? "connection failed" : connectError;
    return false;
  }
  std::ostringstream head;
  head << method << " " << path << " HTTP/1.1\r\n";
  head << "Host: " << host << "\r\n";
  head << "Connection: close\r\n";
  if (!contentType.empty()) head << "Content-Type: " << contentType << "\r\n";
  if (body || bodyLen > 0) head << "Content-Length: " << bodyLen << "\r\n";
  head << "\r\n";
  const std::string header = head.str();
  bool ok = sendAll(s, (const uint8_t*)header.data(), header.size());
  if (ok && body && bodyLen > 0) ok = sendAll(s, body, bodyLen);
  if (!ok) {
    closeSocket(s);
    error = "send failed";
    return false;
  }

  std::vector<uint8_t> raw;
  raw.reserve(8192);
  uint8_t buffer[4096];
  bool recvFailed = false;
  while (true) {
#ifdef _WIN32
    const int n = recv(s, (char*)buffer, (int)sizeof(buffer), 0);
#else
    const ssize_t n = recv(s, buffer, sizeof(buffer), 0);
#endif
    if (n > 0) {
      raw.insert(raw.end(), buffer, buffer + n);
      const size_t headerEnd = findHeaderEnd(raw);
      if (headerEnd != std::string::npos) {
        const long long contentLength = responseContentLength(raw, headerEnd);
        if (contentLength >= 0 && raw.size() >= headerEnd + 4 + (size_t)contentLength) break;
      }
      continue;
    }
    if (n == 0) break;
    const int err = lastSocketError();
    if (interruptedError(err)) continue;
    if (!raw.empty()) break;  // timeout after data: tolerate if complete below
    recvFailed = true;
    break;
  }
  closeSocket(s);
  if (recvFailed || raw.empty()) {
    error = "no response";
    return false;
  }
  const size_t headerEnd = findHeaderEnd(raw);
  if (headerEnd == std::string::npos) {
    error = "invalid HTTP response";
    return false;
  }
  std::string statusLine((const char*)raw.data(), headerEnd);
  const size_t lineEnd = statusLine.find("\r\n");
  if (lineEnd != std::string::npos) statusLine.resize(lineEnd);
  const size_t firstSpace = statusLine.find(' ');
  if (firstSpace == std::string::npos) {
    error = "invalid HTTP status";
    return false;
  }
  response.status = std::atoi(statusLine.c_str() + firstSpace + 1);
  if (response.status < 100 || response.status > 599) {
    error = "invalid HTTP status";
    return false;
  }
  const size_t bodyStart = headerEnd + 4;
  const long long contentLength = responseContentLength(raw, headerEnd);
  size_t bodyLenActual = raw.size() - bodyStart;
  if (contentLength >= 0 && (size_t)contentLength < bodyLenActual) bodyLenActual = (size_t)contentLength;
  response.body.assign(raw.begin() + bodyStart, raw.begin() + bodyStart + bodyLenActual);
  return true;
}

std::string bodyText(const std::vector<uint8_t>& body) {
  return std::string(body.begin(), body.end());
}

}  // namespace

Esp32Client::Esp32Client(std::string host, int port) {
  host_ = "cavian.local";
  port_ = 80;
  if (!host.empty()) {
    if (host.find(':') != std::string::npos) setHost(host);
    else { host_ = host; port_ = port; }
  }
}

void Esp32Client::setHost(const std::string& host) {
  std::string parsed;
  int port = 80;
  splitHostSpec(host, parsed, port);
  host_ = parsed;
  port_ = port;
}

bool Esp32Client::ping(std::string* error, std::string* version) {
  HttpResponse r;
  std::string err;
  if (!httpRequest(host_, port_, "GET", "/api/status", nullptr, 0, "", r, err)) {
    if (error) *error = err;
    return false;
  }
  if (r.status != 200) {
    if (error) *error = "Module HTTP " + std::to_string(r.status);
    return false;
  }
  const std::string body = bodyText(r.body);
  if (body.find("CAVIAN2") == std::string::npos ||
      (body.find("\"status\":\"ok\"") == std::string::npos && body.find("\"status\": \"ok\"") == std::string::npos)) {
    if (error) *error = "not a Cavian Host";
    return false;
  }
  if (version) {
    std::string v;
    if (parseJsonStringField(body, "version", v)) *version = v;
    else version->clear();
  }
  return true;
}

bool Esp32Client::loadLive(Esp32LiveState& out, std::string& error) {
  out = Esp32LiveState();
  HttpResponse patternResp;
  if (!httpRequest(host_, port_, "GET", "/api/host/pattern/live", nullptr, 0, "", patternResp, error)) return false;
  if (patternResp.status != 200) {
    error = "pattern HTTP " + std::to_string(patternResp.status);
    return false;
  }
  Pattern loaded;
  const DecodeResult res = decodePattern(patternResp.body.data(), patternResp.body.size(), loaded);
  if (!res.ok) {
    error = "Module returned an invalid pattern";
    return false;
  }
  out.pattern = loaded;

  // Notes are optional on a clean device; fetch the full 4096-byte matrix.
  HttpResponse notesResp;
  std::string notesErr;
  if (httpRequest(host_, port_, "GET", "/api/host/notes", nullptr, 0, "", notesResp, notesErr) &&
      notesResp.status == 200 && notesResp.body.size() == kEsp32NotesBytes) {
    bool valid = true;
    for (uint8_t b : notesResp.body) {
      if (b > 127) { valid = false; break; }
    }
    if (valid) {
      memcpy(out.notes, notesResp.body.data(), kEsp32NotesBytes);
      out.hasNotes = true;
    }
  }

  // Track state (ordered Bank·Pattern parts) is optional for older firmware.
  HttpResponse trackResp;
  std::string trackErr;
  if (httpRequest(host_, port_, "GET", "/api/host/track", nullptr, 0, "", trackResp, trackErr) &&
      trackResp.status == 200) {
    if (parseEsp32TrackJson(bodyText(trackResp.body), out.track)) out.hasTrack = true;
  }

  // Voices/settings come from /api/host/state; unknown voices stay unset.
  HttpResponse stateResp;
  std::string stateErr;
  if (httpRequest(host_, port_, "GET", "/api/host/state", nullptr, 0, "", stateResp, stateErr) &&
      stateResp.status == 200) {
    const std::string body = bodyText(stateResp.body);
    std::vector<std::string> names;
    if (parseJsonStringArray(body, "voices", names) && names.size() == (size_t)kAudioChannels) {
      for (int c = 0; c < kAudioChannels; c++) {
        AudioVoice voice;
        if (parseAudioVoiceName(names[c].c_str(), &voice)) {
          out.voiceIndices[c] = (int)voice;
          out.hasVoices = true;
        }
      }
    }
  }
  error.clear();
  return true;
}

bool Esp32Client::saveLive(const Pattern& pattern, const uint8_t* notes, size_t notesLen,
                           const AudioVoice* voices, const Track& track, std::string& error) {
  if (!notes || notesLen != kEsp32NotesBytes) {
    error = "notes matrix must be 4096 bytes";
    return false;
  }
  class VecSink : public ByteSink {
   public:
    std::vector<uint8_t> bytes;
    bool write(const uint8_t* data, size_t len) override {
      bytes.insert(bytes.end(), data, data + len);
      return true;
    }
  };
  VecSink sink;
  if (encodeCanonical(pattern, sink) == 0 || sink.bytes.empty()) {
    error = "could not encode pattern";
    return false;
  }
  HttpResponse r;
  if (!httpRequest(host_, port_, "PUT", "/api/host/pattern/live", sink.bytes.data(), sink.bytes.size(),
                   "application/octet-stream", r, error)) {
    return false;
  }
  if (r.status != 200) {
    error = "pattern PUT HTTP " + std::to_string(r.status);
    return false;
  }
  if (!httpRequest(host_, port_, "PUT", "/api/host/notes", notes, notesLen,
                   "application/octet-stream", r, error)) {
    return false;
  }
  if (r.status != 200) {
    error = "notes PUT HTTP " + std::to_string(r.status);
    return false;
  }
  const std::string audioJson = esp32AudioJson(voices, pattern.bpm);
  if (!httpRequest(host_, port_, "POST", "/api/host/audio",
                   (const uint8_t*)audioJson.data(), audioJson.size(), "application/json", r, error)) {
    return false;
  }
  if (r.status != 200) {
    error = "audio POST HTTP " + std::to_string(r.status);
    return false;
  }
  // Only send Track config when VCV actually has a Track; an empty VCV Track
  // must not wipe/replace an arrangement already stored on the ESP32.
  if (track.count > 0) {
    const std::string trackJson = esp32TrackJson(track);
    if (!httpRequest(host_, port_, "POST", "/api/host/track",
                     (const uint8_t*)trackJson.data(), trackJson.size(), "application/json", r, error)) {
      return false;
    }
    if (r.status != 200) {
      error = "track POST HTTP " + std::to_string(r.status);
      return false;
    }
  }
  error.clear();
  return true;
}

std::string esp32AudioJson(const AudioVoice* voices, uint16_t bpm) {
  std::ostringstream out;
  out << "{\"bpm\":" << (int)bpm << ",\"voices\":[";
  for (int c = 0; c < kAudioChannels; c++) {
    if (c) out << ",";
    out << "\"" << audioVoiceName(voices[c]) << "\"";
  }
  out << "]}";
  return out.str();
}

bool parseJsonStringField(const std::string& json, const std::string& key, std::string& out) {
  const std::string needle = "\"" + key + "\"";
  size_t pos = json.find(needle);
  if (pos == std::string::npos) return false;
  pos = json.find(':', pos + needle.size());
  if (pos == std::string::npos) return false;
  pos++;
  while (pos < json.size() && std::isspace((unsigned char)json[pos])) pos++;
  if (pos >= json.size() || json[pos] != '"') return false;
  pos++;
  std::string value;
  while (pos < json.size()) {
    const char ch = json[pos++];
    if (ch == '"') {
      out = value;
      return true;
    }
    if (ch == '\\' && pos < json.size()) value.push_back(json[pos++]);
    else value.push_back(ch);
  }
  return false;
}

bool parseJsonStringArray(const std::string& json, const std::string& key, std::vector<std::string>& out) {
  out.clear();
  const std::string needle = "\"" + key + "\"";
  size_t pos = json.find(needle);
  if (pos == std::string::npos) return false;
  pos = json.find('[', pos + needle.size());
  if (pos == std::string::npos) return false;
  pos++;
  while (pos < json.size()) {
    while (pos < json.size() && (std::isspace((unsigned char)json[pos]) || json[pos] == ',')) pos++;
    if (pos >= json.size()) return false;
    if (json[pos] == ']') return true;
    if (json[pos] != '"') return false;
    pos++;
    std::string value;
    bool closed = false;
    while (pos < json.size()) {
      const char ch = json[pos++];
      if (ch == '"') { closed = true; break; }
      if (ch == '\\' && pos < json.size()) value.push_back(json[pos++]);
      else value.push_back(ch);
    }
    if (!closed) return false;
    out.push_back(value);
  }
  return false;
}

std::string esp32TrackJson(const Track& in) {
  Track t = in;
  t.clamp();
  std::ostringstream out;
  out << "{\"enabled\":" << (t.enabled && t.count > 0 ? "true" : "false")
      << ",\"loopAll\":" << (t.loopAll ? "true" : "false")
      << ",\"index\":" << (int)t.index
      << ",\"pass\":" << (int)t.pass
      << ",\"parts\":[";
  for (uint16_t i = 0; i < t.count; i++) {
    if (i) out << ",";
    out << "{\"g\":" << (int)t.parts[i].group
        << ",\"p\":" << (int)t.parts[i].preset
        << ",\"repeat\":" << (int)t.parts[i].repeat << "}";
  }
  out << "]}";
  return out.str();
}

bool parseEsp32TrackJson(const std::string& json, Track& out) {
  out.clear();
  const std::string quotedTrack = "\"track\"";
  size_t pos = json.find(quotedTrack);
  if (pos != std::string::npos) {
    pos = json.find('{', pos + quotedTrack.size());
  } else {
    pos = json.find('{');
  }
  if (pos == std::string::npos) return false;
  // Isolate the track object (balanced braces, including its parts array).
  int depth = 0;
  size_t end = pos;
  bool inString = false;
  for (; end < json.size(); end++) {
    const char ch = json[end];
    if (ch == '"' && (end == 0 || json[end - 1] != '\\')) inString = !inString;
    if (inString) continue;
    if (ch == '{') depth++;
    else if (ch == '}') {
      depth--;
      if (depth == 0) { end++; break; }
    }
  }
  if (end <= pos) return false;
  const std::string obj = json.substr(pos, end - pos);

  auto boolField = [&](const char* key, bool fallback) {
    const std::string needle = std::string("\"") + key + "\"";
    const size_t p = obj.find(needle);
    if (p == std::string::npos) return fallback;
    const size_t colon = obj.find(':', p + needle.size());
    if (colon == std::string::npos) return fallback;
    size_t v = colon + 1;
    while (v < obj.size() && std::isspace((unsigned char)obj[v])) v++;
    if (obj.compare(v, 4, "true") == 0) return true;
    if (obj.compare(v, 5, "false") == 0) return false;
    return fallback;
  };
  auto intField = [&](const char* key, int fallback) {
    const std::string needle = std::string("\"") + key + "\"";
    const size_t p = obj.find(needle);
    if (p == std::string::npos) return fallback;
    const size_t colon = obj.find(':', p + needle.size());
    if (colon == std::string::npos) return fallback;
    char* endPtr = nullptr;
    const long v = std::strtol(obj.c_str() + colon + 1, &endPtr, 10);
    if (endPtr == obj.c_str() + colon + 1) return fallback;
    return (int)v;
  };

  out.enabled = boolField("enabled", false);
  out.loopAll = boolField("loopAll", true);
  out.index = (uint16_t)std::max(0, intField("index", 0));
  out.pass = (uint16_t)std::max(0, intField("pass", 0));
  out.configRev = (uint32_t)std::max(0, intField("configRev", 0));

  const size_t partsKey = obj.find("\"parts\"");
  const size_t arrStart = partsKey == std::string::npos ? std::string::npos : obj.find('[', partsKey);
  if (arrStart != std::string::npos) {
    size_t p = arrStart + 1;
    while (p < obj.size() && out.count < kMaxTrackParts) {
      const size_t brace = obj.find('{', p);
      const size_t closeArr = obj.find(']', p);
      if (brace == std::string::npos || (closeArr != std::string::npos && closeArr < brace)) break;
      const size_t braceEnd = obj.find('}', brace + 1);
      if (braceEnd == std::string::npos) break;
      const std::string partObj = obj.substr(brace, braceEnd - brace + 1);
      auto partInt = [&](const char* key, int fallback) {
        const std::string needle = std::string("\"") + key + "\"";
        const size_t kp = partObj.find(needle);
        if (kp == std::string::npos) return fallback;
        const size_t colon = partObj.find(':', kp + needle.size());
        if (colon == std::string::npos) return fallback;
        char* ep = nullptr;
        const long v = std::strtol(partObj.c_str() + colon + 1, &ep, 10);
        if (ep == partObj.c_str() + colon + 1) return fallback;
        return (int)v;
      };
      TrackPart part;
      const int g = std::max(0, std::min(7, partInt("g", 0)));
      const int pr = std::max(0, std::min(7, partInt("p", 0)));
      part.group = (uint8_t)g;
      part.preset = (uint8_t)pr;
      part.repeat = (uint16_t)std::max(1, std::min(999, partInt("repeat", 1)));
      out.parts[out.count++] = part;
      p = braceEnd + 1;
    }
  }
  out.clamp();
  return true;
}

}  // namespace cavian
