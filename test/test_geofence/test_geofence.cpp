// Geofence logic (examples/simple_repeater/GeoFence.h): the repeater location
// list format written by meshdevelop/meshcore-repeater-locations, prefix lookups,
// and the path-origin vote ported from RemoteTerm's services/geofence.py. The
// path cases are RemoteTerm's tests/test_geofence_filter.py, so both judge the
// same routes the same way.
#include <gtest/gtest.h>

#include <math.h>
#include <stdint.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "../../examples/simple_repeater/GeoFence.h"
#include "../../examples/simple_repeater/GeoFencePrefix.h"
#include "python_fixture.h"

using namespace GeoFence;

namespace {

const double AMS_LAT = 52.37, AMS_LON = 4.90;
const double DIEMEN[2] = {52.34, 4.96};
const double GRONINGEN[2] = {53.22, 6.57};

struct Rep {
  std::string prefix;  // 6 hex characters
  double lat, lon;
};

uint8_t hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return c - 'A' + 10;
}

std::vector<uint8_t> hexBytes(const std::string& hex) {
  std::vector<uint8_t> out;
  for (size_t i = 0; i + 1 < hex.size(); i += 2) out.push_back((hexNibble(hex[i]) << 4) | hexNibble(hex[i + 1]));
  return out;
}

void put32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; i++) b.push_back((v >> (8 * i)) & 0xff);
}

uint16_t quantize(double v, double lo, double hi) {
  double q = round((v - lo) / (hi - lo) * 65535.0);
  return (uint16_t)std::max(0.0, std::min(65535.0, q));
}

// Same layout as build_list.py's encode(); the CRC comes from the code under
// test, which the Python fixture checks independently.
std::vector<uint8_t> encodeList(std::vector<Rep> reps, uint32_t generated = 1234) {
  const double lat_min = 49.5, lat_max = 55.0, lon_min = 1.5, lon_max = 9.5;
  struct E { std::vector<uint8_t> p; uint16_t la, lo; };
  std::vector<E> es;
  for (auto& r : reps) es.push_back({hexBytes(r.prefix), quantize(r.lat, lat_min, lat_max), quantize(r.lon, lon_min, lon_max)});
  std::sort(es.begin(), es.end(), [](const E& a, const E& b) {
    if (a.p != b.p) return a.p < b.p;
    if (a.la != b.la) return a.la < b.la;
    return a.lo < b.lo;
  });
  std::vector<uint8_t> b = {'M', 'C', 'R', 'L', 1, 3, 0, 0};
  put32(b, generated);
  put32(b, (uint32_t)es.size());
  put32(b, 49500000);
  put32(b, 55000000);
  put32(b, 1500000);
  put32(b, 9500000);
  for (auto& e : es) {
    b.insert(b.end(), e.p.begin(), e.p.end());
    b.push_back(e.la & 0xff); b.push_back(e.la >> 8);
    b.push_back(e.lo & 0xff); b.push_back(e.lo >> 8);
  }
  put32(b, crc32(b.data(), b.size()));
  return b;
}

// A path as the packet carries it: hop 1 first, each hop `hash_size` bytes.
struct Path {
  std::vector<uint8_t> bytes;
  uint8_t hash_size;
  uint8_t count;
};

Path path(const std::string& hex, uint8_t hash_size) {
  Path p{hexBytes(hex), hash_size, 0};
  p.count = (uint8_t)(p.bytes.size() / hash_size);
  return p;
}

class ListFixture {
 public:
  std::vector<uint8_t> data;
  LocationList list;
  explicit ListFixture(const std::vector<Rep>& reps) : data(encodeList(reps)) {
    EXPECT_EQ(list.attach(data.data(), data.size()), LIST_OK);
  }
};

Result judge(const ListFixture& f, const std::string& hex, uint8_t hash_size, double radius_km = 25,
             double lat = AMS_LAT, double lon = AMS_LON) {
  Path p = path(hex, hash_size);
  Circle c{lat, lon, radius_km};
  return classify(p.bytes.data(), p.hash_size, p.count, f.list, c);
}

// The repeaters of RemoteTerm's TestGeofenceFilter (radius 25 km around Amsterdam).
std::vector<Rep> baseReps() {
  return {
      {"77581f", DIEMEN[0], DIEMEN[1]},           // AMS-Diemen
      {"c25ff6", GRONINGEN[0], GRONINGEN[1]},     // GRN-Stad
      {"ab0101", DIEMEN[0], DIEMEN[1]},           // Ambig-In
      {"ab0202", GRONINGEN[0], GRONINGEN[1]},     // Ambig-Out
      {"64d444", 52.3667, 4.8329},                // NL-AMS-Zuiveringspark
      {"f1e455", 52.3661, 4.9566},                // NL-AMS-RP-FLEVO
      {"b13366", 51.8970, 4.6833},                // GM Solar Repeater (Alblasserdam)
      {"ce3f77", 51.5694, 4.6360},                // NL-ETT-Winkelhart
      {"ceee88", 51.5726, 4.8182},                // nl-nb-brd-wolfslaar2
  };
}

}  // namespace

// --- list format -------------------------------------------------------------

TEST(GeoFenceList, Crc32MatchesZlib) {
  const char* s = "123456789";
  EXPECT_EQ(crc32((const uint8_t*)s, 9), 0xCBF43926u);
  // incremental use gives the same result
  uint32_t crc = crc32((const uint8_t*)s, 4);
  EXPECT_EQ(crc32((const uint8_t*)s + 4, 5, crc), 0xCBF43926u);
}

TEST(GeoFenceList, ReadsTheListBuilderOutput) {
  LocationList list;
  ASSERT_EQ(list.attach(PY_FIXTURE, sizeof(PY_FIXTURE)), LIST_OK);
  EXPECT_EQ(list.count(), 4u);
  EXPECT_EQ(list.info().generated, PY_FIXTURE_GENERATED);
  for (uint32_t i = 0; i < list.count(); i++) {
    std::vector<uint8_t> prefix = hexBytes(PY_FIXTURE_ENTRIES[i].prefix);
    EXPECT_EQ(memcmp(list.prefix(i), prefix.data(), 3), 0) << i;
    EXPECT_NEAR(list.lat(i), PY_FIXTURE_ENTRIES[i].lat, 1e-6) << i;
    EXPECT_NEAR(list.lon(i), PY_FIXTURE_ENTRIES[i].lon, 1e-6) << i;
  }
}

TEST(GeoFenceList, ParseHeaderGivesTheExpectedSize) {
  ListInfo info;
  ASSERT_EQ(parseHeader(PY_FIXTURE, HEADER_SIZE, &info), LIST_OK);
  EXPECT_EQ(info.count, 4u);
  EXPECT_EQ(expectedSize(info), sizeof(PY_FIXTURE));
}

TEST(GeoFenceList, RejectsDamage) {
  std::vector<uint8_t> good(PY_FIXTURE, PY_FIXTURE + sizeof(PY_FIXTURE));
  LocationList list;

  EXPECT_EQ(list.attach(good.data(), 10), LIST_ERR_SHORT);

  std::vector<uint8_t> b = good;
  b[0] = 'X';
  EXPECT_EQ(list.attach(b.data(), b.size()), LIST_ERR_MAGIC);

  b = good;
  b[4] = 2;  // format 2
  EXPECT_EQ(list.attach(b.data(), b.size()), LIST_ERR_FORMAT);

  b = good;
  b[5] = 2;  // prefix length 2
  EXPECT_EQ(list.attach(b.data(), b.size()), LIST_ERR_FORMAT);

  EXPECT_EQ(list.attach(good.data(), good.size() - 1), LIST_ERR_LENGTH);

  b = good;
  b[HEADER_SIZE + 4] ^= 0x01;  // a latitude byte
  EXPECT_EQ(list.attach(b.data(), b.size()), LIST_ERR_CRC);

  // a failed attach leaves no list behind
  EXPECT_EQ(list.count(), 0u);
}

TEST(GeoFenceList, RejectsUnsortedEntries) {
  std::vector<uint8_t> b(PY_FIXTURE, PY_FIXTURE + sizeof(PY_FIXTURE));
  // swap the first two entries and fix up the CRC, so only the order is wrong
  std::swap_ranges(b.begin() + HEADER_SIZE, b.begin() + HEADER_SIZE + ENTRY_SIZE, b.begin() + HEADER_SIZE + 2 * ENTRY_SIZE);
  uint32_t crc = crc32(b.data(), b.size() - TRAILER_SIZE);
  memcpy(&b[b.size() - TRAILER_SIZE], &crc, 4);
  LocationList list;
  EXPECT_EQ(list.attach(b.data(), b.size()), LIST_ERR_ORDER);
}

TEST(GeoFenceList, EmptyListIsValid) {
  std::vector<uint8_t> b = encodeList({});
  LocationList list;
  EXPECT_EQ(list.attach(b.data(), b.size()), LIST_OK);
  EXPECT_EQ(list.count(), 0u);
}

TEST(GeoFenceList, PrefixRanges) {
  ListFixture f({{"8888a4", 52.3367, 4.8737}, {"8888a5", 51.4221, 5.4763}, {"888900", 52, 5},
                 {"9a318d", 52.38, 4.83}, {"010203", 52, 5}});
  uint32_t first, end;
  const uint8_t h2[] = {0x88, 0x88};
  f.list.range(h2, 2, &first, &end);
  EXPECT_EQ(end - first, 2u);
  const uint8_t h3[] = {0x88, 0x88, 0xa5};
  f.list.range(h3, 3, &first, &end);
  ASSERT_EQ(end - first, 1u);
  EXPECT_NEAR(f.list.lat(first), 51.4221, 0.0001);
  const uint8_t h1[] = {0x88};
  f.list.range(h1, 1, &first, &end);
  EXPECT_EQ(end - first, 3u);
  const uint8_t none[] = {0x77, 0x77};
  f.list.range(none, 2, &first, &end);
  EXPECT_EQ(first, end);
  const uint8_t low[] = {0x00, 0x00};
  f.list.range(low, 2, &first, &end);
  EXPECT_EQ(first, end);
  const uint8_t high[] = {0xff, 0xff};
  f.list.range(high, 2, &first, &end);
  EXPECT_EQ(first, end);
}

TEST(GeoFenceList, QuantisationStaysWithinFifteenMetres) {
  ListFixture f({{"aaaaaa", 52.3676, 4.9041}, {"bbbbbb", 53.2766, 6.6936}});
  EXPECT_LT(distanceKm(f.list.lat(0), f.list.lon(0), 52.3676, 4.9041), 0.015);
  EXPECT_LT(distanceKm(f.list.lat(1), f.list.lon(1), 53.2766, 6.6936), 0.015);
}

// --- distance ----------------------------------------------------------------

TEST(GeoFenceDistance, AmsterdamGroningen) {
  EXPECT_NEAR(distanceKm(AMS_LAT, AMS_LON, GRONINGEN[0], GRONINGEN[1]), 146, 3);
  EXPECT_DOUBLE_EQ(distanceKm(AMS_LAT, AMS_LON, AMS_LAT, AMS_LON), 0.0);
}

// --- path origin: RemoteTerm's TestGeofenceFilter --------------------------

TEST(GeoFenceOrigin, MajorityInsideIsDropped) {
  ListFixture f(baseReps());
  Result r = judge(f, "775864d4f1e4c25f", 2);
  EXPECT_TRUE(r.judged);
  EXPECT_TRUE(r.inside);
  EXPECT_EQ(r.votes, 3);
  EXPECT_EQ(r.inside_votes, 3);
}

TEST(GeoFenceOrigin, SingleThreeByteHopInsideIsDropped) {
  ListFixture f(baseReps());
  Result r = judge(f, "77581f", 3);
  EXPECT_TRUE(r.inside);
  EXPECT_TRUE(r.decided_by_hop1);
}

TEST(GeoFenceOrigin, OneMisplacedFirstHopIsOutvoted) {
  // hop 1 resolves far away (Alblasserdam), then Amsterdam twice
  ListFixture f(baseReps());
  Result r = judge(f, "b13364d4f1e4c25f", 2);
  EXPECT_TRUE(r.inside);
  EXPECT_EQ(r.votes, 3);
  EXPECT_EQ(r.inside_votes, 2);
}

TEST(GeoFenceOrigin, OutsideOriginPassingAmsterdamIsKept) {
  ListFixture f(baseReps());
  Result r = judge(f, "ce3fceeec25f775864d4", 2);
  EXPECT_TRUE(r.judged);
  EXPECT_FALSE(r.inside);
}

TEST(GeoFenceOrigin, TieIsKept) {
  ListFixture f(baseReps());
  Result r = judge(f, "c25f7758", 2);
  EXPECT_EQ(r.votes, 2);
  EXPECT_EQ(r.inside_votes, 1);
  EXPECT_FALSE(r.inside);
}

TEST(GeoFenceOrigin, UnlocatedHopsDoNotVote) {
  ListFixture f(baseReps());
  Result r = judge(f, "e7ce775864d4", 2);
  EXPECT_TRUE(r.inside);
  EXPECT_EQ(r.votes, 2);
  EXPECT_EQ(r.vote_hop[0], 1);
}

TEST(GeoFenceOrigin, AmbiguousFirstHopWithoutNeighboursCountsInside) {
  std::vector<Rep> reps = baseReps();
  reps.push_back({"abcdc1", DIEMEN[0], DIEMEN[1]});
  reps.push_back({"abcdc2", GRONINGEN[0], GRONINGEN[1]});
  ListFixture f(reps);
  Result r = judge(f, "abcdeeee", 2);
  EXPECT_TRUE(r.inside);
  EXPECT_EQ(r.votes, 1);
}

TEST(GeoFenceOrigin, AmbiguousLaterHopWithoutNeighboursDoesNotVote) {
  std::vector<Rep> reps = baseReps();
  reps.push_back({"abcdc1", DIEMEN[0], DIEMEN[1]});
  reps.push_back({"abcdc2", GRONINGEN[0], GRONINGEN[1]});
  ListFixture f(reps);
  Result r = judge(f, "eeeeabcd", 2);
  EXPECT_FALSE(r.judged);
  EXPECT_FALSE(r.inside);
}

TEST(GeoFenceOrigin, AmbiguousHopsResolvedByNeighbours) {
  // Spam route of 29 Nov: hops 1 and 4 ambiguous (Amsterdam or Essen/Eindhoven),
  // hops 3 and 5 unknown, then out of the circle via Bussum and Hilversum.
  ListFixture f({
      {"0c1ea1", 52.3692, 4.9239},  // NL-AMS-RP-OOSTENBURG1
      {"0c1ea2", 51.2175, 7.0127},  // DE-NW-ME-HaH-TMP2
      {"055fa3", 52.3504, 4.8880},  // NL-AMS-RP-LEIPESHITOUWE
      {"8888a4", 52.3367, 4.8737},  // Ams Zuidas
      {"8888a5", 51.4221, 5.4763},  // NL-EHV-RP-Tube
      {"442fa6", 52.2653, 5.1824},  // NL-NH-BSS-ZUID
      {"7101a7", 52.2152, 5.1435},  // NL-NH-HVS
  });
  Result r = judge(f, "0c1e055ff4cd888889e3442f7101", 2, 15);
  EXPECT_TRUE(r.inside);
  EXPECT_EQ(r.votes, 3);
  EXPECT_EQ(r.vote_hop[0], 0);
  EXPECT_EQ(r.vote_hop[1], 1);
  EXPECT_EQ(r.vote_hop[2], 3);
}

TEST(GeoFenceOrigin, AmbiguousFirstHopResolvedOutside) {
  // A genuine Eindhoven message whose hop 1 hash also matches Amsterdam Zuidas.
  std::vector<Rep> reps = baseReps();
  reps.push_back({"8888a4", 52.3367, 4.8737});
  reps.push_back({"8888a5", 51.4221, 5.4763});
  reps.push_back({"e1e1a8", 51.4416, 5.4697});
  ListFixture f(reps);
  Result r = judge(f, "8888e1e1c25f", 2);
  EXPECT_TRUE(r.judged);
  EXPECT_FALSE(r.inside);
}

TEST(GeoFenceOrigin, NeighbourMustBeClearlyNearer) {
  // hop 2's candidates lie ~45 and ~26 km from hop 1 (Harderwijk): not twice
  // as near, so hop 2 stays unresolved and doesn't vote.
  ListFixture f({{"111100", 52.35, 5.62},                // Harderwijk, outside
                 {"222201", DIEMEN[0], DIEMEN[1]},       // inside
                 {"222202", 52.50, 5.93},                // outside
                 {"333300", GRONINGEN[0], GRONINGEN[1]}});
  Result r = judge(f, "111122223333", 2);
  EXPECT_EQ(r.votes, 2);
  EXPECT_EQ(r.vote_hop[1], 2);
  EXPECT_FALSE(r.inside);
}

TEST(GeoFenceOrigin, NeighbourMustBeWithinRange) {
  // the nearer candidate is clearly nearer, but more than 80 km from hop 1
  ListFixture f({{"111100", 51.6, 4.0},                   // Zeeland, outside
                 {"222201", DIEMEN[0], DIEMEN[1]},       // ~105 km away
                 {"222202", 54.9, 9.4},                  // ~530 km away
                 {"333300", GRONINGEN[0], GRONINGEN[1]}});
  Result r = judge(f, "111122223333", 2);
  EXPECT_EQ(r.votes, 2);
  EXPECT_EQ(r.vote_hop[1], 2);
}

TEST(GeoFenceOrigin, NeighbourResolvesWhenClearlyNearer) {
  ListFixture f({{"111100", 52.35, 5.62},                // Harderwijk, outside
                 {"222201", DIEMEN[0], DIEMEN[1]},       // ~45 km
                 {"222202", 52.40, 5.70},                // ~8 km, outside
                 {"333300", GRONINGEN[0], GRONINGEN[1]}});
  Result r = judge(f, "111122223333", 2);
  EXPECT_EQ(r.votes, 3);
  EXPECT_FALSE(r.vote_inside[1]);
}

TEST(GeoFenceOrigin, NoHopsIsNotJudged) {
  ListFixture f(baseReps());
  Circle c{AMS_LAT, AMS_LON, 25};
  Result r = classify(nullptr, 2, 0, f.list, c);
  EXPECT_FALSE(r.judged);
  EXPECT_FALSE(r.inside);
}

TEST(GeoFenceOrigin, OneByteHashesAreNotJudged) {
  ListFixture f(baseReps());
  Result r = judge(f, "77", 1);
  EXPECT_FALSE(r.judged);
  EXPECT_FALSE(r.inside);
}

TEST(GeoFenceOrigin, NoListOrNoRadiusIsNotJudged) {
  LocationList empty;
  Path p = path("775864d4f1e4", 2);
  Circle c{AMS_LAT, AMS_LON, 25};
  EXPECT_FALSE(classify(p.bytes.data(), 2, p.count, empty, c).judged);
  ListFixture f(baseReps());
  Circle off{AMS_LAT, AMS_LON, 0};
  EXPECT_FALSE(classify(p.bytes.data(), 2, p.count, f.list, off).judged);
}

// --- RemoteTerm's TestClassifyPathOrigin -------------------------------------

TEST(GeoFenceOrigin, OnlyFirstThreePlacedHopsVote) {
  ListFixture f({{"aa0000", GRONINGEN[0], GRONINGEN[1]},
                 {"bb0000", DIEMEN[0], DIEMEN[1]},
                 {"cc0000", DIEMEN[0], DIEMEN[1]},
                 {"dd0000", GRONINGEN[0], GRONINGEN[1]},
                 {"ee0000", GRONINGEN[0], GRONINGEN[1]}});
  Result r = judge(f, "aa00bb00cc00dd00ee00", 2);
  EXPECT_TRUE(r.inside);
  EXPECT_EQ(r.votes, 3);
  EXPECT_EQ(r.inside_votes, 2);
  EXPECT_EQ(r.vote_hop[2], 2);
}

// --- RemoteTerm's TestThreeByteFirstHop (radius 15 km) -----------------------

std::vector<Rep> threeByteReps() {
  return {
      {"9a318d", 52.3838, 4.8291},  // NL-AMS-SLOTERMEER
      {"989aec", 52.2152, 5.1435},  // NL-HVS-PI6HVS
      {"333643", 52.3760, 5.2190},  // Almere Centrum
      {"bd252c", 52.4635, 5.7093},  // NL-BID-SGS
  };
}

TEST(GeoFenceOrigin, AmsterdamHop1JumpingToHighSiteIsDropped) {
  // Spam of 30 Nov: Slotermeer, then Hilversum and Almere (both outside 15 km).
  ListFixture f(threeByteReps());
  Result r = judge(f, "9a318d989aec333643bd252c", 3, 15);
  EXPECT_TRUE(r.inside);
  EXPECT_TRUE(r.decided_by_hop1);
  EXPECT_EQ(r.votes, 1);
}

TEST(GeoFenceOrigin, OutsideThreeByteHop1ThroughAmsterdamIsKept) {
  ListFixture f(threeByteReps());
  Result r = judge(f, "3336439a318d9a318d", 3, 15);
  EXPECT_TRUE(r.judged);
  EXPECT_FALSE(r.inside);
  EXPECT_TRUE(r.decided_by_hop1);
}

TEST(GeoFenceOrigin, TwoByteHop1StillNeedsMajority) {
  ListFixture f(threeByteReps());
  Result r = judge(f, "9a31989a3336", 2, 15);
  EXPECT_FALSE(r.inside);
  EXPECT_FALSE(r.decided_by_hop1);
  EXPECT_EQ(r.votes, 3);
}

TEST(GeoFenceOrigin, ThreeByteHop1WithTwoMatchesGoesToTheVote) {
  std::vector<Rep> reps = threeByteReps();
  reps.push_back({"9a318d", GRONINGEN[0], GRONINGEN[1]});  // same 3-byte prefix
  ListFixture f(reps);
  Result r = judge(f, "9a318d989aec333643", 3, 15);
  EXPECT_FALSE(r.decided_by_hop1);
}

// --- RemoteTerm's TestRepeatedHashes (radius 15 km) ---------------------------

std::vector<Rep> repeatedReps() {
  return {
      {"b133d1", 51.8970, 4.6833},  // GM Solar Repeater
      {"238fd2", 52.4004, 4.8400},  // NL-AMS-Gyroscoopweg
      {"a303d3", 52.3701, 4.9247},  // NL-AMS-FSM-01
      {"8888d4", 52.3367, 4.8737},  // Ams Zuidas
      {"8888d5", 51.4221, 5.4763},  // NL-EHV-RP-Tube
      {"989ad6", 52.2152, 5.1435},  // NL-HVS-PI6HVS
      {"3336d7", 52.3760, 5.2190},  // Almere Centrum
  };
}

TEST(GeoFenceOrigin, SpamRouteOf30NovIsDropped) {
  // B133 -> Gyroscoopweg -> B133 -> FSM-01 -> 8888 -> ... -> Hilversum -> Almere
  ListFixture f(repeatedReps());
  Result r = judge(f, "b133238fb133a3038888989a3336", 2, 15);
  EXPECT_TRUE(r.inside);
}

TEST(GeoFenceOrigin, RepeatedThreeByteHop1DoesNotDecideAlone) {
  ListFixture f({{"aabbcc", 53.2, 6.5}, {"ddeeff", 52.36, 4.9}});
  Result r = judge(f, "aabbccddeeffaabbcc", 3, 15);
  EXPECT_TRUE(r.inside);
  EXPECT_FALSE(r.decided_by_hop1);
  ASSERT_EQ(r.votes, 1);
  EXPECT_EQ(r.vote_hop[0], 1);
}

TEST(GeoFenceOrigin, AmsterdamPingPongRouteOf3DecIsDropped) {
  // 66C2 -> A303 -> 8888 -> A303 -> 8888 -> Almere -> Infinity
  std::vector<Rep> reps = repeatedReps();
  reps.push_back({"66c2d8", 52.4170, 4.8260});  // NL-AMS Westhaven
  reps.push_back({"66c2d9", 53.4, 7.0});        // Room PT
  reps.push_back({"1d31da", 52.5, 5.47});       // Infinity-LOIC
  ListFixture f(reps);
  Result r = judge(f, "66c2a3038888a303888833361d31", 2, 15);
  EXPECT_TRUE(r.inside);
}

TEST(GeoFenceOrigin, RepeatedHashVotesOnceAndOnlyInside) {
  ListFixture f({{"a30300", 52.37, 4.92}, {"a30311", 51.4, 5.5}, {"333600", 52.376, 5.219}});
  Result r = judge(f, "a3033336a303", 2, 15);
  ASSERT_EQ(r.votes, 2);
  EXPECT_EQ(r.vote_hop[0], 0);
  EXPECT_TRUE(r.vote_inside[0]);
  EXPECT_EQ(r.vote_hop[1], 1);
  EXPECT_FALSE(r.vote_inside[1]);
  EXPECT_FALSE(r.inside);  // tie
}

// --- limits --------------------------------------------------------------------

TEST(GeoFenceOrigin, HopWithTooManyCandidatesDoesNotVote) {
  std::vector<Rep> reps;
  for (int i = 0; i < MAX_CANDIDATES + 1; i++) {
    char p[7];
    snprintf(p, sizeof(p), "4242%02x", i);
    reps.push_back({p, DIEMEN[0], DIEMEN[1]});
  }
  ListFixture f(reps);
  EXPECT_FALSE(judge(f, "4242", 2).judged);
}

TEST(GeoFenceOrigin, LongestPathIsHandled) {
  ListFixture f(baseReps());
  std::string hex;
  for (int i = 0; i < 32; i++) hex += "c25f";
  Path p = path(hex, 2);
  Circle c{AMS_LAT, AMS_LON, 25};
  Result r = classify(p.bytes.data(), 2, p.count, f.list, c);
  // one hash repeated 32 times, outside the circle: never votes
  EXPECT_FALSE(r.judged);
}

// --- routes heading straight out of the circle -------------------------------
//
// RemoteTerm's TestHeadingOutOfCircle (tests/test_geofence_filter.py): the 22
// Dec 2026 spam route, 15 km around Amsterdam. Two unknown first hops shift the
// three voting hops to where the packet has already left the small circle; the
// distances (2.9 -> 21.7 -> 63.9 km) show it heading out, so it is dropped.

namespace {

const double RIJNBUURT[2] = {52.346, 4.894};   // NL-AMS Rijnbuurt, 2.9 km
const double BELGIUM[2] = {50.80, 5.47};       // 's Herenelderen
const double ALMERE[2] = {52.376, 5.219};      // Almere Centrum, 21.7 km
const double LOIC[2] = {52.52, 5.80};          // Infinity-LOIC-RPT, 63.9 km
const double PE1HTB[2] = {52.62, 6.12};        // PE1HTB-RAK, 87.7 km

std::vector<Rep> headingOutReps() {
  return {
      {"f0cb11", RIJNBUURT[0], RIJNBUURT[1]},
      {"f0cb99", BELGIUM[0], BELGIUM[1]},
      {"333601", ALMERE[0], ALMERE[1]},
      {"1d3101", LOIC[0], LOIC[1]},
      {"5a5a01", PE1HTB[0], PE1HTB[1]},
      {"a00001", AMS_LAT, AMS_LON},
      {"bbbb01", ALMERE[0], ALMERE[1]},   // two candidates, both outside
      {"bbbb02", LOIC[0], LOIC[1]},
  };
}

Result judge15(const ListFixture& f, const std::string& hex, uint8_t hash_size = 2) {
  return judge(f, hex, hash_size, 15);
}

}  // namespace

TEST(GeoFenceHeadingOut, SpamRouteOf22DecIsDropped) {
  ListFixture f(headingOutReps());
  // 4747 and F4CD unknown, F0CB resolved to Rijnbuurt by Almere, then LOIC, PE1HTB
  Result r = judge15(f, "4747f4cdf0cb33361d315a5a");
  EXPECT_EQ(r.votes, 3);
  EXPECT_EQ(r.inside_votes, 1);
  EXPECT_TRUE(r.vote_inside[0]);
  EXPECT_TRUE(r.heading_out);
  EXPECT_TRUE(r.inside);
}

TEST(GeoFenceHeadingOut, PassingThroughFromOutsideIsKept) {
  ListFixture f(headingOutReps());
  Result r = judge15(f, "3336a0001d31");  // Almere, Amsterdam, LOIC
  EXPECT_EQ(r.votes, 3);
  EXPECT_FALSE(r.heading_out);
  EXPECT_FALSE(r.inside);
}

TEST(GeoFenceHeadingOut, NotSteadilyOutwardIsKept) {
  ListFixture f(headingOutReps());
  Result r = judge15(f, "a0001d313336");  // Amsterdam 0, LOIC ~64, Almere ~22 km
  EXPECT_EQ(r.votes, 3);
  EXPECT_FALSE(r.heading_out);
  EXPECT_FALSE(r.inside);
}

TEST(GeoFenceHeadingOut, HopWithoutASingleLocationKeepsTheVote) {
  ListFixture f(headingOutReps());
  // Amsterdam, then BBBB (Almere or LOIC: outside either way, but no distance), PE1HTB
  Result r = judge15(f, "a000bbbb5a5a");
  EXPECT_EQ(r.votes, 3);
  EXPECT_FALSE(r.vote_inside[1]);
  EXPECT_FALSE(r.heading_out);
  EXPECT_FALSE(r.inside);
}

TEST(GeoFenceHeadingOut, FewerThanThreeVotesIsATieAndKept) {
  ListFixture f(headingOutReps());
  Result r = judge15(f, "a0003336");  // Amsterdam, Almere: 1-1
  EXPECT_EQ(r.votes, 2);
  EXPECT_FALSE(r.heading_out);
  EXPECT_FALSE(r.inside);
}

TEST(GeoFenceHeadingOut, ThreeByteHop1StillDecidesAlone) {
  ListFixture f(headingOutReps());
  Result r = judge15(f, "3336011d31015a5a01", 3);  // unique Almere decides: kept
  EXPECT_TRUE(r.decided_by_hop1);
  EXPECT_FALSE(r.heading_out);
  EXPECT_FALSE(r.inside);
  r = judge15(f, "a000013336011d3101", 3);  // unique Amsterdam decides: dropped
  EXPECT_TRUE(r.decided_by_hop1);
  EXPECT_FALSE(r.heading_out);
  EXPECT_TRUE(r.inside);
}

TEST(GeoFenceHeadingOut, NeverWithThePrefixList) {
  // The prefix list has no coordinates, so it can't see direction.
  GeoFencePrefix::List l;
  bool added;
  GeoFencePrefix::Entry e;
  ASSERT_TRUE(GeoFencePrefix::parseEntry("F0CB11:2", &e));
  l.add(e, &added);
  ASSERT_TRUE(GeoFencePrefix::parseEntry("A00001", &e));
  l.add(e, &added);
  Path p = path("4747f4cdf0cb33361d315a5a", 2);
  Result r = classifyWith(p.bytes.data(), p.hash_size, p.count, GeoFencePrefix::Lookup(l));
  EXPECT_FALSE(r.heading_out);
  p = path("a00033361d31", 2);  // inside, outside, outside
  r = classifyWith(p.bytes.data(), p.hash_size, p.count, GeoFencePrefix::Lookup(l));
  EXPECT_EQ(r.votes, 3);
  EXPECT_FALSE(r.heading_out);
  EXPECT_FALSE(r.inside);
}

// Made-up hops in front (spam of 29 Dec 2026): 3 to 5 repeaters from one area
// elsewhere, then the real path from 8BF0 or C337 in Amsterdam. Routes and
// locations from that evening.

namespace {

std::vector<Rep> jumpReps() {
  return {
      {"8bf052", 52.36133, 4.85198},  {"c33711", 52.34840, 4.81731},  // where it really enters
      {"5dda01", 52.36, 4.93},        {"cce501", 52.37, 4.91},
      {"333601", 52.376, 5.219},      {"1d3101", 52.52, 5.80},
      {"9a7101", 53.20, 5.80},        {"2be401", 53.16, 5.76},        {"75af01", 53.14, 5.70},   // ~105 km
      {"c9ea01", 52.56, 4.67},        {"28cf01", 52.53, 4.70},        {"913301", 52.565, 4.99},  // ~20 km
      {"aaaa01", 52.36, 4.92},        {"aaaa02", 53.15, 5.75},        // same 2 bytes here and there
      {"100001", 52.10, 5.10},        {"200001", 52.22, 5.00},        // Utrecht, on the way in
      {"cb9401", 53.10, 6.10},
  };
}

Result judgeJump(const ListFixture& f, const std::string& hex, double jump_km, uint8_t hash_size = 2) {
  Path p = path(hex, hash_size);
  return classify(p.bytes.data(), p.hash_size, p.count, f.list, Circle{AMS_LAT, AMS_LON, 15}, jump_km);
}

}  // namespace

TEST(GeoFenceJump, MadeUpHopsFarAwayAreSkipped) {
  ListFixture f(jumpReps());
  for (const char* route : {"9a712be475af8bf05dda33361d31", "9a712be475afc3375dda33361d31"}) {
    Result r = judgeJump(f, route, 25);
    EXPECT_TRUE(r.inside) << route;
    EXPECT_TRUE(r.jump) << route;
    EXPECT_FALSE(r.heading_out);
    EXPECT_EQ(r.vote_hop[0], 3) << route;  // counted from the start of the path
  }
}

TEST(GeoFenceJump, OffKeepsThemAsBefore) {
  ListFixture f(jumpReps());
  Result r = judgeJump(f, "9a712be475af8bf05dda33361d31", 0);
  EXPECT_FALSE(r.inside);
  EXPECT_FALSE(r.jump);
}

TEST(GeoFenceJump, ALaterLongLinkDoesNotHideIt) {
  ListFixture f(jumpReps());
  // LOIC to CB94 is ~70 km too; only judging behind the last jump would miss it
  Result r = judgeJump(f, "9a712be475af8bf05dda33361d31cb94", 25);
  EXPECT_TRUE(r.jump);
}

TEST(GeoFenceJump, AJumpThatEndsOutsideIsKept) {
  ListFixture f(jumpReps());
  Result r = judgeJump(f, "100020001d31cb94", 25);
  EXPECT_FALSE(r.inside);
  EXPECT_FALSE(r.jump);
}

TEST(GeoFenceJump, NormalRouteIntoTheCircleIsKept) {
  ListFixture f(jumpReps());
  // 1000 to 2000 to CCE5: ~15 and ~18 km
  EXPECT_FALSE(judgeJump(f, "10002000cce55dda", 25).inside);
}

TEST(GeoFenceJump, NeedsTwoHopsBeforeIt) {
  ListFixture f(jumpReps());
  EXPECT_FALSE(judgeJump(f, "9a711d3133368bf0", 100).inside);
  EXPECT_FALSE(judgeJump(f, "9a718bf033361d31", 25).jump);  // hop 1 alone may be wrong on the map
}

TEST(GeoFenceJump, SharedHashCountsAsTheNearestOne) {
  ListFixture f(jumpReps());
  // AAAA is either near 75AF or in Amsterdam: no step here is impossible for sure
  EXPECT_FALSE(judgeJump(f, "9a7175afaaaa8bf05dda", 25).jump);
}

TEST(GeoFenceJump, UnknownHopsStretchTheDistance) {
  ListFixture f(jumpReps());
  EXPECT_TRUE(judgeJump(f, "9a7175afdead8bf05dda", 25).jump);    // ~105 km over 2 steps
  EXPECT_FALSE(judgeJump(f, "9a7175afdead8bf05dda", 60).jump);   // up to 120 km is allowed
  EXPECT_TRUE(judgeJump(f, "9a7175af8bf05dda", 60).jump);
}

TEST(GeoFenceJump, AlreadyInsideIsNotAJump) {
  ListFixture f(jumpReps());
  Result r = judgeJump(f, "8bf05ddacce53336", 25);
  EXPECT_TRUE(r.inside);
  EXPECT_FALSE(r.jump);
}

TEST(GeoFenceJump, ThreeByteHashes) {
  ListFixture f(jumpReps());
  // a unique 3-byte hop 1 far away would decide alone: keep
  EXPECT_FALSE(judgeJump(f, "9a71012be40175af018bf0525dda01", 0, 3).inside);
  EXPECT_TRUE(judgeJump(f, "9a71012be40175af018bf0525dda01", 25, 3).jump);
}

TEST(GeoFenceJump, OddPathsAreSafe) {
  ListFixture f(jumpReps());
  EXPECT_FALSE(judgeJump(f, "", 25).inside);
  EXPECT_FALSE(judgeJump(f, "8bf0", 25, 1).inside);
  EXPECT_FALSE(judgeJump(f, "deadbeefdead", 25).inside);
  Path p = path("9a71", 2);
  EXPECT_FALSE(classify(nullptr, 2, 5, f.list, Circle{AMS_LAT, AMS_LON, 15}, 25).inside);
  EXPECT_FALSE(classify(p.bytes.data(), 2, 0, f.list, Circle{AMS_LAT, AMS_LON, 15}, 25).inside);
}

TEST(GeoFenceJump, DoesNothingWithThePrefixList) {
  GeoFencePrefix::List prefixes;
  bool added = false;
  prefixes.add({{0x8b, 0xf0, 0x52}, 0}, &added);
  prefixes.add({{0x5d, 0xda, 0x01}, 0}, &added);
  Path p = path("9a712be475af8bf05dda", 2);
  Result r = classifyWithJump(p.bytes.data(), 2, p.count, GeoFencePrefix::Lookup(prefixes), 25);
  EXPECT_FALSE(r.inside);
  EXPECT_FALSE(r.jump);
}

// --- passesInside: did the packet come through the circle at all? -------------------

TEST(GeoFencePasses, AnyHopCertainlyInside) {
  LocationList list;
  std::vector<uint8_t> data = encodeList({{"aa0100", DIEMEN[0], DIEMEN[1]},
                                          {"bb0100", GRONINGEN[0], GRONINGEN[1]},
                                          {"cc0100", DIEMEN[0], DIEMEN[1]},
                                          {"cc0200", GRONINGEN[0], GRONINGEN[1]},
                                          {"cc0201", DIEMEN[0], DIEMEN[1]}});
  ASSERT_EQ(list.attach(data.data(), data.size()), LIST_OK);
  FullListLookup lk(list, Circle{AMS_LAT, AMS_LON, 15});
  auto passes = [&](const char* hex, uint8_t size) {
    std::vector<uint8_t> p = hexBytes(hex);
    return passesInside(p.data(), size, (uint8_t)(p.size() / size), lk);
  };
  EXPECT_TRUE(passes("aa01", 2));
  std::string longest = "bb01";  // 32 hops, the last one inside
  for (int i = 0; i < 30; i++) longest += "dddd";
  EXPECT_TRUE(passes((longest + "aa01").c_str(), 2));
  EXPECT_FALSE(passes((longest + "bb01").c_str(), 2));
  EXPECT_FALSE(passes("bb01bb01", 2));
  EXPECT_FALSE(passes("dddd", 2));       // unknown
  EXPECT_FALSE(passes("cc02", 2));       // a repeater on both sides
  EXPECT_TRUE(passes("cc0201", 3));      // with 3 bytes it is certain
  EXPECT_FALSE(passes("aa", 1));         // 1-byte hashes say too little
  EXPECT_FALSE(passesInside(nullptr, 2, 3, lk));
  EXPECT_FALSE(passes("", 2));
}

TEST(GeoFencePasses, WithThePrefixList) {
  GeoFencePrefix::List l;
  bool added;
  GeoFencePrefix::Entry e;
  ASSERT_TRUE(GeoFencePrefix::parseEntry("AA0100", &e)); l.add(e, &added);
  ASSERT_TRUE(GeoFencePrefix::parseEntry("CC0100:2", &e)); l.add(e, &added);
  GeoFencePrefix::Lookup lk(l);
  const uint8_t in[] = {0xbb, 0x01, 0xaa, 0x01}, mixed[] = {0xbb, 0x01, 0xcc, 0x01}, mixed3[] = {0xcc, 0x01, 0x00};
  EXPECT_TRUE(passesInside(in, 2, 2, lk));
  EXPECT_FALSE(passesInside(mixed, 2, 2, lk));
  EXPECT_TRUE(passesInside(mixed3, 3, 1, lk));  // flagged for 2-byte paths only
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
