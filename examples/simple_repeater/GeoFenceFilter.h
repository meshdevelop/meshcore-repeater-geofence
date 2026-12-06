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
// Header-only so the native tests build it with Filter.cpp. Left out on nRF52,
// STM32 and RP2040: the list needs memory those boards don't have to spare.

#if !defined(NRF52_PLATFORM) && !defined(STM32_PLATFORM) && !defined(RP2040_PLATFORM)
  #define GEOFENCE_SUPPORTED 1
#else
  #define GEOFENCE_SUPPORTED 0
#endif

#if GEOFENCE_SUPPORTED

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Mesh.h"
#include "ChannelKey.h"
#include "GeoFence.h"

#if defined(ESP32)
  #include <esp_heap_caps.h>
#endif

#define GEOFENCE_PREFS_FILE "/geofence_prefs"
#define GEOFENCE_LIST_FILE  "/geofence.bin"

#define GEOFENCE_CHANNEL_COUNT 4
#define GEOFENCE_NAME_SIZE     32
#define GEOFENCE_MAX_LIST_SIZE (256u * 1024u)  // ~37k repeaters; a bigger file is refused
#define GEOFENCE_MIN_KM        0.1
#define GEOFENCE_MAX_KM        500.0

static const char GEOFENCE_HELP[] =
    "> filter geo [ on | off | <lat> <lon> <km> | channel [list|add|remove] <Public|#name> | list ]";

struct GeoFencePrefs {
  bool enabled = false;
  double lat = 0, lon = 0, radius_km = 0;  // radius 0 = no circle set yet
  char channels[GEOFENCE_CHANNEL_COUNT][GEOFENCE_NAME_SIZE] = {{'P', 'u', 'b', 'l', 'i', 'c', '\0'}};
};

// Settings file: "GEOF", version (1), enabled, lat/lon (i32 microdegrees),
// radius (u32 metres), channel count, then each name NUL-terminated.
namespace GeoFencePrefsCodec {

static const uint8_t VERSION = 1;
static const size_t MAX_SIZE = 4 + 1 + 1 + 12 + 1 + GEOFENCE_CHANNEL_COUNT * GEOFENCE_NAME_SIZE;

inline void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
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
  uint8_t count = 0;
  for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++) {
    if (prefs.channels[i][0] == '\0') continue;
    size_t len = strnlen(prefs.channels[i], GEOFENCE_NAME_SIZE - 1);
    memcpy(out + n, prefs.channels[i], len);
    n += len;
    out[n++] = '\0';
    count++;
  }
  out[count_at] = count;
  return n;
}

// False (and `out` untouched) for anything that isn't a complete version-1 file.
inline bool decode(const uint8_t* data, size_t len, GeoFencePrefs* out) {
  if (len < 19 || memcmp(data, "GEOF", 4) != 0 || data[4] != VERSION) return false;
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
  for (int i = 0; i < count; i++) {
    size_t start = pos;
    while (pos < len && data[pos] != '\0') pos++;
    size_t name_len = pos - start;
    if (pos >= len || name_len == 0 || name_len >= GEOFENCE_NAME_SIZE) return false;
    memcpy(p.channels[i], data + start, name_len);
    p.channels[i][name_len] = '\0';
    pos++;
  }
  *out = p;
  return true;
}

}  // namespace GeoFencePrefsCodec

class GeoFenceFilter {
 public:
  enum ListState : uint8_t { LIST_NONE, LIST_LOADED, LIST_BAD, LIST_NO_MEMORY };

  struct Counters {
    uint32_t checked = 0;  // group texts on a listed channel with a 2/3-byte path
    uint32_t judged = 0;   // ... of which at least one hop could be placed
    uint32_t inside = 0;   // ... of which started inside: dropped (or would be, in dry run)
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
  Key _keys[GEOFENCE_CHANNEL_COUNT];

  GeoFence::LocationList _list;
  uint8_t* _list_buf = nullptr;
  ListState _list_state = LIST_NONE;
  GeoFence::ListError _list_error = GeoFence::LIST_OK;
  Counters _cnt;

  static bool validChannelName(const char* name) {
    return name != nullptr && strlen(name) < GEOFENCE_NAME_SIZE &&
           (strcmp(name, "Public") == 0 || ChannelKey::isHashtagName(name));
  }

  void deriveKeys() {
    for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++) {
      if (_prefs.channels[i][0] != '\0') deriveKey(_prefs.channels[i], &_keys[i]);
    }
  }

  bool onListedChannel(const mesh::Packet* packet) const {
    uint8_t hash = packet->payload[0];
    for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++) {
      if (_prefs.channels[i][0] == '\0' || _keys[i].hash != hash) continue;
      uint8_t data[MAX_PACKET_PAYLOAD + 1];
      if (mesh::Utils::MACThenDecrypt(_keys[i].secret, data, &packet->payload[PATH_HASH_SIZE],
                                      packet->payload_len - PATH_HASH_SIZE) > 0)
        return true;
    }
    return false;
  }

  void freeList() {
    _list.clear();
    if (_list_buf != nullptr) {
#if defined(ESP32)
      heap_caps_free(_list_buf);
#else
      free(_list_buf);
#endif
      _list_buf = nullptr;
    }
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

  void formatChannels(char* reply, size_t size) const {
    bool cut = false, any = false;
    for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++) {
      if (_prefs.channels[i][0] == '\0') continue;
      append(reply, size, any ? "," : "", &cut);
      append(reply, size, _prefs.channels[i], &cut);
      any = true;
    }
    if (!any) append(reply, size, "none", &cut);
  }

  void formatList(char* reply, size_t size) const {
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

  static bool parseNumber(const char* s, double lo, double hi, double* out) {
    if (s == nullptr || s[0] == '\0') return false;
    char* end = nullptr;
    double v = strtod(s, &end);
    if (end == s || *end != '\0' || !(v >= lo && v <= hi)) return false;
    *out = v;
    return true;
  }

 public:
  GeoFenceFilter() { deriveKeys(); }
  ~GeoFenceFilter() { freeList(); }
  GeoFenceFilter(const GeoFenceFilter&) = delete;
  GeoFenceFilter& operator=(const GeoFenceFilter&) = delete;

  const GeoFencePrefs& prefs() const { return _prefs; }
  const Counters& counters() const { return _cnt; }
  ListState listState() const { return _list_state; }
  const GeoFence::LocationList& list() const { return _list; }
  bool active() const { return _prefs.enabled && _prefs.radius_km > 0 && _list_state == LIST_LOADED; }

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
    loadList(fs);
  }

  template <typename FS>
  bool save(FS* fs) const {
    if (fs == nullptr) return false;
    uint8_t buf[GeoFencePrefsCodec::MAX_SIZE];
    size_t len = GeoFencePrefsCodec::encode(_prefs, buf);
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
    fs->remove(GEOFENCE_PREFS_FILE);
    File file = fs->open(GEOFENCE_PREFS_FILE, FILE_O_WRITE);
#elif defined(RP2040_PLATFORM)
    File file = fs->open(GEOFENCE_PREFS_FILE, "w");
#else
    File file = fs->open(GEOFENCE_PREFS_FILE, "w", true);
#endif
    if (!file) return false;
    file.write(buf, len);
    file.close();
    return true;
  }

  // (Re)reads GEOFENCE_LIST_FILE into memory. A list that fails any check is
  // not used; no list means the rule judges nothing.
  template <typename FS>
  ListState loadList(FS* fs) {
    freeList();
    _list_state = LIST_NONE;
    _list_error = GeoFence::LIST_OK;
    if (fs == nullptr || !fs->exists(GEOFENCE_LIST_FILE)) return _list_state;
    File file = openRead(fs, GEOFENCE_LIST_FILE);
    if (!file) return _list_state;

    uint8_t header[GeoFence::HEADER_SIZE];
    GeoFence::ListInfo info;
    int got = file.read(header, sizeof(header));
    _list_error = GeoFence::parseHeader(header, got > 0 ? (size_t)got : 0, &info);
    size_t size = _list_error == GeoFence::LIST_OK ? GeoFence::expectedSize(info) : 0;
    if (_list_error == GeoFence::LIST_OK && size > GEOFENCE_MAX_LIST_SIZE) _list_error = GeoFence::LIST_ERR_LENGTH;
    if (_list_error != GeoFence::LIST_OK) {
      file.close();
      _list_state = LIST_BAD;
      return _list_state;
    }
    _list_buf = allocList(size);
    if (_list_buf == nullptr) {
      file.close();
      _list_state = LIST_NO_MEMORY;
      return _list_state;
    }
    memcpy(_list_buf, header, sizeof(header));
    size_t have = sizeof(header);
    while (have < size) {
      int n = file.read(_list_buf + have, size - have);
      if (n <= 0) break;
      have += (size_t)n;
    }
    uint8_t extra;
    bool longer = file.read(&extra, 1) > 0;
    file.close();
    _list_error = longer ? GeoFence::LIST_ERR_LENGTH : _list.attach(_list_buf, have);
    if (_list_error != GeoFence::LIST_OK) {
      freeList();
      _list_state = LIST_BAD;
      return _list_state;
    }
    _list_state = LIST_LOADED;
    return _list_state;
  }

  // The filter's check for one group text (payload type already known). True:
  // the path starts inside the circle and the packet should be dropped.
  bool dropsGroupText(const mesh::Packet* packet) {
    if (!active()) return false;
    uint8_t hash_size = packet->getPathHashSize();
    uint8_t hops = packet->getPathHashCount();
    if (hops == 0 || hash_size < 2) return false;
    if (!onListedChannel(packet)) return false;
    _cnt.checked++;
    GeoFence::Circle circle{_prefs.lat, _prefs.lon, _prefs.radius_km};
    GeoFence::Result r = GeoFence::classify(packet->path, hash_size, hops, _list, circle);
    if (r.judged) _cnt.judged++;
    if (!r.inside) return false;
    _cnt.inside++;
    return true;
  }

  void resetCounters() { _cnt = Counters(); }

  // `filter geo ...`: args are the words after "geo". Saves when settings change.
  template <typename FS>
  void handleCommand(FS* fs, const char* const* args, int n, char* reply, size_t size) {
    reply[0] = '\0';
    if (n == 0) {
      snprintf(reply, size, "> Geo: %s ", _prefs.enabled ? "on" : "off");
      if (_prefs.radius_km > 0) {
        snprintf(reply + strlen(reply), size - strlen(reply), "%.5f,%.5f %gkm, ", _prefs.lat, _prefs.lon,
                 _prefs.radius_km);
      } else {
        snprintf(reply + strlen(reply), size - strlen(reply), "no circle, ");
      }
      formatList(reply, size);
      snprintf(reply + strlen(reply), size - strlen(reply), ", dropped %lu of %lu, ch ",
               (unsigned long)_cnt.inside, (unsigned long)_cnt.checked);
      formatChannels(reply, size);
      return;
    }
    const char* sub = args[0];
    if (n == 1 && strcmp(sub, "help") == 0) {
      snprintf(reply, size, "%s", GEOFENCE_HELP);
    } else if (n == 1 && strcmp(sub, "on") == 0) {
      if (_prefs.radius_km <= 0) {
        snprintf(reply, size, "> Geo: error set <lat> <lon> <km> first");
        return;
      }
      _prefs.enabled = true;
      save(fs);
      snprintf(reply, size, "> Geo: on");
    } else if (n == 1 && strcmp(sub, "off") == 0) {
      _prefs.enabled = false;
      save(fs);
      snprintf(reply, size, "> Geo: off");
    } else if (n == 1 && strcmp(sub, "list") == 0) {
      snprintf(reply, size, "> Geo: ");
      formatList(reply, size);
      if (_list_state == LIST_LOADED) {
        snprintf(reply + strlen(reply), size - strlen(reply), ", built %lu",
                 (unsigned long)_list.info().generated);
      }
    } else if (strcmp(sub, "channel") == 0) {
      handleChannel(fs, args + 1, n - 1, reply, size);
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
      save(fs);
      snprintf(reply, size, "> Geo: on %.5f,%.5f %gkm", lat, lon, km);
    } else {
      snprintf(reply, size, "%s", GEOFENCE_HELP);
    }
  }

 private:
  template <typename FS>
  void handleChannel(FS* fs, const char* const* args, int n, char* reply, size_t size) {
    if (n == 0 || (n == 1 && strcmp(args[0], "list") == 0)) {
      snprintf(reply, size, "> Geo: channels ");
      formatChannels(reply, size);
      return;
    }
    if (n != 2 || (strcmp(args[0], "add") != 0 && strcmp(args[0], "remove") != 0)) {
      snprintf(reply, size, "%s", GEOFENCE_HELP);
      return;
    }
    const char* name = args[1];
    int found = -1, free_slot = -1;
    for (int i = 0; i < GEOFENCE_CHANNEL_COUNT; i++) {
      if (_prefs.channels[i][0] == '\0') {
        if (free_slot < 0) free_slot = i;
      } else if (strcmp(_prefs.channels[i], name) == 0) {
        found = i;
      }
    }
    if (strcmp(args[0], "add") == 0) {
      if (!validChannelName(name)) {
        snprintf(reply, size, "> Geo: error channel is #name or Public");
        return;
      }
      if (found >= 0) {
        snprintf(reply, size, "> Geo: channel %s already listed", name);
        return;
      }
      if (free_slot < 0) {
        snprintf(reply, size, "> Geo: error channel list full (%d)", GEOFENCE_CHANNEL_COUNT);
        return;
      }
      snprintf(_prefs.channels[free_slot], GEOFENCE_NAME_SIZE, "%s", name);
      deriveKey(name, &_keys[free_slot]);
      save(fs);
      snprintf(reply, size, "> Geo: channel %s added", name);
    } else {
      if (found < 0) {
        snprintf(reply, size, "> Geo: channel %s not listed", name);
        return;
      }
      _prefs.channels[found][0] = '\0';
      save(fs);
      snprintf(reply, size, "> Geo: channel %s removed", name);
    }
  }
};

#endif  // GEOFENCE_SUPPORTED
