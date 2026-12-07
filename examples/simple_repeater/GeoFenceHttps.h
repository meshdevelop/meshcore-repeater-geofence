#pragma once

// ESP32 HTTPS fetcher for the geofence location list (meshdevelop fork). Observer
// builds only (they have Wi-Fi and the certificate bundle the pull-OTA uses).
//
// The fetch runs in its own task, like DMC's `ota update`: a TLS handshake with
// certificate-bundle verification needs far more stack than the loop task has,
// and the mesh loop keeps forwarding meanwhile. The MQTT bridge is left running.
// Instead of pausing it, a fetch only starts when the internal heap has room for
// one more TLS session next to the bridge's; otherwise it waits and retries.

#if defined(ESP32) && defined(WITH_MQTT_BRIDGE)

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>

#include <atomic>

#include "GeoFenceFetch.h"
#include "helpers/NetworkLink.h"

extern const uint8_t rootca_crt_bundle_start[] asm("_binary_src_certs_x509_crt_bundle_bin_start") __attribute__((weak));
extern const uint8_t rootca_crt_bundle_end[] asm("_binary_src_certs_x509_crt_bundle_bin_end") __attribute__((weak));

// Room needed before a fetch starts: one TLS session (handshake buffers and
// certificate verify) plus margin for the bridge, and the task's own stack.
#define GEOFENCE_FETCH_MIN_FREE_HEAP    (72u * 1024u)
#define GEOFENCE_FETCH_MIN_LARGEST_HEAP (24u * 1024u)
#define GEOFENCE_FETCH_TASK_STACK       16384
#define GEOFENCE_FETCH_TIMEOUT_MS       20000

template <typename FS>
class GeoFenceHttpsFetcher : public GeoFenceFetch::Fetcher {
  FS* _fs;
  char _base[GEOFENCE_URL_SIZE];
  char _tmp[32];
  uint32_t _current_crc = 0;
  char _detail[40];
  std::atomic<int> _outcome{BUSY};
  std::atomic<bool> _running{false};

  static void taskEntry(void* param) {
    GeoFenceHttpsFetcher* self = static_cast<GeoFenceHttpsFetcher*>(param);
    int outcome = self->run();
    activeNetworkLink().unlockSwitching();
    self->_outcome.store(outcome, std::memory_order_release);
    self->_running.store(false, std::memory_order_release);
    vTaskDelete(nullptr);
  }

  bool beginHttps(HTTPClient& http, WiFiClientSecure& client, const char* url) {
    size_t bundle_len = (size_t)(rootca_crt_bundle_end - rootca_crt_bundle_start);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    client.setCACertBundle(rootca_crt_bundle_start, bundle_len);
#else
    (void)bundle_len;
    client.setCACertBundle(rootca_crt_bundle_start);
#endif
    client.setTimeout(GEOFENCE_FETCH_TIMEOUT_MS / 1000);
    if (!http.begin(client, url)) return false;
    http.useHTTP10(true);  // no chunked encoding: an unframed body, as for DMC's OTA
    http.setTimeout(GEOFENCE_FETCH_TIMEOUT_MS);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    return true;
  }

  int run() {
    char url[GEOFENCE_URL_SIZE + 16];

    // 1. version.txt: is there a different list?
    GeoFenceFetch::VersionLine version;
    {
      HTTPClient http;
      WiFiClientSecure client;
      if (!GeoFenceFetch::joinUrl(_base, "version.txt", url, sizeof(url)) || !beginHttps(http, client, url)) {
        snprintf(_detail, sizeof(_detail), "bad url");
        return FAILED;
      }
      int code = http.GET();
      if (code != HTTP_CODE_OK) {
        snprintf(_detail, sizeof(_detail), "version HTTP %d", code);
        http.end();
        return FAILED;
      }
      String body = http.getString();
      http.end();
      if (!GeoFenceFetch::parseVersionLine(body.c_str(), &version)) {
        snprintf(_detail, sizeof(_detail), "bad version.txt");
        return FAILED;
      }
    }
    if (version.file_crc == _current_crc) return UNCHANGED;

    // 2. repeaters.bin, streamed to the temporary file and checked on the way.
    HTTPClient http;
    WiFiClientSecure client;
    if (!GeoFenceFetch::joinUrl(_base, "repeaters.bin", url, sizeof(url)) || !beginHttps(http, client, url)) {
      snprintf(_detail, sizeof(_detail), "bad url");
      return FAILED;
    }
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
      snprintf(_detail, sizeof(_detail), "list HTTP %d", code);
      http.end();
      return FAILED;
    }
    _fs->remove(_tmp);
    File file = _fs->open(_tmp, "w", true);
    if (!file) {
      snprintf(_detail, sizeof(_detail), "cannot write");
      http.end();
      return FAILED;
    }
    GeoFenceFetch::ListReceiver rx;
    rx.begin(GEOFENCE_MAX_LIST_SIZE);
    WiFiClient* stream = http.getStreamPtr();
    uint8_t buf[512];
    uint32_t last_data = millis();
    bool ok = true;
    while (http.connected() || stream->available() > 0) {
      int avail = stream->available();
      if (avail <= 0) {
        if (millis() - last_data > GEOFENCE_FETCH_TIMEOUT_MS) break;
        delay(10);
        continue;
      }
      int n = stream->readBytes(buf, avail < (int)sizeof(buf) ? avail : (int)sizeof(buf));
      if (n <= 0) continue;
      last_data = millis();
      if (!rx.feed(buf, (size_t)n) || file.write(buf, (size_t)n) != (size_t)n) {
        ok = false;
        break;
      }
    }
    file.close();
    http.end();
    GeoFence::ListError err = ok ? rx.finish() : rx.error();
    if (!ok && err == GeoFence::LIST_OK) {
      snprintf(_detail, sizeof(_detail), "write failed");
      _fs->remove(_tmp);
      return FAILED;
    }
    if (err != GeoFence::LIST_OK) {
      snprintf(_detail, sizeof(_detail), "download %s", GeoFence::listErrorText(err));
      _fs->remove(_tmp);
      return FAILED;
    }
    return DOWNLOADED;
  }

 public:
  explicit GeoFenceHttpsFetcher(FS* fs) : _fs(fs) { _detail[0] = '\0'; }

  bool start(const char* base_url, uint32_t current_file_crc, const char* tmp_path, char* why,
             size_t why_size) override {
    if (_running.load(std::memory_order_acquire)) {
      snprintf(why, why_size, "busy");
      return false;
    }
    if (rootca_crt_bundle_start == nullptr || rootca_crt_bundle_end <= rootca_crt_bundle_start) {
      snprintf(why, why_size, "no cert bundle");
      return false;
    }
    if (!activeNetworkLink().isConnected()) {
      snprintf(why, why_size, "no %s", activeNetworkLink().mediumName());
      return false;
    }
    size_t free_heap = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (free_heap < GEOFENCE_FETCH_MIN_FREE_HEAP || largest < GEOFENCE_FETCH_MIN_LARGEST_HEAP) {
      snprintf(why, why_size, "low memory %uk/%uk", (unsigned)(free_heap / 1024), (unsigned)(largest / 1024));
      return false;
    }
    snprintf(_base, sizeof(_base), "%s", base_url);
    snprintf(_tmp, sizeof(_tmp), "%s", tmp_path);
    _current_crc = current_file_crc;
    _detail[0] = '\0';
    _outcome.store(BUSY, std::memory_order_release);
    _running.store(true, std::memory_order_release);
    activeNetworkLink().lockSwitching();
    if (xTaskCreatePinnedToCore(taskEntry, "geofetch", GEOFENCE_FETCH_TASK_STACK, this, 1, nullptr, 1) != pdPASS) {
      activeNetworkLink().unlockSwitching();
      _running.store(false, std::memory_order_release);
      snprintf(why, why_size, "task failed");
      return false;
    }
    return true;
  }

  Outcome poll(char* detail, size_t detail_size) override {
    if (_running.load(std::memory_order_acquire)) return BUSY;
    snprintf(detail, detail_size, "%s", _detail);
    return (Outcome)_outcome.load(std::memory_order_acquire);
  }
};

#endif  // ESP32 && WITH_MQTT_BRIDGE
