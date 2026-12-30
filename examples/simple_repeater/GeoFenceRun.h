#pragma once

// The run block of the geofence (meshdevelop fork, `filter geo run`): is a spam
// run going on? Two running counts decide, either is enough:
//   fast  channel messages a spam rule dropped in the last fast_mins minutes
//   slow  channel messages that came through the circle in the last slow_mins
//         minutes, dropped or not
// While a run is on, GeoFenceFilter drops what came through the circle on the run
// channels. What that drops must never be noted as a hit, or a run would keep
// itself going; it does count as volume.
//
// "At least N in the last W minutes" only needs the newest N times, so a ring of
// MAX_COUNT times per count is enough (about 800 bytes together).
//
// Firmware-free (only the C library), so the native tests run it.

#include <stdint.h>

namespace GeoFenceRun {

static const uint8_t MAX_COUNT = 100;
static const uint8_t MIN_COUNT = 3;
static const uint8_t MAX_FAST_MINS = 60;
static const uint8_t MAX_SLOW_MINS = 120;

struct Settings {
  bool enabled = false;
  uint8_t fast_count = 10, fast_mins = 10;  // count 0 = this trigger is off
  uint8_t slow_count = 20, slow_mins = 30;
};

inline bool validCount(uint8_t n) { return n == 0 || (n >= MIN_COUNT && n <= MAX_COUNT); }
inline bool validSettings(const Settings& s) {
  return validCount(s.fast_count) && validCount(s.slow_count) && s.fast_mins >= 1 && s.fast_mins <= MAX_FAST_MINS &&
         s.slow_mins >= 1 && s.slow_mins <= MAX_SLOW_MINS;
}

// The newest MAX_COUNT times, in millis().
class Times {
  uint32_t _t[MAX_COUNT];
  uint8_t _first = 0, _n = 0;

 public:
  void add(uint32_t now) {
    if (_n == MAX_COUNT) {
      _first = (uint8_t)((_first + 1) % MAX_COUNT);
      _n--;
    }
    _t[(_first + _n) % MAX_COUNT] = now;
    _n++;
  }
  // Forgets what is `window` ms old or older.
  void expire(uint32_t now, uint32_t window) {
    while (_n > 0 && now - _t[_first] >= window) {
      _first = (uint8_t)((_first + 1) % MAX_COUNT);
      _n--;
    }
  }
  void clear() { _n = 0; }
  uint8_t count() const { return _n; }
};

class Tracker {
  Times _hits, _through;
  bool _active = false;
  uint32_t _since = 0;
  uint32_t _runs = 0;

 public:
  void noteHit(uint32_t now) { _hits.add(now); }
  void noteThrough(uint32_t now) { _through.add(now); }

  // Whether a run is on. Also call it regularly from the main loop: a time left
  // for 49 days would look recent again when millis() wraps.
  bool update(uint32_t now, const Settings& s) {
    if (!s.enabled) {
      _hits.clear();
      _through.clear();
      _active = false;
      return false;
    }
    _hits.expire(now, s.fast_mins * 60000UL);
    _through.expire(now, s.slow_mins * 60000UL);
    bool on = (s.fast_count > 0 && _hits.count() >= s.fast_count) ||
              (s.slow_count > 0 && _through.count() >= s.slow_count);
    if (on && !_active) {
      _since = now;
      if (_runs != 0xFFFFFFFFu) _runs++;
    }
    _active = on;
    return on;
  }

  // As of the last update().
  bool active() const { return _active; }
  uint32_t activeFor(uint32_t now) const { return _active ? now - _since : 0; }
  uint8_t hits() const { return _hits.count(); }        // MAX_COUNT: that many or more
  uint8_t through() const { return _through.count(); }
  uint32_t runs() const { return _runs; }
  void resetRuns() { _runs = _active ? 1 : 0; }  // `clear stats`; the run itself goes on
};

}  // namespace GeoFenceRun
