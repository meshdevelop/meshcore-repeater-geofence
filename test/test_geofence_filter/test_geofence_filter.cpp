// The geofence rule inside the repeater filter (meshdevelop fork): settings file,
// `filter geo` commands, loading the location list from flash, and the drop
// decision through Filter::allowPacketForward.
#include <gtest/gtest.h>

#include <math.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "../../examples/simple_repeater/Filter.h"

// src/Identity.cpp needs the ed25519 library, which the native env does not
// build. ClientACL only needs the default constructor.
mesh::Identity::Identity() { memset(pub_key, 0, sizeof(pub_key)); }

namespace {

class FixedClock : public mesh::RTCClock {
  uint32_t _now = 1796169600;
public:
  uint32_t getCurrentTime() override { return _now; }
  void setCurrentTime(uint32_t time) override { _now = time; }
};

// --- a location list in the repeaters.bin format -----------------------------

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

// Two Amsterdam repeaters (aa01.., aa02..) and two in Groningen (cc01.., cc02..).
std::vector<uint8_t> testList() {
  return encodeList({{{0xaa, 0x01, 0x00}, 52.37, 4.92},
                     {{0xaa, 0x02, 0x00}, 52.35, 4.88},
                     {{0xcc, 0x01, 0x00}, 53.22, 6.57},
                     {{0xcc, 0x02, 0x00}, 53.20, 6.55}});
}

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

// What the run block adds to a settings file with only Public in its channel list.
const size_t RUN_BYTES = 6 + sizeof("Public");

const std::vector<uint8_t> PATH_AMS = {0xaa, 0x01, 0xaa, 0x02, 0xcc, 0x01};  // starts in Amsterdam
const std::vector<uint8_t> PATH_GRN = {0xcc, 0x01, 0xcc, 0x02, 0xaa, 0x01};  // starts in Groningen

class GeoFilterTest : public ::testing::Test {
 protected:
  ClientACL acl;
  FixedClock clock;
  FsMock fs{true};
  Filter filter{acl, clock};

  void SetUp() override { ASSERT_TRUE(filter.load(&fs)); }

  std::string run(Filter& f, const char* cmd) {
    char buf[128];
    char reply[FILTER_REPLY_SIZE] = "";
    strncpy(buf, cmd, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    f.handleCommand(&fs, buf, reply);
    EXPECT_LT(strlen(reply), (size_t)FILTER_REPLY_SIZE) << cmd;
    return reply;
  }
  std::string run(const char* cmd) { return run(filter, cmd); }

  void installList(const std::vector<uint8_t>& bytes) {
    fs.raw(GEOFENCE_LIST_FILE) = bytes;
    filter.geo().loadList(&fs);
  }

  bool forwards(const mesh::Packet& p) { return filter.allowPacketForward(&p); }
};

}  // namespace

// --- settings file ---------------------------------------------------------------

TEST(GeoFencePrefsCodec, RoundTrip) {
  GeoFencePrefs p;
  p.enabled = true;
  p.lat = 52.370001;
  p.lon = -4.9;
  p.radius_km = 15.5;
  strcpy(p.channels[1], "#test");
  uint8_t buf[GeoFencePrefsCodec::MAX_SIZE];
  size_t len = GeoFencePrefsCodec::encode(p, buf);
  GeoFencePrefs q;
  ASSERT_TRUE(GeoFencePrefsCodec::decode(buf, len, &q));
  EXPECT_TRUE(q.enabled);
  EXPECT_NEAR(q.lat, 52.370001, 1e-6);
  EXPECT_NEAR(q.lon, -4.9, 1e-6);
  EXPECT_NEAR(q.radius_km, 15.5, 1e-3);
  EXPECT_STREQ(q.channels[0], "Public");
  EXPECT_STREQ(q.channels[1], "#test");
  EXPECT_STREQ(q.channels[2], "");
}

TEST(GeoFencePrefsCodec, RejectsBadFiles) {
  GeoFencePrefs p;
  p.radius_km = 10;
  uint8_t buf[GeoFencePrefsCodec::MAX_SIZE];
  size_t len = GeoFencePrefsCodec::encode(p, buf);
  GeoFencePrefs out;
  out.radius_km = 99;

  EXPECT_FALSE(GeoFencePrefsCodec::decode(buf, 10, &out));       // short
  EXPECT_FALSE(GeoFencePrefsCodec::decode(buf, len - RUN_BYTES - 5, &out));  // url not terminated (jump and run follow it)
  uint8_t b[GeoFencePrefsCodec::MAX_SIZE];
  memcpy(b, buf, len);
  b[0] = 'X';
  EXPECT_FALSE(GeoFencePrefsCodec::decode(b, len, &out));  // magic
  memcpy(b, buf, len);
  b[4] = 3;
  EXPECT_FALSE(GeoFencePrefsCodec::decode(b, len, &out));  // version
  memcpy(b, buf, len);
  b[18] = 9;
  EXPECT_FALSE(GeoFencePrefsCodec::decode(b, len, &out));  // channel count
  memcpy(b, buf, len);
  GeoFence::readU32(b);  // keep the helper in use
  b[14] = 0xff; b[15] = 0xff; b[16] = 0xff; b[17] = 0x7f;  // radius out of range
  EXPECT_FALSE(GeoFencePrefsCodec::decode(b, len, &out));
  EXPECT_EQ(out.radius_km, 99);  // untouched
}

TEST(GeoFencePrefsCodec, UrlRoundTripAndVersion1) {
  GeoFencePrefs p;
  strcpy(p.url, "https://example.org/lists/nl");
  uint8_t buf[GeoFencePrefsCodec::MAX_SIZE];
  size_t len = GeoFencePrefsCodec::encode(p, buf);
  GeoFencePrefs q;
  ASSERT_TRUE(GeoFencePrefsCodec::decode(buf, len, &q));
  EXPECT_STREQ(q.url, "https://example.org/lists/nl");

  // a version-1 file (no url) gets the default
  GeoFencePrefs d;
  len = GeoFencePrefsCodec::encode(d, buf);
  buf[4] = 1;
  len -= strlen(d.url) + 1;
  GeoFencePrefs v1;
  strcpy(v1.url, "https://x.y");
  ASSERT_TRUE(GeoFencePrefsCodec::decode(buf, len, &v1));
  EXPECT_STREQ(v1.url, GEOFENCE_DEFAULT_URL);

  // a stored url that isn't https is refused
  strcpy(p.url, "http://example.org");
  len = GeoFencePrefsCodec::encode(p, buf);
  EXPECT_FALSE(GeoFencePrefsCodec::decode(buf, len, &q));
}

// --- commands ---------------------------------------------------------------------

TEST_F(GeoFilterTest, DefaultStatus) {
  EXPECT_EQ(run("filter geo"), "> Geo: off no circle, list none, dropped 0 of 0, ch Public");
}

TEST_F(GeoFilterTest, SetCircleSwitchesOnAndSaves) {
  EXPECT_EQ(run("filter geo 52.37 4.9 15"), "> Geo: on 52.37000,4.90000 15km");
  EXPECT_EQ(run("filter geo"), "> Geo: on 52.37000,4.90000 15km, list none, dropped 0 of 0, ch Public");
  // a second filter loading the same flash gets the same settings
  Filter other{acl, clock};
  ASSERT_TRUE(other.load(&fs));
  EXPECT_TRUE(other.geo().prefs().enabled);
  EXPECT_NEAR(other.geo().prefs().lat, 52.37, 1e-6);
  EXPECT_NEAR(other.geo().prefs().radius_km, 15, 1e-6);
}

TEST_F(GeoFilterTest, RejectsBadCircles) {
  const char* bad[] = {"filter geo 91 4.9 15", "filter geo 52.37 181 15", "filter geo 52.37 4.9 0",
                       "filter geo 52.37 4.9 501", "filter geo 52.37x 4.9 15", "filter geo north 4.9 15"};
  for (const char* cmd : bad) EXPECT_EQ(run(cmd), "> Geo: error use <lat> <lon> <km>, km 0.1-500") << cmd;
  EXPECT_FALSE(filter.geo().prefs().enabled);
  EXPECT_EQ(run("filter geo 52.37 4.9 0.5"), "> Geo: on 52.37000,4.90000 0.5km");
}

TEST_F(GeoFilterTest, OnNeedsACircle) {
  EXPECT_EQ(run("filter geo on"), "> Geo: error set <lat> <lon> <km> first");
  EXPECT_FALSE(filter.geo().prefs().enabled);
  run("filter geo 52.37 4.9 15");
  EXPECT_EQ(run("filter geo off"), "> Geo: off");
  EXPECT_FALSE(filter.geo().prefs().enabled);
  EXPECT_EQ(run("filter geo on"), "> Geo: on");
  EXPECT_TRUE(filter.geo().prefs().enabled);
}

TEST_F(GeoFilterTest, Channels) {
  EXPECT_EQ(run("filter geo channel"), "> Geo: channels Public");
  EXPECT_EQ(run("filter geo channel add #test"), "> Geo: channel #test added");
  EXPECT_EQ(run("filter geo channel add #test"), "> Geo: channel #test already listed");
  EXPECT_EQ(run("filter geo channel add test"), "> Geo: error channel is #name, Public or *");
  EXPECT_EQ(run("filter geo channel list"), "> Geo: channels Public,#test");
  EXPECT_EQ(run("filter geo channel remove Public"), "> Geo: channel Public removed");
  EXPECT_EQ(run("filter geo channel remove Public"), "> Geo: channel Public not listed");
  EXPECT_EQ(run("filter geo channel list"), "> Geo: channels #test");
  run("filter geo channel add #a");
  run("filter geo channel add #b");
  run("filter geo channel add #c");
  EXPECT_EQ(run("filter geo channel add #d"), "> Geo: error channel list full (4)");
  run("filter geo channel remove #test");
  run("filter geo channel remove #a");
  run("filter geo channel remove #b");
  run("filter geo channel remove #c");
  EXPECT_EQ(run("filter geo channel"), "> Geo: channels none");
}

TEST_F(GeoFilterTest, LongChannelNamesStayInsideTheReply) {
  run("filter geo 52.37 4.9 15");
  run("filter geo channel remove Public");
  run("filter geo channel add #aaaaaaaaaaaaaaaaaaaaaaaaaaaaa1");
  run("filter geo channel add #aaaaaaaaaaaaaaaaaaaaaaaaaaaaa2");
  run("filter geo channel add #aaaaaaaaaaaaaaaaaaaaaaaaaaaaa3");
  run("filter geo channel add #aaaaaaaaaaaaaaaaaaaaaaaaaaaaa4");
  EXPECT_EQ(run("filter geo channel add #aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"),  // 32 characters
            "> Geo: error channel is #name, Public or *");
  std::string status = run("filter geo");
  EXPECT_NE(status.find("aa1"), std::string::npos) << status;
  EXPECT_NE(status.find(" +"), std::string::npos) << status;  // marked as cut
  EXPECT_EQ(status.find("aa4"), std::string::npos) << status;  // no half name
}

TEST_F(GeoFilterTest, HelpAndUnknown) {
  EXPECT_EQ(run("filter geo help"), GEOFENCE_HELP);
  EXPECT_EQ(run("filter geo nonsense"), GEOFENCE_HELP);
  EXPECT_LT(strlen(GEOFENCE_HELP), (size_t)FILTER_REPLY_SIZE);
}

TEST_F(GeoFilterTest, OtherFilterCommandsUnchanged) {
  EXPECT_EQ(run("filter on"), "> Filter: on");
  EXPECT_EQ(run("filter off"), "> Filter: off");
}

// --- the location list ---------------------------------------------------------

TEST_F(GeoFilterTest, LoadsTheList) {
  installList(testList());
  EXPECT_EQ(filter.geo().listState(), GeoFenceFilter::LIST_LOADED);
  EXPECT_EQ(filter.geo().list().count(), 4u);
  EXPECT_EQ(run("filter geo list"), "> Geo: list 4, built 2026-11-30 00:53Z");
  // and again at boot
  Filter other{acl, clock};
  ASSERT_TRUE(other.load(&fs));
  EXPECT_EQ(other.geo().listState(), GeoFenceFilter::LIST_LOADED);
}

TEST_F(GeoFilterTest, RefusesABadList) {
  std::vector<uint8_t> good = testList();
  std::vector<uint8_t> b = good;
  b[40] ^= 1;
  installList(b);
  EXPECT_EQ(filter.geo().listState(), GeoFenceFilter::LIST_BAD);
  EXPECT_EQ(run("filter geo list"), "> Geo: list bad (bad checksum)");
  EXPECT_EQ(filter.geo().list().count(), 0u);

  installList(std::vector<uint8_t>(good.begin(), good.end() - 3));
  EXPECT_EQ(run("filter geo list"), "> Geo: list bad (wrong length)");

  b = good;
  b.push_back(0);  // longer than the header says
  installList(b);
  EXPECT_EQ(run("filter geo list"), "> Geo: list bad (wrong length)");

  installList(std::vector<uint8_t>(good.begin(), good.begin() + 20));
  EXPECT_EQ(run("filter geo list"), "> Geo: list bad (too short)");

  b = good;
  b[12] = 0xff; b[13] = 0xff; b[14] = 0xff; b[15] = 0x00;  // 16M entries: refused before allocating
  installList(b);
  EXPECT_EQ(run("filter geo list"), "> Geo: list bad (wrong length)");

  installList(good);
  EXPECT_EQ(filter.geo().listState(), GeoFenceFilter::LIST_LOADED);
}

TEST_F(GeoFilterTest, NoListFile) {
  EXPECT_EQ(filter.geo().listState(), GeoFenceFilter::LIST_NONE);
  EXPECT_EQ(run("filter geo list"), "> Geo: list none");
}

// --- the decision in the filter -------------------------------------------------

TEST_F(GeoFilterTest, DropsAPathStartingInside) {
  installList(testList());
  run("filter on");
  run("filter geo 52.37 4.9 15");
  EXPECT_FALSE(forwards(groupText("Public", PATH_AMS, 2)));
  EXPECT_TRUE(forwards(groupText("Public", PATH_GRN, 2)));
  EXPECT_EQ(filter.geo().counters().checked, 2u);
  EXPECT_EQ(filter.geo().counters().judged, 2u);
  EXPECT_EQ(filter.geo().counters().inside, 1u);
  EXPECT_EQ(run("filter geo"), "> Geo: on 52.37000,4.90000 15km, list 4, dropped 1 of 2, ch Public");
}

TEST_F(GeoFilterTest, ThreeBytePaths) {
  installList(testList());
  run("filter on");
  run("filter geo 52.37 4.9 15");
  EXPECT_FALSE(forwards(groupText("Public", {0xaa, 0x01, 0x00, 0xcc, 0x01, 0x00}, 3)));
  EXPECT_TRUE(forwards(groupText("Public", {0xcc, 0x01, 0x00, 0xaa, 0x01, 0x00}, 3)));
}

TEST_F(GeoFilterTest, LeavesOtherTrafficAlone) {
  installList(testList());
  run("filter on");
  run("filter geo 52.37 4.9 15");
  // 1-byte paths, unlisted channels and zero-hop packets are not judged
  EXPECT_TRUE(forwards(groupText("Public", {0xaa, 0xaa, 0xcc}, 1)));
  EXPECT_TRUE(forwards(groupText("#other", PATH_AMS, 2)));
  EXPECT_TRUE(forwards(groupText("Public", {}, 2)));
  EXPECT_EQ(filter.geo().counters().checked, 0u);
  // a direct-routed packet never reaches the rules
  mesh::Packet direct = groupText("Public", PATH_AMS, 2);
  direct.header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_GRP_TXT << PH_TYPE_SHIFT);
  EXPECT_TRUE(forwards(direct));
}

TEST_F(GeoFilterTest, ListedHashtagChannel) {
  installList(testList());
  run("filter on");
  run("filter geo 52.37 4.9 15");
  run("filter geo channel add #test");
  EXPECT_FALSE(forwards(groupText("#test", PATH_AMS, 2)));
  run("filter geo channel remove #test");
  EXPECT_TRUE(forwards(groupText("#test", PATH_AMS, 2)));
}

TEST_F(GeoFilterTest, AllChannelsCommands) {
  EXPECT_EQ(run("filter geo channel add *"), "> Geo: channel * added");
  EXPECT_EQ(run("filter geo channel add *"), "> Geo: channel * already listed");
  EXPECT_EQ(run("filter geo channel"), "> Geo: channels * (all group texts), Public");
  EXPECT_EQ(run("filter geo"), "> Geo: off no circle, list none, dropped 0 of 0, ch *");
  EXPECT_TRUE(filter.geo().allChannels());
  EXPECT_EQ(filter.geo().namedChannelCount(), 1);
  // kept in the settings file
  Filter again{acl, clock};
  ASSERT_TRUE(again.load(&fs));
  EXPECT_TRUE(again.geo().allChannels());
  EXPECT_EQ(run(again, "filter geo channel"), "> Geo: channels * (all group texts), Public");
  run(again, "filter geo channel add #test");
  EXPECT_EQ(run(again, "filter geo channel"), "> Geo: channels * (all group texts), Public,#test");
  EXPECT_EQ(run("filter geo channel remove *"), "> Geo: channel * removed");
  EXPECT_EQ(run("filter geo channel"), "> Geo: channels Public");
  EXPECT_FALSE(filter.geo().allChannels());
  // * alone
  run("filter geo channel remove Public");
  run("filter geo channel add *");
  EXPECT_EQ(run("filter geo channel"), "> Geo: channels * (all group texts)");
  // * takes a slot like any entry
  run("filter geo channel add #a");
  run("filter geo channel add #b");
  run("filter geo channel add #c");
  EXPECT_EQ(run("filter geo channel add #d"), "> Geo: error channel list full (4)");
}

TEST_F(GeoFilterTest, AllChannelsJudgesEveryGroupText) {
  installList(testList());
  run("filter on");
  run("filter geo 52.37 4.9 15");
  run("filter geo channel add *");
  // any channel, hashtag or private, with no key known here
  EXPECT_FALSE(forwards(groupText("#other", PATH_AMS, 2)));
  mesh::Packet priv = groupText("Public", PATH_AMS, 2);
  priv.payload[0] ^= 0x5a;      // another channel's hash byte
  priv.payload[PATH_HASH_SIZE] ^= 0xff;  // and a MAC no listed key opens
  EXPECT_FALSE(forwards(priv));
  EXPECT_FALSE(forwards(groupText("Public", PATH_AMS, 2)));
  EXPECT_TRUE(forwards(groupText("#other", PATH_GRN, 2)));
  // still not judged: 1-byte paths and zero-hop packets
  EXPECT_TRUE(forwards(groupText("#other", {0xaa, 0xaa, 0xcc}, 1)));
  EXPECT_TRUE(forwards(groupText("#other", {}, 2)));
  EXPECT_EQ(filter.geo().counters().checked, 4u);
  EXPECT_EQ(filter.geo().counters().inside, 3u);
  // removing * brings back the named list (Public)
  run("filter geo channel remove *");
  EXPECT_TRUE(forwards(groupText("#other", PATH_AMS, 2)));
  EXPECT_FALSE(forwards(groupText("Public", PATH_AMS, 2)));
}

TEST_F(GeoFilterTest, AllChannelsLeavesOtherTypesAlone) {
  installList(testList());
  run("filter on");
  run("filter geo 52.37 4.9 15");
  run("filter geo channel add *");
  mesh::Packet p = groupText("#other", PATH_AMS, 2);
  p.header = ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_TXT_MSG << PH_TYPE_SHIFT);
  EXPECT_TRUE(forwards(p));
  p.header = ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_GRP_DATA << PH_TYPE_SHIFT);
  EXPECT_TRUE(forwards(p));
  EXPECT_EQ(filter.geo().counters().checked, 0u);
}

TEST_F(GeoFilterTest, AllChannelsInDryRun) {
  installList(testList());
  run("filter on");
  run("filter dryrun on");
  run("filter geo 52.37 4.9 15");
  run("filter geo channel add *");
  EXPECT_TRUE(forwards(groupText("#other", PATH_AMS, 2)));
  EXPECT_EQ(filter.geo().counters().inside, 1u);
}

TEST_F(GeoFilterTest, InactiveWithoutListOrWhenOff) {
  run("filter on");
  run("filter geo 52.37 4.9 15");
  EXPECT_TRUE(forwards(groupText("Public", PATH_AMS, 2)));  // no list yet
  installList(testList());
  run("filter geo off");
  EXPECT_TRUE(forwards(groupText("Public", PATH_AMS, 2)));
  run("filter geo on");
  run("filter off");
  EXPECT_TRUE(forwards(groupText("Public", PATH_AMS, 2)));  // whole filter off
}

TEST_F(GeoFilterTest, DryRunCountsButForwards) {
  installList(testList());
  run("filter on");
  run("filter dryrun on");
  run("filter geo 52.37 4.9 15");
  EXPECT_TRUE(forwards(groupText("Public", PATH_AMS, 2)));
  EXPECT_EQ(filter.geo().counters().inside, 1u);
}

TEST_F(GeoFilterTest, ChannelBlockListComesFirst) {
  installList(testList());
  run("filter on");
  run("filter geo 52.37 4.9 15");
  run("filter channel add Public");
  EXPECT_FALSE(forwards(groupText("Public", PATH_AMS, 2)));
  EXPECT_EQ(filter.geo().counters().checked, 0u);  // dropped before the geofence looked
}

// --- statistics --------------------------------------------------------------------

TEST_F(GeoFilterTest, StatsGeo) {
  EXPECT_EQ(run("filter stats geo"), "> Geo stats: inactive, checked 0, judged 0, dropped 0, list none");
  installList(testList());
  run("filter on");
  run("filter geo 52.37 4.9 15");
  forwards(groupText("Public", PATH_AMS, 2));
  forwards(groupText("Public", PATH_GRN, 2));
  EXPECT_EQ(run("filter stats geo"), "> Geo stats: active, checked 2, judged 2, dropped 1, list 4");
  run("filter dryrun on");
  EXPECT_EQ(run("filter stats geo"), "> Geo stats: active, checked 2, judged 2, would drop 1, list 4");
  filter.resetStats();  // `clear stats`
  EXPECT_EQ(run("filter stats geo"), "> Geo stats: active, checked 0, judged 0, would drop 0, list 4");
}

TEST_F(GeoFilterTest, OtherStatsTopicsUnchanged) {
  EXPECT_EQ(run("filter stats").rfind("> filter stats", 0), 0u);
  EXPECT_EQ(run("filter stats").find("geo"), std::string::npos);  // DMC's help text untouched
  EXPECT_EQ(run("filter stats channel").find("Geo"), std::string::npos);  // still answered by DMC's code
}

// The filter is part of the repeater object, which is created before setup().
// On nRF52 SHA-256 runs on the CC310 crypto hardware, which board.begin() only
// switches on in setup(): hashing in a constructor hung the SenseCAP Solar at
// power-on (v1.19.0.6). Keys are derived in load(), which runs after it.
TEST(GeoFenceKeys, NotDerivedBeforeLoad) {
  GeoFenceFilter geo;
  EXPECT_FALSE(geo.keysDerived());
  FsMock fs{true};
  geo.load(&fs);
  EXPECT_TRUE(geo.keysDerived());

  ClientACL acl;
  FixedClock clock;
  Filter filter{acl, clock};
  EXPECT_FALSE(filter.geo().keysDerived());
}

// A route heading straight out of the circle (22 Dec 2026) counts as a geofence
// drop, and separately as heading out for the MQTT filter message.
TEST_F(GeoFilterTest, HeadingOutCountsAsAGeofenceDrop) {
  installList(encodeList({
      {{0xf0, 0xcb, 0x11}, 52.346, 4.894},  // Rijnbuurt, inside
      {{0xf0, 0xcb, 0x99}, 50.80, 5.47},    // Belgium, outside
      {{0x33, 0x36, 0x01}, 52.376, 5.219},  // Almere
      {{0x1d, 0x31, 0x01}, 52.52, 5.80},    // LOIC
      {{0x5a, 0x5a, 0x01}, 52.62, 6.12},    // PE1HTB
      {{0xa0, 0x00, 0x01}, 52.37, 4.90},    // Amsterdam centre
  }));
  run("filter on");
  run("filter geo 52.37 4.9 15");
  EXPECT_FALSE(forwards(groupText("Public", {0x47, 0x47, 0xf4, 0xcd, 0xf0, 0xcb, 0x33, 0x36, 0x1d, 0x31, 0x5a, 0x5a}, 2)));
  EXPECT_EQ(filter.geo().counters().inside, 1u);
  EXPECT_EQ(filter.geo().counters().heading_out, 1u);
  // a plain majority drop (Amsterdam, Rijnbuurt, Almere) doesn't count as heading out
  EXPECT_FALSE(forwards(groupText("Public", {0xa0, 0x00, 0xf0, 0xcb, 0x33, 0x36}, 2)));
  EXPECT_EQ(filter.geo().counters().inside, 2u);
  EXPECT_EQ(filter.geo().counters().heading_out, 1u);
  filter.resetStats();
  EXPECT_EQ(filter.geo().counters().inside, 0u);
}

// --- filter geo jump: made-up hops in front of the path ----------------------------

TEST(GeoFencePrefsCodec, JumpDistance) {
  GeoFencePrefs p;
  p.radius_km = 15;
  p.jump_km = 27.5;
  uint8_t buf[GeoFencePrefsCodec::MAX_SIZE];
  size_t len = GeoFencePrefsCodec::encode(p, buf);
  EXPECT_EQ(buf[4], 2);  // older firmware must still read the file
  GeoFencePrefs q;
  ASSERT_TRUE(GeoFencePrefsCodec::decode(buf, len, &q));
  EXPECT_NEAR(q.jump_km, 27.5, 1e-3);
  // a file from before the setting: off, the rest intact
  size_t jump_at = len - RUN_BYTES - 4;
  ASSERT_TRUE(GeoFencePrefsCodec::decode(buf, jump_at, &q));
  EXPECT_EQ(q.jump_km, 0);
  EXPECT_NEAR(q.radius_km, 15, 1e-3);
  // nonsense: off, the rest intact
  memset(buf + jump_at, 0xff, 4);
  ASSERT_TRUE(GeoFencePrefsCodec::decode(buf, len, &q));
  EXPECT_EQ(q.jump_km, 0);
  EXPECT_NEAR(q.radius_km, 15, 1e-3);
}

TEST(GeoFencePrefsCodec, LargestFileFits) {
  GeoFencePrefs p;
  p.jump_km = 300;
  for (auto& ch : p.channels) { memset(ch, 'a', sizeof(ch) - 1); ch[0] = '#'; ch[sizeof(ch) - 1] = '\0'; }
  for (auto& ch : p.run_channels) { memset(ch, 'b', sizeof(ch) - 1); ch[0] = '#'; ch[sizeof(ch) - 1] = '\0'; }
  memset(p.url, 'a', sizeof(p.url) - 1);
  memcpy(p.url, "https://", 8);
  p.url[sizeof(p.url) - 1] = '\0';
  uint8_t buf[GeoFencePrefsCodec::MAX_SIZE];
  EXPECT_EQ(GeoFencePrefsCodec::encode(p, buf), GeoFencePrefsCodec::MAX_SIZE);
}

TEST_F(GeoFilterTest, JumpCommand) {
  EXPECT_EQ(run("filter geo jump"), "> Geo: jump off");
  EXPECT_EQ(run("filter geo jump on"), "> Geo: jump 25km, dropped 0");
  EXPECT_EQ(run("filter geo jump 40"), "> Geo: jump 40km, dropped 0");
  EXPECT_EQ(run("filter geo jump on"), "> Geo: jump 40km, dropped 0");  // keeps the distance
  for (const char* bad : {"filter geo jump 9", "filter geo jump 301", "filter geo jump far", "filter geo jump nan"})
    EXPECT_EQ(run(bad), "> Geo: error use jump on, off or 10-300 km") << bad;
  EXPECT_EQ(run("filter geo jump 40 50"), GEOFENCE_HELP);
  EXPECT_EQ(run("filter geo jump"), "> Geo: jump 40km, dropped 0");

  Filter again{acl, clock};  // after a reboot
  ASSERT_TRUE(again.load(&fs));
  EXPECT_EQ(run(again, "filter geo jump"), "> Geo: jump 40km, dropped 0");
  EXPECT_EQ(run("filter geo jump off"), "> Geo: jump off");

  filter.geo().setFullListSupported(false);
  EXPECT_EQ(run("filter geo jump on"), "> Geo: jump not supported on this build");
}

TEST_F(GeoFilterTest, JumpDropsMadeUpHopsInFront) {
  installList(testList());
  run("filter on");
  run("filter geo 52.37 4.9 15");
  // two hops in Groningen, then Amsterdam: ~145 km in one step
  mesh::Packet p = groupText("Public", {0xcc, 0x01, 0xcc, 0x02, 0xaa, 0x01}, 2);
  EXPECT_TRUE(forwards(p));  // off by default
  run("filter geo jump on");
  EXPECT_FALSE(forwards(p));
  EXPECT_EQ(run("filter geo jump"), "> Geo: jump 25km, dropped 1");
  EXPECT_EQ(filter.geo().counters().inside, 1u);
  EXPECT_FALSE(forwards(groupText("Public", PATH_AMS, 2)));  // a plain geofence drop
  EXPECT_EQ(filter.geo().counters().inside, 2u);
  EXPECT_EQ(filter.geo().counters().jump, 1u);
  EXPECT_TRUE(forwards(groupText("#other", {0xcc, 0x01, 0xcc, 0x02, 0xaa, 0x01}, 2)));  // channel not listed
  run("filter dryrun on");
  EXPECT_TRUE(forwards(p));
  EXPECT_EQ(filter.geo().counters().jump, 2u);
  filter.resetStats();
  EXPECT_EQ(filter.geo().counters().jump, 0u);
}

// --- filter geo run: block the area during a spam run --------------------------------

TEST(GeoFencePrefsCodec, RunBlock) {
  GeoFencePrefs p;
  p.radius_km = 15;
  p.jump_km = 25;
  p.run.enabled = true;
  p.run.fast_count = 0;
  p.run.fast_mins = 12;
  p.run.slow_count = 33;
  p.run.slow_mins = 90;
  strcpy(p.run_channels[1], "#nl");
  uint8_t buf[GeoFencePrefsCodec::MAX_SIZE];
  size_t len = GeoFencePrefsCodec::encode(p, buf);
  EXPECT_EQ(buf[4], 2);  // older firmware must still read the file
  GeoFencePrefs q;
  ASSERT_TRUE(GeoFencePrefsCodec::decode(buf, len, &q));
  EXPECT_TRUE(q.run.enabled);
  EXPECT_EQ(q.run.fast_count, 0);
  EXPECT_EQ(q.run.fast_mins, 12);
  EXPECT_EQ(q.run.slow_count, 33);
  EXPECT_EQ(q.run.slow_mins, 90);
  EXPECT_STREQ(q.run_channels[0], "Public");
  EXPECT_STREQ(q.run_channels[1], "#nl");
  EXPECT_EQ(q.jump_km, 25);

  // cut anywhere in the run part (or a file from v1.19.0.11): defaults, the rest intact
  size_t run_at = len - RUN_BYTES - sizeof("#nl");
  for (size_t n = run_at; n < len; n++) {
    GeoFencePrefs c;
    ASSERT_TRUE(GeoFencePrefsCodec::decode(buf, n, &c)) << n;
    EXPECT_FALSE(c.run.enabled) << n;
    EXPECT_EQ(c.run.slow_count, 20) << n;
    EXPECT_STREQ(c.run_channels[0], "Public") << n;
    EXPECT_STREQ(c.run_channels[1], "") << n;
    EXPECT_EQ(c.jump_km, 25) << n;
  }
  // values out of range: the same
  for (int at = 1; at <= 4; at++) {
    uint8_t b[GeoFencePrefsCodec::MAX_SIZE];
    memcpy(b, buf, len);
    b[run_at + at] = 255;
    GeoFencePrefs c;
    ASSERT_TRUE(GeoFencePrefsCodec::decode(b, len, &c)) << at;
    EXPECT_FALSE(c.run.enabled) << at;
    EXPECT_EQ(c.run.fast_mins, 10) << at;
    EXPECT_NEAR(c.radius_km, 15, 1e-3) << at;
  }
}

class GeoRunTest : public GeoFilterTest {
 protected:
  void SetUp() override {
    g_mock_millis = 1000;
    GeoFilterTest::SetUp();
    installList(testList());
    run("filter on");
    run("filter geo 52.37 4.9 15");
    run("filter geo channel add *");
    run("filter geo run on");
    run("filter rate 5 1000 60");  // out of the way
  }
  // PATH_AMS: dropped by the geofence. PATH_GRN: kept, but it passes Amsterdam.
  void amsterdam(int n) { for (int i = 0; i < n; i++) EXPECT_FALSE(forwards(groupText("Public", PATH_AMS, 2))); }
  bool passes(const char* channel = "Public") { return forwards(groupText(channel, PATH_GRN, 2)); }
  std::string status() { return run("filter geo run"); }
};

TEST_F(GeoRunTest, Commands) {
  EXPECT_EQ(status(), "> Geo: run idle, fast 10/10m now 0, slow 20/30m now 0, dropped 0, runs 0, ch Public");
  EXPECT_EQ(run("filter geo run fast 5 15"),
            "> Geo: run idle, fast 5/15m now 0, slow 20/30m now 0, dropped 0, runs 0, ch Public");
  EXPECT_EQ(run("filter geo run slow off"),
            "> Geo: run idle, fast 5/15m now 0, slow off, dropped 0, runs 0, ch Public");
  EXPECT_EQ(run("filter geo run slow 25 120"),
            "> Geo: run idle, fast 5/15m now 0, slow 25/120m now 0, dropped 0, runs 0, ch Public");
  for (const char* bad : {"filter geo run fast 2 10", "filter geo run fast 101 10", "filter geo run fast 10 0",
                          "filter geo run fast 10 61", "filter geo run fast x 10", "filter geo run fast 9.5 10",
                          "filter geo run fast 10"})
    EXPECT_EQ(run(bad), "> Geo: error use run fast off or <3-100> <1-60 min>") << bad;
  EXPECT_EQ(run("filter geo run slow 10 121"), "> Geo: error use run slow off or <3-100> <1-120 min>");
  EXPECT_EQ(run("filter geo run nonsense"), GEOFENCE_RUN_HELP);
  EXPECT_LT(strlen(GEOFENCE_RUN_HELP), (size_t)FILTER_REPLY_SIZE);

  EXPECT_EQ(run("filter geo run channel add #nl"), "> Geo: run channel #nl added");
  EXPECT_EQ(run("filter geo run channel add #nl"), "> Geo: run channel #nl already listed");
  EXPECT_EQ(run("filter geo run channel add nl"), "> Geo: error channel is #name, Public or *");
  EXPECT_EQ(run("filter geo run channel"), "> Geo: run channels Public,#nl");
  EXPECT_EQ(run("filter geo run channel list"), "> Geo: run channels Public,#nl");
  EXPECT_EQ(run("filter geo channel"), "> Geo: channels * (all group texts), Public");  // its own list
  run("filter geo run fast off");

  Filter again{acl, clock};  // after a reboot
  ASSERT_TRUE(again.load(&fs));
  EXPECT_EQ(run(again, "filter geo run"),
            "> Geo: run idle, fast off, slow 25/120m now 0, dropped 0, runs 0, ch Public,#nl");
  EXPECT_EQ(run("filter geo run channel remove #nl"), "> Geo: run channel #nl removed");
  EXPECT_EQ(run("filter geo run channel remove #nl"), "> Geo: run channel #nl not listed");
  EXPECT_EQ(run("filter geo run off"), "> Geo: run off");
  EXPECT_EQ(status(), "> Geo: run off");
}

TEST_F(GeoRunTest, OffByDefault) {
  FsMock empty{true};
  Filter fresh{acl, clock};
  ASSERT_TRUE(fresh.load(&empty));
  EXPECT_EQ(run(fresh, "filter geo run"), "> Geo: run off");
  run("filter geo run off");
  amsterdam(40);
  EXPECT_TRUE(passes());
}

TEST_F(GeoRunTest, SaysWhenTheGeofenceItselfIsOff) {
  run("filter geo off");
  EXPECT_EQ(status().find("> Geo: run inactive, fast "), 0u) << status();
  for (int i = 0; i < 40; i++) EXPECT_TRUE(forwards(groupText("Public", PATH_AMS, 2)));
}

TEST_F(GeoRunTest, LongestRepliesFit) {
  run("filter geo run channel remove Public");
  for (char c = '1'; c <= '4'; c++)
    run((std::string("filter geo run channel add #") + std::string(29, 'a') + c).c_str());
  run("filter geo run fast 100 60");
  run("filter geo run slow 100 120");
  for (int i = 0; i < 101; i++) forwards(groupText("Public", PATH_AMS, 2));
  g_mock_millis += 59 * 60000;
  EXPECT_EQ(status().find("> Geo: run ACTIVE 59m, fast 100/60m now 100+, slow 100/120m now 100+, dropped 0, runs 1, ch #"), 0u)
      << status();
  EXPECT_NE(status().find(" +"), std::string::npos);  // marked as cut
  EXPECT_NE(run("filter geo run channel").find("aaa4"), std::string::npos);
}

TEST_F(GeoRunTest, FilterDropsStartARunAndTheNearPerfectOneIsDropped) {
  amsterdam(9);
  EXPECT_TRUE(passes());
  amsterdam(1);
  EXPECT_FALSE(passes());
  EXPECT_FALSE(passes());
  EXPECT_EQ(status(), "> Geo: run ACTIVE 0m, fast 10/10m now 10, slow 20/30m now 13, dropped 2, runs 1, ch Public");
  // the geofence's own numbers don't include them
  EXPECT_EQ(filter.geo().counters().inside, 10u);
  EXPECT_EQ(filter.geo().runDropped(), 2u);
  // and the run is over by itself
  g_mock_millis += 10 * 60000;
  EXPECT_TRUE(passes());
  EXPECT_EQ(status().find("> Geo: run idle, "), 0u) << status();
}

TEST_F(GeoRunTest, VolumeAloneStartsARun) {
  for (int i = 0; i < 20; i++) EXPECT_TRUE(passes()) << i;
  EXPECT_FALSE(passes());
  // what the block itself drops counts as volume, not as a recognised hit
  EXPECT_EQ(status(), "> Geo: run ACTIVE 0m, fast 10/10m now 0, slow 20/30m now 21, dropped 1, runs 1, ch Public");
  for (int m = 0; m < 60; m++) {  // it goes on as long as they keep coming
    g_mock_millis += 60000;
    EXPECT_FALSE(passes()) << m;
  }
  EXPECT_NE(status().find("fast 10/10m now 0,"), std::string::npos) << status();
  g_mock_millis += 30 * 60000;
  EXPECT_TRUE(passes());
}

TEST_F(GeoRunTest, OtherChannelsAndRoutesGetThrough) {
  amsterdam(10);
  EXPECT_FALSE(passes());
  EXPECT_TRUE(passes("#test"));
  EXPECT_TRUE(forwards(groupText("Public", {0xcc, 0x01, 0xcc, 0x02}, 2)));   // not through Amsterdam
  EXPECT_TRUE(forwards(groupText("Public", {0xcc, 0x01, 0xdd, 0xdd}, 2)));   // unknown hop
  run("filter geo run channel add #test");
  EXPECT_FALSE(passes("#test"));
  run("filter geo run channel remove #test");
  EXPECT_TRUE(passes("#test"));
  run("filter geo run channel add *");
  EXPECT_FALSE(passes("#test"));
  mesh::Packet other = groupText("Public", PATH_GRN, 2);
  other.header = ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT);
  EXPECT_TRUE(forwards(other));  // channel messages only
}

TEST_F(GeoRunTest, WhichRulesCountAsHits) {
  auto hits = [&]() { std::string s = status(); return atoi(s.c_str() + s.find("now ") + 4); };
  // Public as the content rules know it; the natively mocked SHA-256 gives another hash byte
  auto message = [&](std::vector<uint8_t> path) {
    mesh::Packet p = groupText("Public", path, 2);
    p.payload[0] = PUBLIC_CHANNEL_HASH;
    return p;
  };
  const std::vector<uint8_t> north = {0xcc, 0x01, 0xcc, 0x02};
  EXPECT_TRUE(forwards(message(north)));
  run("filter loop on");
  EXPECT_FALSE(forwards(message({0xcc, 0x01, 0xcc, 0x02, 0xcc, 0x01})));
  EXPECT_EQ(hits(), 1);
  run("filter path add cc02");
  EXPECT_FALSE(forwards(message(north)));
  EXPECT_EQ(hits(), 2);
  run("filter path remove cc02");
  run("filter text add hi");
  EXPECT_FALSE(forwards(message(north)));
  EXPECT_EQ(hits(), 3);
  run("filter text remove hi");
  run("filter sender add a");
  EXPECT_FALSE(forwards(message(north)));
  EXPECT_EQ(hits(), 4);
  run("filter sender remove a");
  run("filter forged run 2");
  run("filter forged add cc01,cc02");
  EXPECT_FALSE(forwards(message(north)));
  EXPECT_EQ(hits(), 5);

  // a direct message that `filter forged dm` drops: not a channel message, so no hit
  run("filter forged dm on");
  mesh::Packet dm = message(north);
  dm.header = ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_TXT_MSG << PH_TYPE_SHIFT);
  EXPECT_FALSE(forwards(dm));
  EXPECT_EQ(hits(), 5);
  run("filter forged dm off");
  run("filter forged clear");

  // not: the hop limit, a blocked channel, 1-byte paths, the rate limit, or another packet type
  run("filter hops 5 2");
  EXPECT_FALSE(forwards(message(north)));
  run("filter hops 5 63");
  run("filter channel add #blocked");
  EXPECT_FALSE(forwards(groupText("#blocked", north, 2)));
  run("filter hash 2");
  EXPECT_FALSE(forwards(groupText("Public", {0xcc, 0xcd}, 1)));
  mesh::Packet loop = message({0xcc, 0x01, 0xcc, 0x02, 0xcc, 0x01});
  loop.header = ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_GRP_DATA << PH_TYPE_SHIFT);
  EXPECT_FALSE(forwards(loop));
  run("filter rate 5 1 60");
  EXPECT_TRUE(forwards(message(north)));
  EXPECT_FALSE(forwards(message(north)));
  EXPECT_EQ(hits(), 5);
}

TEST_F(GeoRunTest, ADroppedMessageStillCountsAsVolume) {
  run("filter path add aa01");
  for (int i = 0; i < 20; i++) EXPECT_FALSE(passes());  // by the path rule, ahead of everything
  run("filter geo run fast off");
  run("filter path remove aa01");
  EXPECT_FALSE(passes());
  EXPECT_EQ(filter.geo().runDropped(), 1u);
}

TEST_F(GeoRunTest, DryRun) {
  run("filter dryrun on");
  for (int i = 0; i < 10; i++) EXPECT_TRUE(forwards(groupText("Public", PATH_AMS, 2)));
  EXPECT_TRUE(passes());
  EXPECT_EQ(filter.geo().runDropped(), 1u);
}

TEST_F(GeoRunTest, ClearStats) {
  amsterdam(10);
  EXPECT_FALSE(passes());
  filter.resetStats();
  EXPECT_EQ(filter.geo().runDropped(), 0u);
  EXPECT_FALSE(passes());  // the run goes on
}

TEST_F(GeoRunTest, WorksWithThePrefixListAlone) {
  filter.geo().setFullListSupported(false);
  run("filter geo prefix add aa0100 aa0200");
  run("filter geo on");
  amsterdam(10);
  EXPECT_FALSE(passes());
  EXPECT_TRUE(forwards(groupText("Public", {0xcc, 0x01, 0xcc, 0x02}, 2)));
  // a prefix shared with a repeater outside is not certain
  run("filter geo prefix add aa0100:2");
  EXPECT_TRUE(passes());
}

TEST_F(GeoRunTest, OldTimesDoNotComeBackAfterTheMillisWrap) {
  amsterdam(10);
  for (int i = 0; i < 50; i++) {  // 50 days without a channel message; the main loop goes on
    g_mock_millis += 86400000u;
    filter.geo().loop(&fs, millis());
  }
  EXPECT_TRUE(passes());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
