// Whether this build can use the full repeater location list (meshdevelop fork).
// No include guard: test_geofence_board includes it once per kind of build.
//
// Only where the list can be held (~43 KB, PSRAM) and downloaded (ESP32 observers,
// over Wi-Fi). Every other build has the prefix list only. It then refuses a circle
// and `filter geo jump`: both need the full list, and would do nothing without it.
// Without a board define it is a native test, which can switch it at run time.
#ifndef GEOFENCE_FULL_LIST
  #if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM) || defined(RP2040_PLATFORM)
    #define GEOFENCE_FULL_LIST 0
  #elif defined(ESP32) && !defined(WITH_MQTT_BRIDGE)
    #define GEOFENCE_FULL_LIST 0  // e.g. heltec_v4_repeater: no way to get the list
  #else
    #define GEOFENCE_FULL_LIST 1
  #endif
#endif
