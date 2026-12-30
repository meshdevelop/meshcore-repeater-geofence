// The run block's counting (meshdevelop fork, GeoFenceRun.h): when a spam run
// starts and when it is over.
#include <gtest/gtest.h>

#include <string.h>

#include "../../examples/simple_repeater/Filter.h"

// src/Identity.cpp needs the ed25519 library, which the native env does not build.
mesh::Identity::Identity() { memset(pub_key, 0, sizeof(pub_key)); }

using GeoFenceRun::Settings;
using GeoFenceRun::Tracker;

static const uint32_t MIN = 60000;

static Settings only(uint8_t fast, uint8_t slow) {
  Settings s;
  s.enabled = true;
  s.fast_count = fast;
  s.slow_count = slow;
  return s;
}

TEST(GeoFenceRun, Defaults) {
  Settings s;
  EXPECT_FALSE(s.enabled);
  EXPECT_EQ(s.fast_count, 10);
  EXPECT_EQ(s.fast_mins, 10);
  EXPECT_EQ(s.slow_count, 20);
  EXPECT_EQ(s.slow_mins, 30);
}

TEST(GeoFenceRun, FastStartsExactlyAtTheThreshold) {
  Tracker t;
  Settings s = only(10, 0);
  for (int i = 0; i < 9; i++) t.noteHit(1000 + i);
  EXPECT_FALSE(t.update(2000, s));
  t.noteHit(2000);
  EXPECT_TRUE(t.update(2000, s));
  EXPECT_EQ(t.hits(), 10);
  EXPECT_EQ(t.runs(), 1u);
}

TEST(GeoFenceRun, SlowStartsExactlyAtTheThreshold) {
  Tracker t;
  Settings s = only(0, 20);
  for (int i = 0; i < 19; i++) t.noteThrough(i * MIN);
  EXPECT_FALSE(t.update(19 * MIN, s));
  t.noteThrough(19 * MIN);
  EXPECT_TRUE(t.update(19 * MIN, s));
}

TEST(GeoFenceRun, TimesExpireAfterTheirOwnWindow) {
  Tracker t;
  Settings s = only(3, 3);
  for (int i = 0; i < 3; i++) t.noteHit(0);
  EXPECT_TRUE(t.update(10 * MIN - 1, s));
  EXPECT_FALSE(t.update(10 * MIN, s));
  for (int i = 0; i < 3; i++) t.noteThrough(10 * MIN);
  EXPECT_TRUE(t.update(40 * MIN - 1, s));
  EXPECT_FALSE(t.update(40 * MIN, s));
  EXPECT_EQ(t.hits(), 0);
  EXPECT_EQ(t.through(), 0);
  EXPECT_EQ(t.runs(), 2u);
}

TEST(GeoFenceRun, ARunningCountNotFixedBlocks) {
  Tracker t;
  Settings s = only(3, 0);
  t.noteHit(1 * MIN);
  t.noteHit(9 * MIN);
  EXPECT_FALSE(t.update(10 * MIN + 1, s));
  t.noteHit(10 * MIN + 30000);   // 1, 9 and 10.5 minutes
  EXPECT_TRUE(t.update(10 * MIN + 30000, s));
  EXPECT_FALSE(t.update(11 * MIN, s));  // the first is gone
}

TEST(GeoFenceRun, EitherTriggerKeepsItOnAsOneRun) {
  Tracker t;
  Settings s = only(3, 5);
  for (int i = 0; i < 3; i++) { t.noteHit(0); t.noteThrough(0); }
  EXPECT_TRUE(t.update(0, s));
  for (int i = 0; i < 2; i++) t.noteThrough(5 * MIN);
  EXPECT_TRUE(t.update(5 * MIN, s));
  EXPECT_TRUE(t.update(20 * MIN, s));   // fast is over, slow still holds
  EXPECT_EQ(t.runs(), 1u);
  EXPECT_EQ(t.activeFor(20 * MIN), 20 * MIN);
  EXPECT_FALSE(t.update(30 * MIN, s));
  EXPECT_EQ(t.activeFor(30 * MIN), 0u);
}

TEST(GeoFenceRun, ATriggerCanBeOff) {
  Tracker t;
  for (int i = 0; i < 50; i++) { t.noteHit(0); t.noteThrough(0); }
  EXPECT_FALSE(t.update(1, only(0, 0)));
  EXPECT_TRUE(t.update(1, only(10, 0)));
  EXPECT_FALSE(t.update(1, only(0, 0)));
  EXPECT_TRUE(t.update(1, only(0, 20)));
}

TEST(GeoFenceRun, MoreThanItCanHold) {
  Tracker t;
  Settings s = only(100, 0);
  for (uint32_t i = 0; i < 350; i++) t.noteHit(i);
  EXPECT_TRUE(t.update(350, s));
  EXPECT_EQ(t.hits(), GeoFenceRun::MAX_COUNT);
  // it kept the newest: 250..349
  EXPECT_TRUE(t.update(250 + 10 * MIN - 1, s));
  EXPECT_FALSE(t.update(250 + 10 * MIN, s));
  EXPECT_EQ(t.hits(), 99);
}

TEST(GeoFenceRun, MillisWrap) {
  Tracker t;
  Settings s = only(3, 0);
  uint32_t start = 0xFFFFFFFFu - MIN;
  for (int i = 0; i < 3; i++) t.noteHit(start);
  EXPECT_TRUE(t.update(start + 2 * MIN, s));   // past the wrap
  EXPECT_FALSE(t.update(start + 10 * MIN, s));
}

TEST(GeoFenceRun, OffForgetsEverything) {
  Tracker t;
  Settings s = only(3, 0);
  for (int i = 0; i < 3; i++) t.noteHit(0);
  EXPECT_TRUE(t.update(1, s));
  s.enabled = false;
  EXPECT_FALSE(t.update(2, s));
  s.enabled = true;
  EXPECT_FALSE(t.update(3, s));
  EXPECT_EQ(t.hits(), 0);
}

TEST(GeoFenceRun, ResettingTheStatsDoesNotEndARun) {
  Tracker t;
  Settings s = only(3, 0);
  for (int i = 0; i < 3; i++) t.noteHit(0);
  EXPECT_TRUE(t.update(1, s));
  t.resetRuns();
  EXPECT_TRUE(t.update(2, s));
  EXPECT_EQ(t.runs(), 1u);   // the one going on
  EXPECT_FALSE(t.update(10 * MIN, s));
  t.resetRuns();
  EXPECT_EQ(t.runs(), 0u);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
