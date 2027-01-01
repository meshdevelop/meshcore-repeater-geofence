// Geofence counters in the observer `filter` MQTT message (meshdevelop fork): added
// only, so DMC's established payload and the sites that read it (cornmeister.nl,
// mc-radar) see nothing change but the extra keys; and the worst case still fits
// the bridge's publish buffer.
#include <gtest/gtest.h>

#include <ArduinoJson.h>
#include <cstring>
#include <string>

#include "helpers/MQTTFilterStatsJson.h"

static const size_t PUBLISH_BUFFER = 13312;   // MQTTBridge::FILTER_JSON_BUFFER_SIZE

static void envelope(MQTTFilterStatsView& v) {
  v.origin = "repeater-1";
  v.origin_id = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
  v.timestamp = "2026-09-25T12:00:00.000Z";
  v.uptime_secs = 86400;
  v.boot_id = 4711;
  v.enabled = true;
}

static std::string render(const MQTTFilterStatsView& v) {
  JsonDocument doc;
  JsonObject root = doc.to<JsonObject>();
  MQTTFilterStatsJson::fill(root, v);
  std::string out;
  serializeJson(root, out);
  return out;
}

static void geo(MQTTFilterStatsView& v) {
  v.geo_present = true;
  v.geo_enabled = true;
  v.geo_active = true;
  v.geo_radius_km = 15;
  v.geo_channels = 2;
  v.geo_list = "loaded";
  v.geo_list_entries = 6014;
  v.geo_list_built = 1796169600;
  v.geo_fetch = "unchanged";
  v.geo_fetch_age_s = 10800;
  v.geo_checked = 340;
  v.geo_judged = 300;
  v.geo_dropped = 12;
  v.geo_heading_out = 3;
}

// DMC's worst case from test_mqtt_filter_stats_json (HeavyRealisticPayloadFitsThePublishBuffer),
// copied so this suite needs no change to theirs.
static void heavy(MQTTFilterStatsView& v) {
  envelope(v);
  v.dryrun = true;
  for (int i = 0; i < MQTTFilterStatsView::TYPE_COUNT; i++) {
    v.hops[i] = 4294967295u;
    v.rate[i] = 4294967295u;
    v.cfg_limit[i] = 20;
    v.cfg_secs[i] = 60;
    v.cfg_soft[i] = 15;
    v.cfg_hops_max[i] = 32;
  }
  v.channel_total = 4294967295u;
  v.hash_total = 4294967295u;
  v.malformed_total = 4294967295u;
  v.advert_total = 4294967295u;
  v.path_total = 4294967295u;
  v.age_total = 4294967295u;
  v.age_max_mins = 10080;
  v.age_clock_set = true;
  v.air_ms = 4294967295u;
  for (int j = 0; j < 4; j++) { v.hash_size[j] = 4294967295u; v.malformed_reason[j] = 4294967295u; }
  // filter_channels at their full 31-char names, all 16 slots
  static char names[16][32];
  for (int i = 0; i < 16; i++) {
    snprintf(names[i], sizeof(names[i]), "#blocked-channel-name-number-%02d", i);
    v.channels[i].hash = 0xa0 + i; v.channels[i].name = names[i]; v.channels[i].drops = 4294967295u;
  }
  v.channel_count = 16;
  for (int i = 0; i < 8; i++) { v.top_sources[i].hash = i; v.top_sources[i].drops = 4294967295u; }
  v.top_count = 8;
  for (int i = 0; i < 3; i++) { v.hash_top_types[i].type = i; v.hash_top_types[i].drops = 4294967295u; }
  v.hash_top_count = 3;
  v.advert_window_h = 720;
  v.advert_cache = 256;
  v.advert_cache_size = 256;
  static const char* prefixes[] = { "A1B2C3D4", "B2C3D4E5", "C3D4E5F6", "D4E5F6A7", "E5F6A7B8", "F6A7B8C9", "A7B8C9D0", "B8C9D0E1" };
  for (int i = 0; i < 8; i++) { v.paths[i].prefix = prefixes[i]; v.paths[i].drops = 4294967295u; }
  v.path_count = 8;
  v.sender_total = 4294967295u;
  v.text_total = 4294967295u;
  // worst case: every pattern at its full length (sender 48, text 64 chars), all backslashes
  static const std::string longest_name(48, '\\'), longest_text(64, '\\');
  static const char* snames[] = { "SpamBot12345678", "Bot*[a-z]{2,9}$", "Alice|Bob|Caro", "Dave[0-9]{1,4}x",
                                  "Erin.{2,8}abcde", "Frank\\|Bot1234", "Grace[^a-z]xyzw", "Heidi{2,3}abcde" };
  v.senders_max = 64; v.texts_max = 64; v.senders_set = 64; v.texts_set = 64; v.rules_cut = 4294967295u;
  for (int i = 0; i < 8; i++) {
    v.senders[i] = { longest_name.c_str(), 65535, 100, 4294967295u, 4294967295u };
    v.texts[i] = { longest_text.c_str(), 65535, 100, 4294967295u, 4294967295u };
  }
  v.sender_count = 8;
  v.text_count = 8;
  // channel names at their full 31 chars
  static const char* wnames[] = { "#wardriving-long-name-here-1234", "#memes-memes-memes-memes-memes1",
                                  "#weather-weather-weather-weath2", "#local-local-local-local-local3" };
  for (int i = 0; i < 4; i++) { v.watch[i] = wnames[i]; v.watch_private[i] = true; }
  v.watch_count = 4;
  v.snr_total = 4294967295u;
  v.allow_total = 4294967295u;
  v.snr_min_q = -119;   // -29.75 dB
  for (int i = 0; i < 8; i++) v.allow[i] = { snames[i], wnames[i & 3], 0xa0 + i, 4294967295u };
  v.allow_count = 8;
  v.clock_mesh_enabled = true; v.clock_mesh_state = "standby"; v.clock_mesh_source = "clock already set";
  v.clock_mesh_sources = 16; v.clock_mesh_quorum = 16; v.clock_mesh_syncs = 4294967295u;
  v.clock_mesh_last_sync = 4294967295u; v.clock_mesh_last_step = -2147483647 - 1;
  v.clock_mesh_refused = 4294967295u; v.clock_mesh_rejected = 4294967295u;
  v.radio2_enabled = true; v.radio2_state = "waiting"; v.radio2_queue = 8; v.radio2_queue_size = 8;
  for (int i = 0; i < 2; i++) { v.radio2_rx[i] = v.radio2_tx[i] = v.radio2_air_s[i] = 4294967295u; }
  v.radio2_cross_in = v.radio2_cross_out = 4294967295u;
  v.radio2_windows_run = v.radio2_windows_skipped = v.radio2_windows_cut = 4294967295u;
  v.radio2_drop_full = v.radio2_drop_expired = v.radio2_drop_listen = v.radio2_drop_pool = 4294967295u;
  v.fleet_enabled = true; v.fleet_busy = true;
  v.fleet_rx = v.fleet_run = v.fleet_failed = v.fleet_bad = v.fleet_untargeted = v.fleet_dup = 4294967295u;
  v.fleet_stale = v.fleet_bad_sig = v.fleet_denied = v.fleet_expired = 4294967295u;
  v.fleet_rate_limited = v.fleet_busy_refused = v.fleet_acks = v.fleet_ack_suppressed = 4294967295u;
  v.dc_gate_enabled = true;
  v.dc_gate_duty = 100; v.dc_gate_level = 4; v.dc_gate_max_level = 4;
  v.dc_gate_threshold = 70; v.dc_gate_hysteresis = 10;
  v.bat_gate_enabled = true; v.bat_gate_suspended = true; v.bat_gate_has_reading = true;
  v.bat_gate_mv = 29999; v.bat_gate_cut_mv = 29998; v.bat_gate_resume_mv = 30000;
  v.bat_gate_secs = 4294967295u; v.bat_gate_suspends = 4294967295u; v.bat_gate_held = 4294967295u;

  // repeater rules added after the first release, every counter at its maximum
  v.loop_enabled = true; v.loop_total = 4294967295u;
  v.whitelist_enabled = true; v.whitelist_channels = 255; v.whitelist_total = 4294967295u;
  v.multipart_enabled = true; v.multipart_total = 4294967295u;
  v.unscoped_total = 4294967295u;
  for (int i = 0; i < MQTTFilterStatsView::TYPE_COUNT; i++) {
    v.loop_type[i] = 4294967295u;
    v.unscoped_max[i] = 64;
    v.unscoped_drops[i] = 4294967295u;
  }
  v.advert_time_enabled = true; v.advert_skew_mins = 65535;
  v.advert_replay = v.advert_future = 4294967295u;
  v.flow_enabled = true; v.flow_direct = true; v.flow_acl_mult = 16;
  for (int i = 0; i < MQTTFilterStatsView::FLOW_CLASSES; i++) v.flow_class[i] = { 255, 3600, 4294967295u };
  v.flow_direct_drops = v.flow_evicted = 4294967295u;
  v.flow_tracked = v.flow_slots = v.flow_machine = 255;
  v.sweep_targets = 8; v.sweep_mins = 1440; v.sweep_drops = 4294967295u; v.sweep_tracked = 16;
  v.dead_requests = 50; v.dead_mins = 1440; v.dead_drops = v.dead_revived = 4294967295u;
  v.dead_tracked = v.dead_held = 32;
  v.whitelist_limit = 9999; v.whitelist_limit_hour = 23;
  v.whitelist_limit_passed = v.whitelist_limit_over = v.whitelist_limit_checks = 4294967295u;
  v.whitelist_limit_blocked = 256;
  v.path_first = 3; v.path_later = 4294967295u;
  v.forged_listed = 128; v.forged_run = 8; v.forged_total = 4294967295u;
  v.forged_dm = false; v.forged_dm_total = 4294967295u;   // "false" is the longer word
  v.air_gate_enabled = true; v.air_gate_limit = 1000; v.air_gate_over = 32; v.air_gate_total = 4294967295u;
  v.key_total = 4294967295u;
  for (int i = 0; i < MQTTFilterStatsView::KEY_RULES; i++) {
    snprintf(v.keys[i].prefix, sizeof(v.keys[i].prefix), "%016X", 0x0102030405060708ULL + i);   // the longest prefix
    v.keys[i].secs = 65535;
    v.keys[i].drops = 4294967295u;
  }
  v.key_count = MQTTFilterStatsView::KEY_RULES;
}


TEST(GeoFenceMqtt, AbsentInBuildsWithoutTheGeofence) {
  MQTTFilterStatsView v;
  envelope(v);
  JsonDocument doc;
  deserializeJson(doc, render(v));
  EXPECT_FALSE(doc["totals"]["geo"].is<JsonVariant>() && !doc["totals"]["geo"].isNull());
  EXPECT_TRUE(doc["totals"]["geo"].isNull());
  EXPECT_TRUE(doc["geo"].isNull());
}

TEST(GeoFenceMqtt, PublishesTheBlockAndTheTotal) {
  MQTTFilterStatsView v;
  envelope(v);
  geo(v);
  JsonDocument doc;
  deserializeJson(doc, render(v));
  EXPECT_EQ(doc["totals"]["geo"].as<uint32_t>(), 12u);
  JsonObject g = doc["geo"];
  EXPECT_TRUE(g["enabled"].as<bool>());
  EXPECT_TRUE(g["active"].as<bool>());
  EXPECT_EQ(g["radius_km"].as<double>(), 15.0);
  EXPECT_EQ(g["channels"].as<int>(), 2);
  EXPECT_STREQ(g["list"], "loaded");
  EXPECT_EQ(g["list_entries"].as<uint32_t>(), 6014u);
  EXPECT_EQ(g["list_built"].as<uint32_t>(), 1796169600u);
  EXPECT_STREQ(g["fetch"], "unchanged");
  EXPECT_EQ(g["fetch_age_s"].as<int>(), 10800);
  EXPECT_TRUE(g["fetch_detail"].isNull());
  EXPECT_EQ(g["checked"].as<uint32_t>(), 340u);
  EXPECT_EQ(g["judged"].as<uint32_t>(), 300u);
  EXPECT_EQ(g["dropped"].as<uint32_t>(), 12u);
  EXPECT_EQ(g["heading_out"].as<uint32_t>(), 3u);  // part of dropped
  EXPECT_TRUE(g["jump_km"].isNull());               // off: not mentioned
  EXPECT_TRUE(g["jump"].isNull());
  v.geo_jump_km = 25;
  v.geo_jump = 7;
  deserializeJson(doc, render(v));
  EXPECT_EQ(doc["geo"]["jump_km"].as<double>(), 25.0);
  EXPECT_EQ(doc["geo"]["jump"].as<uint32_t>(), 7u);
}

TEST(GeoFenceMqtt, AllChannelsOnlyWhenSet) {
  MQTTFilterStatsView v;
  envelope(v);
  geo(v);
  JsonDocument doc;
  deserializeJson(doc, render(v));
  EXPECT_TRUE(doc["geo"]["all_channels"].isNull());
  v.geo_all_channels = true;
  deserializeJson(doc, render(v));
  EXPECT_TRUE(doc["geo"]["all_channels"].as<bool>());
  EXPECT_EQ(doc["geo"]["channels"].as<int>(), 2);
}

TEST(GeoFenceMqtt, OptionalFieldsOnlyWhenKnown) {
  MQTTFilterStatsView v;
  envelope(v);
  v.geo_present = true;  // fresh: no list, never fetched
  JsonDocument doc;
  deserializeJson(doc, render(v));
  JsonObject g = doc["geo"];
  EXPECT_STREQ(g["list"], "none");
  EXPECT_TRUE(g["list_built"].isNull());
  EXPECT_TRUE(g["fetch_age_s"].isNull());
  EXPECT_TRUE(g["fetch_detail"].isNull());
  v.geo_fetch = "waiting";
  v.geo_fetch_age_s = 0;
  v.geo_fetch_detail = "low memory 58k/20k";
  deserializeJson(doc, render(v));
  EXPECT_STREQ(doc["geo"]["fetch_detail"], "low memory 58k/20k");
  EXPECT_EQ(doc["geo"]["fetch_age_s"].as<int>(), 0);
}

// Everything DMC publishes stays exactly as it was: remove the two geofence keys
// and the message is byte-for-byte the one without the geofence.
TEST(GeoFenceMqtt, OnlyAddsKeys) {
  MQTTFilterStatsView plain;
  heavy(plain);
  MQTTFilterStatsView with = plain;
  geo(with);
  JsonDocument a, b;
  deserializeJson(a, render(plain));
  deserializeJson(b, render(with));
  b["totals"].remove("geo");
  b.remove("geo");
  std::string sa, sb;
  serializeJson(a, sa);
  serializeJson(b, sb);
  EXPECT_EQ(sa, sb);
}

TEST(GeoFenceMqtt, WorstCaseStillFitsThePublishBuffer) {
  MQTTFilterStatsView v;
  heavy(v);
  size_t without = render(v).size();
  geo(v);
  v.geo_radius_km = 499.999;
  v.geo_channels = 3;
  v.geo_all_channels = true;
  v.geo_list = "no_memory";
  v.geo_list_entries = v.geo_list_built = 4294967295u;
  v.geo_fetch = "unsupported";
  v.geo_fetch_age_s = 2147483647;
  v.geo_fetch_detail = "new list unknown format 0123456789012";  // 39 chars, the buffer's limit
  v.geo_checked = v.geo_judged = v.geo_dropped = v.geo_heading_out = v.geo_jump = 4294967295u;
  v.geo_jump_km = 299.9f;
  v.geo_run_enabled = true;
  v.geo_run_dropped = v.geo_run_count = 4294967295u;
  size_t with = render(v).size();
  printf("worst-case filter payload: %u bytes without, %u with the geofence (buffer %u)\n", (unsigned)without,
         (unsigned)with, (unsigned)PUBLISH_BUFFER);
  EXPECT_LT(with - without, 500u);
  EXPECT_LT(with + 256, PUBLISH_BUFFER) << "under 256 bytes of margin";
}

TEST(GeofenceMqtt, RunBlockOnlyWhenOn) {
  MQTTFilterStatsView v;
  envelope(v);
  geo(v);
  JsonDocument off;
  ASSERT_FALSE(deserializeJson(off, render(v)));
  EXPECT_TRUE(off["geo"]["run"].isNull());
  v.geo_run_enabled = true;
  v.geo_run_active = true;
  v.geo_run_dropped = 23;
  v.geo_run_count = 2;
  JsonDocument doc;
  ASSERT_FALSE(deserializeJson(doc, render(v)));
  EXPECT_TRUE(doc["geo"]["run"]["active"].as<bool>());
  EXPECT_EQ(doc["geo"]["run"]["dropped"].as<int>(), 23);
  EXPECT_EQ(doc["geo"]["run"]["runs"].as<int>(), 2);
  EXPECT_EQ(doc["geo"]["dropped"].as<int>(), 12);  // not part of it
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
