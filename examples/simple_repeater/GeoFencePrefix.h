#pragma once

// The geofence prefix list (meshdevelop fork): for boards that can't hold or
// download the full location list (nRF52 such as the SenseCAP Solar, ESP32
// builds without Wi-Fi). Instead of every repeater with its coordinates, the
// repeater keeps only the 3-byte prefixes of the repeaters inside the circle,
// filled by CLI (`filter geo prefix add`, generated from the public list by
// scripts/geo_prefix_cmds.py). The list itself is the circle.
//
// A flag marks a prefix that a repeater outside the circle shares:
//   MIXED2  an outside repeater has the same first 2 bytes (mixed on 2-byte paths)
//   MIXED3  an outside repeater has the same 3 bytes (mixed on 2- and 3-byte paths)
//
// Paths are judged by GeoFence::classifyWith(), the same rules as with the full
// list. Lookup turns the list into candidates so those rules apply unchanged:
//   on the list, not mixed for this hash size   one inside candidate
//   on the list, mixed for this hash size       the inside candidate(s) plus an
//                                               "outside" one without coordinates;
//                                               the neighbour tie-break can't use
//                                               it, so hop 1 votes inside and
//                                               later hops don't vote
//   not on the list                             one "outside" candidate: an
//                                               outside vote, and a 3-byte hop 1
//                                               decides alone (keep)
// Differences from the full list: a repeater that isn't on the map counts as
// outside instead of not voting, and a mixed hop never gets the tie-break. In the
// rare case that the full list would resolve a mixed hop 1 to "outside", the
// prefix list drops where the full list keeps; otherwise it is never stricter.
//
// Firmware-free (only the C library), so the native tests run it.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "GeoFence.h"

namespace GeoFencePrefix {

static const int MAX_ENTRIES = 256;
static const uint8_t MIXED2 = 0x01;
static const uint8_t MIXED3 = 0x02;
static const size_t ENTRY_TEXT_SIZE = 9;  // "AABBCC:3" + NUL

struct Entry {
  uint8_t prefix[3];
  uint8_t flags;
};

inline int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// "AABBCC", "aabbcc:2" or "AABBCC:3".
inline bool parseEntry(const char* s, Entry* out) {
  if (s == nullptr) return false;
  Entry e = {{0, 0, 0}, 0};
  for (int i = 0; i < 6; i++) {
    int v = hexValue(s[i]);
    if (v < 0) return false;
    e.prefix[i / 2] = (uint8_t)((e.prefix[i / 2] << 4) | v);
  }
  if (s[6] == ':') {
    if (s[7] == '2') e.flags = MIXED2;
    else if (s[7] == '3') e.flags = MIXED3;
    else return false;
    if (s[8] != '\0') return false;
  } else if (s[6] != '\0') {
    return false;
  }
  *out = e;
  return true;
}

inline void formatEntry(const Entry& e, char* out) {
  static const char DIGITS[] = "0123456789ABCDEF";
  for (int i = 0; i < 3; i++) {
    out[2 * i] = DIGITS[e.prefix[i] >> 4];
    out[2 * i + 1] = DIGITS[e.prefix[i] & 0x0f];
  }
  size_t n = 6;
  if (e.flags & MIXED3) { out[n++] = ':'; out[n++] = '3'; }
  else if (e.flags & MIXED2) { out[n++] = ':'; out[n++] = '2'; }
  out[n] = '\0';
}

// Sorted by prefix, one entry per prefix, at most MAX_ENTRIES.
class List {
  Entry _e[MAX_ENTRIES];
  uint16_t _n = 0;

  // First index whose prefix is >= p (len bytes compared).
  uint16_t lowerBound(const uint8_t* p, uint8_t len) const {
    uint16_t lo = 0, hi = _n;
    while (lo < hi) {
      uint16_t mid = (uint16_t)(lo + (hi - lo) / 2);
      if (memcmp(_e[mid].prefix, p, len) < 0) lo = (uint16_t)(mid + 1); else hi = mid;
    }
    return lo;
  }

 public:
  uint16_t count() const { return _n; }
  const Entry& at(uint16_t i) const { return _e[i]; }
  void clear() { _n = 0; }

  int find(const uint8_t* prefix) const {
    uint16_t i = lowerBound(prefix, 3);
    return i < _n && memcmp(_e[i].prefix, prefix, 3) == 0 ? i : -1;
  }

  // Adds an entry, or updates the flags of the same prefix (*added false). False
  // only when the list is full and the prefix is new.
  bool add(const Entry& e, bool* added) {
    uint16_t i = lowerBound(e.prefix, 3);
    if (i < _n && memcmp(_e[i].prefix, e.prefix, 3) == 0) {
      _e[i].flags = e.flags;
      *added = false;
      return true;
    }
    if (_n >= MAX_ENTRIES) return false;
    memmove(&_e[i + 1], &_e[i], (size_t)(_n - i) * sizeof(Entry));
    _e[i] = e;
    _n++;
    *added = true;
    return true;
  }

  bool remove(const uint8_t* prefix) {
    int i = find(prefix);
    if (i < 0) return false;
    memmove(&_e[i], &_e[i + 1], (size_t)(_n - i - 1) * sizeof(Entry));
    _n--;
    return true;
  }

  // Entries [*first, *end) whose prefix starts with hash[0..len), len 1..3.
  void range(const uint8_t* hash, uint8_t len, uint16_t* first, uint16_t* end) const {
    if (len > 3) len = 3;
    *first = lowerBound(hash, len);
    uint16_t i = *first;
    while (i < _n && memcmp(_e[i].prefix, hash, len) == 0) i++;
    *end = i;
  }

  // CRC-32 over the entries in order (prefix + flags), 0 for an empty list, so
  // a script can tell whether the repeater holds the list it generated.
  uint32_t crc() const {
    if (_n == 0) return 0;
    uint32_t c = 0;
    for (uint16_t i = 0; i < _n; i++) {
      uint8_t b[4] = {_e[i].prefix[0], _e[i].prefix[1], _e[i].prefix[2], _e[i].flags};
      c = GeoFence::crc32(b, 4, c);
    }
    return c;
  }
};

// The list as classifyWith() sees it.
class Lookup {
  const List& _list;

 public:
  static const GeoFence::Candidate OUTSIDE = 0xFFFF;  // a repeater outside, or not on the map

  explicit Lookup(const List& list) : _list(list) {}
  bool ready() const { return _list.count() > 0; }
  int candidates(const uint8_t* hash, uint8_t len, GeoFence::Candidate* out, int max) const {
    uint16_t first, end;
    _list.range(hash, len, &first, &end);
    uint8_t mixed_flags = len >= 3 ? MIXED3 : (MIXED2 | MIXED3);
    bool mixed = false;
    int n = 0;
    for (uint16_t i = first; i < end; i++) {
      if (n >= max) return -1;
      out[n++] = i;
      if (_list.at(i).flags & mixed_flags) mixed = true;
    }
    if (n == 0 || mixed) {
      if (n >= max) return -1;
      out[n++] = OUTSIDE;
    }
    return n;
  }
  bool inside(GeoFence::Candidate c) const { return c != OUTSIDE; }
  bool located() const { return false; }
  double distance(GeoFence::Candidate, GeoFence::Candidate) const { return 0; }
  double centreDistance(GeoFence::Candidate) const { return NAN; }  // never called: located() is false
};

// The file /geofence_pfx: "GEOP", version (1), count (u16), count x (prefix[3],
// flags), CRC-32 of everything before it.
namespace Codec {

static const uint8_t VERSION = 1;
static const size_t HEADER_SIZE = 7;
static const size_t MAX_SIZE = HEADER_SIZE + MAX_ENTRIES * 4 + 4;

inline size_t encode(const List& l, uint8_t* out) {
  size_t n = 0;
  memcpy(out, "GEOP", 4); n += 4;
  out[n++] = VERSION;
  out[n++] = (uint8_t)(l.count() & 0xff);
  out[n++] = (uint8_t)(l.count() >> 8);
  for (uint16_t i = 0; i < l.count(); i++) {
    memcpy(out + n, l.at(i).prefix, 3); n += 3;
    out[n++] = l.at(i).flags;
  }
  uint32_t c = GeoFence::crc32(out, n);
  for (int i = 0; i < 4; i++) out[n++] = (uint8_t)(c >> (8 * i));
  return n;
}

// False (and `out` untouched) for anything but a complete, sorted file.
inline bool decode(const uint8_t* data, size_t len, List* out) {
  if (len < HEADER_SIZE + 4 || memcmp(data, "GEOP", 4) != 0 || data[4] != VERSION) return false;
  uint16_t count = (uint16_t)(data[5] | (data[6] << 8));
  if (count > MAX_ENTRIES || len != HEADER_SIZE + (size_t)count * 4 + 4) return false;
  if (GeoFence::crc32(data, len - 4) != GeoFence::readU32(data + len - 4)) return false;
  for (uint16_t i = 1; i < count; i++) {  // sorted, no duplicates
    const uint8_t* p = data + HEADER_SIZE + (size_t)i * 4;
    if (memcmp(p - 4, p, 3) >= 0) return false;
  }
  out->clear();  // valid: fill in place (no second 1 KB list on the stack)
  for (uint16_t i = 0; i < count; i++) {
    const uint8_t* p = data + HEADER_SIZE + (size_t)i * 4;
    Entry e;
    memcpy(e.prefix, p, 3);
    e.flags = p[3] & (MIXED2 | MIXED3);
    bool added;
    out->add(e, &added);
  }
  return true;
}

}  // namespace Codec

}  // namespace GeoFencePrefix
