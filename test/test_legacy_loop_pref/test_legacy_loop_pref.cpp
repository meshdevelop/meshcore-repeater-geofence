// Older meshdevelop fork builds kept `filter loop` in /loop_prefs. DMC's own loop
// check replaced it; a repeater that had the check on must not lose it silently
// on the update.
#include <gtest/gtest.h>

#include <stddef.h>
#include <string.h>

#include <string>
#include <vector>

#include "../../examples/simple_repeater/Filter.h"

mesh::Identity::Identity() { memset(pub_key, 0, sizeof(pub_key)); }

namespace {

class FixedClock : public mesh::RTCClock {
public:
  uint32_t getCurrentTime() override { return 1796169600; }
  void setCurrentTime(uint32_t) override {}
};

// sizeof(FilterPrefs) in 43fad02 and in DMC before 18 Dec 2026 (snr_min last).
const size_t OLD_FILE_SIZE = 2024;
static_assert(offsetof(FilterPrefs, snr_min) == 2020, "the old layout moved: check OLD_FILE_SIZE");
static_assert(offsetof(FilterPrefs, whitelist_enabled) < OLD_FILE_SIZE, "these fields sit in the old padding");

struct LegacyLoopTest : ::testing::Test {
  ClientACL acl;
  FixedClock clock;
  FsMock fs{true};

  std::string run(Filter& f, const char* cmd) {
    char buf[96];
    char reply[FILTER_REPLY_SIZE] = "";
    strncpy(buf, cmd, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    f.handleCommand(&fs, buf, reply);
    return reply;
  }
  void legacy(uint8_t on) { fs.raw(LEGACY_LOOP_PREFS_FILE) = {'L', 'O', 'O', 'P', 1, on}; }
  // /filter_prefs as firmware from before the loop field wrote it: the whole
  // struct, so after snr_min come the padding bytes that round its size up to a
  // multiple of 4. loop_check and whitelist_enabled now sit in those bytes.
  void oldFilterPrefs(uint8_t padding = 0) {
    Filter f{acl, clock};
    f.load(&fs);
    run(f, "filter on");
    auto& raw = fs.raw(FILTER_PREFS_FILE);
    ASSERT_GT(raw.size(), offsetof(FilterPrefs, loop_check));
    raw.resize(OLD_FILE_SIZE);
    for (size_t i = offsetof(FilterPrefs, snr_min) + 1; i < raw.size(); i++) raw[i] = padding;
  }
  std::string loopAfterBoot() {
    Filter f{acl, clock};
    EXPECT_TRUE(f.load(&fs));
    return run(f, "filter loop");
  }
};

}  // namespace

TEST_F(LegacyLoopTest, OnCarriesOver) {
  oldFilterPrefs();
  legacy(1);
  Filter f{acl, clock};
  ASSERT_TRUE(f.load(&fs));
  EXPECT_EQ(run(f, "filter loop"), "> Filter: loop check on");
  EXPECT_TRUE(f.isEnabled());  // the rest of the file still counts
}

TEST_F(LegacyLoopTest, OffOrNoFileStaysOff) {
  oldFilterPrefs();
  EXPECT_EQ(loopAfterBoot(), "> Filter: loop check off");
  legacy(0);
  EXPECT_EQ(loopAfterBoot(), "> Filter: loop check off");
}

TEST_F(LegacyLoopTest, PaddingIsNeverReadAsASetting) {
  for (uint8_t padding : {0x00, 0x01, 0xFF}) {
    for (uint8_t on : {0, 1}) {
      oldFilterPrefs(padding);
      legacy(on);
      Filter f{acl, clock};
      ASSERT_TRUE(f.load(&fs));
      EXPECT_EQ(f.getPrefs().loop_check, on) << (int)padding;
      EXPECT_EQ(f.getPrefs().whitelist_enabled, 0) << (int)padding;
    }
  }
  oldFilterPrefs(0xFF);  // DMC's older firmware: no /loop_prefs at all
  fs.raw(LEGACY_LOOP_PREFS_FILE).clear();
  EXPECT_EQ(loopAfterBoot(), "> Filter: loop check off");
}

TEST_F(LegacyLoopTest, AStoredOnWinsOverAnOldOff) {
  {
    Filter f{acl, clock};
    f.load(&fs);
    run(f, "filter loop on");
  }
  legacy(0);
  EXPECT_EQ(loopAfterBoot(), "> Filter: loop check on");
}

TEST_F(LegacyLoopTest, OnWithoutFilterPrefs) {
  legacy(1);  // `filter loop on` was the only thing ever set
  EXPECT_EQ(loopAfterBoot(), "> Filter: loop check on");
}

TEST_F(LegacyLoopTest, TheNewSettingWinsOnceStored) {
  oldFilterPrefs();
  legacy(1);
  {
    Filter f{acl, clock};
    f.load(&fs);
    run(f, "filter loop off");
  }
  EXPECT_EQ(loopAfterBoot(), "> Filter: loop check off");
}

TEST_F(LegacyLoopTest, AnyOtherChangeStoresIt) {
  oldFilterPrefs();
  legacy(1);
  {
    Filter f{acl, clock};
    f.load(&fs);
    run(f, "filter hash 2");
  }
  fs.raw(LEGACY_LOOP_PREFS_FILE).clear();
  EXPECT_EQ(loopAfterBoot(), "> Filter: loop check on");
}

TEST_F(LegacyLoopTest, FilterResetTurnsItOffForGood) {
  oldFilterPrefs();
  legacy(1);
  {
    Filter f{acl, clock};
    f.load(&fs);
    run(f, "filter reset");
  }
  EXPECT_EQ(loopAfterBoot(), "> Filter: loop check off");
}

TEST_F(LegacyLoopTest, DamagedFileIsIgnored) {
  oldFilterPrefs();
  fs.raw(LEGACY_LOOP_PREFS_FILE) = {'L', 'O', 'O', 'P', 1};
  EXPECT_EQ(loopAfterBoot(), "> Filter: loop check off");
  fs.raw(LEGACY_LOOP_PREFS_FILE) = {'X', 'O', 'O', 'P', 1, 1};
  EXPECT_EQ(loopAfterBoot(), "> Filter: loop check off");
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
