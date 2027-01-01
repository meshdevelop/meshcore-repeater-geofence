// Which builds use the full repeater location list, and which only the prefix list
// (meshdevelop fork). GeoFenceBoard.h only has preprocessor lines, so it is
// included here once for each kind of build.
#include <gtest/gtest.h>

#undef GEOFENCE_FULL_LIST
#include "../../examples/simple_repeater/GeoFenceBoard.h"
static const int NATIVE = GEOFENCE_FULL_LIST;
#undef GEOFENCE_FULL_LIST

#define ESP32 1
#include "../../examples/simple_repeater/GeoFenceBoard.h"
static const int ESP32_PLAIN = GEOFENCE_FULL_LIST;
#undef GEOFENCE_FULL_LIST

#define WITH_MQTT_BRIDGE 1
#include "../../examples/simple_repeater/GeoFenceBoard.h"
static const int ESP32_OBSERVER = GEOFENCE_FULL_LIST;
#undef GEOFENCE_FULL_LIST
#undef WITH_MQTT_BRIDGE
#undef ESP32

#define NRF52_PLATFORM 1
#include "../../examples/simple_repeater/GeoFenceBoard.h"
static const int NRF52 = GEOFENCE_FULL_LIST;
#undef GEOFENCE_FULL_LIST
#undef NRF52_PLATFORM

#define GEOFENCE_FULL_LIST 0
#include "../../examples/simple_repeater/GeoFenceBoard.h"
static const int OWN_CHOICE = GEOFENCE_FULL_LIST;

TEST(GeoFenceBoard, FullListOnlyWhereItCanBeDownloaded) {
  EXPECT_EQ(ESP32_OBSERVER, 1);
  EXPECT_EQ(ESP32_PLAIN, 0);
  EXPECT_EQ(NRF52, 0);
  EXPECT_EQ(NATIVE, 1);
}

TEST(GeoFenceBoard, ABuildFlagWins) { EXPECT_EQ(OWN_CHOICE, 0); }

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
