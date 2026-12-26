// The fork's `ota check` over HTTPS (src/helpers/OtaCheckTls.h), and the rule the
// firmware applies to the address of the file it downloads.
#include <gtest/gtest.h>

#include "helpers/OtaCheckTls.h"
#include "helpers/OtaManifest.h"

static const char* BASE = "https://meshdevelop.github.io/meshcore-repeater-geofence/ota/v";
static const char* ENV = "heltec_v4_repeater_observer_mqtt";

TEST(OtaCheckTls, OffUnlessTheBuildAsksForIt) { EXPECT_FALSE(OtaCheckTls::kEnabled); }

TEST(OtaCheckTls, PlainCheckReadsAnHttpsBaseOverHttp) {
  char url[200];
  ASSERT_TRUE(OtaCheckTls::manifestUrl("https://ota.dutchmeshcore.nl/mqtt/v", "env", false, url, sizeof(url)));
  EXPECT_STREQ("http://ota.dutchmeshcore.nl/mqtt/v/env.json", url);
  ASSERT_TRUE(OtaCheckTls::manifestUrl("http://host/v", "env", false, url, sizeof(url)));
  EXPECT_STREQ("http://host/v/env.json", url);
}

TEST(OtaCheckTls, TlsCheckKeepsHttps) {
  char url[200];
  ASSERT_TRUE(OtaCheckTls::manifestUrl(BASE, ENV, true, url, sizeof(url)));
  EXPECT_STREQ("https://meshdevelop.github.io/meshcore-repeater-geofence/ota/v/heltec_v4_repeater_observer_mqtt.json", url);
}

TEST(OtaCheckTls, UrlThatDoesNotFitIsRefused) {
  char url[40];
  EXPECT_FALSE(OtaCheckTls::manifestUrl(BASE, ENV, true, url, sizeof(url)));
}

TEST(OtaCheckTls, StackAndMemory) {
  EXPECT_EQ(8192u, OtaCheckTls::stackBytes(false));
  EXPECT_EQ(16384u, OtaCheckTls::stackBytes(true));
  EXPECT_TRUE(OtaCheckTls::memoryOk(56 * 1024, 24 * 1024));
  EXPECT_FALSE(OtaCheckTls::memoryOk(56 * 1024 - 1, 24 * 1024));
  EXPECT_FALSE(OtaCheckTls::memoryOk(200 * 1024, 24 * 1024 - 1));
}

// scripts/make_ota_site.py puts the firmware here.
TEST(OtaCheckTls, OnlyFilesOfTheForkAreAccepted) {
  EXPECT_TRUE(ota_firmware_url_allowed(
      "https://meshdevelop.github.io/meshcore-repeater-geofence/ota/fw/heltec_v4_repeater_observer_mqtt-v1.19.0.10-abcdef0.bin", BASE));
  EXPECT_FALSE(ota_firmware_url_allowed("https://ota.dutchmeshcore.nl/mqtt/fw/x.bin", BASE));
  EXPECT_FALSE(ota_firmware_url_allowed("https://meshdevelop.github.io/other/ota/fw/x.bin", BASE));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
