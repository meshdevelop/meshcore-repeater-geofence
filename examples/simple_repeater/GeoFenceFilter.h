#pragma once

// The geofence rule of the repeater packet filter (meshdevelop fork): drop group
// texts on listed channels whose path starts inside a circle. GeoFence.h has
// the list format and the vote; this file has the settings, the `filter geo`
// commands, loading the list from flash, and the check Filter.cpp calls.
//
// Kept apart from DMC's FilterPrefs on purpose: DMC appends fields to that
// struct, so fields of ours appended there would shift on the next sync. The
// settings live in their own file with a magic and a version instead.
//
// Header-only so the native tests build it with Filter.cpp. Built on every board,
// with what a board can carry: the full location list (GeoFence.h, ~43 KB in
// PSRAM) only where there is memory for it, the download only on observer builds
// with Wi-Fi, and everywhere the prefix list (GeoFencePrefix.h), filled by CLI.
// Where the full list is loaded it is used; otherwise the prefix list is.

#define GEOFENCE_SUPPORTED 1  // the rule itself: every board

#ifndef GEOFENCE_FULL_LIST
  #if !defined(NRF52_PLATFORM) && !defined(STM32_PLATFORM) && !defined(RP2040_PLATFORM)
    #define GEOFENCE_FULL_LIST 1
  #else
    #define GEOFENCE_FULL_LIST 0  // not enough memory: prefix list only
  #endif
#endif

#if GEOFENCE_SUPPORTED

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <Arduino.h>
#include <helpers/IdentityStore.h>  // File and the platform filesystem, as ClientACL uses
#include "Mesh.h"
#include "ChannelKey.h"
#include "GeoFence.h"
#include "GeoFenceFetch.h"
#include "GeoFencePrefix.h"
#include "GeoFenceRun.h"

#if defined(ESP32)
  #include <esp_heap_caps.h>
#endif

#define GEOFENCE_PREFS_FILE "/geofence_prefs"
#define GEOFENCE_LIST_FILE  "/geofence.bin"
#define GEOFENCE_TMP_FILE   "/geofence.tmp"
#define GEOFENCE_PREFIX_FILE "/geofence_pfx"
#define GEOFENCE_PREFIX_PAGE 12  // entries per `filter geo prefix list` page

#define GEOFENCE_CHANNEL_COUNT 4
#define GEOFENCE_ALL_CHANNELS  "*"  // list entry: every group text, whatever its channel
#define GEOFENCE_NAME_SIZE     32
#define GEOFENCE_MAX_LIST_SIZE (256u * 1024u)  // ~37k repeaters; a bigger file is refused
#define GEOFENCE_MIN_KM        0.1
#define GEOFENCE_MAX_KM        500.0
#define GEOFENCE_JUMP_DEFAULT_KM 25.0   // `filter geo jump on`
#define GEOFENCE_JUMP_MIN_KM     10.0
#define GEOFENCE_JUMP_MAX_KM     300.0

#include "GeoFenceHttps.h"  // ESP32 observer builds only; needs the defines above

static const char GEOFENCE_HELP[] =
    "> filter geo [on|off|<lat> <lon> <km>|channel [list|add|remove] <Public|#name|*>|jump [on|off|<km>]|run|prefix|list|update|url]";
static const char GEOFENCE_PREFIX_HELP[] = "> filter geo prefix [add <hex>[:2|:3] ...|remove <hex> ...|clear|list [page]]";
static const char GEOFENCE_RUN_HELP[] =
    "> filter geo run [on|off|fast <count> <min>|slow <count> <min>|fast off|slow off|channel [list|add|remove] <Public|#name|*>]";
static const char GEOFENCE_SAVE_ERROR[] = "> Geo: error could not save settings";

struct GeoFencePrefs {
  bool enabled = false;
  double lat = 0, lon = 0, radius_km = 0;  // radius 0 = no circle set yet
  char channels[GEOFENCE_CHANNEL_COUNT][GEOFENCE_NAME_SIZE] = {{'P', 'u', 'b', 'l', 'i', 'c', '\0'}};
  char url[GEOFENCE_URL_SIZE] = GEOFENCE_DEFAULT_URL;  // where the list is fetched from
  double jump_km = 0;  // impossible jump between two hops (GeoFence::classifyWithJump), 0 = off
  GeoFenceRun::Settings run;  // the run block, and the channels it drops on
  char run_channels[GEOFENCE_CHANNEL_COUNT][GEOFENCE_NAME_SIZE] = {{'P', 'u', 'b', 'l', 'i', 'c', '\0'}};
};

// Settings file: "GEOF", version (2), enabled, lat/lon (i32 microdegrees),
// radius (u32 metres), channel count, each name NUL-terminated, then the list
// URL NUL-terminated (version 2; a version-1 file gets the default URL). Behind
// the URL, since v1.19.0.11: the jump distance (u32 metres). Still version 2: older
// firmware ignores what follows the URL, and would refuse a version 3 and lose the
// circle; a file without it means off. Behind that, since v1.19.0.12, the run block:
// enabled, fast count and minutes, slow count and minutes, channel count (a byte
// each), then each name NUL-terminated. Missing, cut or out of range: its defaults.
namespace GeoFencePrefsCodec {

static const uint8_t VERSION = 2;
static const size_t MAX_SIZE = 4 + 1 + 1 + 12 + 1 + GEOFENCE_CHANNEL_COUNT * GEOFENCE_NAME_SIZE + GEOFENCE_URL_SIZE + 4 +
                               6 + GEOFENCE_CHANNEL_COUNT * GEOFENCE_NAME_SIZE;

inline void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

typedef char Names[GEOFENCE_CHANNEL_COUNT][GEOFENCE_NAME_SIZE];

// Appends the names in use at *n; returns how many.
inline uint8_t encodeNames(const Names& names, uint8_t* out, size_t* n) {
  uint8_t count = 0;
  for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++) {
    if (names[i][0] == '\0') continue;
    size_t len = strnlen(names[i], GEOFENCE_NAME_SIZE - 1);
    memcpy(out + *n, names[i], len);
    *n += len;
    out[(*n)++] = '\0';
    count++;
  }
  return count;
}

// Reads `count` names at *pos into names, which must be empty.
inline bool decodeNames(const uint8_t* data, size_t len, uint8_t count, size_t* pos, Names& names) {
  if (count > GEOFENCE_CHANNEL_COUNT) return false;
  for (int i = 0; i < count; i++) {
    size_t start = *pos;
    while (*pos < len && data[*pos] != '\0') (*pos)++;
    size_t name_len = *pos - start;
    if (*pos >= len || name_len == 0 || name_len >= GEOFENCE_NAME_SIZE) return false;
    memcpy(names[i], data + start, name_len);
    names[i][name_len] = '\0';
    (*pos)++;
  }
  return true;
}

// The run block at `pos`; false (and the prefs untouched) when it isn't all there.
inline bool decodeRun(const uint8_t* data, size_t len, size_t pos, GeoFencePrefs* p) {
  if (len < pos + 6) return false;
  GeoFenceRun::Settings run;
  run.enabled = data[pos] != 0;
  run.fast_count = data[pos + 1];
  run.fast_mins = data[pos + 2];
  run.slow_count = data[pos + 3];
  run.slow_mins = data[pos + 4];
  uint8_t count = data[pos + 5];
  pos += 6;
  Names names = {};
  if (!GeoFenceRun::validSettings(run) || !decodeNames(data, len, count, &pos, names)) return false;
  p->run = run;
  memcpy(p->run_channels, names, sizeof(names));
  return true;
}

inline size_t encode(const GeoFencePrefs& prefs, uint8_t* out) {
  size_t n = 0;
  memcpy(out, "GEOF", 4); n += 4;
  out[n++] = VERSION;
  out[n++] = prefs.enabled ? 1 : 0;
  put32(out + n, (uint32_t)(int32_t)lround(prefs.lat * 1e6)); n += 4;
  put32(out + n, (uint32_t)(int32_t)lround(prefs.lon * 1e6)); n += 4;
  put32(out + n, (uint32_t)lround(prefs.radius_km * 1000)); n += 4;
  size_t count_at = n++;
  out[count_at] = encodeNames(prefs.channels, out, &n);
  size_t url_len = strnlen(prefs.url, GEOFENCE_URL_SIZE - 1);
  memcpy(out + n, prefs.url, url_len);
  n += url_len;
  out[n++] = '\0';
  put32(out + n, (uint32_t)lround(prefs.jump_km * 1000)); n += 4;
  out[n++] = prefs.run.enabled ? 1 : 0;
  out[n++] = prefs.run.fast_count;
  out[n++] = prefs.run.fast_mins;
  out[n++] = prefs.run.slow_count;
  out[n++] = prefs.run.slow_mins;
  size_t run_count_at = n++;
  out[run_count_at] = encodeNames(prefs.run_channels, out, &n);
  return n;
}

// False (and `out` untouched) for anything that isn't a complete version-1 or -2 file.
inline bool decode(const uint8_t* data, size_t len, GeoFencePrefs* out) {
  if (len < 19 || memcmp(data, "GEOF", 4) != 0 || data[4] < 1 || data[4] > VERSION) return false;
  GeoFencePrefs p;
  for (auto& ch : p.channels) ch[0] = '\0';
  p.enabled = data[5] != 0;
  p.lat = (int32_t)GeoFence::readU32(data + 6) / 1e6;
  p.lon = (int32_t)GeoFence::readU32(data + 10) / 1e6;
  p.radius_km = GeoFence::readU32(data + 14) / 1000.0;
  uint8_t count = data[18];
  if (count > GEOFENCE_CHANNEL_COUNT) return false;
  if (p.lat < -90 || p.lat > 90 || p.lon < -180 || p.lon > 180 || p.radius_km > GEOFENCE_MAX_KM) return false;
  size_t pos = 19;
  if (!decodeNames(data, len, count, &pos, p.channels)) return false;
  if (data[4] >= 2) {
    size_t start = pos;
    while (pos < len && data[pos] != '\0') pos++;
    size_t url_len = pos - start;
    if (pos >= len || url_len >= GEOFENCE_URL_SIZE) return false;
    memcpy(p.url, data + start, url_len);
    p.url[url_len] = '\0';
    if (!GeoFenceFetch::validBaseUrl(p.url)) return false;
    pos++;
    if (len - pos >= 4) {
      double km = GeoFence::readU32(data + pos) / 1000.0;
      // out of range: off, without giving up the circle
      if (km >= GEOFENCE_JUMP_MIN_KM && km <= GEOFENCE_JUMP_MAX_KM) p.jump_km = km;
      decodeRun(data, len, pos + 4, &p);
    }
  }
  *out = p;
  return true;
}

}  // namespace GeoFencePrefsCodec

class GeoFenceFilter {
 public:
  enum ListState : uint8_t { LIST_NONE, LIST_LOADED, LIST_BAD, LIST_NO_MEMORY };
  enum FetchResult : uint8_t { FETCH_NEVER, FETCH_NEW, FETCH_UNCHANGED, FETCH_FAILED, FETCH_WAITING };

  struct Counters {
    uint32_t checked = 0;  // group texts on a listed channel (or any, with *) with a 2/3-byte path
    uint32_t judged = 0;   // ... of which at least one hop could be placed
    uint32_t inside = 0;   // ... of which started inside: dropped (or would be, in dry run)
    uint32_t heading_out = 0;  // ... of those, dropped because the route heads out of the circle
    uint32_t jump = 0;         // ... of those, dropped because the path behind an impossible jump starts inside
  };

  struct Key {
    uint8_t hash;
    uint8_t secret[PUB_KEY_SIZE];
  };

  // Same derivation as Filter::getChannelHash.
  static void deriveKey(const char* name, Key* key) {
    static const uint8_t PUBLIC_SECRET[16] = {0x8B, 0x33, 0x87, 0xE9, 0xC5, 0xCD, 0xEA, 0x6A,
                                              0xC9, 0xE5, 0xED, 0xBA, 0xA1, 0x15, 0xCD, 0x72};
    memset(key->secret, 0, sizeof(key->secret));
    if (strcmp(name, "Public") == 0) {
      memcpy(key->secret, PUBLIC_SECRET, sizeof(PUBLIC_SECRET));
    } else {
      mesh::Utils::sha256(key->secret, 16, (const uint8_t*)name, strlen(name));
    }
    mesh::Utils::sha256(&key->hash, 1, key->secret, 16);
  }

 private:
  GeoFencePrefs _prefs;
  Key _keys[GEOFENCE_CHANNEL_COUNT] = {};
  Key _run_keys[GEOFENCE_CHANNEL_COUNT] = {};
  bool _keys_derived = false;  // by load(), never in the constructor

  GeoFencePrefix::List _prefixes;        // the prefix list; the lookup where no full list is loaded
  bool _full_list = GEOFENCE_FULL_LIST;  // whether this build can hold the full list

  GeoFence::LocationList _list;
  uint8_t* _list_buf = nullptr;
  ListState _list_state = LIST_NONE;
  GeoFence::ListError _list_error = GeoFence::LIST_OK;
  Counters _cnt;

  // The run block (GeoFenceRun.h)
  GeoFenceRun::Tracker _run;
  uint32_t _run_dropped = 0;
  bool _msg_in_run = false;   // the group text being judged: did a run go on when it came in,
  bool _msg_through = false;  // ... and did it come through the circle

  // Downloading the list (observer builds; a fake in the tests)
  GeoFenceFetch::Fetcher* _fetcher = nullptr;
  bool _fetcher_checked = false;
  GeoFenceFetch::Schedule _schedule;
  bool _fetching = false;
  bool _update_requested = false;
  FetchResult _fetch_result = FETCH_NEVER;
  char _fetch_detail[40] = "";
  uint32_t _fetch_at = 0;  // millis() of the last result
  uint32_t _now = 0;       // millis() as of the last loop()

  static bool validChannelName(const char* name) {
    return name != nullptr && strlen(name) < GEOFENCE_NAME_SIZE &&
           (strcmp(name, "Public") == 0 || strcmp(name, GEOFENCE_ALL_CHANNELS) == 0 ||
            ChannelKey::isHashtagName(name));
  }

  typedef GeoFencePrefsCodec::Names Names;  // a channel list: of the geofence, or of the run block

  static bool isAll(const char* name) { return strcmp(name, GEOFENCE_ALL_CHANNELS) == 0; }
  static bool hasAll(const Names& names) {
    for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++)
      if (isAll(names[i])) return true;
    return false;
  }

  void deriveKeys() {
    for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++) {
      if (_prefs.channels[i][0] != '\0') deriveKey(_prefs.channels[i], &_keys[i]);
      if (_prefs.run_channels[i][0] != '\0') deriveKey(_prefs.run_channels[i], &_run_keys[i]);
    }
    _keys_derived = true;
  }

  // With * every group text counts and no key is needed: the path the verdict
  // rests on is outside the encryption. Otherwise the MAC must check out under
  // a listed channel's key.
  static bool onChannels(const mesh::Packet* packet, const Names& names, const Key* keys) {
    if (hasAll(names)) return true;
    uint8_t hash = packet->payload[0];
    for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++) {
      if (names[i][0] == '\0' || isAll(names[i]) || keys[i].hash != hash) continue;
      uint8_t data[MAX_PACKET_PAYLOAD + 1];
      if (mesh::Utils::MACThenDecrypt(keys[i].secret, data, &packet->payload[PATH_HASH_SIZE],
                                      packet->payload_len - PATH_HASH_SIZE) > 0)
        return true;
    }
    return false;
  }

  static void freeBuffer(uint8_t* buf) {
    if (buf == nullptr) return;
#if defined(ESP32)
    heap_caps_free(buf);
#else
    free(buf);
#endif
  }

  void freeList() {
    _list.clear();
    freeBuffer(_list_buf);
    _list_buf = nullptr;
  }

  // PSRAM only on ESP32: the internal heap is what the MQTT TLS sessions need.
  static uint8_t* allocList(size_t size) {
#if defined(ESP32)
    return (uint8_t*)heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
#else
    return (uint8_t*)malloc(size);
#endif
  }

  template <typename FS>
  static File openRead(FS* fs, const char* path) {
#if defined(RP2040_PLATFORM)
    return fs->open(path, "r");
#else
    return fs->open(path);
#endif
  }

  // Appends `text` whole, or not at all; then marks the reply as cut.
  static void append(char* reply, size_t size, const char* text, bool* cut) {
    if (*cut) return;
    size_t used = strlen(reply), len = strlen(text);
    if (used + len + 3 < size) {
      memcpy(reply + used, text, len + 1);
    } else {
      memcpy(reply + used, " +", 3);  // more than fits
      *cut = true;
    }
  }

  // With * listed the status line shows just "*": the named channels then make no
  // difference. `channel list` (named = true) also lists the named channels,
  // which apply again when * is removed.
  static void formatChannels(const Names& names, char* reply, size_t size, bool named = false) {
    bool cut = false, any = false;
    if (hasAll(names)) {
      append(reply, size, named ? "* (all group texts)" : "*", &cut);
      if (!named) return;
      for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++) {
        if (names[i][0] == '\0' || isAll(names[i])) continue;
        append(reply, size, any ? "," : ", ", &cut);
        append(reply, size, names[i], &cut);
        any = true;
      }
      return;
    }
    for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++) {
      if (names[i][0] == '\0') continue;
      append(reply, size, any ? "," : "", &cut);
      append(reply, size, names[i], &cut);
      any = true;
    }
    if (!any) append(reply, size, "none", &cut);
  }

  // Unix time as "2026-12-06 12:41Z" (days-from-civil inverse, no libc time).
  static void formatUtc(uint32_t t, char* out, size_t size) {
    uint32_t days = t / 86400, secs = t % 86400;
    int32_t z = (int32_t)days + 719468;
    int32_t era = z / 146097;
    uint32_t doe = (uint32_t)(z - era * 146097);
    uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int32_t y = (int32_t)yoe + era * 400;
    uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    uint32_t mp = (5 * doy + 2) / 153;
    uint32_t d = doy - (153 * mp + 2) / 5 + 1;
    uint32_t m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y++;
    snprintf(out, size, "%04d-%02u-%02u %02u:%02uZ", (int)y, (unsigned)m, (unsigned)d, (unsigned)(secs / 3600),
             (unsigned)(secs % 3600 / 60));
  }

  static void formatAge(uint32_t ms, char* out, size_t size) {
    uint32_t min = ms / 60000;
    if (min < 120) snprintf(out, size, "%lum", (unsigned long)min);
    else snprintf(out, size, "%luh", (unsigned long)(min / 60));
  }

  void formatFetch(char* reply, size_t size) const {
    char age[12];
    formatAge(_now - _fetch_at, age, sizeof(age));
    size_t used = strlen(reply);
    if (_fetching) {
      snprintf(reply + used, size - used, ", fetch running");
      return;
    }
    switch (_fetch_result) {
      case FETCH_NEW: snprintf(reply + used, size - used, ", fetched new %s ago", age); break;
      case FETCH_UNCHANGED: snprintf(reply + used, size - used, ", checked %s ago, unchanged", age); break;
      case FETCH_FAILED: snprintf(reply + used, size - used, ", fetch failed %s ago: %s", age, _fetch_detail); break;
      case FETCH_WAITING: snprintf(reply + used, size - used, ", fetch waiting: %s", _fetch_detail); break;
      default: snprintf(reply + used, size - used, ", not fetched yet"); break;
    }
  }

  void formatList(char* reply, size_t size) const {
    if (!_full_list) {  // the prefix list is the list on these builds
      snprintf(reply + strlen(reply), size - strlen(reply), "list %u", (unsigned)_prefixes.count());
      return;
    }
    formatFullList(reply, size);
    if (_list_state != LIST_LOADED && _prefixes.count() > 0) {
      snprintf(reply + strlen(reply), size - strlen(reply), " (prefix list %u)", (unsigned)_prefixes.count());
    }
  }

  void formatFullList(char* reply, size_t size) const {
    switch (_list_state) {
      case LIST_LOADED:
        snprintf(reply + strlen(reply), size - strlen(reply), "list %lu",
                 (unsigned long)_list.count());
        break;
      case LIST_BAD:
        snprintf(reply + strlen(reply), size - strlen(reply), "list bad (%s)",
                 GeoFence::listErrorText(_list_error));
        break;
      case LIST_NO_MEMORY:
        snprintf(reply + strlen(reply), size - strlen(reply), "list no memory");
        break;
      default:
        snprintf(reply + strlen(reply), size - strlen(reply), "list none");
        break;
    }
  }

  template <typename FS>
  static GeoFenceFetch::Fetcher* defaultFetcher(FS* fs) {
#if defined(ESP32) && defined(WITH_MQTT_BRIDGE)
    static GeoFenceHttpsFetcher<FS> fetcher(fs);
    return &fetcher;
#else
    (void)fs;
    return nullptr;
#endif
  }

  // Replaces a file; true only when all of it was written.
  template <typename FS>
  static bool writeFile(FS* fs, const char* path, const uint8_t* data, size_t len) {
    fs->remove(path);
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
    File file = fs->open(path, FILE_O_WRITE);
#elif defined(RP2040_PLATFORM)
    File file = fs->open(path, "w");
#else
    File file = fs->open(path, "w", true);
#endif
    if (!file) return false;
    size_t written = file.write(data, len);
    file.close();
    return written == len;
  }

  // A downloaded list is checked in full, from flash, before it replaces the
  // one in use; a bad one is discarded and the old list stays.
  template <typename FS>
  void finishFetch(FS* fs, GeoFenceFetch::Fetcher::Outcome outcome, const char* detail, uint32_t now) {
    _fetch_at = now;
    _fetch_detail[0] = '\0';
    if (outcome == GeoFenceFetch::Fetcher::UNCHANGED) {
      _fetch_result = FETCH_UNCHANGED;
      _schedule.afterSuccess(now);
      return;
    }
    if (outcome != GeoFenceFetch::Fetcher::DOWNLOADED) {
      _fetch_result = FETCH_FAILED;
      snprintf(_fetch_detail, sizeof(_fetch_detail), "%s", detail);
      _schedule.afterFailure(now);
      return;
    }
    uint8_t* buf = nullptr;
    GeoFence::LocationList list;
    GeoFence::ListError err;
    ListState state = readList(fs, GEOFENCE_TMP_FILE, &buf, &list, &err);
    fs->remove(GEOFENCE_TMP_FILE);
    if (state != LIST_LOADED) {
      _fetch_result = FETCH_FAILED;
      snprintf(_fetch_detail, sizeof(_fetch_detail), "new list %s",
               state == LIST_NO_MEMORY ? "no memory" : GeoFence::listErrorText(err));
      _schedule.afterFailure(now);
      return;
    }
    freeList();
    _list_buf = buf;
    _list = list;
    _list_state = LIST_LOADED;
    _list_error = GeoFence::LIST_OK;
    _fetch_result = FETCH_NEW;
    if (!writeFile(fs, GEOFENCE_LIST_FILE, _list_buf, GeoFence::expectedSize(_list.info()))) {
      snprintf(_fetch_detail, sizeof(_fetch_detail), "not saved");
    }
    _schedule.afterSuccess(now);
  }

  static bool parseNumber(const char* s, double lo, double hi, double* out) {
    if (s == nullptr || s[0] == '\0') return false;
    char* end = nullptr;
    double v = strtod(s, &end);
    if (end == s || *end != '\0' || !(v >= lo && v <= hi)) return false;
    *out = v;
    return true;
  }

 public:
  // No crypto here: the filter is part of the repeater object, created before
  // setup(), and on nRF52 SHA-256 runs on the CC310 hardware that board.begin()
  // only switches on in setup() (hashing here hung the SenseCAP Solar at
  // power-on). load() derives the keys.
  GeoFenceFilter() {}
  ~GeoFenceFilter() { freeList(); }
  GeoFenceFilter(const GeoFenceFilter&) = delete;
  GeoFenceFilter& operator=(const GeoFenceFilter&) = delete;

  const GeoFencePrefs& prefs() const { return _prefs; }
  // * is listed: every group text is judged, whatever its channel.
  bool allChannels() const { return hasAll(_prefs.channels); }
  // Named channels listed (* not counted).
  uint8_t namedChannelCount() const {
    uint8_t n = 0;
    for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++)
      n += _prefs.channels[i][0] != '\0' && !isAll(_prefs.channels[i]);
    return n;
  }
  const Counters& counters() const { return _cnt; }
  ListState listState() const { return _list_state; }
  const GeoFence::LocationList& list() const { return _list; }
  const GeoFencePrefix::List& prefixes() const { return _prefixes; }
  bool keysDerived() const { return _keys_derived; }
  bool fullListSupported() const { return _full_list; }
  // Tests: behave like a build with or without the full list.
  void setFullListSupported(bool on) { _full_list = on; }
  // The full list and a circle are there, so they are used; else the prefix list.
  bool usingFullList() const { return _full_list && _prefs.radius_km > 0 && _list_state == LIST_LOADED; }
  bool active() const { return _prefs.enabled && (usingFullList() || _prefixes.count() > 0); }

  // Settings and list from flash; missing files leave the defaults (off, no list).
  template <typename FS>
  void load(FS* fs) {
    if (fs == nullptr) return;
    if (fs->exists(GEOFENCE_PREFS_FILE)) {
      File file = openRead(fs, GEOFENCE_PREFS_FILE);
      if (file) {
        uint8_t buf[GeoFencePrefsCodec::MAX_SIZE];
        int got = file.read(buf, sizeof(buf));
        file.close();
        GeoFencePrefs p;
        if (got > 0 && GeoFencePrefsCodec::decode(buf, (size_t)got, &p)) _prefs = p;
      }
    }
    deriveKeys();
    if (_full_list) loadList(fs);
    loadPrefixes(fs);
  }

  template <typename FS>
  void loadPrefixes(FS* fs) {
    _prefixes.clear();
    if (fs == nullptr || !fs->exists(GEOFENCE_PREFIX_FILE)) return;
    File file = openRead(fs, GEOFENCE_PREFIX_FILE);
    if (!file) return;
    static uint8_t buf[GeoFencePrefix::Codec::MAX_SIZE + 1];  // static: 1 KB off the stack
    int got = file.read(buf, sizeof(buf));
    file.close();
    if (got > 0 && !GeoFencePrefix::Codec::decode(buf, (size_t)got, &_prefixes)) _prefixes.clear();
  }

  template <typename FS>
  bool savePrefixes(FS* fs) const {
    if (fs == nullptr) return false;
    static uint8_t buf[GeoFencePrefix::Codec::MAX_SIZE];
    size_t len = GeoFencePrefix::Codec::encode(_prefixes, buf);
    return writeFile(fs, GEOFENCE_PREFIX_FILE, buf, len);
  }

  template <typename FS>
  bool save(FS* fs) const {
    if (fs == nullptr) return false;
    uint8_t buf[GeoFencePrefsCodec::MAX_SIZE];
    size_t len = GeoFencePrefsCodec::encode(_prefs, buf);
    return writeFile(fs, GEOFENCE_PREFS_FILE, buf, len);
  }

  // Reads a list file into a new buffer. On success *buf_out owns the bytes and
  // *list_out points into them; on failure nothing is kept.
  template <typename FS>
  static ListState readList(FS* fs, const char* path, uint8_t** buf_out, GeoFence::LocationList* list_out,
                            GeoFence::ListError* err_out) {
    *buf_out = nullptr;
    list_out->clear();
    *err_out = GeoFence::LIST_OK;
    if (fs == nullptr || !fs->exists(path)) return LIST_NONE;
    File file = openRead(fs, path);
    if (!file) return LIST_NONE;

    uint8_t header[GeoFence::HEADER_SIZE];
    GeoFence::ListInfo info;
    int got = file.read(header, sizeof(header));
    *err_out = GeoFence::parseHeader(header, got > 0 ? (size_t)got : 0, &info);
    size_t size = *err_out == GeoFence::LIST_OK ? GeoFence::expectedSize(info) : 0;
    if (*err_out == GeoFence::LIST_OK && size > GEOFENCE_MAX_LIST_SIZE) *err_out = GeoFence::LIST_ERR_LENGTH;
    if (*err_out != GeoFence::LIST_OK) {
      file.close();
      return LIST_BAD;
    }
    uint8_t* buf = allocList(size);
    if (buf == nullptr) {
      file.close();
      return LIST_NO_MEMORY;
    }
    memcpy(buf, header, sizeof(header));
    size_t have = sizeof(header);
    while (have < size) {
      int n = file.read(buf + have, size - have);
      if (n <= 0) break;
      have += (size_t)n;
    }
    uint8_t extra;
    bool longer = file.read(&extra, 1) > 0;
    file.close();
    *err_out = longer ? GeoFence::LIST_ERR_LENGTH : list_out->attach(buf, have);
    if (*err_out != GeoFence::LIST_OK) {
      list_out->clear();
      freeBuffer(buf);
      return LIST_BAD;
    }
    *buf_out = buf;
    return LIST_LOADED;
  }

  // (Re)reads GEOFENCE_LIST_FILE into memory. A list that fails any check is
  // not used; no list means the rule judges nothing.
  template <typename FS>
  ListState loadList(FS* fs) {
    freeList();
    _list_state = readList(fs, GEOFENCE_LIST_FILE, &_list_buf, &_list, &_list_error);
    return _list_state;
  }

  // CRC of the list in memory (its trailer), 0 without one.
  uint32_t listCrc() const {
    if (_list_state != LIST_LOADED || _list_buf == nullptr) return 0;
    return GeoFence::readU32(_list_buf + GeoFence::expectedSize(_list.info()) - GeoFence::TRAILER_SIZE);
  }

  void setFetcher(GeoFenceFetch::Fetcher* fetcher) {
    _fetcher = fetcher;
    _fetcher_checked = true;
  }
  FetchResult fetchResult() const { return _fetch_result; }
  bool fetching() const { return _fetching; }
  const GeoFenceFetch::Schedule& schedule() const { return _schedule; }

  // Called from the main loop: starts a due download, and installs its result.
  template <typename FS>
  void loop(FS* fs, uint32_t now) {
    _now = now;
    _run.update(now, _prefs.run);
    if (!_full_list) return;  // nothing to download on these builds
    if (!_fetcher_checked) {
      _fetcher = defaultFetcher(fs);
      _fetcher_checked = true;
    }
    if (_fetcher == nullptr) return;
    if (!_schedule.armed()) _schedule.afterBoot(now);

    if (_fetching) {
      char detail[40];
      GeoFenceFetch::Fetcher::Outcome outcome = _fetcher->poll(detail, sizeof(detail));
      if (outcome == GeoFenceFetch::Fetcher::BUSY) return;
      _fetching = false;
      finishFetch(fs, outcome, detail, now);
      return;
    }

    if (!_update_requested && !_schedule.due(now)) return;
    if (!_update_requested && !_prefs.enabled) {
      _schedule.afterDeferral(now);  // nothing to fetch for while the geofence is off
      return;
    }
    char why[40];
    if (_fetcher->start(_prefs.url, listCrc(), GEOFENCE_TMP_FILE, why, sizeof(why))) {
      _fetching = true;
      _update_requested = false;
    } else {
      _fetch_result = FETCH_WAITING;
      snprintf(_fetch_detail, sizeof(_fetch_detail), "%s", why);
      _fetch_at = now;
      _update_requested = false;
      _schedule.afterDeferral(now);
    }
  }

  // The filter's check for one group text (payload type already known). True:
  // the path starts inside the circle and the packet should be dropped.
  bool dropsGroupText(const mesh::Packet* packet) {
    if (!active()) return false;
    uint8_t hash_size = packet->getPathHashSize();
    uint8_t hops = packet->getPathHashCount();
    if (hops == 0 || hash_size < 2) return false;
    if (!onChannels(packet, _prefs.channels, _keys)) return false;
    _cnt.checked++;
    GeoFence::Result r;
    if (usingFullList()) {
      GeoFence::Circle circle{_prefs.lat, _prefs.lon, _prefs.radius_km};
      r = GeoFence::classify(packet->path, hash_size, hops, _list, circle, _prefs.jump_km);
    } else {
      r = GeoFence::classifyWith(packet->path, hash_size, hops, GeoFencePrefix::Lookup(_prefixes));
    }
    if (r.judged) _cnt.judged++;
    if (!r.inside) return false;
    _cnt.inside++;
    if (r.heading_out) _cnt.heading_out++;
    if (r.jump) _cnt.jump++;
    return true;
  }

  // The run block's part, three calls from Filter.cpp for each flood group text:
  // before any rule, when a spam rule drops it, and after all rules have kept it.
  // The verdict rests on the messages before this one, and what the block itself
  // drops is no hit: a run must not keep itself going.
  void noteGroupText(const mesh::Packet* packet, uint32_t now) {
    _msg_in_run = _msg_through = false;
    if (!_prefs.run.enabled || !active()) return;
    _msg_in_run = _run.update(now, _prefs.run);
    uint8_t size = packet->getPathHashSize(), hops = packet->getPathHashCount();
    if (usingFullList()) {
      GeoFence::Circle circle{_prefs.lat, _prefs.lon, _prefs.radius_km};
      _msg_through = GeoFence::passesInside(packet->path, size, hops, GeoFence::FullListLookup(_list, circle));
    } else {
      _msg_through = GeoFence::passesInside(packet->path, size, hops, GeoFencePrefix::Lookup(_prefixes));
    }
    if (_msg_through) _run.noteThrough(now);
  }
  void noteSpamHit(uint32_t now) {
    if (_prefs.run.enabled && active()) _run.noteHit(now);
  }
  bool runDropsGroupText(const mesh::Packet* packet) {
    if (!_msg_in_run || !_msg_through || !onChannels(packet, _prefs.run_channels, _run_keys)) return false;
    if (_run_dropped != 0xFFFFFFFFu) _run_dropped++;
    return true;
  }
  const GeoFenceRun::Tracker& runTracker() const { return _run; }
  uint32_t runDropped() const { return _run_dropped; }

  void resetCounters() {
    _cnt = Counters();
    _run_dropped = 0;
    _run.resetRuns();
  }

  // `filter stats geo`: what the rule did since boot (or the last stats reset).
  void formatStats(char* reply, size_t size, bool dryrun) const {
    snprintf(reply, size, "> Geo stats: %s, checked %lu, judged %lu, %s %lu, ", active() ? "active" : "inactive",
             (unsigned long)_cnt.checked, (unsigned long)_cnt.judged, dryrun ? "would drop" : "dropped",
             (unsigned long)_cnt.inside);
    formatList(reply, size);
    if (_fetcher != nullptr) {
      char fetch[80] = "";
      formatFetch(fetch, sizeof(fetch));
      bool cut = false;
      append(reply, size, fetch, &cut);  // whole, or marked as cut
    }
  }

  // `filter geo prefix ...`, with any number of spaces between the words.
  static const char* skipWord(const char* s, const char* word) {
    while (*s == ' ') s++;
    size_t n = strlen(word);
    if (strncmp(s, word, n) != 0 || (s[n] != ' ' && s[n] != '\0')) return nullptr;
    return s + n;
  }
  static bool isPrefixCommand(const char* line) {
    const char* s = skipWord(line, "filter");
    if (s) s = skipWord(s, "geo");
    if (s) s = skipWord(s, "prefix");
    return s != nullptr;
  }

  // The prefix commands. Each line is checked whole before anything changes,
  // and the file is written once.
  template <typename FS>
  void handlePrefixCommand(FS* fs, const char* line, char* reply, size_t size) {
    const char* s = skipWord(skipWord(skipWord(line, "filter"), "geo"), "prefix");
    char word[16];
    s = nextWord(s, word, sizeof(word));
    if (word[0] == '\0') {
      snprintf(reply, size, "> Geo: prefix list %u of %d, crc %08lx", (unsigned)_prefixes.count(),
               GeoFencePrefix::MAX_ENTRIES, (unsigned long)_prefixes.crc());
      return;
    }
    bool add = strcmp(word, "add") == 0, remove = strcmp(word, "remove") == 0;
    if (add || remove) {
      GeoFencePrefix::Entry entries[24];  // a 160-byte line holds at most ~22
      int n = 0;
      char item[16];
      for (s = nextWord(s, item, sizeof(item)); item[0] != '\0'; s = nextWord(s, item, sizeof(item))) {
        GeoFencePrefix::Entry e;
        if (n >= (int)(sizeof(entries) / sizeof(entries[0])) || !GeoFencePrefix::parseEntry(item, &e) ||
            (remove && e.flags != 0)) {
          snprintf(reply, size, "> Geo: error prefix is 6 hex digits, optional :2 or :3");
          return;
        }
        entries[n++] = e;
      }
      if (n == 0) {
        snprintf(reply, size, "%s", GEOFENCE_PREFIX_HELP);
        return;
      }
      int added = 0, changed = 0, removed = 0, missing = 0;
      if (add) {
        int fresh = 0;  // new prefixes, counted once each, so a full list refuses the whole line
        for (int i = 0; i < n; i++) {
          bool dup = _prefixes.find(entries[i].prefix) >= 0;
          for (int k = 0; k < i && !dup; k++) dup = memcmp(entries[k].prefix, entries[i].prefix, 3) == 0;
          if (!dup) fresh++;
        }
        if (_prefixes.count() + fresh > GeoFencePrefix::MAX_ENTRIES) {
          snprintf(reply, size, "> Geo: error prefix list full (%d)", GeoFencePrefix::MAX_ENTRIES);
          return;
        }
        for (int i = 0; i < n; i++) {
          int at = _prefixes.find(entries[i].prefix);
          bool was_added = false;
          if (at >= 0 && _prefixes.at((uint16_t)at).flags == entries[i].flags) continue;
          _prefixes.add(entries[i], &was_added);
          if (was_added) added++; else changed++;
        }
      } else {
        for (int i = 0; i < n; i++) {
          if (_prefixes.remove(entries[i].prefix)) removed++; else missing++;
        }
      }
      if ((added || changed || removed) && !savePrefixes(fs)) {
        snprintf(reply, size, "%s", GEOFENCE_SAVE_ERROR);
        return;
      }
      int len = snprintf(reply, size, "> Geo: prefix list %u of %d, ", (unsigned)_prefixes.count(),
                         GeoFencePrefix::MAX_ENTRIES);
      if (add) {
        len += snprintf(reply + len, size - len, "added %d", added);
        if (changed) snprintf(reply + len, size - len, ", changed %d", changed);
      } else {
        len += snprintf(reply + len, size - len, "removed %d", removed);
        if (missing) snprintf(reply + len, size - len, ", not listed %d", missing);
      }
      return;
    }
    char extra[16];
    if (strcmp(word, "clear") == 0 && (nextWord(s, extra, sizeof(extra)), extra[0] == '\0')) {
      _prefixes.clear();
      snprintf(reply, size, "%s", savePrefixes(fs) ? "> Geo: prefix list cleared" : GEOFENCE_SAVE_ERROR);
      return;
    }
    if (strcmp(word, "list") == 0) {
      char page_word[16];
      const char* rest = nextWord(s, page_word, sizeof(page_word));
      nextWord(rest, extra, sizeof(extra));
      unsigned pages = (_prefixes.count() + GEOFENCE_PREFIX_PAGE - 1) / GEOFENCE_PREFIX_PAGE;
      unsigned page = 1;
      if (page_word[0] != '\0') {
        char* end = nullptr;
        unsigned long v = strtoul(page_word, &end, 10);
        page = (end != page_word && *end == '\0') ? (unsigned)v : 0;
      }
      if (_prefixes.count() == 0 && page_word[0] == '\0') {
        snprintf(reply, size, "> Geo: prefix list empty");
        return;
      }
      if (page < 1 || page > pages || extra[0] != '\0') {
        snprintf(reply, size, "> Geo: error page range is 1-%u", pages > 0 ? pages : 1);
        return;
      }
      unsigned first = (page - 1) * GEOFENCE_PREFIX_PAGE;
      unsigned end = first + GEOFENCE_PREFIX_PAGE;
      if (end > _prefixes.count()) end = _prefixes.count();
      int len = snprintf(reply, size, "> Geo: prefixes %u-%u of %u:", first + 1, end, (unsigned)_prefixes.count());
      for (unsigned i = first; i < end && len < (int)size; i++) {
        char e[GeoFencePrefix::ENTRY_TEXT_SIZE];
        GeoFencePrefix::formatEntry(_prefixes.at((uint16_t)i), e);
        len += snprintf(reply + len, size - len, " %s", e);
      }
      return;
    }
    snprintf(reply, size, "%s", GEOFENCE_PREFIX_HELP);
  }

  // Copies the next space-separated word (cut to size) and returns what follows.
  static const char* nextWord(const char* s, char* out, size_t size) {
    out[0] = '\0';
    if (s == nullptr) return s;
    while (*s == ' ') s++;
    size_t n = 0;
    while (*s != '\0' && *s != ' ') {
      if (n + 1 < size) out[n++] = *s;
      else n = size;  // too long: mark it so it never parses
      s++;
    }
    if (n >= size) n = size - 1, out[0] = '!';
    out[n] = '\0';
    return s;
  }

  // Short words for the MQTT `filter` message.
  const char* listStateName() const {
    switch (_list_state) {
      case LIST_LOADED: return "loaded";
      case LIST_BAD: return "bad";
      case LIST_NO_MEMORY: return "no_memory";
      default: return "none";
    }
  }
  const char* fetchStateName() const {
    if (_fetcher == nullptr) return "unsupported";
    if (_fetching) return "running";
    switch (_fetch_result) {
      case FETCH_NEW: return "new";
      case FETCH_UNCHANGED: return "unchanged";
      case FETCH_FAILED: return "failed";
      case FETCH_WAITING: return "waiting";
      default: return "never";
    }
  }
  const char* fetchDetail() const { return _fetch_detail; }
  // Seconds since the last download result, or -1 without one.
  int32_t fetchAgeSecs() const {
    if (_fetch_result == FETCH_NEVER) return -1;
    return (int32_t)((_now - _fetch_at) / 1000);
  }

  // `filter geo ...`: args are the words after "geo". Saves when settings change.
  template <typename FS>
  void handleCommand(FS* fs, const char* const* args, int n, char* reply, size_t size) {
    reply[0] = '\0';
    if (n == 0) {
      snprintf(reply, size, "> Geo: %s ", _prefs.enabled ? "on" : "off");
      if (!_full_list) {
        snprintf(reply + strlen(reply), size - strlen(reply), "prefix list, ");
      } else if (_prefs.radius_km > 0) {
        snprintf(reply + strlen(reply), size - strlen(reply), "%.5f,%.5f %gkm, ", _prefs.lat, _prefs.lon,
                 _prefs.radius_km);
      } else {
        snprintf(reply + strlen(reply), size - strlen(reply), "no circle, ");
      }
      formatList(reply, size);
      snprintf(reply + strlen(reply), size - strlen(reply), ", dropped %lu of %lu, ch ",
               (unsigned long)_cnt.inside, (unsigned long)_cnt.checked);
      formatChannels(_prefs.channels, reply, size);
      return;
    }
    const char* sub = args[0];
    if (n == 1 && strcmp(sub, "help") == 0) {
      snprintf(reply, size, "%s", GEOFENCE_HELP);
    } else if (n == 1 && strcmp(sub, "on") == 0) {
      if (!_full_list && _prefixes.count() == 0) {
        snprintf(reply, size, "> Geo: error 'filter geo prefix add' first");
        return;
      }
      if (_full_list && _prefs.radius_km <= 0 && _prefixes.count() == 0) {
        snprintf(reply, size, "> Geo: error set <lat> <lon> <km> first");
        return;
      }
      _prefs.enabled = true;
      snprintf(reply, size, save(fs) ? "> Geo: on" : GEOFENCE_SAVE_ERROR);
    } else if (n == 1 && strcmp(sub, "off") == 0) {
      _prefs.enabled = false;
      snprintf(reply, size, save(fs) ? "> Geo: off" : GEOFENCE_SAVE_ERROR);
    } else if (strcmp(sub, "jump") == 0) {
      handleJump(fs, args + 1, n - 1, reply, size);
    } else if (strcmp(sub, "run") == 0) {
      handleRun(fs, args + 1, n - 1, reply, size);
    } else if (strcmp(sub, "prefix") == 0) {
      snprintf(reply, size, "%s", GEOFENCE_PREFIX_HELP);  // Filter.cpp routes the full line to handlePrefixCommand
    } else if (!_full_list && (strcmp(sub, "list") == 0 || strcmp(sub, "update") == 0 || strcmp(sub, "url") == 0)) {
      snprintf(reply, size, "> Geo: list not supported on this build");
    } else if (!_full_list && n == 3 && strcmp(sub, "channel") != 0) {
      snprintf(reply, size, "> Geo: circle not supported on this build, use 'filter geo prefix add'");
    } else if (n == 1 && strcmp(sub, "list") == 0) {
      snprintf(reply, size, "> Geo: ");
      formatList(reply, size);
      if (_list_state == LIST_LOADED) {
        char built[24];
        formatUtc(_list.info().generated, built, sizeof(built));
        snprintf(reply + strlen(reply), size - strlen(reply), ", built %s", built);
      }
      if (_fetcher != nullptr) formatFetch(reply, size);
    } else if (n == 1 && strcmp(sub, "update") == 0) {
      if (_fetcher == nullptr) {
        snprintf(reply, size, "> Geo: download not supported on this build");
      } else if (_fetching) {
        snprintf(reply, size, "> Geo: download already running");
      } else {
        _update_requested = true;
        snprintf(reply, size, "> Geo: download starting; see filter geo list");
      }
    } else if (strcmp(sub, "url") == 0 && n <= 2) {
      if (n == 1) {
        snprintf(reply, size, "> Geo: url %s", _prefs.url);
        return;
      }
      const char* url = strcmp(args[1], "default") == 0 ? GEOFENCE_DEFAULT_URL : args[1];
      if (!GeoFenceFetch::validBaseUrl(url)) {
        snprintf(reply, size, "> Geo: error url must start with https:// (max %d chars)", GEOFENCE_URL_SIZE - 1);
        return;
      }
      snprintf(_prefs.url, sizeof(_prefs.url), "%s", url);
      if (!save(fs)) {
        snprintf(reply, size, "%s", GEOFENCE_SAVE_ERROR);
        return;
      }
      snprintf(reply, size, "> Geo: url %s", _prefs.url);
    } else if (strcmp(sub, "channel") == 0) {
      handleChannel(fs, _prefs.channels, _keys, "", GEOFENCE_HELP, args + 1, n - 1, reply, size);
    } else if (n == 3) {
      double lat, lon, km;
      if (!parseNumber(args[0], -90, 90, &lat) || !parseNumber(args[1], -180, 180, &lon) ||
          !parseNumber(args[2], GEOFENCE_MIN_KM, GEOFENCE_MAX_KM, &km)) {
        snprintf(reply, size, "> Geo: error use <lat> <lon> <km>, km 0.1-500");
        return;
      }
      _prefs.lat = lat;
      _prefs.lon = lon;
      _prefs.radius_km = km;
      _prefs.enabled = true;
      if (!save(fs)) {
        snprintf(reply, size, "%s", GEOFENCE_SAVE_ERROR);
        return;
      }
      snprintf(reply, size, "> Geo: on %.5f,%.5f %gkm", lat, lon, km);
    } else {
      snprintf(reply, size, "%s", GEOFENCE_HELP);
    }
  }

 private:
  // `filter geo jump [on|off|<km>]`
  template <typename FS>
  void handleJump(FS* fs, const char* const* args, int n, char* reply, size_t size) {
    if (!_full_list) {
      snprintf(reply, size, "> Geo: jump not supported on this build");
      return;
    }
    if (n == 1) {
      double km = 0;
      if (strcmp(args[0], "on") == 0) {
        km = _prefs.jump_km > 0 ? _prefs.jump_km : GEOFENCE_JUMP_DEFAULT_KM;
      } else if (strcmp(args[0], "off") != 0 && !parseNumber(args[0], GEOFENCE_JUMP_MIN_KM, GEOFENCE_JUMP_MAX_KM, &km)) {
        snprintf(reply, size, "> Geo: error use jump on, off or %g-%g km", GEOFENCE_JUMP_MIN_KM, GEOFENCE_JUMP_MAX_KM);
        return;
      }
      _prefs.jump_km = km;
      if (!save(fs)) {
        snprintf(reply, size, "%s", GEOFENCE_SAVE_ERROR);
        return;
      }
    } else if (n != 0) {
      snprintf(reply, size, "%s", GEOFENCE_HELP);
      return;
    }
    if (_prefs.jump_km > 0) snprintf(reply, size, "> Geo: jump %gkm, dropped %lu", _prefs.jump_km, (unsigned long)_cnt.jump);
    else snprintf(reply, size, "> Geo: jump off");
  }

  // "fast 10/10m now 4", or "fast off".
  static void formatTrigger(char* reply, size_t size, const char* name, uint8_t count, uint8_t mins, uint8_t now) {
    size_t used = strlen(reply);
    if (count == 0) {
      snprintf(reply + used, size - used, "%s off, ", name);
    } else {
      snprintf(reply + used, size - used, "%s %u/%um now %u%s, ", name, count, mins, now,
               now >= GeoFenceRun::MAX_COUNT ? "+" : "");
    }
  }

  // `filter geo run [on|off|fast ...|slow ...|channel ...]`
  template <typename FS>
  void handleRun(FS* fs, const char* const* args, int n, char* reply, size_t size) {
    GeoFenceRun::Settings& run = _prefs.run;
    if (n > 0) {
      const char* sub = args[0];
      if (strcmp(sub, "channel") == 0) {
        handleChannel(fs, _prefs.run_channels, _run_keys, "run ", GEOFENCE_RUN_HELP, args + 1, n - 1, reply, size);
        return;
      }
      bool fast = strcmp(sub, "fast") == 0;
      if (n == 1 && (strcmp(sub, "on") == 0 || strcmp(sub, "off") == 0)) {
        run.enabled = strcmp(sub, "on") == 0;
      } else if (fast || strcmp(sub, "slow") == 0) {
        int max_mins = fast ? GeoFenceRun::MAX_FAST_MINS : GeoFenceRun::MAX_SLOW_MINS;
        double count = 0, mins = fast ? run.fast_mins : run.slow_mins;
        bool ok = n == 2 && strcmp(args[1], "off") == 0;
        if (n == 3) {
          ok = parseNumber(args[1], GeoFenceRun::MIN_COUNT, GeoFenceRun::MAX_COUNT, &count) &&
               parseNumber(args[2], 1, max_mins, &mins) && count == floor(count) && mins == floor(mins);
        }
        if (!ok) {
          snprintf(reply, size, "> Geo: error use run %s off or <%d-%d> <1-%d min>", sub, GeoFenceRun::MIN_COUNT,
                   GeoFenceRun::MAX_COUNT, max_mins);
          return;
        }
        (fast ? run.fast_count : run.slow_count) = (uint8_t)count;
        (fast ? run.fast_mins : run.slow_mins) = (uint8_t)mins;
      } else {
        snprintf(reply, size, "%s", GEOFENCE_RUN_HELP);
        return;
      }
      if (!save(fs)) {
        snprintf(reply, size, "%s", GEOFENCE_SAVE_ERROR);
        return;
      }
    }
    uint32_t now = millis();
    bool on = _run.update(now, run);
    if (!run.enabled) {
      snprintf(reply, size, "> Geo: run off");
      return;
    }
    if (!active()) {
      snprintf(reply, size, "> Geo: run inactive, ");  // no circle or list, or the geofence is off
    } else if (on) {
      char age[12];
      formatAge(_run.activeFor(now), age, sizeof(age));
      snprintf(reply, size, "> Geo: run ACTIVE %s, ", age);
    } else {
      snprintf(reply, size, "> Geo: run idle, ");
    }
    formatTrigger(reply, size, "fast", run.fast_count, run.fast_mins, _run.hits());
    formatTrigger(reply, size, "slow", run.slow_count, run.slow_mins, _run.through());
    snprintf(reply + strlen(reply), size - strlen(reply), "dropped %lu, runs %lu, ch ", (unsigned long)_run_dropped,
             (unsigned long)_run.runs());
    formatChannels(_prefs.run_channels, reply, size);
  }

  // The channel list of the geofence (list = "") or of the run block (list = "run ").
  template <typename FS>
  void handleChannel(FS* fs, Names& names, Key* keys, const char* list, const char* help, const char* const* args, int n, char* reply, size_t size) {
    if (n == 0 || (n == 1 && strcmp(args[0], "list") == 0)) {
      snprintf(reply, size, "> Geo: %schannels ", list);
      formatChannels(names, reply, size, true);
      return;
    }
    if (n != 2 || (strcmp(args[0], "add") != 0 && strcmp(args[0], "remove") != 0)) {
      snprintf(reply, size, "%s", help);
      return;
    }
    const char* name = args[1];
    int found = -1, free_slot = -1;
    for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++) {
      if (names[i][0] == '\0') {
        if (free_slot < 0) free_slot = i;
      } else if (strcmp(names[i], name) == 0) {
        found = i;
      }
    }
    if (strcmp(args[0], "add") == 0) {
      if (!validChannelName(name)) {
        snprintf(reply, size, "> Geo: error channel is #name, Public or *");
        return;
      }
      if (found >= 0) {
        snprintf(reply, size, "> Geo: %schannel %s already listed", list, name);
        return;
      }
      if (free_slot < 0) {
        snprintf(reply, size, "> Geo: error channel list full (%d)", GEOFENCE_CHANNEL_COUNT);
        return;
      }
      snprintf(names[free_slot], GEOFENCE_NAME_SIZE, "%s", name);
      deriveKey(name, &keys[free_slot]);
      if (!save(fs)) {
        snprintf(reply, size, "%s", GEOFENCE_SAVE_ERROR);
        return;
      }
      snprintf(reply, size, "> Geo: %schannel %s added", list, name);
    } else {
      if (found < 0) {
        snprintf(reply, size, "> Geo: %schannel %s not listed", list, name);
        return;
      }
      names[found][0] = '\0';
      if (!save(fs)) {
        snprintf(reply, size, "%s", GEOFENCE_SAVE_ERROR);
        return;
      }
      snprintf(reply, size, "> Geo: %schannel %s removed", list, name);
    }
  }
};

#endif  // GEOFENCE_SUPPORTED
