#pragma once

// Downloading the geofence location list (meshdevelop fork): the parts that need
// no network, so the native tests cover them. GeoFenceHttps.h has the ESP32
// HTTPS fetcher; GeoFenceFilter.h drives both from the main loop.
//
// The published list (meshdevelop/meshcore-repeater-locations) has two files:
//   version.txt   "MCRL <format> <generated> <count> <file_crc32> <content_crc32>"
//   repeaters.bin the list itself; its trailer is <file_crc32>
// A repeater fetches version.txt first and downloads repeaters.bin only when
// file_crc32 differs from the list it holds, so most days write nothing.

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "GeoFence.h"

#define GEOFENCE_DEFAULT_URL "https://meshdevelop.github.io/meshcore-repeater-locations"
#define GEOFENCE_URL_SIZE    112

namespace GeoFenceFetch {

static const uint32_t BOOT_DELAY_MS = 90UL * 1000;             // let Wi-Fi, NTP and MQTT settle
static const uint32_t DAILY_MS = 24UL * 60 * 60 * 1000;
static const uint32_t RETRY_FAILED_MS = 60UL * 60 * 1000;      // download or list failed
static const uint32_t RETRY_DEFERRED_MS = 5UL * 60 * 1000;     // no Wi-Fi or not enough memory yet

struct VersionLine {
  uint8_t format = 0;
  uint32_t generated = 0, count = 0, file_crc = 0, content_crc = 0;
};

// False for anything that isn't a version line this firmware can use.
inline bool parseVersionLine(const char* text, VersionLine* out) {
  if (text == nullptr || strncmp(text, "MCRL ", 5) != 0) return false;
  const char* p = text + 5;
  unsigned long v[5];
  for (int i = 0; i < 5; i++) {
    char* end = nullptr;
    v[i] = strtoul(p, &end, i < 3 ? 10 : 16);
    if (end == p || (*end != ' ' && *end != '\n' && *end != '\r' && *end != '\0')) return false;
    if ((i < 4) != (*end == ' ')) return false;  // exactly five fields
    p = end + (*end == ' ' ? 1 : 0);
  }
  if (v[0] != GeoFence::FORMAT_VERSION) return false;
  out->format = (uint8_t)v[0];
  out->generated = (uint32_t)v[1];
  out->count = (uint32_t)v[2];
  out->file_crc = (uint32_t)v[3];
  out->content_crc = (uint32_t)v[4];
  return true;
}

// "https://host/path" (no trailing slash needed) + "/" + file.
inline bool joinUrl(const char* base, const char* file, char* out, size_t size) {
  size_t len = strlen(base);
  bool slash = len > 0 && base[len - 1] == '/';
  int n = snprintf(out, size, "%s%s%s", base, slash ? "" : "/", file);
  return n > 0 && (size_t)n < size;
}

inline bool validBaseUrl(const char* url) {
  return url != nullptr && strncmp(url, "https://", 8) == 0 && strlen(url) > 8 && strlen(url) < GEOFENCE_URL_SIZE &&
         strchr(url, ' ') == nullptr;
}

// Checks repeaters.bin as it streams in: the header once 32 bytes are there
// (so an oversized or foreign file is refused before it is stored), the size,
// and the CRC over everything but the trailer.
class ListReceiver {
  uint8_t _header[GeoFence::HEADER_SIZE];
  uint8_t _trailer[GeoFence::TRAILER_SIZE];
  size_t _received = 0, _expected = 0, _max_size = 0;
  uint32_t _crc = 0;
  GeoFence::ListError _error = GeoFence::LIST_OK;

 public:
  void begin(size_t max_size) {
    _received = _expected = 0;
    _max_size = max_size;
    _crc = 0;
    _error = GeoFence::LIST_OK;
  }

  // False once the data can't be a usable list; error() says why.
  bool feed(const uint8_t* data, size_t len) {
    if (_error != GeoFence::LIST_OK) return false;
    for (size_t i = 0; i < len; i++) {
      uint8_t b = data[i];
      size_t pos = _received;
      if (pos >= GeoFence::HEADER_SIZE && pos >= _expected) {
        _error = GeoFence::LIST_ERR_LENGTH;  // more than the header announced
        return false;
      }
      _received++;
      if (pos < GeoFence::HEADER_SIZE) {
        _header[pos] = b;
        if (pos + 1 == GeoFence::HEADER_SIZE) {
          GeoFence::ListInfo info;
          _error = GeoFence::parseHeader(_header, GeoFence::HEADER_SIZE, &info);
          if (_error == GeoFence::LIST_OK) {
            _expected = GeoFence::expectedSize(info);
            if (_expected > _max_size) _error = GeoFence::LIST_ERR_LENGTH;
          }
        }
      }
      if (_expected == 0 || pos < _expected - GeoFence::TRAILER_SIZE) {
        _crc = GeoFence::crc32(&b, 1, _crc);
      } else {
        _trailer[pos - (_expected - GeoFence::TRAILER_SIZE)] = b;
      }
      if (_error != GeoFence::LIST_OK) return false;
    }
    return true;
  }

  // After the last byte: is it a complete list with a matching checksum?
  GeoFence::ListError finish() {
    if (_error != GeoFence::LIST_OK) return _error;
    if (_received < GeoFence::HEADER_SIZE) return _error = GeoFence::LIST_ERR_SHORT;
    if (_received != _expected) return _error = GeoFence::LIST_ERR_LENGTH;
    if (GeoFence::readU32(_trailer) != _crc) return _error = GeoFence::LIST_ERR_CRC;
    return GeoFence::LIST_OK;
  }

  GeoFence::ListError error() const { return _error; }
  size_t received() const { return _received; }
  size_t expected() const { return _expected; }
  uint32_t fileCrc() const { return GeoFence::readU32(_trailer); }
};

// When to fetch next. Times are millis(); comparisons survive the wrap.
class Schedule {
  uint32_t _next = 0;
  bool _armed = false;

 public:
  void at(uint32_t when) {
    _next = when;
    _armed = true;
  }
  void afterBoot(uint32_t now) { at(now + BOOT_DELAY_MS); }
  void afterSuccess(uint32_t now) { at(now + DAILY_MS); }
  void afterFailure(uint32_t now) { at(now + RETRY_FAILED_MS); }
  void afterDeferral(uint32_t now) { at(now + RETRY_DEFERRED_MS); }
  void now(uint32_t now) { at(now); }
  bool due(uint32_t now) const { return _armed && (int32_t)(now - _next) >= 0; }
  bool armed() const { return _armed; }
  uint32_t next() const { return _next; }
};

// What the filter needs from a downloader. The ESP32 one runs in its own task;
// tests use a fake.
class Fetcher {
 public:
  enum Outcome { BUSY, DOWNLOADED, UNCHANGED, FAILED };

  virtual ~Fetcher() {}
  // Starts a fetch from base_url. The new list, if any, goes to `tmp_path`.
  // False when it can't start now (no network, low memory); `why` says so.
  virtual bool start(const char* base_url, uint32_t current_file_crc, const char* tmp_path, char* why,
                     size_t why_size) = 0;
  // BUSY until the fetch ends; then the outcome, with a short detail on failure.
  virtual Outcome poll(char* detail, size_t detail_size) = 0;
};

}  // namespace GeoFenceFetch
