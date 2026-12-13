#pragma once

// The repeated-hop rule of the repeater packet filter (meshdevelop fork): a flood
// whose 2- or 3-byte path holds the same repeater hash twice has gone round a
// loop somewhere in the mesh, and is not relayed again. Every payload type
// counts; direct-routed packets and 1-byte paths are left alone.
//
// Not the same as `set loop.detect`, which only counts this repeater's own hash
// in the path. This rule catches a loop between any repeaters on the way.
//
// Kept apart from DMC's FilterPrefs for the same reason as the geofence: DMC
// appends fields to that struct, so a field of ours appended there would shift
// on the next sync. The setting lives in its own file with a magic and a
// version. Header-only and stateless apart from the counters, so it runs on
// every board.

#include <stdio.h>
#include <string.h>

#include <Arduino.h>
#include <helpers/IdentityStore.h>  // File and the platform filesystem, as ClientACL uses
#include "Mesh.h"
#include "RepeatedHop.h"

#define LOOP_PREFS_FILE  "/loop_prefs"
#define LOOP_TYPE_COUNT  16  // every 4-bit payload type

static const char LOOP_HELP[] = "> filter loop [on|off|help]; filter stats loop";

// Settings file: "LOOP", version (1), enabled.
namespace LoopPrefsCodec {

static const uint8_t VERSION = 1;
static const size_t SIZE = 4 + 1 + 1;

inline void encode(bool enabled, uint8_t* out) {
  memcpy(out, "LOOP", 4);
  out[4] = VERSION;
  out[5] = enabled ? 1 : 0;
}

// A later version may add fields after these; it is still read.
inline bool decode(const uint8_t* in, size_t len, bool* enabled) {
  if (len < SIZE || memcmp(in, "LOOP", 4) != 0 || in[4] < 1) return false;
  *enabled = in[5] != 0;
  return true;
}

}  // namespace LoopPrefsCodec

class LoopFilter {
 public:
  struct Counters {
    uint32_t dropped = 0;                    // looped floods dropped (or counted, in dry run)
    uint32_t type[LOOP_TYPE_COUNT] = {};     // ... per payload type
  };

  // Saturates rather than wraps, like DMC's counters.
  static void record(Counters& c, uint8_t type) {
    if (c.dropped < 0xFFFFFFFFu) c.dropped++;
    if (type < LOOP_TYPE_COUNT && c.type[type] < 0xFFFFFFFFu) c.type[type]++;
  }

  // `filter stats loop`: the total, then the three types with most drops.
  static void formatStats(char* reply, size_t size, bool enabled, bool dryrun, const Counters& c) {
    int len = snprintf(reply, size, "> Loop stats: %s, %s %lu", enabled ? "on" : "off",
                       dryrun ? "would drop" : "dropped", (unsigned long)c.dropped);
    bool used[LOOP_TYPE_COUNT] = {};
    for (int k = 0; k < 3 && len > 0 && (size_t)len < size; k++) {
      int best = -1;
      for (int i = 0; i < LOOP_TYPE_COUNT; i++) {
        if (used[i] || c.type[i] == 0) continue;
        if (best < 0 || c.type[i] > c.type[best]) best = i;
      }
      if (best < 0) break;
      used[best] = true;
      len += snprintf(reply + len, size - len, k == 0 ? ", top %02d:%lu" : " %02d:%lu", best,
                      (unsigned long)c.type[best]);
    }
  }

  bool enabled() const { return _enabled; }
  const Counters& counters() const { return _cnt; }
  void resetCounters() { _cnt = Counters(); }

  // Called from Filter::allowPacketForward; true = drop (Filter::drop applies dry run).
  bool dropsPacket(const mesh::Packet* packet) {
    if (!_enabled || !packet->isRouteFlood()) return false;
    if (!RepeatedHop::found(packet->path, packet->getPathHashSize(), packet->getPathHashCount())) return false;
    record(_cnt, packet->getPayloadType());
    return true;
  }

  // Setting from flash; a missing or unreadable file leaves it off.
  template <typename FS>
  void load(FS* fs) {
    if (fs == nullptr || !fs->exists(LOOP_PREFS_FILE)) return;
#if defined(RP2040_PLATFORM)
    File file = fs->open(LOOP_PREFS_FILE, "r");
#else
    File file = fs->open(LOOP_PREFS_FILE);
#endif
    if (!file) return;
    uint8_t buf[LoopPrefsCodec::SIZE];
    int got = file.read(buf, sizeof(buf));
    file.close();
    bool on;
    if (got > 0 && LoopPrefsCodec::decode(buf, (size_t)got, &on)) _enabled = on;
  }

  template <typename FS>
  bool save(FS* fs) const {
    if (fs == nullptr) return false;
    uint8_t buf[LoopPrefsCodec::SIZE];
    LoopPrefsCodec::encode(_enabled, buf);
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
    fs->remove(LOOP_PREFS_FILE);
    File file = fs->open(LOOP_PREFS_FILE, FILE_O_WRITE);
#elif defined(RP2040_PLATFORM)
    File file = fs->open(LOOP_PREFS_FILE, "w");
#else
    File file = fs->open(LOOP_PREFS_FILE, "w", true);
#endif
    if (!file) return false;
    size_t written = file.write(buf, sizeof(buf));
    file.close();
    return written == sizeof(buf);
  }

  // `filter loop ...`; args are the words after "loop".
  template <typename FS>
  void handleCommand(FS* fs, const char* const* args, int n, char* reply, size_t size) {
    if (n == 0) {
      snprintf(reply, size, "> Loop: %s, dropped %lu", _enabled ? "on" : "off", (unsigned long)_cnt.dropped);
    } else if (n == 1 && strcmp(args[0], "help") == 0) {
      snprintf(reply, size, "%s", LOOP_HELP);
    } else if (n == 1 && (strcmp(args[0], "on") == 0 || strcmp(args[0], "off") == 0)) {
      _enabled = strcmp(args[0], "on") == 0;
      if (save(fs)) snprintf(reply, size, "> Loop: %s", _enabled ? "on" : "off");
      else snprintf(reply, size, "> Loop: error could not save settings");
    } else {
      snprintf(reply, size, "> Loop: command error");
    }
  }

 private:
  bool _enabled = false;
  Counters _cnt;
};
