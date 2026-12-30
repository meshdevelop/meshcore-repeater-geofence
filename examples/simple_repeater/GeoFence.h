#pragma once

// Geofence: decide whether a flood packet entered the mesh inside a circle, from
// the repeaters in its path. Firmware-free (only the C library), so it runs in
// the native unit tests; the filter glue lives elsewhere.
//
// Repeater locations come from the list published by
// meshdevelop/meshcore-repeater-locations (repeaters.bin, format 1, all integers
// little-endian):
//
//   header, 32 bytes   "MCRL", format (1), prefix_len (3), flags (u16),
//                      generated (u32 Unix time), count (u32),
//                      lat_min, lat_max, lon_min, lon_max (i32 microdegrees)
//   count x 7 bytes    3-byte key prefix, lat (u16), lon (u16), sorted by
//                      prefix; value v means min + v * (max - min) / 65535
//   trailer, 4 bytes   zlib CRC-32 of everything before it
//
// The vote is a port of RemoteTerm's classify_path_origin()
// (meshdevelop/remoteterm-meshcore, app/services/geofence.py):
//
// - A hop's candidates are the list entries whose prefix starts with its hash.
//   All inside the circle: the hop votes inside; all outside: outside.
// - Candidates on both sides: the candidate nearest the closest hop (before or
//   after) with a single candidate, if within NEIGHBOUR_RANGE_KM of it and at
//   least NEIGHBOUR_MARGIN times nearer than the next one. Failing that, hop 1
//   votes inside (it is the repeater next to the sender); later hops don't vote.
// - No candidates (or more than MAX_CANDIDATES): the hop doesn't vote. (The
//   prefix list, GeoFencePrefix.h, answers "outside" instead: see there.)
// - A hash that occurs more than once in the path is a forged prefix (a repeater
//   forwards a packet only once): it counts at its first occurrence only, and
//   only with its inside candidates, so it can point into the circle but never
//   help a packet escape it.
// - A 3-byte hop 1 that occurs once and has exactly one candidate decides alone.
// - Otherwise the first VOTE_HOPS voting hops decide by majority; a tie, or no
//   vote at all, keeps the packet. Unless the first voting hop is inside and
//   each next one, each on a single location, lies further from the centre:
//   the route heads out of the circle, and the packet is dropped. Needs
//   coordinates, so not with the prefix list.
// - Impossible jump (classifyWithJump(), off unless a distance is set): made-up
//   hops in front of the real path. See there.
// - 1-byte paths are not judged: with thousands of repeaters a 1-byte hash
//   matches some in any area by chance.

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace GeoFence {

static const uint8_t MAGIC[4] = {'M', 'C', 'R', 'L'};
static const uint8_t FORMAT_VERSION = 1;
static const uint8_t PREFIX_LEN = 3;
static const size_t HEADER_SIZE = 32;
static const size_t ENTRY_SIZE = 7;
static const size_t TRAILER_SIZE = 4;

static const int VOTE_HOPS = 3;
static const double NEIGHBOUR_RANGE_KM = 80.0;
static const double NEIGHBOUR_MARGIN = 2.0;
static const int MAX_CANDIDATES = 8;  // per hop; more and the hop doesn't vote
static const int MAX_HOPS = 32;       // MAX_PATH_SIZE (64) / 2: a judged path has 2+ byte hashes
static const double EARTH_RADIUS_KM = 6371.0;
static const double DEG_TO_RAD_FACTOR = 3.14159265358979323846 / 180.0;  // M_PI is missing on mingw

enum ListError {
  LIST_OK = 0,
  LIST_ERR_SHORT,   // not even a header
  LIST_ERR_MAGIC,   // not a repeater location list
  LIST_ERR_FORMAT,  // unknown format version or prefix length
  LIST_ERR_LENGTH,  // size doesn't match the entry count
  LIST_ERR_CRC,     // damaged
  LIST_ERR_ORDER,   // entries not sorted by prefix
};

inline const char* listErrorText(ListError e) {
  switch (e) {
    case LIST_OK: return "ok";
    case LIST_ERR_SHORT: return "too short";
    case LIST_ERR_MAGIC: return "not a list";
    case LIST_ERR_FORMAT: return "unknown format";
    case LIST_ERR_LENGTH: return "wrong length";
    case LIST_ERR_CRC: return "bad checksum";
    case LIST_ERR_ORDER: return "not sorted";
  }
  return "?";
}

// zlib-compatible CRC-32; pass the previous result to continue over more data.
inline uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc = 0) {
  crc = ~crc;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

inline uint16_t readU16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t readU32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

struct ListInfo {
  uint32_t generated = 0;
  uint32_t count = 0;
  double lat_min = 0, lat_max = 0, lon_min = 0, lon_max = 0;
};

// Checks the header (len must be at least HEADER_SIZE). Enough to know how many
// bytes a download should bring, before it is all there.
inline ListError parseHeader(const uint8_t* data, size_t len, ListInfo* out) {
  if (data == nullptr || len < HEADER_SIZE) return LIST_ERR_SHORT;
  if (memcmp(data, MAGIC, 4) != 0) return LIST_ERR_MAGIC;
  if (data[4] != FORMAT_VERSION || data[5] != PREFIX_LEN) return LIST_ERR_FORMAT;
  ListInfo info;
  info.generated = readU32(data + 8);
  info.count = readU32(data + 12);
  info.lat_min = (int32_t)readU32(data + 16) / 1e6;
  info.lat_max = (int32_t)readU32(data + 20) / 1e6;
  info.lon_min = (int32_t)readU32(data + 24) / 1e6;
  info.lon_max = (int32_t)readU32(data + 28) / 1e6;
  if (out) *out = info;
  return LIST_OK;
}

inline size_t expectedSize(const ListInfo& info) {
  return HEADER_SIZE + (size_t)info.count * ENTRY_SIZE + TRAILER_SIZE;
}

inline double distanceKm(double lat1, double lon1, double lat2, double lon2) {
  const double rad = DEG_TO_RAD_FACTOR;
  double d_lat = (lat2 - lat1) * rad;
  double d_lon = (lon2 - lon1) * rad;
  double a = sin(d_lat / 2) * sin(d_lat / 2) + cos(lat1 * rad) * cos(lat2 * rad) * sin(d_lon / 2) * sin(d_lon / 2);
  return EARTH_RADIUS_KM * 2 * atan2(sqrt(a), sqrt(1 - a));
}

// A validated list over a caller-owned buffer, which must outlive it.
class LocationList {
  const uint8_t* _entries = nullptr;
  ListInfo _info;

  const uint8_t* entry(uint32_t i) const { return _entries + (size_t)i * ENTRY_SIZE; }

 public:
  ListError attach(const uint8_t* data, size_t len) {
    clear();
    ListInfo info;
    ListError e = parseHeader(data, len, &info);
    if (e != LIST_OK) return e;
    if (len != expectedSize(info)) return LIST_ERR_LENGTH;
    if (crc32(data, len - TRAILER_SIZE) != readU32(data + len - TRAILER_SIZE)) return LIST_ERR_CRC;
    const uint8_t* entries = data + HEADER_SIZE;
    for (uint32_t i = 1; i < info.count; i++) {
      if (memcmp(entries + (size_t)(i - 1) * ENTRY_SIZE, entries + (size_t)i * ENTRY_SIZE, PREFIX_LEN) > 0)
        return LIST_ERR_ORDER;
    }
    _entries = entries;
    _info = info;
    return LIST_OK;
  }

  void clear() {
    _entries = nullptr;
    _info = ListInfo();
  }

  uint32_t count() const { return _entries ? _info.count : 0; }
  const ListInfo& info() const { return _info; }
  const uint8_t* prefix(uint32_t i) const { return entry(i); }
  double lat(uint32_t i) const { return _info.lat_min + readU16(entry(i) + 3) * (_info.lat_max - _info.lat_min) / 65535.0; }
  double lon(uint32_t i) const { return _info.lon_min + readU16(entry(i) + 5) * (_info.lon_max - _info.lon_min) / 65535.0; }

  // Entries [*first, *end) whose prefix starts with hash[0..len), len 1..PREFIX_LEN.
  void range(const uint8_t* hash, uint8_t len, uint32_t* first, uint32_t* end) const {
    uint32_t n = count();
    if (len > PREFIX_LEN) len = PREFIX_LEN;
    uint32_t lo = 0, hi = n;  // lower bound: first entry >= hash
    while (lo < hi) {
      uint32_t mid = lo + (hi - lo) / 2;
      if (memcmp(entry(mid), hash, len) < 0) lo = mid + 1; else hi = mid;
    }
    *first = lo;
    hi = n;  // upper bound: first entry > hash
    while (lo < hi) {
      uint32_t mid = lo + (hi - lo) / 2;
      if (memcmp(entry(mid), hash, len) <= 0) lo = mid + 1; else hi = mid;
    }
    *end = lo;
  }
};

struct Circle {
  double lat, lon, radius_km;
};

struct Result {
  bool judged = false;           // at least one hop voted
  bool inside = false;           // drop: the path starts inside the circle
  bool decided_by_hop1 = false;  // a unique 3-byte hop 1 decided alone
  bool heading_out = false;      // dropped because the route heads out of the circle, not by majority
  bool jump = false;             // dropped because the path behind an impossible jump starts inside
  uint8_t votes = 0;
  uint8_t inside_votes = 0;
  int8_t vote_hop[VOTE_HOPS] = {-1, -1, -1};  // 0-based hop index per vote
  bool vote_inside[VOTE_HOPS] = {};
};

// What classifyWith() needs from a list (meshdevelop fork: the full location
// list below, or the prefix list in GeoFencePrefix.h):
//   bool ready() const                    something to judge with
//   int candidates(hash, len, out, max)   the candidates for one hop hash; -1
//                                         for more than `max` (the hop doesn't vote)
//   bool inside(Candidate) const          whether a candidate is inside the circle
//   bool located() const                  whether distance() is available
//   double distance(Candidate, Candidate) km between two candidates
//   double centreDistance(Candidate)      km from the circle centre (only when located())
typedef uint16_t Candidate;

// The full list with coordinates, and the circle.
class FullListLookup {
  const LocationList& _list;
  Circle _circle;

 public:
  FullListLookup(const LocationList& list, const Circle& circle) : _list(list), _circle(circle) {}
  bool ready() const { return _list.count() > 0 && _list.count() <= 0xFFFFu && _circle.radius_km > 0; }
  int candidates(const uint8_t* hash, uint8_t len, Candidate* out, int max) const {
    uint32_t first, end;
    _list.range(hash, len, &first, &end);
    if (end - first > (uint32_t)max) return -1;
    int n = 0;
    for (uint32_t i = first; i < end; i++) out[n++] = (Candidate)i;
    return n;
  }
  double centreDistance(Candidate c) const { return distanceKm(_circle.lat, _circle.lon, _list.lat(c), _list.lon(c)); }
  bool inside(Candidate c) const { return centreDistance(c) <= _circle.radius_km; }
  bool located() const { return true; }
  double distance(Candidate a, Candidate b) const {
    return distanceKm(_list.lat(a), _list.lon(a), _list.lat(b), _list.lon(b));
  }
};

namespace detail {

struct Hop {
  uint8_t n;  // candidates kept
  Candidate idx[MAX_CANDIDATES];
};

// Candidates of the single-candidate hop nearest to `index` (both sides at each
// step), then the candidate of `hop` nearest to one of them, as RemoteTerm's
// _resolve_by_neighbours. Returns -1 when unresolved, and always without
// coordinates (the prefix list).
template <typename Lookup>
int resolveByNeighbours(int index, const Hop& hop, const Hop* hops, int hop_count, const Lookup& lk) {
  if (!lk.located()) return -1;
  Candidate refs[2];
  int nrefs = 0;
  for (int step = 1; step < hop_count && nrefs == 0; step++) {
    int js[2] = {index - step, index + step};
    for (int k = 0; k < 2; k++) {
      int j = js[k];
      if (j >= 0 && j < hop_count && hops[j].n == 1) refs[nrefs++] = hops[j].idx[0];
    }
  }
  if (nrefs == 0) return -1;
  double best = INFINITY, second = INFINITY;
  int best_i = -1;
  for (int c = 0; c < hop.n; c++) {
    double d = INFINITY;
    for (int r = 0; r < nrefs; r++) {
      double dr = lk.distance(hop.idx[c], refs[r]);
      if (dr < d) d = dr;
    }
    if (d < best) {
      second = best;
      best = d;
      best_i = c;
    } else if (d < second) {
      second = d;
    }
  }
  if (best_i >= 0 && best <= NEIGHBOUR_RANGE_KM && second >= best * NEIGHBOUR_MARGIN) return best_i;
  return -1;
}

}  // namespace detail

// path: hop_count hashes of hash_size bytes each, hop 1 first.
template <typename Lookup>
Result classifyWith(const uint8_t* path, uint8_t hash_size, uint8_t hop_count, const Lookup& lk) {
  Result res;
  if (path == nullptr || hop_count == 0 || hash_size < 2 || hash_size > PREFIX_LEN) return res;
  if (!lk.ready()) return res;
  if (hop_count > MAX_HOPS) hop_count = MAX_HOPS;

  auto hash = [&](int h) { return path + (size_t)h * hash_size; };
  auto occurrences = [&](int h) {
    int n = 0;
    for (int k = 0; k < hop_count; k++) n += memcmp(hash(k), hash(h), hash_size) == 0;
    return n;
  };

  detail::Hop hops[MAX_HOPS];
  for (int h = 0; h < hop_count; h++) {
    detail::Hop& hop = hops[h];
    hop.n = 0;
    Candidate found[MAX_CANDIDATES];
    int count = lk.candidates(hash(h), hash_size, found, MAX_CANDIDATES);
    bool repeated = occurrences(h) > 1;
    bool seen_before = false;
    for (int k = 0; k < h && repeated; k++) seen_before |= memcmp(hash(k), hash(h), hash_size) == 0;
    if (count < 0 || seen_before) continue;
    for (int i = 0; i < count; i++) {
      if (repeated && !lk.inside(found[i])) continue;  // a forged prefix only points inwards
      hop.idx[hop.n++] = found[i];
    }
  }

  // A unique 3-byte hop 1 with one candidate: the repeater that heard the sender.
  if (hash_size >= 3 && hops[0].n == 1 && occurrences(0) == 1) {
    bool in = lk.inside(hops[0].idx[0]);
    res.judged = true;
    res.inside = in;
    res.decided_by_hop1 = true;
    res.votes = 1;
    res.inside_votes = in ? 1 : 0;
    res.vote_hop[0] = 0;
    res.vote_inside[0] = in;
    return res;
  }

  // km from the centre of each voting hop placed on a single location, NAN otherwise
  double vote_km[VOTE_HOPS] = {NAN, NAN, NAN};
  for (int h = 0; h < hop_count && res.votes < VOTE_HOPS; h++) {
    const detail::Hop& hop = hops[h];
    if (hop.n == 0) continue;
    int in_count = 0;
    for (int c = 0; c < hop.n; c++) in_count += lk.inside(hop.idx[c]);
    bool votes = false, in = false;
    double km = NAN;
    if (in_count == hop.n || in_count == 0) {
      votes = true;
      in = in_count == hop.n;
      if (hop.n == 1 && lk.located()) km = lk.centreDistance(hop.idx[0]);
    } else {
      int chosen = detail::resolveByNeighbours(h, hop, hops, hop_count, lk);
      if (chosen >= 0) {
        votes = true;
        in = lk.inside(hop.idx[chosen]);
        km = lk.centreDistance(hop.idx[chosen]);  // resolved only with coordinates
      } else if (h == 0) {
        votes = true;  // hop 1 next to the sender: one candidate inside is enough
        in = true;
      }
    }
    if (!votes) continue;
    vote_km[res.votes] = km;
    res.vote_hop[res.votes] = (int8_t)h;
    res.vote_inside[res.votes] = in;
    res.votes++;
    if (in) res.inside_votes++;
  }
  res.judged = res.votes > 0;
  res.inside = res.inside_votes * 2 > res.votes;
  // A route that starts inside and heads straight out: each voting hop, each on
  // a single location, further from the centre than the one before. Unknown
  // first hops would otherwise shift the vote to where the packet has already
  // left a small circle (as RemoteTerm's classify_path_origin()).
  if (!res.inside && res.votes == VOTE_HOPS && res.vote_inside[0] && lk.located()) {
    bool out = true;
    for (int i = 0; i < VOTE_HOPS && out; i++) out = !isnan(vote_km[i]);
    for (int i = 1; i < VOTE_HOPS && out; i++) out = vote_km[i] > vote_km[i - 1];
    if (out) res.inside = res.heading_out = true;
  }
  return res;
}

// Made-up hops in front of the real path: a sender can write the start of the
// path itself, e.g. repeaters from an area 100 km away (spam of 29 Dec 2026). The
// step from there to where the packet really entered is one no radio link makes.
// So when the path as a whole is kept, it is judged again from the hop behind
// each step longer than `jump_km`; one that starts inside the circle drops it.
//
// - The step is between two consecutive hops with known locations, measured
//   between their nearest candidates: when in doubt it is short. Hops without a
//   location in between each allow another jump_km.
// - At least JUMP_MIN_HOPS hops come before it, so one repeater with a wrong
//   location on the map does not make a jump right behind hop 1.
// - Every jump is tried, not only the last: a genuine long link further on would
//   hide the made-up part.
// Needs coordinates, so it does nothing with the prefix list. jump_km 0 = off.
static const int JUMP_MIN_HOPS = 2;

template <typename Lookup>
Result classifyWithJump(const uint8_t* path, uint8_t hash_size, uint8_t hop_count, const Lookup& lk, double jump_km) {
  Result whole = classifyWith(path, hash_size, hop_count, lk);
  if (whole.inside || !(jump_km > 0) || !lk.located()) return whole;
  if (path == nullptr || hash_size < 2 || hash_size > PREFIX_LEN || !lk.ready()) return whole;
  if (hop_count > MAX_HOPS) hop_count = MAX_HOPS;

  Candidate prev[MAX_CANDIDATES];
  int prev_n = 0, prev_hop = -1;
  for (int h = 0; h < hop_count; h++) {
    Candidate here[MAX_CANDIDATES];
    int n = lk.candidates(path + (size_t)h * hash_size, hash_size, here, MAX_CANDIDATES);
    if (n <= 0) continue;
    if (prev_hop >= 0 && h >= JUMP_MIN_HOPS) {
      double nearest = INFINITY;
      for (int a = 0; a < prev_n; a++) {
        for (int b = 0; b < n; b++) {
          double d = lk.distance(prev[a], here[b]);
          if (d < nearest) nearest = d;
        }
      }
      if (nearest > jump_km * (h - prev_hop)) {
        Result rest = classifyWith(path + (size_t)h * hash_size, hash_size, (uint8_t)(hop_count - h), lk);
        if (rest.inside) {
          for (int i = 0; i < rest.votes && i < VOTE_HOPS; i++) rest.vote_hop[i] = (int8_t)(rest.vote_hop[i] + h);
          rest.jump = true;
          return rest;
        }
      }
    }
    memcpy(prev, here, sizeof(prev[0]) * (size_t)n);
    prev_n = n;
    prev_hop = h;
  }
  return whole;
}

// The full list and a circle.
inline Result classify(const uint8_t* path, uint8_t hash_size, uint8_t hop_count, const LocationList& list,
                       const Circle& circle, double jump_km = 0) {
  return classifyWithJump(path, hash_size, hop_count, FullListLookup(list, circle), jump_km);
}

// Whether the packet certainly came through the circle: at least one hop, anywhere
// in the path, whose candidates all lie inside it. For the run block
// (GeoFenceRun.h), which looks at where a packet has been, not where it started.
template <typename Lookup>
bool passesInside(const uint8_t* path, uint8_t hash_size, uint8_t hop_count, const Lookup& lk) {
  if (path == nullptr || hash_size < 2 || hash_size > PREFIX_LEN || !lk.ready()) return false;
  if (hop_count > MAX_HOPS) hop_count = MAX_HOPS;
  for (int h = 0; h < hop_count; h++) {
    Candidate found[MAX_CANDIDATES];
    int count = lk.candidates(path + (size_t)h * hash_size, hash_size, found, MAX_CANDIDATES);
    bool inside = count > 0;
    for (int i = 0; i < count && inside; i++) inside = lk.inside(found[i]);
    if (inside) return true;
  }
  return false;
}

}  // namespace GeoFence
