// The repeated-hop rule of the repeater filter (meshdevelop fork): a flood whose
// 2- or 3-byte path holds the same repeater hash twice has gone round a loop and
// is not relayed. The path check, the settings file, the `filter loop` commands,
// the drop through Filter::allowPacketForward, and the MQTT counts.
#include <gtest/gtest.h>

#include <ArduinoJson.h>
#include <string.h>

#include <string>
#include <vector>

#include "../../examples/simple_repeater/Filter.h"
#include "helpers/MQTTFilterStatsJson.h"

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

bool repeated(std::vector<uint8_t> path, uint8_t hash_size) {
  return RepeatedHop::found(path.data(), hash_size, (uint8_t)(path.size() / hash_size));
}

// A packet of this type and route with this path; a zeroed 20-byte payload.
mesh::Packet packet(uint8_t type, std::vector<uint8_t> path, uint8_t hash_size,
                    uint8_t route = ROUTE_TYPE_FLOOD) {
  mesh::Packet p;
  p.header = route | (type << PH_TYPE_SHIFT);
  p.setPathHashSizeAndCount(hash_size, (uint8_t)(path.size() / hash_size));
  memset(p.path, 0, sizeof(p.path));
  memcpy(p.path, path.data(), path.size());
  memset(p.payload, 0, sizeof(p.payload));
  p.payload_len = 20;
  return p;
}

const std::vector<uint8_t> LOOPED = {0xaa, 0x01, 0xcc, 0x01, 0xbb, 0x02, 0xaa, 0x01};  // aa01 twice
const std::vector<uint8_t> CLEAN = {0xaa, 0x01, 0xcc, 0x01, 0xbb, 0x02, 0xaa, 0x02};

class LoopFilterTest : public ::testing::Test {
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

  bool forwards(const mesh::Packet& p) { return filter.allowPacketForward(&p); }
};

std::string render(const MQTTFilterStatsView& v) {
  JsonDocument doc;
  JsonObject root = doc.to<JsonObject>();
  MQTTFilterStatsJson::fill(root, v);
  std::string out;
  serializeJson(root, out);
  return out;
}

}  // namespace

// --- the path check ------------------------------------------------------------

TEST(RepeatedHop, DistinctHashes) {
  EXPECT_FALSE(repeated(CLEAN, 2));
  EXPECT_FALSE(repeated({0xaa, 0x01, 0xaa, 0x02}, 2));  // same first byte, different hash
  EXPECT_FALSE(repeated({0xaa, 0x01, 0x05, 0xaa, 0x01, 0x06}, 3));
}

TEST(RepeatedHop, SameHashTwice) {
  EXPECT_TRUE(repeated(LOOPED, 2));
  EXPECT_TRUE(repeated({0xaa, 0x01, 0xaa, 0x01}, 2));  // adjacent
  EXPECT_TRUE(repeated({0xaa, 0x01, 0x05, 0xcc, 0x01, 0x05, 0xaa, 0x01, 0x05}, 3));
}

TEST(RepeatedHop, OneByteAndShortPathsAreNotJudged) {
  EXPECT_FALSE(repeated({0xaa, 0xcc, 0xaa}, 1));  // a 1-byte hash matches repeaters everywhere
  EXPECT_FALSE(repeated({}, 2));
  EXPECT_FALSE(repeated({0xaa, 0x01}, 2));
}

TEST(RepeatedHop, FullPath) {
  std::vector<uint8_t> path;
  for (int i = 0; i < 32; i++) {
    path.push_back(0x10);
    path.push_back((uint8_t)i);
  }
  EXPECT_FALSE(repeated(path, 2));  // 32 hops, 64 bytes, all different
  path[62] = 0x10;
  path[63] = 0x00;  // the last hop equals the first
  EXPECT_TRUE(repeated(path, 2));
}

// --- settings file --------------------------------------------------------------

TEST(LoopPrefsCodec, RoundTrip) {
  uint8_t buf[LoopPrefsCodec::SIZE];
  bool on = false;
  LoopPrefsCodec::encode(true, buf);
  ASSERT_TRUE(LoopPrefsCodec::decode(buf, sizeof(buf), &on));
  EXPECT_TRUE(on);
  LoopPrefsCodec::encode(false, buf);
  ASSERT_TRUE(LoopPrefsCodec::decode(buf, sizeof(buf), &on));
  EXPECT_FALSE(on);
}

TEST(LoopPrefsCodec, RejectsBadFiles) {
  uint8_t buf[LoopPrefsCodec::SIZE];
  bool on = false;
  LoopPrefsCodec::encode(true, buf);
  EXPECT_FALSE(LoopPrefsCodec::decode(buf, sizeof(buf) - 1, &on));  // short
  buf[0] = 'X';
  EXPECT_FALSE(LoopPrefsCodec::decode(buf, sizeof(buf), &on));      // magic
  LoopPrefsCodec::encode(true, buf);
  buf[4] = 0;
  EXPECT_FALSE(LoopPrefsCodec::decode(buf, sizeof(buf), &on));      // version 0
  EXPECT_FALSE(on);
}

// --- commands -------------------------------------------------------------------

TEST_F(LoopFilterTest, OffByDefault) {
  EXPECT_FALSE(filter.loopCheck().enabled());
  EXPECT_EQ(run("filter loop"), "> Loop: off, dropped 0");
  run("filter on");
  EXPECT_TRUE(forwards(packet(PAYLOAD_TYPE_GRP_TXT, LOOPED, 2)));
  EXPECT_EQ(filter.loopCheck().counters().dropped, 0u);
}

TEST_F(LoopFilterTest, Commands) {
  EXPECT_EQ(run("filter loop on"), "> Loop: on");
  EXPECT_EQ(run("filter loop"), "> Loop: on, dropped 0");
  EXPECT_EQ(run("filter loop off"), "> Loop: off");
  EXPECT_EQ(run("filter loop help"), "> filter loop [on|off|help]; filter stats loop");
  EXPECT_EQ(run("filter loop maybe"), "> Loop: command error");
  EXPECT_EQ(run("filter loop on off"), "> Loop: command error");
}

TEST_F(LoopFilterTest, KeptInItsOwnSettingsFile) {
  run("filter loop on");
  EXPECT_TRUE(fs.exists(LOOP_PREFS_FILE));
  Filter again{acl, clock};
  ASSERT_TRUE(again.load(&fs));
  EXPECT_TRUE(again.loopCheck().enabled());
  run("filter loop off");
  Filter third{acl, clock};
  ASSERT_TRUE(third.load(&fs));
  EXPECT_FALSE(third.loopCheck().enabled());
}

TEST_F(LoopFilterTest, FilterResetLeavesIt) {
  run("filter loop on");
  run("filter reset");
  EXPECT_TRUE(filter.loopCheck().enabled());
}

// --- the drop -------------------------------------------------------------------

TEST_F(LoopFilterTest, DropsALoopedFlood) {
  run("filter on");
  run("filter loop on");
  EXPECT_FALSE(forwards(packet(PAYLOAD_TYPE_GRP_TXT, LOOPED, 2)));
  EXPECT_TRUE(forwards(packet(PAYLOAD_TYPE_GRP_TXT, CLEAN, 2)));
  EXPECT_FALSE(forwards(packet(PAYLOAD_TYPE_GRP_TXT, LOOPED, 2, ROUTE_TYPE_TRANSPORT_FLOOD)));
  EXPECT_EQ(filter.loopCheck().counters().dropped, 2u);
  EXPECT_EQ(filter.loopCheck().counters().type[PAYLOAD_TYPE_GRP_TXT], 2u);
  EXPECT_EQ(run("filter loop"), "> Loop: on, dropped 2");
}

TEST_F(LoopFilterTest, EveryFloodType) {
  run("filter on");
  run("filter loop on");
  const uint8_t types[] = {PAYLOAD_TYPE_REQ, PAYLOAD_TYPE_TXT_MSG, PAYLOAD_TYPE_ADVERT, PAYLOAD_TYPE_GRP_DATA,
                           PAYLOAD_TYPE_ANON_REQ, PAYLOAD_TYPE_PATH};
  for (uint8_t t : types) {
    EXPECT_FALSE(forwards(packet(t, LOOPED, 2))) << (int)t;
    EXPECT_EQ(filter.loopCheck().counters().type[t], 1u) << (int)t;
  }
  EXPECT_EQ(filter.loopCheck().counters().dropped, (uint32_t)sizeof(types));
}

TEST_F(LoopFilterTest, LeavesOneBytePathsAndDirectRoutesAlone) {
  run("filter on");
  run("filter loop on");
  EXPECT_TRUE(forwards(packet(PAYLOAD_TYPE_GRP_TXT, {0xaa, 0xcc, 0xaa}, 1)));
  EXPECT_TRUE(forwards(packet(PAYLOAD_TYPE_TXT_MSG, LOOPED, 2, ROUTE_TYPE_DIRECT)));
  EXPECT_EQ(filter.loopCheck().counters().dropped, 0u);
}

TEST_F(LoopFilterTest, FollowsFilterOff) {
  run("filter loop on");  // the filter itself is still off
  EXPECT_TRUE(forwards(packet(PAYLOAD_TYPE_GRP_TXT, LOOPED, 2)));
  EXPECT_EQ(filter.loopCheck().counters().dropped, 0u);
}

TEST_F(LoopFilterTest, DryRunCountsButForwards) {
  run("filter on");
  run("filter dryrun on");
  run("filter loop on");
  EXPECT_TRUE(forwards(packet(PAYLOAD_TYPE_GRP_TXT, LOOPED, 2)));
  EXPECT_EQ(filter.loopCheck().counters().dropped, 1u);
  EXPECT_EQ(run("filter stats loop"), "> Loop stats: on, would drop 1, top 05:1");
}

TEST_F(LoopFilterTest, RunsBeforeTheRateLimit) {
  run("filter on");
  run("filter loop on");
  run("filter rate 2 1 60");  // one TXT_MSG a minute
  EXPECT_FALSE(forwards(packet(PAYLOAD_TYPE_TXT_MSG, LOOPED, 2)));  // dropped as a loop...
  EXPECT_TRUE(forwards(packet(PAYLOAD_TYPE_TXT_MSG, CLEAN, 2)));    // ...so the budget is still there
  EXPECT_FALSE(forwards(packet(PAYLOAD_TYPE_TXT_MSG, CLEAN, 2)));   // and now it is used up
  EXPECT_EQ(filter.loopCheck().counters().dropped, 1u);
}

// --- statistics -----------------------------------------------------------------

TEST_F(LoopFilterTest, Stats) {
  EXPECT_EQ(run("filter stats loop"), "> Loop stats: off, dropped 0");
  run("filter on");
  run("filter loop on");
  forwards(packet(PAYLOAD_TYPE_GRP_TXT, LOOPED, 2));
  forwards(packet(PAYLOAD_TYPE_ADVERT, LOOPED, 2));
  forwards(packet(PAYLOAD_TYPE_GRP_TXT, LOOPED, 2));
  forwards(packet(PAYLOAD_TYPE_TXT_MSG, LOOPED, 2));
  forwards(packet(PAYLOAD_TYPE_REQ, LOOPED, 2));
  EXPECT_EQ(run("filter stats loop"), "> Loop stats: on, dropped 5, top 05:2 00:1 02:1");
  filter.resetStats();  // `clear stats`
  EXPECT_EQ(run("filter stats loop"), "> Loop stats: on, dropped 0");
}

TEST_F(LoopFilterTest, ExistingRepliesUnchanged) {
  run("filter on");
  std::string summary = run("filter");
  std::string stats_help = run("filter stats");
  run("filter loop on");
  forwards(packet(PAYLOAD_TYPE_GRP_TXT, LOOPED, 2));
  EXPECT_EQ(run("filter"), summary);
  EXPECT_EQ(run("filter stats"), stats_help);
}

TEST(LoopStats, FitsWithEveryCounterFull) {
  LoopFilter::Counters c;
  c.dropped = 4294967295u;
  for (int i = 0; i < LOOP_TYPE_COUNT; i++) c.type[i] = 4294967295u;
  char reply[FILTER_REPLY_SIZE];
  LoopFilter::formatStats(reply, sizeof(reply), true, true, c);
  EXPECT_STREQ(reply, "> Loop stats: on, would drop 4294967295, top 00:4294967295 01:4294967295 02:4294967295");
}

TEST(LoopStats, CountersSaturate) {
  LoopFilter::Counters c;
  c.dropped = 4294967295u;
  c.type[5] = 4294967295u;
  LoopFilter::record(c, 5);
  LoopFilter::record(c, 200);  // unknown type: counted in the total only
  EXPECT_EQ(c.dropped, 4294967295u);
  EXPECT_EQ(c.type[5], 4294967295u);
}

// --- MQTT -----------------------------------------------------------------------

TEST(LoopMqtt, AbsentUnlessPresent) {
  MQTTFilterStatsView v;
  std::string without = render(v);
  EXPECT_EQ(without.find("loop"), std::string::npos);
}

TEST(LoopMqtt, TotalAndBlock) {
  MQTTFilterStatsView v;
  v.loop_present = true;
  v.loop_enabled = true;
  v.loop_dropped = 12;
  v.loop_type[PAYLOAD_TYPE_GRP_TXT] = 9;
  v.loop_type[PAYLOAD_TYPE_ADVERT] = 3;
  JsonDocument doc;
  ASSERT_FALSE(deserializeJson(doc, render(v)));
  EXPECT_EQ(doc["totals"]["loop"].as<uint32_t>(), 12u);
  EXPECT_TRUE(doc["loop"]["enabled"].as<bool>());
  EXPECT_EQ(doc["loop"]["dropped"].as<uint32_t>(), 12u);
  EXPECT_EQ(doc["loop"]["types"]["05"].as<uint32_t>(), 9u);
  EXPECT_EQ(doc["loop"]["types"]["04"].as<uint32_t>(), 3u);
  EXPECT_TRUE(doc["loop"]["types"]["02"].isNull());  // zero counts left out
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
