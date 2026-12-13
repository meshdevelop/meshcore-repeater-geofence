// The geofence prefix list (meshdevelop fork): for boards without the full
// location list (nRF52 such as the SenseCAP Solar, ESP32 builds without Wi-Fi).
// The repeater only holds the 3-byte prefixes of the repeaters inside the circle,
// with flags for prefixes that a repeater outside shares, and judges paths with
// the same algorithm as the full list. Covers the list and its file, the lookup,
// the `filter geo prefix` commands, the refusals on builds without the full list,
// and how often the two lookups disagree on a synthetic mesh.
#include <gtest/gtest.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "../../examples/simple_repeater/Filter.h"

// src/Identity.cpp needs the ed25519 library, which the native env does not
// build. ClientACL only needs the default constructor.
mesh::Identity::Identity() { memset(pub_key, 0, sizeof(pub_key)); }

using GeoFencePrefix::Entry;
using GeoFencePrefix::List;

namespace {

class FixedClock : public mesh::RTCClock {
  uint32_t _now = 1796169600;
public:
  uint32_t getCurrentTime() override { return _now; }
  void setCurrentTime(uint32_t time) override { _now = time; }
};

Entry entry(const char* text) {
  Entry e;
  EXPECT_TRUE(GeoFencePrefix::parseEntry(text, &e)) << text;
  return e;
}

std::string fmt(const Entry& e) {
  char buf[GeoFencePrefix::ENTRY_TEXT_SIZE];
  GeoFencePrefix::formatEntry(e, buf);
  return buf;
}

// aa0101 inside; aa0202 inside, an outside repeater shares aa02; bb0303 inside,
// an outside repeater shares all of bb0303.
List testPrefixes() {
  List l;
  bool added = false;
  l.add(entry("AA0101"), &added);
  l.add(entry("AA0202:2"), &added);
  l.add(entry("BB0303:3"), &added);
  return l;
}

GeoFence::Result judge(const List& l, std::vector<uint8_t> path, uint8_t hash_size) {
  GeoFencePrefix::Lookup lookup(l);
  return GeoFence::classifyWith(path.data(), hash_size, (uint8_t)(path.size() / hash_size), lookup);
}

// --- a full location list in the repeaters.bin format, for the comparison ----

struct Rep {
  uint8_t prefix[3];
  double lat, lon;
};

void put32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; i++) b.push_back((v >> (8 * i)) & 0xff);
}

std::vector<uint8_t> encodeList(std::vector<Rep> reps) {
  std::sort(reps.begin(), reps.end(), [](const Rep& a, const Rep& b) { return memcmp(a.prefix, b.prefix, 3) < 0; });
  std::vector<uint8_t> b = {'M', 'C', 'R', 'L', 1, 3, 0, 0};
  put32(b, 1796000000);
  put32(b, (uint32_t)reps.size());
  put32(b, 49500000);
  put32(b, 55000000);
  put32(b, 1500000);
  put32(b, 9500000);
  for (auto& r : reps) {
    uint16_t la = (uint16_t)lround((r.lat - 49.5) / 5.5 * 65535);
    uint16_t lo = (uint16_t)lround((r.lon - 1.5) / 8.0 * 65535);
    b.insert(b.end(), r.prefix, r.prefix + 3);
    b.push_back(la & 0xff); b.push_back(la >> 8);
    b.push_back(lo & 0xff); b.push_back(lo >> 8);
  }
  put32(b, GeoFence::crc32(b.data(), b.size()));
  return b;
}

// What scripts/geo_prefix_cmds.py does: the inside repeaters, flagged where an
// outside repeater shares 2 or 3 bytes.
List prefixesFor(const GeoFence::LocationList& list, const GeoFence::Circle& c) {
  std::set<std::string> inside, outside;
  for (uint32_t i = 0; i < list.count(); i++) {
    std::string p((const char*)list.prefix(i), 3);
    bool in = GeoFence::distanceKm(c.lat, c.lon, list.lat(i), list.lon(i)) <= c.radius_km;
    (in ? inside : outside).insert(p);
  }
  std::set<std::string> out2;
  for (auto& p : outside) out2.insert(p.substr(0, 2));
  List l;
  for (auto& p : inside) {
    Entry e;
    memcpy(e.prefix, p.data(), 3);
    e.flags = outside.count(p) ? GeoFencePrefix::MIXED3 : (out2.count(p.substr(0, 2)) ? GeoFencePrefix::MIXED2 : 0);
    bool added;
    EXPECT_TRUE(l.add(e, &added));
  }
  return l;
}

class PrefixFilterTest : public ::testing::Test {
 protected:
  ClientACL acl;
  FixedClock clock;
  FsMock fs{true};
  Filter filter{acl, clock};

  void SetUp() override {
    filter.geo().setFullListSupported(false);  // as on nRF52
    ASSERT_TRUE(filter.load(&fs));
  }

  std::string run(Filter& f, FsMock& on, const char* cmd) {
    char buf[200];
    char reply[FILTER_REPLY_SIZE] = "";
    strncpy(buf, cmd, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    f.handleCommand(&on, buf, reply);
    EXPECT_LT(strlen(reply), (size_t)FILTER_REPLY_SIZE) << cmd;
    return reply;
  }
  std::string run(const char* cmd) { return run(filter, fs, cmd); }

  bool forwards(const mesh::Packet& p) { return filter.allowPacketForward(&p); }
};

// A flood group text on `channel`, MACed under its key, with this path.
mesh::Packet groupText(const char* channel, std::vector<uint8_t> path, uint8_t hash_size) {
  GeoFenceFilter::Key key;
  GeoFenceFilter::deriveKey(channel, &key);
  mesh::Packet p;
  p.header = ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_GRP_TXT << PH_TYPE_SHIFT);
  p.setPathHashSizeAndCount(hash_size, (uint8_t)(path.size() / hash_size));
  memset(p.path, 0, sizeof(p.path));
  memcpy(p.path, path.data(), path.size());
  memset(p.payload, 0, sizeof(p.payload));
  uint8_t plain[16] = {0x00, 0xF1, 0x53, 0x65, 0x00, 'a', ':', ' ', 'h', 'i'};
  p.payload[0] = key.hash;
  int len = mesh::Utils::encryptThenMAC(key.secret, &p.payload[PATH_HASH_SIZE], plain, sizeof(plain));
  p.payload_len = PATH_HASH_SIZE + len;
  return p;
}

}  // namespace

// --- entries --------------------------------------------------------------------

TEST(GeoPrefixEntry, Parses) {
  Entry e = entry("aa0b1C");
  EXPECT_EQ(e.prefix[0], 0xaa);
  EXPECT_EQ(e.prefix[1], 0x0b);
  EXPECT_EQ(e.prefix[2], 0x1c);
  EXPECT_EQ(e.flags, 0);
  EXPECT_EQ(entry("AA0B1C:2").flags, GeoFencePrefix::MIXED2);
  EXPECT_EQ(entry("AA0B1C:3").flags, GeoFencePrefix::MIXED3);
  EXPECT_EQ(fmt(entry("aa0b1c")), "AA0B1C");
  EXPECT_EQ(fmt(entry("aa0b1c:2")), "AA0B1C:2");
  EXPECT_EQ(fmt(entry("aa0b1c:3")), "AA0B1C:3");
}

TEST(GeoPrefixEntry, RejectsBadText) {
  const char* bad[] = {"", "AA0B", "AA0B1", "AA0B1C2", "AA0B1CDD", "GG0B1C", "AA0B1C:", "AA0B1C:1",
                       "AA0B1C:4", "AA0B1C:22", "AA0B1C 2", ":2"};
  Entry e;
  for (const char* s : bad) EXPECT_FALSE(GeoFencePrefix::parseEntry(s, &e)) << s;
  EXPECT_FALSE(GeoFencePrefix::parseEntry(nullptr, &e));
}

// --- the list -------------------------------------------------------------------

TEST(GeoPrefixList, KeepsSortedAndUnique) {
  List l;
  bool added = false;
  EXPECT_TRUE(l.add(entry("CC0000"), &added));
  EXPECT_TRUE(added);
  EXPECT_TRUE(l.add(entry("AA0000"), &added));
  EXPECT_TRUE(l.add(entry("BB0000:2"), &added));
  EXPECT_TRUE(l.add(entry("BB0000:3"), &added));  // same prefix: flags updated
  EXPECT_FALSE(added);
  ASSERT_EQ(l.count(), 3);
  EXPECT_EQ(fmt(l.at(0)), "AA0000");
  EXPECT_EQ(fmt(l.at(1)), "BB0000:3");
  EXPECT_EQ(fmt(l.at(2)), "CC0000");
  EXPECT_TRUE(l.remove(entry("BB0000").prefix));
  EXPECT_FALSE(l.remove(entry("BB0000").prefix));
  EXPECT_EQ(l.count(), 2);
  l.clear();
  EXPECT_EQ(l.count(), 0);
}

TEST(GeoPrefixList, Cap) {
  List l;
  bool added;
  for (int i = 0; i < GeoFencePrefix::MAX_ENTRIES; i++) {
    Entry e{{(uint8_t)(i >> 8), (uint8_t)i, 0x55}, 0};
    ASSERT_TRUE(l.add(e, &added));
  }
  EXPECT_EQ(l.count(), GeoFencePrefix::MAX_ENTRIES);
  Entry more{{0xff, 0xff, 0xff}, 0};
  EXPECT_FALSE(l.add(more, &added));
  Entry again{{0x00, 0x00, 0x55}, GeoFencePrefix::MIXED2};
  EXPECT_TRUE(l.add(again, &added));  // updating an existing entry is fine when full
  EXPECT_EQ(l.count(), GeoFencePrefix::MAX_ENTRIES);
}

TEST(GeoPrefixList, CrcDependsOnContentNotOrderOfAdding) {
  List a, b;
  bool added;
  a.add(entry("AA0101"), &added);
  a.add(entry("BB0202:2"), &added);
  b.add(entry("BB0202:2"), &added);
  b.add(entry("AA0101"), &added);
  EXPECT_EQ(a.crc(), b.crc());
  b.add(entry("BB0202"), &added);  // flags changed
  EXPECT_NE(a.crc(), b.crc());
  List empty;
  EXPECT_EQ(empty.crc(), 0u);
}

TEST(GeoPrefixList, Range) {
  List l = testPrefixes();
  uint16_t first, end;
  uint8_t aa[3] = {0xaa, 0x02, 0x02};
  l.range(aa, 2, &first, &end);
  EXPECT_EQ(end - first, 1);
  EXPECT_EQ(fmt(l.at(first)), "AA0202:2");
  l.range(aa, 1, &first, &end);
  EXPECT_EQ(end - first, 2);
  uint8_t none[3] = {0xcc, 0x01, 0x00};
  l.range(none, 2, &first, &end);
  EXPECT_EQ(end - first, 0);
}

// --- the file -------------------------------------------------------------------

TEST(GeoPrefixCodec, RoundTrip) {
  List l = testPrefixes();
  uint8_t buf[GeoFencePrefix::Codec::MAX_SIZE];
  size_t len = GeoFencePrefix::Codec::encode(l, buf);
  EXPECT_EQ(len, GeoFencePrefix::Codec::HEADER_SIZE + 3 * 4 + 4);
  List m;
  ASSERT_TRUE(GeoFencePrefix::Codec::decode(buf, len, &m));
  ASSERT_EQ(m.count(), 3);
  EXPECT_EQ(m.crc(), l.crc());
  EXPECT_EQ(fmt(m.at(2)), "BB0303:3");
}

TEST(GeoPrefixCodec, RejectsBadFiles) {
  List l = testPrefixes();
  uint8_t buf[GeoFencePrefix::Codec::MAX_SIZE];
  size_t len = GeoFencePrefix::Codec::encode(l, buf);
  List m;
  EXPECT_FALSE(GeoFencePrefix::Codec::decode(buf, len - 1, &m));  // short
  std::vector<uint8_t> bad(buf, buf + len);
  bad[0] = 'X';
  EXPECT_FALSE(GeoFencePrefix::Codec::decode(bad.data(), len, &m));  // magic
  bad.assign(buf, buf + len);
  bad[4] = 0;
  EXPECT_FALSE(GeoFencePrefix::Codec::decode(bad.data(), len, &m));  // version
  bad.assign(buf, buf + len);
  bad[GeoFencePrefix::Codec::HEADER_SIZE + 1] ^= 0xff;  // a prefix byte: checksum fails
  EXPECT_FALSE(GeoFencePrefix::Codec::decode(bad.data(), len, &m));
  EXPECT_EQ(m.count(), 0);  // untouched
}

// --- judging with the prefix list -------------------------------------------------

TEST(GeoPrefixJudge, InsideAndOutside) {
  List l = testPrefixes();
  EXPECT_TRUE(judge(l, {0xaa, 0x01}, 2).inside);                         // on the list
  EXPECT_FALSE(judge(l, {0xcc, 0x01}, 2).inside);                        // not on it: outside
  EXPECT_TRUE(judge(l, {0xcc, 0x01}, 2).judged);
  EXPECT_FALSE(judge(l, {0xaa, 0x01, 0xcc, 0x01, 0xdd, 0x01}, 2).inside);  // 1 in, 2 out
  GeoFence::Result r = judge(l, {0xaa, 0x01, 0xaa, 0x02, 0xcc, 0x01}, 2);  // in, mixed (no vote), out
  EXPECT_EQ(r.votes, 2);
  EXPECT_FALSE(r.inside);  // a tie keeps the packet
}

TEST(GeoPrefixJudge, MixedHopFallsBack) {
  List l = testPrefixes();
  EXPECT_TRUE(judge(l, {0xaa, 0x02}, 2).inside);              // mixed hop 1: votes inside
  EXPECT_FALSE(judge(l, {0xaa, 0x02, 0xcc, 0x01}, 2).inside);  // in, out: tie keeps
  GeoFence::Result r = judge(l, {0xcc, 0x01, 0xaa, 0x02, 0xaa, 0x01}, 2);
  EXPECT_EQ(r.votes, 2);  // the mixed later hop doesn't vote
  EXPECT_FALSE(r.inside);
  EXPECT_TRUE(judge(l, {0xbb, 0x03}, 2).inside);  // :3 is mixed on 2-byte paths too
}

TEST(GeoPrefixJudge, ThreeByteHop1) {
  List l = testPrefixes();
  GeoFence::Result r = judge(l, {0xaa, 0x01, 0x01, 0xcc, 0x01, 0x00, 0xdd, 0x01, 0x00}, 3);
  EXPECT_TRUE(r.decided_by_hop1);  // on the list, not mixed: decides alone
  EXPECT_TRUE(r.inside);
  // not on the list: decides alone too, and keeps, even when the path then runs
  // through the circle (correction 1)
  r = judge(l, {0xcc, 0x01, 0x01, 0xaa, 0x01, 0x01, 0xaa, 0x02, 0x02}, 3);
  EXPECT_TRUE(r.decided_by_hop1);
  EXPECT_FALSE(r.inside);
  // aa0202 is only mixed on 2 bytes: on a 3-byte path it decides alone
  EXPECT_TRUE(judge(l, {0xaa, 0x02, 0x02, 0xcc, 0x01, 0x00}, 3).decided_by_hop1);
  // bb0303:3 is mixed on 3 bytes as well: votes inside as hop 1, doesn't decide alone
  r = judge(l, {0xbb, 0x03, 0x03, 0xcc, 0x01, 0x00, 0xdd, 0x01, 0x00}, 3);
  EXPECT_FALSE(r.decided_by_hop1);
  EXPECT_FALSE(r.inside);  // in, out, out
  EXPECT_TRUE(judge(l, {0xbb, 0x03, 0x03}, 3).inside);
}

TEST(GeoPrefixJudge, RepeatedHashOnlyPointsInwards) {
  List l = testPrefixes();
  // cc01 twice: not on the list, so its only candidate is "outside", which a
  // repeated hash may not use: no vote. dd01 votes outside: keep.
  GeoFence::Result r = judge(l, {0xcc, 0x01, 0xdd, 0x01, 0xcc, 0x01}, 2);
  EXPECT_EQ(r.votes, 1);
  EXPECT_FALSE(r.inside);
  // aa01 twice still counts once, inside
  r = judge(l, {0xaa, 0x01, 0xaa, 0x01}, 2);
  EXPECT_EQ(r.votes, 1);
  EXPECT_TRUE(r.inside);
}

TEST(GeoPrefixJudge, NotJudged) {
  List l = testPrefixes();
  EXPECT_FALSE(judge(l, {0xaa, 0xaa}, 1).judged);  // 1-byte path
  EXPECT_FALSE(judge(l, {}, 2).judged);
  List empty;
  EXPECT_FALSE(judge(empty, {0xaa, 0x01}, 2).judged);  // no list: nothing judged
}

// --- how often the two lookups disagree --------------------------------------------

// A synthetic mesh: repeaters spread over the Netherlands with a cluster around
// Amsterdam, 2-byte prefixes drawn from a small space so that some collide (as
// with ~6,100 real repeaters in 65,536 2-byte prefixes), and paths that hop to
// a nearby repeater each time. Reports how often the prefix list keeps or drops
// where the full list does the other; the prefix list may be stricter only in
// the rare case of a mixed hop 1 (correction 2), so that share must stay small.
TEST(GeoPrefixCompare, AgainstTheFullList) {
  uint32_t seed = 12345;
  auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
  auto uni = [&](double lo, double hi) { return lo + (hi - lo) * (rnd() % 100000) / 100000.0; };
  std::vector<Rep> reps;
  std::set<std::string> used;
  while (reps.size() < 600) {
    Rep r;
    uint32_t v = rnd();
    uint16_t two = (uint16_t)(v % 5000);  // collisions on 2 bytes, as in the real list
    r.prefix[0] = (uint8_t)(two >> 8);
    r.prefix[1] = (uint8_t)two;
    r.prefix[2] = (uint8_t)(rnd() % 256);
    if (!used.insert(std::string((const char*)r.prefix, 3)).second) continue;
    if (reps.size() % 4 == 0) {  // a quarter around Amsterdam
      r.lat = uni(52.25, 52.50);
      r.lon = uni(4.70, 5.10);
    } else {
      r.lat = uni(51.3, 53.4);
      r.lon = uni(3.6, 7.1);
    }
    reps.push_back(r);
  }
  std::vector<uint8_t> bytes = encodeList(reps);
  GeoFence::LocationList full;
  ASSERT_EQ(full.attach(bytes.data(), bytes.size()), GeoFence::LIST_OK);
  GeoFence::Circle circle{52.37, 4.90, 15};
  List prefixes = prefixesFor(full, circle);
  ASSERT_GT(prefixes.count(), 0);

  int both_drop = 0, both_keep = 0, prefix_stricter = 0, prefix_lenient = 0, paths = 0;
  for (int n = 0; n < 4000; n++) {
    for (int hash_size = 2; hash_size <= 3; hash_size++) {
      int hops = 1 + (int)(rnd() % 6);
      std::vector<uint8_t> path;
      const Rep* at = &reps[rnd() % reps.size()];
      for (int h = 0; h < hops; h++) {
        path.insert(path.end(), at->prefix, at->prefix + hash_size);
        const Rep* next = at;
        for (int tries = 0; tries < 50; tries++) {  // a repeater within ~40 km
          const Rep* c = &reps[rnd() % reps.size()];
          if (c != at && GeoFence::distanceKm(at->lat, at->lon, c->lat, c->lon) < 40) { next = c; break; }
        }
        at = next;
      }
      bool f = GeoFence::classify(path.data(), (uint8_t)hash_size, (uint8_t)hops, full, circle).inside;
      bool p = judge(prefixes, path, (uint8_t)hash_size).inside;
      paths++;
      if (f && p) both_drop++;
      else if (!f && !p) both_keep++;
      else if (p) prefix_stricter++;
      else prefix_lenient++;
    }
  }
  printf("prefix list vs full list over %d paths: both drop %d, both keep %d, "
         "prefix list stricter %d, more lenient %d\n",
         paths, both_drop, both_keep, prefix_stricter, prefix_lenient);
  EXPECT_GT(both_drop, 0);
  EXPECT_LT(prefix_stricter * 100, paths);  // under 1% of all paths
}

// --- the commands, as on a build without the full list ------------------------------

TEST_F(PrefixFilterTest, RefusesTheCircleAndTheList) {
  EXPECT_EQ(run("filter geo 52.37 4.9 15"), "> Geo: circle not supported on this build, use 'filter geo prefix add'");
  EXPECT_EQ(run("filter geo list"), "> Geo: list not supported on this build");
  EXPECT_EQ(run("filter geo update"), "> Geo: list not supported on this build");
  EXPECT_EQ(run("filter geo url"), "> Geo: list not supported on this build");
  EXPECT_EQ(run("filter geo url default"), "> Geo: list not supported on this build");
  EXPECT_EQ(run("filter geo on"), "> Geo: error 'filter geo prefix add' first");
  EXPECT_EQ(run("filter geo"), "> Geo: off prefix list, list 0, dropped 0 of 0, ch Public");
}

TEST_F(PrefixFilterTest, PrefixCommands) {
  EXPECT_EQ(run("filter geo prefix"), "> Geo: prefix list 0 of 256, crc 00000000");
  EXPECT_EQ(run("filter geo prefix add aa0101 AA0202:2 bb0303:3"), "> Geo: prefix list 3 of 256, added 3");
  EXPECT_EQ(run("filter geo prefix add AA0101 AA0202:3"), "> Geo: prefix list 3 of 256, added 0, changed 1");
  EXPECT_EQ(run("filter geo prefix list"), "> Geo: prefixes 1-3 of 3: AA0101 AA0202:3 BB0303:3");
  EXPECT_EQ(run("filter geo prefix remove BB0303 CC0000"), "> Geo: prefix list 2 of 256, removed 1, not listed 1");
  EXPECT_EQ(run("filter geo prefix list 2"), "> Geo: error page range is 1-1");
  EXPECT_EQ(run("filter geo prefix clear"), "> Geo: prefix list cleared");
  EXPECT_EQ(run("filter geo prefix list"), "> Geo: prefix list empty");
  EXPECT_EQ(run("filter geo prefix"), "> Geo: prefix list 0 of 256, crc 00000000");
}

TEST_F(PrefixFilterTest, StatusShowsTheCrc) {
  run("filter geo prefix add AA0101 AA0202:2 BB0303:3");
  char expect[64];
  snprintf(expect, sizeof(expect), "> Geo: prefix list 3 of 256, crc %08lx", (unsigned long)testPrefixes().crc());
  EXPECT_EQ(run("filter geo prefix"), expect);
}

TEST_F(PrefixFilterTest, BadLinesChangeNothing) {
  run("filter geo prefix add AA0101");
  const char* err = "> Geo: error prefix is 6 hex digits, optional :2 or :3";
  EXPECT_EQ(run("filter geo prefix add BB0202 AA01"), err);
  EXPECT_EQ(run("filter geo prefix add BB0202 ZZ0000"), err);
  EXPECT_EQ(run("filter geo prefix remove AA01"), err);
  EXPECT_EQ(filter.geo().prefixes().count(), 1);  // BB0202 not added either
  const char* help = "> filter geo prefix [add <hex>[:2|:3] ...|remove <hex> ...|clear|list [page]]";
  EXPECT_EQ(run("filter geo prefix add"), help);
  EXPECT_EQ(run("filter geo prefix remove"), help);
  EXPECT_EQ(run("filter geo prefix nonsense"), help);
  EXPECT_EQ(run("filter geo prefix list x"), "> Geo: error page range is 1-1");
}

TEST_F(PrefixFilterTest, Paging) {
  std::string line = "filter geo prefix add";
  for (int i = 0; i < 14; i++) {
    char e[8];
    snprintf(e, sizeof(e), " 0A%02X00", i);
    line += e;
  }
  EXPECT_EQ(run(line.c_str()), "> Geo: prefix list 14 of 256, added 14");
  std::string p1 = run("filter geo prefix list");
  EXPECT_EQ(p1.rfind("> Geo: prefixes 1-12 of 14: 0A0000 0A0100", 0), 0u) << p1;
  EXPECT_EQ(run("filter geo prefix list 2"), "> Geo: prefixes 13-14 of 14: 0A0C00 0A0D00");
  EXPECT_EQ(run("filter geo prefix list 3"), "> Geo: error page range is 1-2");
}

TEST_F(PrefixFilterTest, CapRefusesTheWholeLine) {
  for (int b = 0; b < 256; b += 16) {
    std::string line = "filter geo prefix add";
    for (int i = b; i < b + 16; i++) {
      char e[8];
      snprintf(e, sizeof(e), " %02X0000", i);
      line += e;
    }
    run(line.c_str());
  }
  EXPECT_EQ(filter.geo().prefixes().count(), 256);
  EXPECT_EQ(run("filter geo prefix add 000000:2 FFFF01"), "> Geo: error prefix list full (256)");
  EXPECT_EQ(fmt(filter.geo().prefixes().at(0)), "000000");  // the line changed nothing
  EXPECT_EQ(run("filter geo prefix add 000000:2"), "> Geo: prefix list 256 of 256, added 0, changed 1");
}

TEST_F(PrefixFilterTest, DropsWithThePrefixList) {
  run("filter on");
  run("filter geo prefix add AA0101 AA0202:2");
  EXPECT_EQ(run("filter geo on"), "> Geo: on");
  EXPECT_EQ(run("filter geo"), "> Geo: on prefix list, list 2, dropped 0 of 0, ch Public");
  EXPECT_FALSE(forwards(groupText("Public", {0xaa, 0x01}, 2)));
  EXPECT_TRUE(forwards(groupText("Public", {0xcc, 0x01, 0xdd, 0x01}, 2)));
  EXPECT_TRUE(forwards(groupText("#other", {0xaa, 0x01}, 2)));  // not a listed channel
  EXPECT_EQ(run("filter stats geo"), "> Geo stats: active, checked 2, judged 2, dropped 1, list 2");
  EXPECT_EQ(run("filter geo"), "> Geo: on prefix list, list 2, dropped 1 of 2, ch Public");
}

TEST_F(PrefixFilterTest, KeptInItsOwnFile) {
  run("filter geo prefix add AA0101 BB0202:3");
  run("filter geo on");
  EXPECT_TRUE(fs.exists(GEOFENCE_PREFIX_FILE));
  Filter again{acl, clock};
  again.geo().setFullListSupported(false);
  ASSERT_TRUE(again.load(&fs));
  EXPECT_EQ(again.geo().prefixes().count(), 2);
  EXPECT_EQ(again.geo().prefixes().crc(), filter.geo().prefixes().crc());
  EXPECT_TRUE(again.geo().active());
  run("filter reset");
  EXPECT_EQ(filter.geo().prefixes().count(), 2);  // filter reset leaves the geofence alone
}

TEST_F(PrefixFilterTest, ReportsSaveFailures) {
  FsMock broken;  // opens nothing: every save fails
  EXPECT_EQ(run(filter, broken, "filter geo prefix add AA0101"), "> Geo: error could not save settings");
  EXPECT_EQ(filter.geo().prefixes().count(), 1);  // still in use until a reboot
  EXPECT_EQ(run(filter, broken, "filter geo on"), "> Geo: error could not save settings");
  EXPECT_EQ(run(filter, broken, "filter geo channel add #nl"), "> Geo: error could not save settings");
  EXPECT_EQ(run(filter, broken, "filter loop on"), "> Loop: error could not save settings");
  EXPECT_EQ(run(filter, broken, "filter geo prefix clear"), "> Geo: error could not save settings");
}

// --- the prefix list as a fallback on a build with the full list --------------------

TEST_F(PrefixFilterTest, FallbackOnFullListBuilds) {
  filter.geo().setFullListSupported(true);
  EXPECT_EQ(run("filter geo on"), "> Geo: error set <lat> <lon> <km> first");
  run("filter geo prefix add AA0101");
  EXPECT_EQ(run("filter geo on"), "> Geo: on");  // no circle, no list, but prefixes
  EXPECT_EQ(run("filter geo"), "> Geo: on no circle, list none (prefix list 1), dropped 0 of 0, ch Public");
  run("filter on");
  EXPECT_FALSE(forwards(groupText("Public", {0xaa, 0x01}, 2)));
  EXPECT_EQ(run("filter geo 52.37 4.9 15"), "> Geo: on 52.37000,4.90000 15km");  // the circle is fine here
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
